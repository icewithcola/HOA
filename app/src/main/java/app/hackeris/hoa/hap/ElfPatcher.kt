package app.hackeris.hoa.hap

object ElfPatcher {
    @JvmStatic
    external fun patchSo(path: String): Boolean

    /**
     * Patch GOT entries for "sigaction" in a loaded .so to point to
     * libb.so's bridge, bypassing libsigchain.so interception.
     * Returns the number of GOT entries patched.
     */
    @JvmStatic
    external fun patchGot(path: String): Int

    /**
     * Load an .so via native dlopen(RTLD_GLOBAL), bypassing the
     * Android classloader namespace so DT_NEEDED dependencies within
     * the HAP can resolve each other's symbols.
     * Returns 0 on success, -1 on failure.
     */
    @JvmStatic
    external fun nativeLoad(path: String): Int

    /**
     * Patch DT_RUNPATH (and DT_RPATH) of an ELF .so to "$ORIGIN"
     * so that DT_NEEDED dependencies resolve from the same directory.
     * Returns true if a RUNPATH/RPATH was found and patched.
     */
    @JvmStatic
    external fun patchRunpath(path: String): Boolean

    /**
     * Patch DT_SONAME and DT_NEEDED matching "libc++_shared.so" to
     * "libcpp_n1_oh.so" so OHOS std::__n1 libc++ does not collide with
     * Android NDK's libc++_shared.so (std::__ndk1).
     */
    @JvmStatic
    external fun patchLibcxx(path: String): Boolean

    /**
     * Rewrite UND signal symbol names (sigaction, sigprocmask, signal) in
     * .dynstr to libb.so aliases (hoa_sigac, hoa_sigmask, hoa_sg) on disk
     * before dlopen(), so constructors (.init/.init_array) resolve directly
     * to libb.so's musl ABI bridge instead of libsigchain.so/bionic.
     * Returns the number of symbols patched, or -1 on error.
     */
    @JvmStatic
    external fun patchSignals(path: String): Int

    /**
     * Load or promote a shared library in the caller's linker namespace
     * (clns) with RTLD_GLOBAL so its symbols are visible to subsequent
     * dlopen() calls without explicit DT_NEEDED entries.
     */
    @JvmStatic
    external fun loadGlobal(name: String): Boolean
}
