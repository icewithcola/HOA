"""Generates pure-ABC stub modules that ArkUI-X does not implement.

When the ability runtime cannot resolve an @ohos / @hms module, importing it
yields `undefined` and subclassing it aborts script evaluation with
"parent class is not constructor" before any page can be created.

Two modes:

1. Named exports (preferred): parse the module's .d.ts from the ArkUI-X SDK
   and emit one `export let <Name>` per namespace member, so both
   `import X from '...'` (default export stays a permissive Proxy) and
   `import { A, B } from '...'` resolve.

2. Fallback: a single permissive Proxy default export.

Usage:
  python3 scripts/gen_missing_sys_abc.py --es2abc <es2abc> \
      [--api-dir <sdk api dir>] [--out <abc out dir>] [--names a,b,c]

If --names is omitted, every @ohos/@hms module name in --modules-file is
processed (one line per module, e.g. "@ohos:data.preferences").
"""

import argparse
import glob
import os
import re
import subprocess
import sys

PROXY_HELPER = """\
function __hoaStub() {
    return new Proxy(function __noop() {}, {
        get(target, prop) {
            if (prop === 'then') return undefined;
            if (prop === 'prototype' || prop === 'name' || prop === 'length' ||
                prop === 'call' || prop === 'apply' || prop === 'bind') {
                return target[prop];
            }
            if (prop === 'toString' || prop === 'valueOf') return () => '';
            if (typeof prop === 'symbol') return __hoaStub();
            return __hoaStub();
        },
        apply() { return undefined; },
        construct() { return {}; }
    });
}
const __stub = __hoaStub();
export default __stub;
"""

# Extract top-level exported identifiers from a .d.ts file.
DECL_RE = re.compile(
    r'^[ \t]*(?:export[ \t]+)?(?:declare[ \t]+)?'
    r'(?:function|class|enum|interface|namespace|const|let|var|type)[ \t]+'
    r'([A-Za-z_$][A-Za-z0-9_$]*)', re.MULTILINE)
EXPORT_LIST_RE = re.compile(r'^\s*export\s*\{([^}]*)\}', re.MULTILINE)
EXPORT_KW_RE = re.compile(r'^\s*export\s+(?:default\s+)?(?:declare\s+)?'
                          r'(?:const|let|var|function|class|enum|interface|namespace)\s+'
                          r'([A-Za-z_$][A-Za-z0-9_$]*)', re.MULTILINE)


def dts_to_abc_path(api_dir: str, module_name: str) -> str:
    """@ohos:data.preferences -> @ohos.data.preferences.d.ts"""
    suffix = module_name.replace(':', '.', 1)
    for ext in ('.d.ts', '.d.ets'):
        p = os.path.join(api_dir, suffix + ext)
        if os.path.exists(p):
            return p
    return ''


# Hand-maintained export names for modules whose .d.ts is unavailable in the
# ArkUI-X SDK (HMS-only modules).  Add names here when the runtime reports
# "does not provide an export name X".
MANUAL_EXPORTS = {
    "@hms:ai.aiCaption": ["WindowManager", "AICaption", "aiCaption"],
    "@hms:core.account.LoginComponent": ["LoginComponent"],
    "@hms:core.appgalleryservice.productViewManager": ["ProductViewManager"],
    "@hms:collaboration.rcp": ["rcp"],
    "@hms:networkboost.netquality": ["netQuality"],
    "@ohos:data.sendablePreferences": ["sendablePreferences"],
    "@ohos:file.PhotoPickerComponent": ["PhotoPickerComponent"],
}


def collect_export_names(dts_path: str) -> list:
    names = set()
    text = open(dts_path, encoding='utf-8', errors='ignore').read()
    for m in DECL_RE.finditer(text):
        names.add(m.group(1))
    for m in EXPORT_KW_RE.finditer(text):
        names.add(m.group(1))
    for m in EXPORT_LIST_RE.finditer(text):
        for part in m.group(1).split(','):
            part = part.strip()
            if not part:
                continue
            alias = part.split(' as ')[-1].strip()
            if re.fullmatch(r'[A-Za-z_$][A-Za-z0-9_$]*', alias):
                names.add(alias)
    # Filter TS-only keywords that slipped in
    names.discard('default')
    return sorted(d for d in names if re.fullmatch(r'[A-Za-z_$][A-Za-z0-9_$]*', d))


def build_source(export_names: list) -> str:
    lines = [PROXY_HELPER]
    for n in export_names:
        lines.append(f'export let {n} = __stub;')
    return '\n'.join(lines) + '\n'


def compile_abc(name: str, source: str, es2abc: str, out_dir: str) -> bool:
    src_dir = os.path.join(out_dir, '_src')
    os.makedirs(src_dir, exist_ok=True)
    js_path = os.path.join(src_dir, name + '.js')
    abc_path = os.path.join(out_dir, name + '.abc')
    with open(js_path, 'w', encoding='utf-8') as f:
        f.write(source)
    proc = subprocess.run([es2abc, '--module', '--output', abc_path, js_path],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        print(f'[FAIL] {name}: {proc.stderr.strip()[:200]}', file=sys.stderr)
        return False
    print(f'[ OK ] {name}.abc ({os.path.getsize(abc_path)} bytes, {source.count("export let")} named exports)')
    return True


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser()
    parser.add_argument('--es2abc', required=True)
    parser.add_argument('--api-dir', default=os.path.join(root, 'arkui-x/interface/sdk-js/api'))
    parser.add_argument('--out', default=os.path.join(
        root, 'app/src/main/assets/sys/systemres/abc'))
    parser.add_argument('--names', default='',
                        help='comma separated abc basenames')
    parser.add_argument('--modules-file', default='',
                        help='file with @ohos:/@hms: module names, one per line')
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)

    targets = []
    if args.names:
        targets = [(n.strip(), '') for n in args.names.split(',') if n.strip()]
    elif args.modules_file:
        for line in open(args.modules_file):
            mod = line.strip()
            if not mod:
                continue
            # Runtime derives the abc basename from the last dotted segment,
            # lowercased: @ohos:app.ability.contextConstant -> contextconstant
            tail = mod.split(':', 1)[1] if ':' in mod else mod
            base = tail.rsplit('.', 1)[-1].lower()
            targets.append((base, mod))
    else:
        print('need --names or --modules-file', file=sys.stderr)
        return 2

    failures = 0
    for base, mod in targets:
        exports = []
        if mod:
            dts = dts_to_abc_path(args.api_dir, mod)
            if dts:
                exports = collect_export_names(dts)
            if mod in MANUAL_EXPORTS:
                exports = sorted(set(exports) | set(MANUAL_EXPORTS[mod]))
        source = build_source(exports)
        if not compile_abc(base, source, args.es2abc, args.out):
            failures += 1
    return 1 if failures else 0


if __name__ == '__main__':
    raise SystemExit(main())
