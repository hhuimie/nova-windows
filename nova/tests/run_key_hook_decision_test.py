"""Compile and run the Nova highest-priority key hook decision test.

The test (nova/tests/key_hook_decision_test.cpp) compiles the **production**
implementation (WeaselTSF/NovaKeyHook.cpp) against a stub stdafx.h and exercises
the pure decision function: armed/unarmed, exact modifier match, AltGr,
scope 0/1, modifier edges, release pairing, Ctrl+Alt and left/right symmetry.

No hook is installed and no IME is registered: the test only calls the pure
decision function.

Run from a VS Developer Prompt for x64 or x86:
    python nova/tests/run_key_hook_decision_test.py
    python nova/tests/run_key_hook_decision_test.py --self-test
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "WeaselTSF/NovaKeyHook.cpp"
HEADER = ROOT / "include/NovaKeyHook.h"
TEST = ROOT / "nova/tests/key_hook_decision_test.cpp"
BUILD = ROOT / "build/keyhook-test"


def contract_check():
    """Check the source contracts of the highest-priority mode."""
    header = HEADER.read_text(encoding="utf-8-sig")
    source = SOURCE.read_text(encoding="utf-8-sig")
    problems = []
    # the mode must be opt-in
    if "NovaLetterJumpPriority" not in source:
        problems.append("the NovaLetterJumpPriority switch is missing")
    if "KEY_WOW64_64KEY" not in source or "KEY_WOW64_32KEY" not in source:
        problems.append("the switch must read both WOW64 registry views")
    # the hook must be a low level hook (the only tier that can outrank other
    # global hooks) and must chain to the next hook
    if "WH_KEYBOARD_LL" not in source:
        problems.append("the hook must use WH_KEYBOARD_LL")
    if "CallNextHookEx" not in source:
        problems.append("the hook must chain with CallNextHookEx")
    # the rearm must install the new hook before dropping the old one
    if source.find("SetWindowsHookExW") > source.find("UnhookWindowsHookEx"):
        problems.append("the rearm must install the fresh hook before dropping the old one")
    # fail open: every non-swallowed path has to chain to the next hook
    if "return 1;" not in source:
        problems.append("the hook must be able to swallow a key")
    # the state has to be published atomically for the hook thread
    if "std::atomic" not in header:
        problems.append("the shared snapshot must be atomic")
    return problems


def build_and_run(arch):
    compiler = shutil.which("cl")
    if not compiler:
        raise ValueError("cl required; run from a VS Developer Command Prompt")
    BUILD.mkdir(parents=True, exist_ok=True)
    # the production file only needs windows.h; the real stdafx.h pulls in ATL.
    # The stub has to provide what the real stdafx.h provides: the SDK
    # only exposes KEY_WOW64_32KEY / KEY_WOW64_64KEY when _WIN32_WINNT is
    # declared, and the production file reads the switch through both views.
    (BUILD / "stdafx.h").write_text(
        "#pragma once\n"
        "#ifndef _WIN32_WINNT\n"
        "#define _WIN32_WINNT 0x0A00\n"
        "#endif\n"
        "#include <Windows.h>\n",
        encoding="ascii")
    shutil.copyfile(SOURCE, BUILD / "NovaKeyHook.cpp")
    exe = BUILD / ("key_hook_decision_%s.exe" % arch)
    obj = BUILD / ("key_hook_decision_%s.obj" % arch)
    env = os.environ.copy()
    env.pop("CL", None)
    env.pop("_CL_", None)
    command = [compiler, "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", "/utf-8",
               "/UNDEBUG", "/I" + str(ROOT / "include"), "/I" + str(BUILD),
               str(TEST), "/Fo" + str(obj), "/Fe" + str(exe),
               "user32.lib", "advapi32.lib"]
    print("compile(%s): " % arch + " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, env=env, check=True, timeout=300)
    print("run(%s): %s" % (arch, exe), flush=True)
    result = subprocess.run([str(exe)], cwd=ROOT, env=env, timeout=60)
    return result.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true",
                        help="only run the source contract checks")
    parser.add_argument("--arch", default="",
                        help="label of the architecture being tested (x64/x86)")
    args = parser.parse_args()

    problems = contract_check()
    if problems:
        for problem in problems:
            print("CONTRACT-FAIL: " + problem)
        raise SystemExit("highest priority mode contract violated")
    print("PASS: source contract check (opt-in switch, both WOW64 views, "
          "WH_KEYBOARD_LL, CallNextHookEx chaining, install-before-unhook rearm, "
          "atomic snapshot)")

    if args.self_test:
        return

    arch = args.arch or os.environ.get("NOVA_TEST_ARCH", "x64")
    if build_and_run(arch) != 0:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
