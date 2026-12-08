"""Lock official ordinary TSF callbacks; compile only fake boundary tests, no IME registration.
Run in a VS Developer Prompt; --self-test checks source/extraction without cl.
This does not prove physical keyboard or external host routing.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BASE = "37e3628a46896d6776471246630daf16d79a55ed"
SINK_SHA = "9cb120acec1b5503430ebdb0302e5df2e5c54e31d75036f8075f7f6d16c60d3a"
NAMES = ("OnTestKeyDown", "OnKeyDown", "OnTestKeyUp", "OnKeyUp")


def extract(source, name):
    matches = list(re.finditer(r"^STDMETHODIMP WeaselTSF::" + name + r"\([^{};]*\)\s*\{", source, re.M))
    if len(matches) != 1:
        raise ValueError(name + ": expected exactly one official callback")
    start = matches[0].start()
    end = matches[0].end()
    depth = 1
    while end < len(source) and depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    if depth:
        raise ValueError(name + ": unbalanced official callback")
    body = source[start:end]
    if "#" in body or '"' in body or "/*" in body or "//" in body:
        raise ValueError(name + ": callback changed; review extraction")
    return body


HARNESS = r'''
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <string>
struct ITfContext {};
class WeaselTSF {
 public:
  BOOL _fTestKeyDownPending = FALSE, _fTestKeyUpPending = FALSE;
  BOOL _async_edit = FALSE;
  unsigned calls = 0, downCalls = 0, updates = 0;
  LONG messageTime = 100;
  std::string keys;
  void _ProcessKeyEvent(WPARAM key, LPARAM lp, BOOL* eaten) {
    ++calls;
    if (!(static_cast<ULONG_PTR>(lp) & 0x80000000u)) {
      ++downCalls;
      keys += static_cast<char>(key + 'a' - 'A');
    }
    *eaten = TRUE;  // Test accepted: host should subsequently call Real.
  }
  void _UpdateComposition(ITfContext*) { ++updates; messageTime += 7; }
  STDMETHODIMP OnTestKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnTestKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*);
};
// @METHODS@
int main() {
  ITfContext context;
  BOOL eaten = FALSE;
  WeaselTSF paired;
  for (WPARAM key : {WPARAM('N'), WPARAM('I')}) {
    const auto before = paired.calls;
    const auto time = paired.messageTime;
    paired.OnTestKeyDown(&context, key, 1, &eaten);
    assert(eaten && paired.messageTime != time);
    paired.OnTestKeyDown(&context, key, 1, &eaten);  // Word-style repeated Test.
    paired.OnKeyDown(&context, key, 1, &eaten);
    assert(eaten && paired.calls == before + 1);
    paired.OnTestKeyUp(&context, key, static_cast<LPARAM>(0x80000001u), &eaten);
    paired.OnKeyUp(&context, key, static_cast<LPARAM>(0x80000001u), &eaten);
    assert(eaten && paired.calls == before + 2);
  }
  assert(paired.keys == "ni" && paired.downCalls == 2);
  WeaselTSF direct;
  direct.OnKeyDown(&context, 'N', 1, &eaten);
  direct.OnKeyDown(&context, 'N', 1, &eaten);  // Real-only host, same tick.
  assert(direct.keys == "nn" && direct.downCalls == 2);
  WeaselTSF repeat;
  for (unsigned index = 0; index < 3; ++index) {
    const LPARAM lp = index ? static_cast<LPARAM>(0x40000001u) : 1;
    repeat.OnTestKeyDown(&context, 'N', lp, &eaten);
    repeat.OnKeyDown(&context, 'N', lp, &eaten);
  }
  assert(repeat.keys == "nnn" && repeat.downCalls == 3);
  WeaselTSF release;
  release._async_edit = TRUE;
  release.OnTestKeyUp(&context, 'N', static_cast<LPARAM>(0x80000001u), &eaten);
  release.OnKeyUp(&context, 'N', static_cast<LPARAM>(0x80000001u), &eaten);
  assert(release.calls == 1 && release.keys.empty());
  std::puts("PASS: official Test/Real ni=ni, repeated Test, Real-only, held repeat and keyup (fake boundaries)");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    source = (ROOT / "WeaselTSF/KeyEventSink.cpp").read_text(encoding="utf-8-sig")
    if hashlib.sha256(source.encode()).hexdigest() != SINK_SHA:
        raise ValueError("TSF key sink differs from official " + BASE + "; review native changes first")
    methods = "\n\n".join(extract(source, name) for name in NAMES)
    print("PASS: official TSF key sink unchanged; four production callbacks extracted", flush=True)
    if args.self_test:
        return
    compiler = shutil.which("cl")
    if not compiler:
        raise ValueError("cl required; use a VS Developer Command Prompt")
    build = ROOT / "build/official-tsf-input"
    build.mkdir(parents=True, exist_ok=True)
    cpp, exe = build / "test.cpp", build / "test.exe"
    cpp.write_bytes(HARNESS.replace("// @METHODS@", methods).encode())
    environment = os.environ.copy()
    environment.pop("CL", None)
    environment.pop("_CL_", None)
    subprocess.run([compiler, "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", "/utf-8", "/UNDEBUG",
                    str(cpp), "/Fo" + str(build / "test.obj"), "/Fe" + str(exe)],
                   cwd=ROOT, env=environment, check=True, timeout=120)
    subprocess.run([str(exe)], cwd=ROOT, check=True, timeout=30)


if __name__ == "__main__":
    main()
