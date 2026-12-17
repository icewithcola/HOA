#!/usr/bin/env python3
"""Insert ArkUI C API exports into libarkui_android.map.

The Android version script ends with `local: *;`, which hides every
OH_ArkUI_* symbol compiled into libarkui_android.so. Kuikly resolves those
symbols through libace_ndk.z.so's DT_NEEDED edge. This script is idempotent
and does nothing when the map is absent (non-Android checkouts).
"""

import pathlib
import sys

MARKER = "OH_ArkUI_*;"
BLOCK = """    extern "C" {
      OH_ArkUI_*;
      OH_NativeXComponent_*;
      GetArkUIAnyFullNodeAPI;
      GetArkUIDrawableDescriptor;
    };
"""

OLD_BLOCK = """    extern "C" {
      OH_ArkUI_*;
      GetArkUIAnyFullNodeAPI;
      GetArkUIDrawableDescriptor;
    };
"""


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: patch_android_capi_map.py <map> <stamp>", file=sys.stderr)
        return 2
    map_path = pathlib.Path(sys.argv[1])
    stamp_path = pathlib.Path(sys.argv[2])
    stamp_path.parent.mkdir(parents=True, exist_ok=True)
    if map_path.is_file():
        text = map_path.read_text(encoding="utf-8")
        if MARKER not in text:
            needle = "  local:\n    *;"
            if needle not in text:
                print(f"version script has no local:* sentinel: {map_path}", file=sys.stderr)
                return 1
            text = text.replace(needle, BLOCK + needle, 1)
            map_path.write_text(text, encoding="utf-8")
        elif "OH_NativeXComponent_*;" not in text:
            # Older stamp state: the block exists but predates the
            # OH_NativeXComponent_* export. Upgrade it in place.
            text = text.replace(OLD_BLOCK, BLOCK, 1)
            map_path.write_text(text, encoding="utf-8")
    stamp_path.write_text("ok\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
