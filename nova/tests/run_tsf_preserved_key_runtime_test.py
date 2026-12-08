"""Compile extracted production TSF methods with fake COM/IPC boundaries.

Run from a VS Developer Command Prompt (cl + Windows SDK on PATH):
    python nova/tests/run_tsf_preserved_key_runtime_test.py
Portable extraction checks only:
    python nova/tests/run_tsf_preserved_key_runtime_test.py --self-test

This is a fake state-machine test, NOT Windows TSF or host-routing evidence.
No IME registration, server, network or third-party Python packages are used.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build/tsf-preserved-key"
GROUPS = ("registration", "failure", "sequence", "guard", "compartment")
METHODS = (
    "OnSetFocus", "_ResetKeyEventPending", "_HandleKeyEvent",
    "OnTestKeyDown", "OnKeyDown", "OnTestKeyUp", "OnKeyUp", "OnPreservedKey",
    "_InitPreservedKey", "_SyncPreservedKey", "_SetPreservedKeyRegistration",
    "_UninitPreservedKey",
)


def code_only(source):
    """Mask comments/literals without changing offsets; unsupported syntax fails shut."""
    output = list(source)
    index = 0
    while index < len(source):
        start = index
        if source.startswith('//', index):
            end = source.find('\n', index)
            end = len(source) if end < 0 else end
            if source[index:end].rstrip().endswith('\\'):
                raise ValueError("continued // comment is unsupported")
        elif source.startswith('/*', index):
            closing = source.find('*/', index + 2)
            if closing < 0:
                raise ValueError("unterminated block comment")
            end = closing + 2
        elif source.startswith('R"', index):
            raise ValueError("raw C++ strings are unsupported by this extractor")
        elif source[index] in ('"', "'"):
            quote = source[index]
            index += 1
            while index < len(source) and source[index] != quote:
                if source[index] == '\n':
                    raise ValueError("unterminated C++ literal")
                index += 2 if source[index] == '\\' else 1
            if index >= len(source):
                raise ValueError("unterminated C++ literal")
            end = index + 1
        else:
            index += 1
            continue
        output[start:end] = ['\n' if char == '\n' else ' ' for char in source[start:end]]
        index = end
    return ''.join(output)


def extract(source, pattern, label, block=True, semicolon=False):
    code = code_only(source)
    matches = list(re.finditer(pattern, code, re.M))
    if len(matches) != 1:
        raise ValueError(f"{label}: expected exactly one definition, got {len(matches)}")
    match = matches[0]
    end = match.end()
    if block:
        if code[end - 1] != '{':
            raise ValueError(f"{label}: expected opening brace")
        depth = 1
        while end < len(code) and depth:
            depth += (code[end] == '{') - (code[end] == '}')
            end += 1
        if depth:
            raise ValueError(f"{label}: unbalanced braces")
        if semicolon:
            following = re.match(r"\s*;", code[end:])
            if not following:
                raise ValueError(f"{label}: missing trailing semicolon")
            end += following.end()
    # Never lift code out of a conditional branch and silently make it active.
    depth = 0
    for directive in re.finditer(r"^[ \t]*#[ \t]*(\w+)[^\n]*", code[:end], re.M):
        if directive.start() >= match.start():
            raise ValueError(f"{label}: preprocessor directive inside extracted code")
        if directive[1] in ('if', 'ifdef', 'ifndef'):
            depth += 1
        elif directive[1] == 'endif':
            depth -= 1
        if depth < 0:
            raise ValueError(f"{label}: unmatched preprocessor conditional")
    if depth:
        raise ValueError(f"{label}: conditionally compiled definition is unsupported")
    return source[match.start():end]


def method(source, name):
    pattern = (r"^[ \t]*(?:void|bool|BOOL|STDMETHODIMP)[ \t]+WeaselTSF::"
               + re.escape(name) + r"\s*\([^{};]*\)\s*\{")
    return extract(source, pattern, "WeaselTSF::" + name)


def render(template, replacements):
    for marker, replacement in replacements.items():
        if template.count(marker) != 1:
            raise ValueError(f"expected exactly one template marker: {marker}")
        template = template.replace(marker, replacement)
    if re.search(r"@[A-Z_]+@", template):
        raise ValueError("unresolved template marker")
    return template


def self_test():
    body = 'BOOL WeaselTSF::Probe() { const char* s = "}"; /* } */ return TRUE; }'
    if method(body, 'Probe') != body:
        raise ValueError("extractor changed production text")
    invalid = (
        '', '// ' + body, '/* ' + body + ' */', body + '\n' + body,
        '#if 0\n' + body + '\n#endif',
        'BOOL WeaselTSF::Probe() { /* unterminated',
        'BOOL WeaselTSF::Probe() { return TRUE;',
        'BOOL WeaselTSF::Probe() {\n#if 1\nreturn TRUE;\n#endif\n}',
        'BOOL WeaselTSF::Probe() { "unterminated',
    )
    for source in invalid:
        try:
            method(source, 'Probe')
        except ValueError:
            continue
        raise ValueError("extractor accepted missing/duplicate/disabled/malformed definition")
    for template in ('', '// @METHODS@\n// @METHODS@', '// @METHODS@\n// @UNKNOWN@'):
        try:
            render(template, {'// @METHODS@': body})
        except ValueError:
            continue
        raise ValueError("renderer accepted missing/duplicate/unknown marker")
    print("PASS: strict extraction/placeholder self-checks", flush=True)


def generate():
    paths = [ROOT / "WeaselTSF" / name for name in
             ("KeyEventSink.cpp", "WeaselTSF.h", "Composition.cpp", "Compartment.cpp")]
    paths.append(Path(__file__).with_name("tsf_preserved_key_harness.cpp.in"))
    raw = [path.read_bytes() for path in paths]
    sink, header, composition, compartment, template = [data.decode('utf-8-sig') for data in raw]
    helpers = [extract(sink, r"^constexpr auto MakePreservedKeyGuids\s*\([^{};]*\)\s*\{",
                       "MakePreservedKeyGuids")]
    for name in ("kPreservedKeyGuids", "kLetterJumpModifiers"):
        helpers.append(extract(sink, r"^static (?:constexpr auto|const DWORD) "
                               + name + r"(?:\[\])?\s*=[^;]*;", name, block=False))
    helpers.append(extract(sink, r"^static DWORD PreservedKeyModifiers\s*\([^{};]*\)\s*\{",
                           "PreservedKeyModifiers"))
    pending = extract(header, r"^[ \t]*struct PendingKeyEvent\s*\{", "PendingKeyEvent",
                      semicolon=True)
    methods = [method(sink, name) for name in METHODS]
    methods += [method(composition, "_AbortComposition"), method(compartment, "_IsKeyboardDisabled")]
    generated = render(template, {
        '// @GUID_HELPERS@': '\n\n'.join(helpers),
        '// @PENDING_TYPE@': pending,
        '// @METHODS@': '\n\n'.join(methods),
    })
    hashes = {path.relative_to(ROOT).as_posix(): hashlib.sha256(data).hexdigest()
              for path, data in zip(paths, raw)}
    # Read once, hash exactly what was extracted, and fail if a concurrent edit landed.
    if any(path.read_bytes() != data for path, data in zip(paths, raw)):
        raise ValueError("production inputs changed during extraction; rerun")
    return generated, hashes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true', help='check extraction only; no cl required')
    args = parser.parse_args()
    self_test()
    generated, hashes = generate()
    print(f"Extracted {len(METHODS) + 2} production methods + GUID helpers + PendingKeyEvent", flush=True)
    if args.self_test:
        return 0
    compiler = shutil.which('cl')
    if os.name != 'nt' or not compiler:
        raise ValueError("cl/Windows SDK required: run in a VS Developer Command Prompt")
    BUILD.mkdir(parents=True, exist_ok=True)
    cpp = BUILD / 'tsf_preserved_key_harness.cpp'
    exe = BUILD / 'tsf_preserved_key_harness.exe'
    cpp.write_text(generated, encoding='utf-8', newline='\n')
    environment = os.environ.copy()
    # Do not let CI's implicit CL flags disable the assertions or select another output.
    environment.pop('CL', None)
    environment.pop('_CL_', None)
    command = [compiler, '/nologo', '/std:c++17', '/EHsc', '/W4', '/utf-8', '/Od', '/UNDEBUG',
               str(cpp), '/Fo' + str(cpp.with_suffix('.obj')), '/Fe' + str(exe),
               '/link', 'user32.lib', 'uuid.lib']
    receipt = {'scope': 'fake state-machine; NOT Windows TSF/host routing',
               'inputs_sha256': hashes, 'generated_sha256': hashlib.sha256(generated.encode()).hexdigest(),
               'command': command, 'groups': {}}
    receipt_path = BUILD / 'receipt.json'
    # Erase a previous success receipt before starting; no stale pass on tool failure.
    receipt_path.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    print('> ' + subprocess.list2cmdline(command), flush=True)
    receipt['compile_exit'] = subprocess.run(command, cwd=BUILD, env=environment, timeout=120).returncode
    if receipt['compile_exit'] == 0:
        for group in GROUPS:
            print('> ' + subprocess.list2cmdline([str(exe), group]), flush=True)
            receipt['groups'][group] = subprocess.run([str(exe), group], cwd=BUILD, timeout=30).returncode
    receipt_path.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    failed = receipt['compile_exit'] != 0 or any(receipt['groups'].values())
    print(('FAIL' if failed else 'PASS') + ': fake state-machine; NOT Windows TSF/host routing', flush=True)
    print(f'Receipt: {receipt_path}', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.TimeoutExpired) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        sys.exit(1)
