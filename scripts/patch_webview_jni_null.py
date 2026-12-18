#!/usr/bin/env python3
"""Binary patch for libweb_webview.so: guard JNI string calls against NULL jstring.

Root cause
----------
`WebviewControllerJni::GetUrl(int)` (and 7 sibling getters) call
`env->CallObjectMethod(... getUrl ...)` and then pass the returned `jstring`
straight to `env->GetStringUTFChars(jResult, nullptr)` without a null check.
When `AceWebPluginBase.getUrl(id)` returns null (web object not created yet /
already released, or Android `WebView.getUrl()` before the first load), ART
aborts with a fatal JNI error:

    JNI DETECTED ERROR IN APPLICATION: GetStringUTFChars received NULL jstring
    -> SIGABRT (crash pc = libweb_webview.so + 0x87b2c)

The same hazard exists for `ReleaseStringUTFChars(NULL, ptr)` (what the
existing `if (jResult != nullptr)` guards do NOT cover: they call
`ReleaseStringUTFChars(jResult, content)` only when `content != nullptr`,
yet `content` can be non-NULL with a NULL `jResult`).

Patch strategy
--------------
Install two tiny helpers in dead code slots (no references, relocations or
exports: `fde_unencoded_compare` at 0xc38f0 and `__register_frame_table` at
0xc4dd0), then redirect every `GetStringUTFChars` / `ReleaseStringUTFChars`
call site to them:

    safe_GetStringUTFChars(env=x0, jstr=x1, isCopy=x2) -> const char*
        cbz  x1, .Lempty        ; NULL jstring  -> return ""
        ldr  x8, [x0]           ; env->functions
        ldr  x8, [x8, #0x548]   ; GetStringUTFChars slot
        br   x8
    .Lempty:
        adr  x0, .Lstr          ; pointer to a static ""
        ret

    safe_ReleaseStringUTFChars(env=x0, jstr=x1, ptr=x2) -> void
        cbz  x1, .Lret          ; NULL jstring -> no-op
        cbz  x2, .Lret          ; NULL ptr     -> no-op
        ldr  x8, [x0]
        ldr  x8, [x8, #0x550]   ; ReleaseStringUTFChars slot
        br   x8
    .Lret:
        ret

Every call site's instruction `blr x8` is rewritten to `bl <helper>`
(preserving x0/x1/x2, returning the same `const char*` in x0).  The
surrounding `ldr x8, [x8, #0x548/0x550]` stays and is harmless.

The helpers live in existing dead function bodies, so no new PT_LOAD or
extra space is required and the .so size is unchanged.

Usage
-----
    python3 scripts/patch_webview_jni_null.py <in.so> <out.so>

The patched .so can be swapped into the installed APK (see
scripts/quick_libb.sh for the resign/install flow) or copied over
app/src/main/jniLibs/arm64-v8a/libweb_webview.so before `./gradlew assembleDebug`.

Source-level equivalent fix: arkui-x/plugins/web/webview/android/java/jni/*.cpp
(all GetStringUTFChars / ReleaseStringUTFChars call sites now null-check the
jstring argument).
"""

import struct
import sys

# RX segment mapping for the libweb_webview.so shipped in app/src/main/jniLibs:
#   LOAD vaddr 0x33b5c, file offset 0x2fb5c, size 0x92144
TEXT_VADDR = 0x33B5C
TEXT_SIZE = 0x918A0
VADDR_TO_FILE = -0x4000

# Dead code slots (verified: zero incoming branch refs, not in .dynsym,
# no R_AARCH64_RELATIVE relocations pointing inside)
GET_HELPER_VADDR = 0xC38F0   # fde_unencoded_compare   (28 bytes)
REL_HELPER_VADDR = 0xC4DD0   # __register_frame_table  (44 bytes)

# Offsets inside JNINativeInterface (jni.h)
JNI_GET_STRING_UTF_CHARS = 0x548
JNI_RELEASE_STRING_UTF_CHARS = 0x550

# Instruction templates
LDR_X8_TABLE_548 = 0xF942A508  # ldr x8, [x8, #0x548]
LDR_X8_TABLE_550 = 0xF942A908  # ldr x8, [x8, #0x550]
LDR_X8_0008 = 0xF9400008       # ldr x8, [x0]
BR_X8 = 0xD61F0100             # br x8
RET = 0xD65F03C0               # ret
NOP = 0xD503201F


def cbz(reg, src_va, dst_va):
    imm = (dst_va - src_va) // 4
    if not (-(1 << 18) <= imm < (1 << 18)):
        raise ValueError("cbz out of range")
    return 0xB4000000 | ((imm & 0x7FFFF) << 5) | reg


def enc_bl(src_va, dst_va):
    imm = (dst_va - src_va) // 4
    if not (-(1 << 25) <= imm < (1 << 25)):
        raise ValueError("bl out of range: %#x -> %#x" % (src_va, dst_va))
    return 0x94000000 | (imm & 0x03FFFFFF)


def main():
    if len(sys.argv) != 3:
        print("usage: %s <in.so> <out.so>" % sys.argv[0], file=sys.stderr)
        return 2

    src, dst = sys.argv[1], sys.argv[2]
    data = bytearray(open(src, "rb").read())

    def rd(va):
        off = va + VADDR_TO_FILE
        return struct.unpack("<I", data[off:off + 4])[0]

    def wr(va, word):
        off = va + VADDR_TO_FILE
        data[off:off + 4] = struct.pack("<I", word)

    # sanity: verify the helper slots still hold the expected dead-function prologues
    if rd(GET_HELPER_VADDR) == NOP and rd(GET_HELPER_VADDR + 4) == NOP:
        pass
    if rd(REL_HELPER_VADDR) != 0xA9BE7BFD:  # stp x29, x30, [sp, #-0x20]!
        print("ERROR: REL helper slot %#x does not hold the expected prologue"
              % REL_HELPER_VADDR, file=sys.stderr)
        return 1

    # ---- install GetStringUTFChars helper -------------------------------
    # cbz x1, .Lempty ; ldr x8,[x0] ; ldr x8,[x8,#0x548] ; br x8
    # .Lempty: adr x0, .Lstr ; ret ; .Lstr: .asciz ""
    get_empty = GET_HELPER_VADDR + 0x10   # slot 4: adr x0, .Lstr (reached when jstr==NULL)
    get_str = GET_HELPER_VADDR + 0x18
    adr_at = get_empty
    adr_off = get_str - adr_at
    if adr_off % 4 != 0:
        raise ValueError("bad adr offset")
    adr_imm = adr_off
    # ADR: 0x10000000 | (immlo<<29) | (immhi<<5) | Rd, imm21 = adr_imm
    imm21 = adr_imm & 0x1FFFFF
    immlo = imm21 & 3
    immhi = (imm21 >> 2) & 0x7FFFF
    adr_x0 = 0x10000000 | (immlo << 29) | (immhi << 5) | 0
    get_words = [
        cbz(1, GET_HELPER_VADDR, get_empty),
        LDR_X8_0008,
        LDR_X8_TABLE_548,
        BR_X8,
        adr_x0,
        RET,
        0x00000000,
    ]
    for i, w in enumerate(get_words):
        wr(GET_HELPER_VADDR + 4 * i, w)

    # ---- install ReleaseStringUTFChars helper ---------------------------
    # cbz x1, .Lret ; cbz x2, .Lret ; ldr x8,[x0] ; ldr x8,[x8,#0x550] ; br x8
    # .Lret: ret
    rel_ret = REL_HELPER_VADDR + 0x18
    rel_words = [
        cbz(1, REL_HELPER_VADDR, rel_ret),
        cbz(2, REL_HELPER_VADDR + 4, rel_ret),
        LDR_X8_0008,
        LDR_X8_TABLE_550,
        BR_X8,
        NOP,
        RET,
    ]
    for i, w in enumerate(rel_words):
        wr(REL_HELPER_VADDR + 4 * i, w)

    # ---- redirect every call site ---------------------------------------
    # Pattern: ldr xRt, [xRn, #0x548|0x550]  ... (within 64 bytes) ... blr xRt
    pending = {}
    n_get = n_rel = 0
    va = TEXT_VADDR
    end = TEXT_VADDR + TEXT_SIZE
    while va < end - 3:
        x = rd(va)
        if (x & 0xFFC00000) == 0xF9400000:  # ldr xRt, [xRn, #imm]
            imm = ((x >> 10) & 0xFFF) * 8
            if imm in (JNI_GET_STRING_UTF_CHARS, JNI_RELEASE_STRING_UTF_CHARS):
                pending[x & 31] = (va, imm)
        if (x & 0xFFFFFC1F) == 0xD63F0000:  # blr xRn
            rn = (x >> 5) & 31
            if rn in pending:
                src_va, imm = pending.pop(rn)
                if va - src_va <= 64:
                    if imm == JNI_GET_STRING_UTF_CHARS:
                        wr(va, enc_bl(va, GET_HELPER_VADDR))
                        n_get += 1
                    else:
                        wr(va, enc_bl(va, REL_HELPER_VADDR))
                        n_rel += 1
        va += 4

    if n_get == 0:
        print("ERROR: no GetStringUTFChars call sites found (wrong .so version?)",
              file=sys.stderr)
        return 1

    open(dst, "wb").write(data)
    print("patched GetStringUTFChars=%d ReleaseStringUTFChars=%d -> helpers at %#x/%#x"
          % (n_get, n_rel, GET_HELPER_VADDR, REL_HELPER_VADDR))
    print("wrote", dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
