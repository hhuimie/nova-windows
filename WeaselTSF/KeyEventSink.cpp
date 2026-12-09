#include "stdafx.h"
#include "WeaselIPC.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>
#include "CandidateList.h"
#include "ResponseParser.h"
#include <NovaOptions.h>
#include <resource.h>

static weasel::KeyEvent prevKeyEvent;
static BOOL prevfEaten = FALSE;
static int keyCountToSimulate = 0;

// Nova (nova-macos#27): with Caps Lock on, a single tap of Shift turns Caps
// Lock off and switches back to Chinese. The decision is nova::CapsShiftTap
// (include/NovaCapsShift.h, same rules as macOS: any other key, another
// modifier, both Shifts or holding >= 500 ms cancels). Off by default
// (registry NovaCapsShiftToChinese); does nothing while Caps Lock is off.
// On a tap: the Shift release is eaten (so ascii_composer does not toggle),
// a synthetic Caps Lock press is injected with SendInput from this (the app's)
// thread, that Caps Lock goes to Rime as usual, and after its release we set
// ascii_mode off. The synthetic keys are recognised so they neither cancel nor
// start a tap.
static bool IsShiftKey(WPARAM vk) {
  return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT;
}

static bool IsOtherModifier(WPARAM vk) {
  return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
         vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN ||
         vk == VK_RWIN || vk == VK_CAPITAL;
}

bool WeaselTSF::_NovaCapsShift(WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
  const ULONGLONG now = GetTickCount64();
  const bool up = (lParam & 0x80000000) != 0;
  if (_novaSynthDown || _novaSynthUp) {
    if (now - _novaSynthTime > 1000)
      _novaSynthDown = _novaSynthUp = false;  // never arrived (focus moved)
    else if (wParam == VK_CAPITAL)
      return false;  // our own Caps Lock: see _NovaCapsShiftAfterKey
  }
  // Same event delivered twice (test + real), or auto-repeat of a held key.
  if (wParam == _novaLastW && lParam == _novaLastL)
    return false;
  _novaLastW = wParam;
  _novaLastL = lParam;
  if (!up && (lParam & 0x40000000))
    return false;

  const bool caps_on = (_lpbKeyState[VK_CAPITAL] & 0x01) != 0;
  if (!caps_on && !_novaCapsTap.pending())
    return false;
  const bool other = ((_lpbKeyState[VK_CONTROL] | _lpbKeyState[VK_MENU] |
                       _lpbKeyState[VK_LWIN] | _lpbKeyState[VK_RWIN]) &
                      0x80) != 0;
  if (IsShiftKey(wParam)) {
    const UINT scan = (lParam >> 16) & 0xFF;
    const bool right = wParam == VK_RSHIFT || scan == 0x36;
    const auto key = right ? nova::CapsShiftTap::kRightShift
                           : nova::CapsShiftTap::kLeftShift;
    // Is any Shift still down after this event?
    const bool other_shift =
        (_lpbKeyState[right ? VK_LSHIFT : VK_RSHIFT] & 0x80) != 0;
    const bool shift_down = !up || other_shift;
    const bool enabled = nova::caps_shift_to_chinese();
    if (_novaCapsTap.modifier(key, shift_down, other, caps_on, enabled, now) !=
        nova::CapsShiftTap::kCapsOffToChinese)
      return false;
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_CAPITAL;
    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    _novaSynthDown = _novaSynthUp = true;
    _novaSynthTime = now;
    if (::SendInput(2, inputs, sizeof(INPUT)) != 2) {
      // Blocked (e.g. UIPI): leave the Shift release to the normal path.
      _novaSynthDown = _novaSynthUp = false;
      return false;
    }
    *pfEaten = TRUE;
    return true;
  }
  if (IsOtherModifier(wParam)) {
    _novaCapsTap.modifier(nova::CapsShiftTap::kOther, false, other, caps_on,
                          false, now);
    return false;
  }
  if (!up)
    _novaCapsTap.key_down();
  return false;
}

// After the synthetic Caps Lock went through Rime: back to Chinese.
void WeaselTSF::_NovaCapsShiftAfterKey(WPARAM wParam, LPARAM lParam) {
  if (wParam != VK_CAPITAL || !(_novaSynthDown || _novaSynthUp))
    return;
  if (!(lParam & 0x80000000)) {
    _novaSynthDown = false;
    return;
  }
  _novaSynthDown = _novaSynthUp = false;
  m_client.TrayCommand(ID_WEASELTRAY_DISABLE_ASCII);
  // Refresh the language bar with the new status.
  if (m_client.Echo()) {
    m_client.ProcessKeyEvent(0);
    weasel::ResponseParser parser(NULL, NULL, &_status, NULL, &_cand->style());
    if (m_client.GetResponseData(std::ref(parser)))
      _UpdateLanguageBar(_status);
  }
}

void WeaselTSF::_ProcessKeyEvent(WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
  // when _IsKeyboardDisabled don't eat the key,
  // when keyboard closable and keyboard closed, don't eat the key
  if ((_isToOpenClose && !_IsKeyboardOpen()) || _IsKeyboardDisabled()) {
    *pfEaten = FALSE;
    return;
  }

  // if server connection is Not OK, don't eat it.
  if (!_EnsureServerConnected()) {
    *pfEaten = FALSE;
    return;
  }
  weasel::KeyEvent ke;
  GetKeyboardState(_lpbKeyState);
  if (_NovaCapsShift(wParam, lParam, pfEaten))
    return;
  if (!ConvertKeyEvent(static_cast<UINT>(wParam), lParam, _lpbKeyState, ke)) {
    /* Unknown key event */
    *pfEaten = FALSE;
  } else {
    // cheet key code when vertical auto reverse happened, swap up and down
    if (_cand->GetIsReposition()) {
      if (ke.keycode == ibus::Up)
        ke.keycode = ibus::Down;
      else if (ke.keycode == ibus::Down)
        ke.keycode = ibus::Up;
    }
    if (!keyCountToSimulate)
      *pfEaten = (BOOL)m_client.ProcessKeyEvent(ke);

    if (ke.keycode == ibus::Caps_Lock) {
      if (prevKeyEvent.keycode == ibus::Caps_Lock && prevfEaten == TRUE &&
          (ke.mask & ibus::RELEASE_MASK) && (!keyCountToSimulate)) {
        if ((GetKeyState(VK_CAPITAL) & 0x01)) {
          if (_committed || (!*pfEaten && _status.composing)) {
            keyCountToSimulate = 2;
            INPUT inputs[2];
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki = {VK_CAPITAL, 0, 0, 0, 0};
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki = {VK_CAPITAL, 0, KEYEVENTF_KEYUP, 0, 0};
            ::SendInput(sizeof(inputs) / sizeof(INPUT), inputs, sizeof(INPUT));
          }
        }
        *pfEaten = TRUE;
      }
      if (keyCountToSimulate)
        keyCountToSimulate--;
    }

    prevfEaten = *pfEaten;
    prevKeyEvent = ke;
  }
  _NovaCapsShiftAfterKey(wParam, lParam);
}


namespace {
GUID LetterJumpGuid(unsigned group, unsigned letter) {
  GUID guid = {0xc9215a60, 0x47d3, 0x4e72,
               {0x8c, 0x6e, 0xb5, 0x91, 0xb2, 0x60, 0, 0}};
  guid.Data4[6] = static_cast<BYTE>(group);
  guid.Data4[7] = static_cast<BYTE>(letter);
  return guid;
}

unsigned LetterJumpConfiguredModifier() {
  const DWORD value = nova::letter_jump_modifier();
  return ((value & 4) ? nova::tsf::kControl : 0u) |
         ((value & 8) ? nova::tsf::kAlt : 0u);
}

UINT LetterJumpNativeModifiers(unsigned modifier) {
  return ((modifier & nova::tsf::kControl) ? TF_MOD_CONTROL : 0u) |
         ((modifier & nova::tsf::kAlt) ? TF_MOD_ALT : 0u);
}
}  // namespace

unsigned WeaselTSF::_LetterJumpPhysicalModifiers() {
  BYTE state[256] = {};
  if (!GetKeyboardState(state))
    return nova::tsf::kWindows;
  unsigned modifiers = 0;
  if ((state[VK_CONTROL] | state[VK_LCONTROL] | state[VK_RCONTROL]) & 0x80)
    modifiers |= nova::tsf::kControl;
  if ((state[VK_MENU] | state[VK_LMENU] | state[VK_RMENU]) & 0x80)
    modifiers |= nova::tsf::kAlt;
  if ((state[VK_SHIFT] | state[VK_LSHIFT] | state[VK_RSHIFT]) & 0x80)
    modifiers |= nova::tsf::kShift;
  if ((state[VK_LWIN] | state[VK_RWIN]) & 0x80)
    modifiers |= nova::tsf::kWindows;
  // Right Alt with Ctrl is conservatively left to AltGr text input.
  if ((state[VK_RMENU] & 0x80) && (modifiers & nova::tsf::kControl))
    modifiers |= nova::tsf::kAltGr;
  return modifiers;
}

bool WeaselTSF::_LetterJumpAuthorized(ITfContext* pContext) {
  if (!_novaLetterJumpHasFocus || _novaLetterJumpAborted ||
      _pThreadMgr == nullptr || pContext == nullptr ||
      pContext != _novaLetterJumpContext || !_status.composing ||
      _status.ascii_mode || _IsKeyboardDisabled() ||
      (_isToOpenClose && !_IsKeyboardOpen()))
    return false;
  com_ptr<ITfDocumentMgr> document;
  com_ptr<ITfContext> top;
  return _pThreadMgr->GetFocus(&document) == S_OK && document != nullptr &&
         document->GetTop(&top) == S_OK && top == pContext;
}

const std::array<bool, 26>& WeaselTSF::_LetterJumpLetters() const {
  return _novaLetterJumpCandidates.forMode(nova::letter_jump_mode());
}

void WeaselTSF::_DispatchLetterJump(ITfContext* pContext, WPARAM key,
                                      LPARAM keyInfo) {
  const unsigned letter = static_cast<unsigned>(key - 'A');
  if (!_LetterJumpLetters()[letter])
    return;  // All-A-Z scope consumes a missing target without sending it to Rime.
  _fTestKeyDownPending = FALSE;
  _fTestKeyUpPending = FALSE;
  BOOL ignored = FALSE;
  _ProcessKeyEvent(key, keyInfo, &ignored);
  _UpdateComposition(pContext, true);
}

bool WeaselTSF::_RouteLetterJumpKey(ITfContext* pContext, WPARAM wParam,
                                    LPARAM lParam, BOOL* pfEaten, bool realEvent) {
  // Settings may change during composition without another edit response.
  _RefreshLetterJumpPreservedKeys();
  const unsigned configured = LetterJumpConfiguredModifier();
  const unsigned physical = _LetterJumpPhysicalModifiers();
  const bool keyUp = (static_cast<ULONG_PTR>(lParam) & 0x80000000u) != 0;
  const bool altKey = wParam == VK_MENU || wParam == VK_LMENU ||
                      wParam == VK_RMENU;
  if (altKey) {
    // A FALSE Test-up may have no Real-up; a fresh press ends the old bypass.
    if (!keyUp && !(static_cast<ULONG_PTR>(lParam) & 0x40000000u)) {
      _novaLetterJumpAltBypass = false;
      _novaLetterJumpAltKey = 0;
      _novaLetterJumpAltExtended = false;
    }
    const bool sameAlt = wParam == _novaLetterJumpAltKey &&
                         ((lParam & 0x01000000) != 0) == _novaLetterJumpAltExtended;
    if (!keyUp && (configured & nova::tsf::kAlt) &&
        nova::tsf::ExactLetterJumpModifier(configured, physical) &&
        _LetterJumpAuthorized(pContext)) {
      // Keep both Alt edges out of ascii_composer; matched letters are routed separately.
      _novaLetterJumpAltBypass = true;
      _novaLetterJumpAltKey = wParam;
      _novaLetterJumpAltExtended = (lParam & 0x01000000) != 0;
      *pfEaten = FALSE;
      return true;
    }
    if (keyUp && sameAlt && _novaLetterJumpAltBypass) {
      *pfEaten = FALSE;
      if (realEvent) {
        _novaLetterJumpAltBypass = false;
      }
      return true;
    }
    return false;
  }
  if (wParam < 'A' || wParam > 'Z')
    return false;
  const unsigned letter = static_cast<unsigned>(wParam - 'A');
  if (keyUp) {
    if (_novaLetterJumpDispatch.held(letter)) {
      *pfEaten = TRUE;
      if (realEvent)
        _novaLetterJumpDispatch.release(letter, static_cast<std::uint32_t>(lParam));
      return true;
    }
    return false;
  }
  if (_novaLetterJumpDispatch.held(letter)) {
    const auto phase = realEvent ? nova::tsf::LetterJumpDispatch::Phase::Real
                                 : nova::tsf::LetterJumpDispatch::Phase::Test;
    if (!nova::tsf::ExactLetterJumpModifier(
            _novaLetterJumpDispatch.modifier(letter), physical) &&
        !_novaLetterJumpDispatch.paired(
            letter, phase, static_cast<std::uint32_t>(lParam))) {
      *pfEaten = FALSE;
      return true;
    }
    const bool fresh = _novaLetterJumpDispatch.claim(
        letter, phase, static_cast<std::uint32_t>(lParam),
        _novaLetterJumpDispatch.modifier(letter));
    *pfEaten = TRUE;
    const bool stillAuthorized = _LetterJumpAuthorized(pContext) &&
        _novaLetterJumpDispatch.modifier(letter) == configured &&
        nova::tsf::ExactLetterJumpModifier(configured, physical) &&
        (nova::letter_jump_scope() == 1 || _LetterJumpLetters()[letter]);
    if (fresh && stillAuthorized)
      _DispatchLetterJump(pContext, wParam, lParam);
    return true;  // Previously eaten down cannot leak its Real/repeat edge.
  }
  if (!nova::tsf::ExactLetterJumpModifier(configured, physical)) {
    if (physical & (nova::tsf::kControl | nova::tsf::kAlt)) {
      *pfEaten = FALSE;  // Preserve extra Shift/Win/AltGr in the official path.
      return true;
    }
    return false;
  }
  // ITfKeyEventSink Test/Real is authoritative for consumption; PreserveKey is
  // an optional early callback route and may fail for host-reserved Alt chords.
  const bool authorized = _LetterJumpAuthorized(pContext);
  const bool allowed = nova::letter_jump_scope() == 1 ||
                       _LetterJumpLetters()[letter];
  *pfEaten = authorized && allowed;
  if (!*pfEaten)
    return true;
  const auto phase = realEvent ? nova::tsf::LetterJumpDispatch::Phase::Real
                               : nova::tsf::LetterJumpDispatch::Phase::Test;
  if (_novaLetterJumpDispatch.claim(letter, phase,
                                    static_cast<std::uint32_t>(lParam),
                                    configured))
    _DispatchLetterJump(pContext, wParam, lParam);
  return true;
}

void WeaselTSF::_RefreshLetterJumpPreservedKeys() {
  if (_novaLetterJumpMgr == nullptr)
    return;
  const unsigned wanted = _LetterJumpAuthorized(_novaLetterJumpContext)
                              ? LetterJumpConfiguredModifier() : 0;
  const DWORD scope = nova::letter_jump_scope();
  const auto& letters = _LetterJumpLetters();
  if (wanted == _novaLetterJumpAppliedModifier &&
      scope == _novaLetterJumpAppliedScope &&
      letters == _novaLetterJumpAppliedLetters &&
      !_novaLetterJumpRegistrationRetry)
    return;
  _novaLetterJumpAppliedModifier = wanted;
  _novaLetterJumpAppliedScope = scope;
  _novaLetterJumpAppliedLetters = letters;
  _novaLetterJumpRegistrationRetry = FALSE;
  for (unsigned group = 0; group < 3; ++group) {
    const unsigned modifier = group + 1;
    for (unsigned letter = 0; letter < 26; ++letter) {
      TF_PRESERVEDKEY key = {static_cast<UINT>('A' + letter),
                             LetterJumpNativeModifiers(modifier)};
      const GUID guid = LetterJumpGuid(group, letter);
      bool& owned = _novaLetterJumpOwned[group][letter];
      const bool wantedKey = wanted == modifier &&
                             (scope == 1 || letters[letter]);
      if (owned && !wantedKey) {
        if (SUCCEEDED(_novaLetterJumpMgr->UnpreserveKey(guid, &key)))
          owned = false;
        else
          _novaLetterJumpRegistrationRetry = TRUE;
      } else if (!owned && wantedKey) {
        if (SUCCEEDED(_novaLetterJumpMgr->PreserveKey(
                _tfClientId, guid, &key, L"Nova letter locator", 19)))
          owned = true;
        else
          _novaLetterJumpRegistrationRetry = TRUE;
      }
    }
  }
}

STDMETHODIMP WeaselTSF::OnSetFocus(BOOL fForeground) {
  _novaLetterJumpHasFocus = fForeground;
  if (fForeground)
    m_client.FocusIn();
  else {
    m_client.FocusOut();
    _AbortComposition();
  }

  _RefreshLetterJumpPreservedKeys();
  return S_OK;
}

/* Some apps sends strange OnTestKeyDown/OnKeyDown combinations:
 *  Some sends OnKeyDown() only. (QQ2012)
 *  Some sends multiple OnTestKeyDown() for a single key event. (MS WORD 2010
 * x64)
 *
 * We assume every key event will eventually cause a OnKeyDown() call.
 * We use _fTestKeyDownPending to omit multiple OnTestKeyDown() calls,
 *  and for OnKeyDown() to check if the key has already been sent to the server.
 */

STDMETHODIMP WeaselTSF::OnTestKeyDown(ITfContext* pContext,
                                      WPARAM wParam,
                                      LPARAM lParam,
                                      BOOL* pfEaten) {
  if (_RouteLetterJumpKey(pContext, wParam, lParam, pfEaten, false))
    return S_OK;
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  _ProcessKeyEvent(wParam, lParam, pfEaten);
  _UpdateComposition(pContext, true);
  if (*pfEaten)
    _fTestKeyDownPending = TRUE;
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyDown(ITfContext* pContext,
                                  WPARAM wParam,
                                  LPARAM lParam,
                                  BOOL* pfEaten) {
  if (_RouteLetterJumpKey(pContext, wParam, lParam, pfEaten, true))
    return S_OK;
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    _fTestKeyDownPending = FALSE;
    *pfEaten = TRUE;
  } else {
    _ProcessKeyEvent(wParam, lParam, pfEaten);
    _UpdateComposition(pContext, true);
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnTestKeyUp(ITfContext* pContext,
                                    WPARAM wParam,
                                    LPARAM lParam,
                                    BOOL* pfEaten) {
  if (_RouteLetterJumpKey(pContext, wParam, lParam, pfEaten, false))
    return S_OK;
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  _ProcessKeyEvent(wParam, lParam, pfEaten);
  _UpdateComposition(pContext, true);
  if (*pfEaten)
    _fTestKeyUpPending = TRUE;
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyUp(ITfContext* pContext,
                                WPARAM wParam,
                                LPARAM lParam,
                                BOOL* pfEaten) {
  if (_RouteLetterJumpKey(pContext, wParam, lParam, pfEaten, true))
    return S_OK;
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    _fTestKeyUpPending = FALSE;
    *pfEaten = TRUE;
  } else {
    _ProcessKeyEvent(wParam, lParam, pfEaten);
    if (!_async_edit)
      _UpdateComposition(pContext, true);
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnPreservedKey(ITfContext* pContext,
                                       REFGUID rguid,
                                       BOOL* pfEaten) {
  _RefreshLetterJumpPreservedKeys();
  *pfEaten = FALSE;
  for (unsigned group = 0; group < 3; ++group) {
    for (unsigned letter = 0; letter < 26; ++letter) {
      if (!IsEqualGUID(rguid, LetterJumpGuid(group, letter)))
        continue;
      const unsigned modifier = group + 1;
      const unsigned physical = _LetterJumpPhysicalModifiers();
      const bool continuation = _novaLetterJumpDispatch.held(letter) &&
          _novaLetterJumpDispatch.modifier(letter) == modifier &&
          nova::tsf::ExactLetterJumpModifier(modifier, physical);
      const bool authorized = nova::tsf::CanDispatchPreservedLetterJump(
          _novaLetterJumpOwned[group][letter],
          _LetterJumpAuthorized(pContext) &&
              modifier == LetterJumpConfiguredModifier() &&
              (nova::letter_jump_scope() == 1 || _LetterJumpLetters()[letter]),
          modifier, physical);
      if (!continuation && !authorized)
        return S_OK;
      *pfEaten = TRUE;
      if (_novaLetterJumpDispatch.claim(
              letter, nova::tsf::LetterJumpDispatch::Phase::Preserved, 0,
              modifier) && authorized) {
        const LPARAM keyInfo =
            static_cast<LPARAM>(MapVirtualKeyW('A' + letter, MAPVK_VK_TO_VSC)) << 16;
        _DispatchLetterJump(pContext, 'A' + letter, keyInfo);
      }
      return S_OK;
    }
  }
  return S_OK;
}

BOOL WeaselTSF::_InitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
  HRESULT hr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return FALSE;

  hr = pKeystrokeMgr->AdviseKeyEventSink(_tfClientId, (ITfKeyEventSink*)this,
                                         TRUE);

  return (hr == S_OK);
}

void WeaselTSF::_UninitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return;

  pKeystrokeMgr->UnadviseKeyEventSink(_tfClientId);
}

BOOL WeaselTSF::_InitPreservedKey() {
  // A failed cleanup still belongs to the old manager; never reuse that ledger
  // with another manager or silently abandon successful registrations.
  _UninitPreservedKey();
  if (_novaLetterJumpMgr != nullptr)
    return FALSE;
  const bool initialized =
      _pThreadMgr->QueryInterface(&_novaLetterJumpMgr) == S_OK;
  _novaLetterJumpAppliedModifier = static_cast<DWORD>(-1);
  _novaLetterJumpRegistrationRetry = TRUE;
  return initialized;
}

void WeaselTSF::_UninitPreservedKey() {
  _novaLetterJumpHasFocus = FALSE;
  _novaLetterJumpAborted = TRUE;
  _novaLetterJumpCandidates = {};
  _novaLetterJumpDispatch.clear();
  _novaLetterJumpAppliedScope = static_cast<DWORD>(-1);
  _novaLetterJumpAppliedLetters = {};
  _novaLetterJumpAltBypass = false;
  _novaLetterJumpAltKey = 0;
  _novaLetterJumpAltExtended = false;
  _RefreshLetterJumpPreservedKeys();
  for (const auto& group : _novaLetterJumpOwned)
    for (bool owned : group)
      if (owned)
        return;
  _novaLetterJumpMgr = nullptr;
  _novaLetterJumpAppliedModifier = static_cast<DWORD>(-1);
  _novaLetterJumpRegistrationRetry = TRUE;
}
