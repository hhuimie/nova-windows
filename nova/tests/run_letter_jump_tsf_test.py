"""Compile production TSF callback slices and exercise mixed dispatch.

Run from a VS Developer Prompt for the selected x64 or x86 toolchain. This
uses fake COM and IPC boundaries; it never registers or installs the IME.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "WeaselTSF/KeyEventSink.cpp"
POLICY = ROOT / "include/NovaLetterJumpTSF.h"
BUILD = ROOT / "build/letter-jump-tsf"

HARNESS = r'''#include <windows.h>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>
struct ITfContext {};
namespace nova { namespace tsf { enum LetterJumpModifier : unsigned { kNoModifier=0, kControl=1, kAlt=2, kShift=4, kWindows=8, kAltGr=16 }; bool ExactLetterJumpModifier(unsigned, unsigned); bool CanDispatchPreservedLetterJump(bool,bool,unsigned,unsigned); } }
namespace weasel {
struct KeyEvent { unsigned keycode, mask; KeyEvent(unsigned k,unsigned m):keycode(k),mask(m){} };
struct Client { unsigned calls=0, key=0, mask=0; bool ProcessKeyEvent(KeyEvent e){++calls;key=e.keycode;mask=e.mask;return true;} };
}
static unsigned configuredModifier = nova::tsf::kControl;
static unsigned LetterJumpConfiguredModifier(){return configuredModifier;}
// @GUID@
class WeaselTSF {
 public:
  BOOL _fTestKeyDownPending=FALSE,_fTestKeyUpPending=FALSE,_async_edit=FALSE;
  bool _novaLetterJumpOwned[3][26]{};
  bool _novaLetterJumpAltConsumed=false;
  WPARAM _novaLetterJumpAltKey=0;
  bool _novaLetterJumpAltExtended=false;
  DWORD _novaLetterJumpAppliedModifier=static_cast<DWORD>(-1);
  BOOL _novaLetterJumpRegistrationRetry=TRUE;
  unsigned refreshes=0;
  unsigned physicalModifiers=nova::tsf::kControl;
  bool authorized=true;
  unsigned calls=0,updates=0;
  std::string keys;
  weasel::Client m_client;
  bool _LetterJumpAuthorized(ITfContext*){return authorized;}
  unsigned _LetterJumpPhysicalModifiers(){return physicalModifiers;}
  bool _EnsureServerConnected(){return true;}
  void _RefreshLetterJumpPreservedKeys(){++refreshes;_novaLetterJumpAppliedModifier=configuredModifier;_novaLetterJumpRegistrationRetry=FALSE;}
  void _UpdateComposition(ITfContext*, bool){++updates;}
  void _ProcessKeyEvent(WPARAM key,LPARAM,BOOL* eaten){++calls;keys+=static_cast<char>(key);*eaten=m_client.ProcessKeyEvent(weasel::KeyEvent(static_cast<unsigned>(key-'A'+'a'),configuredModifier==nova::tsf::kControl?4:(configuredModifier==nova::tsf::kAlt?8:12)));}
  bool _RouteLetterJumpKey(ITfContext*,WPARAM,LPARAM,BOOL*,bool);
  STDMETHODIMP OnTestKeyDown(ITfContext*,WPARAM,LPARAM,BOOL*);
  STDMETHODIMP OnKeyDown(ITfContext*,WPARAM,LPARAM,BOOL*);
  STDMETHODIMP OnTestKeyUp(ITfContext*,WPARAM,LPARAM,BOOL*);
  STDMETHODIMP OnKeyUp(ITfContext*,WPARAM,LPARAM,BOOL*);
  STDMETHODIMP OnPreservedKey(ITfContext*,REFGUID,BOOL*);
};
// @METHODS@
static void check(bool ok,const char* message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(2);}}
static void mixed(unsigned order){
  ITfContext ctx; WeaselTSF ime; BOOL eaten=FALSE;
  ime._novaLetterJumpOwned[0][0]=true;
  GUID guid=LetterJumpGuid(0,0);
  if(order==0){ime.OnTestKeyDown(&ctx,'A',1,&eaten);check(!eaten&&ime.calls==0,"Test defers without dispatch");ime.OnPreservedKey(&ctx,guid,&eaten);check(eaten&&ime.m_client.calls==1,"Preserved owns dispatch");ime.OnKeyDown(&ctx,'A',1,&eaten);check(!eaten&&ime.m_client.calls==1,"Real does not replay");}
  if(order==1){ime.OnPreservedKey(&ctx,guid,&eaten);check(eaten&&ime.m_client.calls==1,"Preserved first dispatch");ime.OnTestKeyDown(&ctx,'A',1,&eaten);ime.OnKeyDown(&ctx,'A',1,&eaten);check(ime.m_client.calls==1,"later Test/Real do not replay");}
  if(order==2){ime.OnTestKeyDown(&ctx,'A',1,&eaten);ime.OnKeyDown(&ctx,'A',1,&eaten);check(ime.m_client.calls==0,"Test/Real defer");ime.OnPreservedKey(&ctx,guid,&eaten);check(eaten&&ime.m_client.calls==1,"late Preserved dispatches once");}
  check(ime.m_client.key=='a'&&ime.m_client.mask==4,"letter and Ctrl mask preserved");
}
static void mixedAlt(unsigned modifier,unsigned group,unsigned key){
  ITfContext ctx;WeaselTSF ime;BOOL eaten=FALSE;const unsigned previous=configuredModifier;configuredModifier=modifier;ime.physicalModifiers=modifier;ime._novaLetterJumpOwned[group][key-'A']=true;
  ime.OnTestKeyDown(&ctx,key,1,&eaten);check(!eaten&&ime.m_client.calls==0,"Alt combo Test defers");
  GUID guid=LetterJumpGuid(group,key-'A');ime.OnPreservedKey(&ctx,guid,&eaten);check(eaten&&ime.m_client.calls==1,"Alt combo Preserved dispatches once");
  ime.OnKeyDown(&ctx,key,1,&eaten);check(!eaten&&ime.m_client.calls==1,"Alt combo Real does not replay");
  check(ime.m_client.mask==modifier*4,"Alt combo forwards selected mask");configuredModifier=previous;
}
int main(){
  mixed(0);mixed(1);mixed(2);
  mixedAlt(nova::tsf::kAlt,1,'B');
  mixedAlt(nova::tsf::kControl|nova::tsf::kAlt,2,'C');
  ITfContext ctx; BOOL eaten=FALSE; GUID a=LetterJumpGuid(0,0);
  WeaselTSF repeat;repeat._novaLetterJumpOwned[0][0]=true;
  repeat.OnPreservedKey(&ctx,a,&eaten);repeat.OnPreservedKey(&ctx,a,&eaten);
  check(repeat.m_client.calls==2,"distinct physical repeats are not folded");
  WeaselTSF wrong;wrong._novaLetterJumpOwned[0][0]=true;wrong.physicalModifiers=nova::tsf::kControl|nova::tsf::kShift;
  wrong.OnPreservedKey(&ctx,a,&eaten);check(wrong.m_client.calls==0&&!eaten,"extra Shift is rejected");
  WeaselTSF inactive;inactive._novaLetterJumpOwned[0][0]=true;inactive.authorized=false;
  inactive.OnPreservedKey(&ctx,a,&eaten);check(inactive.m_client.calls==0&&!eaten,"stale ownership is not authorization");
  WeaselTSF failed;failed.OnPreservedKey(&ctx,a,&eaten);check(failed.m_client.calls==0&&!eaten,"registration failure does not invent ownership");
  failed.OnTestKeyDown(&ctx,'A',1,&eaten);check(!eaten&&failed.calls==0,"unregistered shortcut passes to app");
  WeaselTSF alt;configuredModifier=nova::tsf::kAlt;alt.physicalModifiers=nova::tsf::kAlt;
  check(alt._RouteLetterJumpKey(&ctx,VK_MENU,0,&eaten,false)&&eaten,"Alt down is consumed");
  alt.authorized=false;alt.physicalModifiers=0;
  check(alt._RouteLetterJumpKey(&ctx,VK_MENU,static_cast<LPARAM>(0x80000000u),&eaten,true)&&eaten,"Alt up stays consumed after focus/state change");
  check(!alt._novaLetterJumpAltConsumed,"Real key-up clears Alt ownership");
  configuredModifier=nova::tsf::kControl;
  std::puts("PASS: mixed Test/Real/Preserved orders; ordinary failure; exact modifiers; repeated keys; paired Alt menu handling");
}
'''

def extract(source, name, prefix=r"(?:STDMETHODIMP|bool) WeaselTSF::"):
    match = re.search(r"^" + prefix + re.escape(name) + r"\([^{};]*\)\s*\{", source, re.M)
    if not match:
        raise ValueError("missing production method: " + name)
    end = match.end()
    depth = 1
    while end < len(source) and depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    if depth:
        raise ValueError("unbalanced production method: " + name)
    return source[match.start():end]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test",action="store_true")
    args=parser.parse_args()
    source=SOURCE.read_text(encoding="utf-8-sig")
    names=("_RouteLetterJumpKey","OnTestKeyDown","OnKeyDown","OnTestKeyUp","OnKeyUp","OnPreservedKey")
    methods="\n\n".join(extract(source,n) for n in names)
    guid=extract(source,"LetterJumpGuid",prefix=r"GUID ")
    policy=POLICY.read_text(encoding="utf-8")
    if "CanDispatchPreservedLetterJump" not in source or "_novaLetterJumpOwned[group][letter]" not in source:
        raise ValueError("production preserved ownership gate missing")
    if "_novaLetterJumpAltConsumed" not in source:
        raise ValueError("paired Alt ownership missing")
    print("PASS: extracted real Test/Real/Preserved callbacks and shared policy",flush=True)
    if args.self_test:return
    compiler=shutil.which("cl")
    if not compiler:raise ValueError("cl required; use a VS Developer Command Prompt")
    BUILD.mkdir(parents=True,exist_ok=True)
    code=HARNESS.replace("// @GUID@",guid).replace("// @METHODS@",methods)
    # Embed the actual tested policy header, independent of production include paths.
    code=code.replace("namespace nova { namespace tsf { enum LetterJumpModifier : unsigned { kNoModifier=0, kControl=1, kAlt=2, kShift=4, kWindows=8, kAltGr=16 }; bool ExactLetterJumpModifier(unsigned, unsigned); bool CanDispatchPreservedLetterJump(bool,bool,unsigned,unsigned); } }",policy)
    env=os.environ.copy();env.pop("CL",None);env.pop("_CL_",None)
    def build_run(filename,contents,expect_success):
        cpp=BUILD/(filename+".cpp");exe=BUILD/(filename+".exe")
        cpp.write_text(contents,encoding="utf-8")
        subprocess.run([compiler,"/nologo","/std:c++17","/EHsc","/W4","/WX","/UNDEBUG",str(cpp),"/Fo"+str(BUILD/(filename+".obj")),"/Fe"+str(exe),"User32.lib"],cwd=ROOT,env=env,check=True,timeout=120)
        if expect_success:
            result=subprocess.run([str(exe)],cwd=ROOT,env=env,check=False,timeout=30)
        else:
            result=subprocess.run([str(exe)],cwd=ROOT,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=False,timeout=30)
        if (result.returncode==0)!=expect_success:raise ValueError(filename+" returned unexpected status "+str(result.returncode))
    build_run("positive",code,True)
    broken_source=source.replace("_LetterJumpAuthorized(pContext) &&\n                  modifier == LetterJumpConfiguredModifier(),","true && modifier == LetterJumpConfiguredModifier(),",1)
    if broken_source==source:raise ValueError("negative mutation anchor missing")
    broken_methods="\n\n".join(extract(broken_source,n) for n in names)
    build_run("mutation",code.replace(methods,broken_methods),False)
    print("PASS: positive suite and authorization-removal negative mutation",flush=True)
if __name__=="__main__":main()
