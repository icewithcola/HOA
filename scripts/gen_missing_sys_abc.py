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

# Native-module lookup resolves named exports by inspecting the *own*
# properties of the default export object (a Proxy's get trap is bypassed).
# Emit a real function carrying every name as an own property so both
# `import X from` (subclassable) and `import { Y } from` resolve.
NAMED_HELPER_TEMPLATE = """\
function __stub() {{}}
"""



# Modules whose stub must be a real @Sendable class (ARKTS shared memory type
# checking rejects Proxy values assigned to sendable class fields).
SPECIAL_TS_SOURCES = {
    # HAP startup tasks declare `@Sendable class X extends StartupTask`; the
    # base must therefore be a genuine sendable class (ArkTS rejects deriving
    # a @Sendable class from a non-sendable value with "Class not derived from
    # a sendable object").
    "startuptask": """\
/* HAP startup tasks declare `@Sendable class X extends StartupTask`.  Using
 * the decorator form here fails at runtime ("Sendable is not defined"), so
 * emit a plain class carrying the same two overridable methods. */
class StartupTask {
    init(context: Object): Promise<Object | void> { return Promise.resolve(); }
    onDependencyCompleted(dependency: string, result: Object): void {}
}

export default StartupTask;
""",
    "sendablepreferences": """\
@Sendable class PrefStub {
    getSync(key: string, defValue: string): string { return defValue; }
    putSync(key: string, value: string): void {}
    hasSync(key: string): boolean { return false; }
    deleteSync(key: string): void {}
    flushSync(): void {}
    clearSync(): void {}
    getAllSync(): Record<string, string> { return {}; }
    get(key: string, defValue: string): Promise<string> { return Promise.resolve(defValue); }
    put(key: string, value: string): Promise<void> { return Promise.resolve(); }
    has(key: string): Promise<boolean> { return Promise.resolve(false); }
    delete(key: string): Promise<void> { return Promise.resolve(); }
    flush(): Promise<void> { return Promise.resolve(); }
    clear(): Promise<void> { return Promise.resolve(); }
}

const sendablePreferences = {
    getPreferencesSync(context: Object, options: Object): PrefStub { return new PrefStub(); },
    getPreferences(context: Object, options: Object): Promise<PrefStub> { return Promise.resolve(new PrefStub()); },
};

export default sendablePreferences;
""",
}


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
    """Emit a stub module.

    The module's default export is a real function (so `class X extends mod`
    works) with every imported name attached as an *own* property.  Named
    imports are resolved by inspecting own properties of the default export,
    so a Proxy alone is not enough.
    """
    if not export_names:
        return PROXY_HELPER
    lines = ['function __stub() {}']
    lines.append('function __mk() {')
    lines.append('    return new Proxy(__stub, {')
    lines.append('        get(target, prop) {')
    lines.append("            if (prop === 'then') return undefined;")
    lines.append("            if (prop === 'prototype' || prop === 'name' || prop === 'length' ||")
    lines.append("                prop === 'call' || prop === 'apply' || prop === 'bind') {")
    lines.append('                return target[prop];')
    lines.append('            }')
    lines.append("            if (typeof prop === 'symbol') return target;")
    lines.append('            return target;')
    lines.append('        },')
    lines.append('        apply() { return undefined; },')
    lines.append('        construct() { return {}; }')
    lines.append('    });')
    lines.append('}')
    lines.append('const __proxy = __mk();')
    for n in export_names:
        lines.append(f'__stub.{n} = __stub;')
    lines.append('__stub.default = __proxy;')
    lines.append('__stub.__esModule = true;')
    lines.append('export default __stub;')
    return '\n'.join(lines) + '\n'


def compile_abc(name: str, source: str, es2abc: str, out_dir: str,
                is_ts: bool = False) -> bool:
    src_dir = os.path.join(out_dir, '_src')
    os.makedirs(src_dir, exist_ok=True)
    ext = '.ts' if is_ts else '.js'
    js_path = os.path.join(src_dir, name + ext)
    abc_path = os.path.join(out_dir, name + '.abc')
    with open(js_path, 'w', encoding='utf-8') as f:
        f.write(source)
    cmd = [es2abc, '--module', '--output', abc_path]
    if is_ts:
        cmd += ['--extension', 'ts']
    cmd.append(js_path)
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        print(f'[FAIL] {name}: {proc.stderr.strip()[:200]}', file=sys.stderr)
        return False
    n_named = source.count('__stub.') - 4  # discount helper assigns
    print(f'[ OK ] {name}.abc ({os.path.getsize(abc_path)} bytes, ~{max(n_named, 0)} named exports)')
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
        if base in SPECIAL_TS_SOURCES:
            if not compile_abc(base, SPECIAL_TS_SOURCES[base], args.es2abc,
                               args.out, is_ts=True):
                failures += 1
            continue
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
