"""Compile actual TSF letter-jump authorization and preserved-key lifecycle methods.

Run from a VS Developer Prompt for x64 or x86. COM, keyboard state and option
reads are faked at their boundaries; no IME is registered or installed.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "WeaselTSF/KeyEventSink.cpp"
COMPOSITION = ROOT / "WeaselTSF/Composition.cpp"
POLICY = ROOT / "include/NovaLetterJumpTSF.h"
BUILD = ROOT / "build/letter-jump-tsf-boundary"

HARNESS = r'''#include <windows.h>
#include <msctf.h>
#include <atlbase.h>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <cstring>
#include <cstdlib>
#define GetKeyboardState FakeGetKeyboardState
#define ITfContext FakeITfContext
#define ITfDocumentMgr FakeITfDocumentMgr
#define ITfKeystrokeMgr FakeITfKeystrokeMgr
#define ITfThreadMgr FakeITfThreadMgr

// Small owning-shape stand-in for the repository com_ptr. COM interfaces below
// are borrowed test objects, so releasing them is intentionally a no-op.
template<class T> struct com_ptr {
  T* p = nullptr;
  com_ptr() = default;
  com_ptr(T* v) : p(v) {}
  com_ptr& operator=(T* v) { p=v; return *this; }
  T* operator->() const { return p; }
  operator T*() const { return p; }
  bool operator==(std::nullptr_t) const { return p==nullptr; }
  bool operator!=(std::nullptr_t) const { return p!=nullptr; }
};
struct ITfContext {
  unsigned editRequests=0;
  HRESULT RequestEditSession(TfClientId, void*, DWORD, HRESULT* result) {
    ++editRequests; *result=S_OK; return S_OK;
  }
};
struct ITfDocumentMgr {
  ITfContext* top=nullptr; HRESULT topHr=S_OK;
  HRESULT GetTop(com_ptr<ITfContext>* out) { if(FAILED(topHr))return topHr; *out=top; return topHr; }
};
struct ITfKeystrokeMgr {
  bool preserveFail[3][26]{}; bool unpreserveFail[3][26]{};
  bool present[3][26]{}; unsigned preserveCalls=0, unpreserveCalls=0;
  static int group(REFGUID g) { return static_cast<int>(g.Data4[6]); }
  static int letter(REFGUID g) { return static_cast<int>(g.Data4[7]); }
  HRESULT PreserveKey(TfClientId, REFGUID g, const TF_PRESERVEDKEY*, const WCHAR*, ULONG) {
    ++preserveCalls; int x=group(g), y=letter(g); if(x<0||x>2||y<0||y>25)return E_INVALIDARG;
    if(preserveFail[x][y])return E_FAIL; present[x][y]=true; return S_OK;
  }
  HRESULT UnpreserveKey(REFGUID g, const TF_PRESERVEDKEY*) {
    ++unpreserveCalls; int x=group(g), y=letter(g); if(x<0||x>2||y<0||y>25)return E_INVALIDARG;
    if(unpreserveFail[x][y])return E_FAIL; present[x][y]=false; return S_OK;
  }
};
struct ITfThreadMgr {
  ITfKeystrokeMgr* keys=nullptr; ITfDocumentMgr* focus=nullptr;
  HRESULT queryHr=S_OK, focusHr=S_OK;
  HRESULT QueryInterface(com_ptr<ITfKeystrokeMgr>* out) { if(FAILED(queryHr))return queryHr; *out=keys; return keys?S_OK:E_NOINTERFACE; }
  HRESULT GetFocus(com_ptr<ITfDocumentMgr>* out) { if(FAILED(focusHr))return focusHr; *out=focus; return S_OK; }
};
static BYTE keyboard[256]{}; static bool keyboardOk=true;
static DWORD configuredOption=4; static bool disabled=false, keyboardOpen=true;
namespace nova { static DWORD letter_jump_modifier() { return configuredOption; } }
static BOOL FakeGetKeyboardState(PBYTE out) { if(!keyboardOk)return FALSE; std::memcpy(out,keyboard,256); return TRUE; }
static bool IsKeyboardDisabled() { return disabled; }
class WeaselTSF {
 public:
  TfClientId _tfClientId=7;
  com_ptr<ITfThreadMgr> _pThreadMgr;
  com_ptr<ITfKeystrokeMgr> _novaLetterJumpMgr;
  bool _novaLetterJumpOwned[3][26]{};
  DWORD _novaLetterJumpAppliedModifier=static_cast<DWORD>(-1);
  BOOL _novaLetterJumpRegistrationRetry=TRUE;
  bool _novaLetterJumpAltConsumed=false; WPARAM _novaLetterJumpAltKey=0; bool _novaLetterJumpAltExtended=false;
  BOOL _novaLetterJumpHasFocus=FALSE, _novaLetterJumpAborted=TRUE;
  com_ptr<ITfContext> _novaLetterJumpContext;
  com_ptr<ITfContext> _pTextEditSinkContext, _pEditSessionContext;
  BOOL _async_edit=FALSE;
  struct { bool composing=false, ascii_mode=false; } _status;
  bool _isToOpenClose=false;
  bool _IsKeyboardDisabled() { return IsKeyboardDisabled(); }
  bool _IsKeyboardOpen() { return keyboardOpen; }
  unsigned _LetterJumpPhysicalModifiers();
  bool _LetterJumpAuthorized(ITfContext*);
  void _RefreshLetterJumpPreservedKeys();
  void _UpdateComposition(com_ptr<ITfContext> pContext, bool keyboardInput=false);
  BOOL _InitPreservedKey();
  void _UninitPreservedKey();
};
// @POLICY@
// @HELPERS@
// @METHODS@
static void check(bool v,const char* why){if(!v){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(2);}}
static ITfContext ctx1,ctx2; static ITfDocumentMgr doc;
static void setup(WeaselTSF& ime,ITfThreadMgr& tm,ITfKeystrokeMgr& km) {
  ime._pThreadMgr=&tm; tm.keys=&km; tm.focus=&doc; doc.top=&ctx1;
  ime._novaLetterJumpContext=&ctx1; ime._novaLetterJumpHasFocus=TRUE;
  ime._pTextEditSinkContext=&ctx1;
  ime._novaLetterJumpAborted=FALSE; ime._status.composing=true;
  ime._status.ascii_mode=false; ime._isToOpenClose=false; disabled=false; keyboardOpen=true;
  configuredOption=4; std::memset(keyboard,0,sizeof(keyboard)); keyboard[VK_CONTROL]=0x80;
}
int main(){
  // Only configured group is registered: 26 keys, and a second refresh is stable.
  { WeaselTSF i; ITfThreadMgr t; ITfKeystrokeMgr k; setup(i,t,k); check(i._InitPreservedKey(),"manager initialization"); i._novaLetterJumpHasFocus=TRUE;i._novaLetterJumpAborted=FALSE;i._RefreshLetterJumpPreservedKeys();
    unsigned n=0; for(int g=0;g<3;++g)for(int l=0;l<26;++l){check(i._novaLetterJumpOwned[g][l]==(g==0),"only selected group ownership");check(k.present[g][l]==(g==0),"only selected group registration");n+=k.present[g][l];}
    check(n==26&&k.preserveCalls==26,"exactly 26 selected keys");i._RefreshLetterJumpPreservedKeys();check(k.preserveCalls==26,"idempotent refresh"); }
  // Every independent live authorization failure denies permission.
  { ITfThreadMgr t; ITfKeystrokeMgr k; WeaselTSF i; setup(i,t,k); check(i._LetterJumpAuthorized(&ctx1),"authorized baseline");
    i._novaLetterJumpHasFocus=FALSE;check(!i._LetterJumpAuthorized(&ctx1),"focus denied");i._novaLetterJumpHasFocus=TRUE;
    i._novaLetterJumpAborted=TRUE;check(!i._LetterJumpAuthorized(&ctx1),"abort denied");i._novaLetterJumpAborted=FALSE;
    i._status.ascii_mode=true;check(!i._LetterJumpAuthorized(&ctx1),"ASCII denied");i._status.ascii_mode=false;
    i._status.composing=false;check(!i._LetterJumpAuthorized(&ctx1),"no composition denied");i._status.composing=true;
    disabled=true;check(!i._LetterJumpAuthorized(&ctx1),"disabled denied");disabled=false;
    i._isToOpenClose=true;keyboardOpen=false;check(!i._LetterJumpAuthorized(&ctx1),"closed denied");i._isToOpenClose=false;keyboardOpen=true;
    check(!i._LetterJumpAuthorized(&ctx2)&&!i._LetterJumpAuthorized(nullptr),"wrong/null context denied");
    doc.top=&ctx2;check(!i._LetterJumpAuthorized(&ctx1),"TSF focus context mismatch denied");doc.top=&ctx1;
    t.focusHr=E_FAIL;check(!i._LetterJumpAuthorized(&ctx1),"GetFocus failure denied");t.focusHr=S_OK;
    doc.topHr=E_FAIL;check(!i._LetterJumpAuthorized(&ctx1),"GetTop failure denied");doc.topHr=S_OK;
  }
  // Failed per-key Preserve and Unpreserve retain truthful ownership and retry.
  { ITfThreadMgr t; ITfKeystrokeMgr k; WeaselTSF i; setup(i,t,k); check(i._InitPreservedKey(),"init for partial failures");i._novaLetterJumpHasFocus=TRUE;i._novaLetterJumpAborted=FALSE;
    k.preserveFail[0][2]=true;i._RefreshLetterJumpPreservedKeys();check(!i._novaLetterJumpOwned[0][2]&&!k.present[0][2],"failed preserve is not owned");
    k.preserveFail[0][2]=false;i._RefreshLetterJumpPreservedKeys();check(i._novaLetterJumpOwned[0][2]&&k.present[0][2],"failed preserve retried");
    k.unpreserveFail[0][4]=true;i._novaLetterJumpHasFocus=FALSE;i._RefreshLetterJumpPreservedKeys();
    check(i._novaLetterJumpOwned[0][4]&&k.present[0][4],"failed unpreserve remains in ledger");
    k.unpreserveFail[0][4]=false;i._RefreshLetterJumpPreservedKeys();check(!i._novaLetterJumpOwned[0][4]&&!k.present[0][4],"failed unpreserve retried");
  }
  // A replacement manager cannot inherit/erase an old manager's failed ledger.
  { ITfThreadMgr oldT,newT; ITfKeystrokeMgr oldK,newK; WeaselTSF i; setup(i,oldT,oldK);check(i._InitPreservedKey(),"old manager init");i._novaLetterJumpHasFocus=TRUE;i._novaLetterJumpAborted=FALSE;i._RefreshLetterJumpPreservedKeys();
    oldK.unpreserveFail[0][7]=true; i._pThreadMgr=&newT;newT.keys=&newK;
    check(!i._InitPreservedKey(),"manager switch blocked while cleanup incomplete");
    check(i._novaLetterJumpMgr==&oldK&&i._novaLetterJumpOwned[0][7]&&oldK.present[0][7],"old manager and ledger retained");
    check(newK.preserveCalls==0&&newK.unpreserveCalls==0,"new manager untouched before old cleanup");
    oldK.unpreserveFail[0][7]=false;check(i._InitPreservedKey(),"manager switch succeeds after retry");
    check(i._novaLetterJumpMgr==&newK&&!i._novaLetterJumpOwned[0][7]&&!oldK.present[0][7],"old registrations released before replacement");
    i._novaLetterJumpAltConsumed=true;i._novaLetterJumpAltKey=VK_MENU;i._novaLetterJumpAltExtended=true;i._UninitPreservedKey();check(i._novaLetterJumpMgr==nullptr,"successful uninit clears manager");check(!i._novaLetterJumpAltConsumed&&i._novaLetterJumpAltKey==0&&!i._novaLetterJumpAltExtended,"uninit clears stale Alt pairing");
  }
  // Stale response refreshes cannot undo invalidation; a new valid input can.
  { ITfThreadMgr t; ITfKeystrokeMgr k; WeaselTSF i; setup(i,t,k);
    check(i._InitPreservedKey(),"manager init for input restoration");
    i._novaLetterJumpHasFocus=TRUE;i._novaLetterJumpAborted=FALSE;
    i._RefreshLetterJumpPreservedKeys();check(k.present[0][0],"initial registration before invalidation");
    for(unsigned cause=0;cause<3;++cause) {
      // Exercise abort, lost context, and their combined cleanup independently.
      i._novaLetterJumpAborted=cause!=1;
      i._novaLetterJumpContext=cause==0?&ctx1:nullptr;
      i._RefreshLetterJumpPreservedKeys();i._RefreshLetterJumpPreservedKeys();
      check(!i._LetterJumpAuthorized(&ctx1)&&!k.present[0][0],"old refresh cannot restore invalidated authorization");
      check(i._novaLetterJumpAborted==(cause!=1)&&
            static_cast<ITfContext*>(i._novaLetterJumpContext)==(cause==0?&ctx1:nullptr),"refresh does not rewrite invalidation state");
      unsigned requests=ctx1.editRequests;i._async_edit=TRUE;i._UpdateComposition(&ctx1,false);
      check(ctx1.editRequests==requests+1&&!i._async_edit&&i._pEditSessionContext==&ctx1,"non-keyboard update requests edit session at fake boundary");
      check(!i._LetterJumpAuthorized(&ctx1)&&!k.present[0][0]&&
            i._novaLetterJumpAborted==(cause!=1)&&
            static_cast<ITfContext*>(i._novaLetterJumpContext)==(cause==0?&ctx1:nullptr),"non-keyboard update cannot revive invalidated authorization");
      i._UpdateComposition(&ctx1,true);
      check(!i._novaLetterJumpAborted&&i._novaLetterJumpContext==&ctx1&&i._LetterJumpAuthorized(&ctx1),"new valid keyboard input restores authorization");
      i._RefreshLetterJumpPreservedKeys();check(k.present[0][0],"valid input permits registration again");
    }
    i._novaLetterJumpAborted=TRUE;i._novaLetterJumpContext=nullptr;i._novaLetterJumpHasFocus=FALSE;
    i._RefreshLetterJumpPreservedKeys();i._UpdateComposition(&ctx1,false);i._RefreshLetterJumpPreservedKeys();
    check(i._novaLetterJumpAborted&&i._novaLetterJumpContext==nullptr&&!k.present[0][0],"input without focus cannot restore authorization");
    i._novaLetterJumpHasFocus=TRUE;i._UpdateComposition(&ctx2,false);i._RefreshLetterJumpPreservedKeys();
    check(i._novaLetterJumpAborted&&i._novaLetterJumpContext==nullptr&&!k.present[0][0],"wrong input context cannot restore authorization");
    i._pTextEditSinkContext=&ctx2;doc.top=&ctx2;i._UpdateComposition(&ctx1,true);i._RefreshLetterJumpPreservedKeys();
    check(i._novaLetterJumpAborted&&i._novaLetterJumpContext==nullptr&&!k.present[0][0],"old input context stays invalid after context switch");
    i._UpdateComposition(&ctx2,true);i._RefreshLetterJumpPreservedKeys();
    check(!i._novaLetterJumpAborted&&i._novaLetterJumpContext==&ctx2&&i._LetterJumpAuthorized(&ctx2)&&k.present[0][0],"new focused input context restores authorization");
    i._UninitPreservedKey();i._UpdateComposition(&ctx2,true);i._RefreshLetterJumpPreservedKeys();
    check(i._novaLetterJumpAborted&&!i._LetterJumpAuthorized(&ctx2)&&i._novaLetterJumpMgr==nullptr,"input after uninit cannot restore authorization");
  }
  // Physical state aggregates left/right sides, rejects extras and AltGr.
  { WeaselTSF i; ITfThreadMgr t;ITfKeystrokeMgr k;setup(i,t,k);
    keyboard[VK_LCONTROL]=0x80;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kControl,"left Ctrl");
    keyboard[VK_CONTROL]=0;keyboard[VK_RCONTROL]=0x80;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kControl,"right Ctrl");
    keyboard[VK_RCONTROL]=0;keyboard[VK_LCONTROL]=0;keyboard[VK_CONTROL]=0;keyboard[VK_LMENU]=0x80;configuredOption=8;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kAlt,"left Alt");
    keyboard[VK_LMENU]=0;keyboard[VK_RMENU]=0x80;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kAlt,"right Alt");
    configuredOption=4;keyboard[VK_CONTROL]=0x80;keyboard[VK_RMENU]=0;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kControl,"Ctrl baseline");
    keyboard[VK_SHIFT]=0x80;check(!nova::tsf::ExactLetterJumpModifier(nova::tsf::kControl,i._LetterJumpPhysicalModifiers()),"Shift extra rejected");
    keyboard[VK_SHIFT]=0;keyboard[VK_LWIN]=0x80;check(!nova::tsf::ExactLetterJumpModifier(nova::tsf::kControl,i._LetterJumpPhysicalModifiers()),"Win extra rejected");
    keyboard[VK_LWIN]=0;keyboard[VK_RMENU]=0x80;check((i._LetterJumpPhysicalModifiers()&nova::tsf::kAltGr)!=0,"AltGr detected");
    check(!nova::tsf::ExactLetterJumpModifier(nova::tsf::kControl,i._LetterJumpPhysicalModifiers()),"AltGr rejected for Ctrl");
    keyboardOk=false;check(i._LetterJumpPhysicalModifiers()==nova::tsf::kWindows,"keyboard-state failure is conservative");keyboardOk=true;
  }
  std::puts("PASS: extracted authorization, physical modifiers, registration refresh and preserved-key lifecycle");
}
'''

def extract(source, name, prefix=r"(?:STDMETHODIMP|bool|unsigned|void|BOOL|GUID) WeaselTSF::"):
    match = re.search(r"^" + prefix + re.escape(name) + r"\([^{};]*\)\s*\{", source, re.M)
    if not match:
        raise ValueError("missing production method: " + name)
    depth=1; i=match.end(); state="code"
    while i<len(source) and depth:
        c=source[i]; n=source[i+1] if i+1<len(source) else ""
        if state=="code":
            if c=="/" and n=="/": state="line";i+=2;continue
            if c=="/" and n=="*": state="block";i+=2;continue
            if c=='"': state="string"
            elif c=="'": state="char"
            elif c=="{": depth+=1
            elif c=="}": depth-=1
        elif state=="line":
            if c=="\n": state="code"
        elif state=="block":
            if c=="*" and n=="/": state="code";i+=2;continue
        elif state in ("string","char"):
            if c=="\\": i+=2;continue
            if (state=="string" and c=='"') or (state=="char" and c=="'"): state="code"
        i+=1
    if depth: raise ValueError("unbalanced production method: "+name)
    return source[match.start():i]

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument("--self-test",action="store_true");args=ap.parse_args()
    source=SOURCE.read_text(encoding="utf-8-sig");policy=POLICY.read_text(encoding="utf-8-sig")
    names=("_LetterJumpPhysicalModifiers","_LetterJumpAuthorized","_RefreshLetterJumpPreservedKeys","_InitPreservedKey","_UninitPreservedKey")
    methods="\n\n".join(extract(source,n) for n in names)
    methods+="\n\n"+extract(COMPOSITION.read_text(encoding="utf-8-sig"),"_UpdateComposition")
    helpers="\n\n".join((extract(source,"LetterJumpGuid",prefix=r"GUID "),extract(source,"LetterJumpConfiguredModifier",prefix=r"unsigned "),extract(source,"LetterJumpNativeModifiers",prefix=r"UINT ")))
    code=HARNESS.replace("// @POLICY@",policy).replace("// @HELPERS@",helpers).replace("// @METHODS@",methods)
    if args.self_test:
        assert "_UninitPreservedKey" in methods and "GetKeyboardState" in methods and "RequestEditSession" in methods
        print("PASS: located six production methods, three helpers and the actual modifier policy")
        return
    compiler=shutil.which("cl")
    if not compiler: raise ValueError("cl required; run from the selected VS Developer Prompt")
    BUILD.mkdir(parents=True,exist_ok=True); cpp=BUILD/"letter_jump_tsf_boundary.cpp";exe=BUILD/"letter_jump_tsf_boundary.exe"
    cpp.write_text(code,encoding="utf-8");env=os.environ.copy();env.pop("CL",None);env.pop("_CL_",None)
    subprocess.run([compiler,"/nologo","/std:c++17","/EHsc","/W4","/WX","/UNDEBUG",str(cpp),"/Fo"+str(BUILD/"test.obj"),"/Fe"+str(exe)],cwd=ROOT,env=env,check=True,timeout=120)
    subprocess.run([str(exe)],cwd=ROOT,env=env,check=True,timeout=30)
if __name__=="__main__":main()
