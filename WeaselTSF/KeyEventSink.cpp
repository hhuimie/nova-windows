#include "stdafx.h"
#include "WeaselIPC.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>
#include "CandidateList.h"
#include "ResponseParser.h"
#include <NovaOptions.h>
#include <resource.h>
#include <array>

static weasel::KeyEvent prevKeyEvent;
static BOOL prevfEaten = FALSE;
static int keyCountToSimulate = 0;

constexpr auto MakePreservedKeyGuids() {
  std::array<std::array<GUID, 26>, 3> guids{};
  for (unsigned modifier = 0; modifier < 3; ++modifier) {
    for (unsigned letter = 0; letter < 26; ++letter) {
      const unsigned index = modifier * 26 + letter;
      guids[modifier][letter] = {0x8e4e0000u + index, 0x9d3b, 0x4c15,
                                 {0xa3, 0x71, 0x29, 0xe0, 0x74, 0xbc, 0x51, 0x02}};
    }
  }
  return guids;
}

static constexpr auto kPreservedKeyGuids = MakePreservedKeyGuids();
static const DWORD kLetterJumpModifiers[] = {4, 8, 12};

static DWORD PreservedKeyModifiers(DWORD modifier) {
  switch (modifier) {
    case 4: return TF_MOD_CONTROL;
    case 8: return TF_MOD_ALT;
    case 12: return TF_MOD_CONTROL | TF_MOD_ALT;
    default: return 0;
  }
}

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
    const bool alt_key = ke.keycode == ibus::Alt_L || ke.keycode == ibus::Alt_R;
    if (alt_key) {
      // Let the IME decide whether this Alt press belongs to the selected locator chord.
      // An unselected Alt keeps its normal host-menu behavior.
      *pfEaten = (BOOL)m_client.ProcessKeyEvent(ke);
      prevfEaten = *pfEaten;
      prevKeyEvent = ke;
      return;
    }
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

STDMETHODIMP WeaselTSF::OnSetFocus(BOOL fForeground) {
  _keyEventFocused = !!fForeground;
  _ResetKeyEventPending();
  if (fForeground)
    m_client.FocusIn();
  else {
    m_client.FocusOut();
    _AbortComposition();
  }
  _SyncPreservedKey();
  return S_OK;
}

void WeaselTSF::_ResetKeyEventPending() {
  _fTestKeyDownPending = _fTestKeyUpPending = FALSE;
  _testKeyDown.context = nullptr;
  _testKeyUp.context = nullptr;
}

// TSF can deliver test, real and preserved callbacks for one key message.
// Keep both accepted and declined results, scoped to that message and context.
void WeaselTSF::_HandleKeyEvent(ITfContext* pContext, WPARAM wParam,
                                LPARAM lParam, BOOL* pfEaten,
                                bool keyUp, bool test) {
  *pfEaten = FALSE;
  if (!pContext) {
    _ResetKeyEventPending();
    return;
  }
  auto& pending = keyUp ? _testKeyUp : _testKeyDown;
  const BOOL valid = keyUp ? _fTestKeyUpPending : _fTestKeyDownPending;
  const LONG messageTime = GetMessageTime();
  // An edit session can pump messages between Test and Real; only repeated Tests share a timestamp.
  if (valid && !pending.realSeen && pending.context == pContext &&
      pending.vkey == wParam &&
      (!test || pending.messageTime == messageTime) &&
      (!pending.hasLParam || pending.lparam == lParam)) {
    pending.lparam = lParam;
    pending.hasLParam = true;
    pending.realSeen = !test;
    *pfEaten = pending.eaten;
    return;
  }
  _ResetKeyEventPending();
  _keyEventFocused = true;
  _SyncPreservedKey();
  _ProcessKeyEvent(wParam, lParam, pfEaten);
  pending.context = pContext;
  pending.vkey = wParam;
  pending.lparam = lParam;
  pending.messageTime = messageTime;
  pending.hasLParam = true;
  pending.realSeen = !test;
  pending.preservedSeen = false;
  pending.eaten = *pfEaten;
  (keyUp ? _fTestKeyUpPending : _fTestKeyDownPending) = TRUE;
  if (!keyUp || test || !_async_edit)
    _UpdateComposition(pContext);
}

STDMETHODIMP WeaselTSF::OnTestKeyDown(ITfContext* pContext,
                                       WPARAM wParam,
                                       LPARAM lParam,
                                       BOOL* pfEaten) {
  _HandleKeyEvent(pContext, wParam, lParam, pfEaten, false, true);
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyDown(ITfContext* pContext,
                                   WPARAM wParam,
                                   LPARAM lParam,
                                   BOOL* pfEaten) {
  _HandleKeyEvent(pContext, wParam, lParam, pfEaten, false, false);
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnTestKeyUp(ITfContext* pContext,
                                     WPARAM wParam,
                                     LPARAM lParam,
                                     BOOL* pfEaten) {
  _HandleKeyEvent(pContext, wParam, lParam, pfEaten, true, true);
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyUp(ITfContext* pContext,
                                 WPARAM wParam,
                                 LPARAM lParam,
                                 BOOL* pfEaten) {
  _HandleKeyEvent(pContext, wParam, lParam, pfEaten, true, false);
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnPreservedKey(ITfContext* pContext,
                                        REFGUID rguid,
                                        BOOL* pfEaten) {
  *pfEaten = FALSE;
  if (!pContext)
    return S_OK;
  for (unsigned modifier = 0; modifier < 3; ++modifier) {
    for (unsigned letter = 0; letter < 26; ++letter) {
      if (!IsEqualGUID(rguid, kPreservedKeyGuids[modifier][letter]))
        continue;
      const WPARAM vkey = static_cast<UINT>('A' + letter);
      const LONG messageTime = GetMessageTime();
      // Reuse the ordinary path even if that event has ended composition.
      if (_fTestKeyDownPending && !_testKeyDown.preservedSeen &&
          _testKeyDown.context == pContext &&
          _testKeyDown.vkey == vkey && _testKeyDown.messageTime == messageTime) {
        _testKeyDown.preservedSeen = true;
        *pfEaten = _testKeyDown.eaten;
        return S_OK;
      }
      if (!_preservedKeyActive || !_keyEventFocused ||
          pContext != _pEditSessionContext || !_EnsureServerConnected())
        return S_OK;
      if (!_SyncPreservedKey())
        return S_OK;
      BYTE keyState[256] = {};
      if (!_preservedKeyActive || !_keyEventFocused ||
          !_preservedKeysRegistered[modifier][letter] ||
          pContext != _pEditSessionContext || !_status.composing ||
          _status.ascii_mode || !_IsKeyboardOpen() || _IsKeyboardDisabled() ||
          nova::letter_jump_modifier() != kLetterJumpModifiers[modifier] ||
          !GetKeyboardState(keyState))
        return S_OK;
      const bool control = (keyState[VK_CONTROL] & 0x80) != 0;
      const bool alt = (keyState[VK_MENU] & 0x80) != 0;
      const DWORD actual = (control ? 4u : 0u) | (alt ? 8u : 0u);
      if (actual != kLetterJumpModifiers[modifier] ||
          ((keyState[VK_SHIFT] | keyState[VK_LWIN] | keyState[VK_RWIN]) & 0x80))
        return S_OK;
      _ResetKeyEventPending();
      weasel::KeyEvent key(static_cast<UINT>('a' + letter), actual |
          ((keyState[VK_CAPITAL] & 0x01) ? ibus::LOCK_MASK : 0));
      *pfEaten = (BOOL)m_client.ProcessKeyEvent(key);
      _testKeyDown.context = pContext;
      _testKeyDown.vkey = vkey;
      _testKeyDown.messageTime = messageTime;
      _testKeyDown.hasLParam = false;
      _testKeyDown.realSeen = false;
      _testKeyDown.preservedSeen = true;
      _testKeyDown.eaten = *pfEaten;
      _fTestKeyDownPending = TRUE;
      _UpdateComposition(pContext);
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
  // Do not lose ownership of a key whose previous UnpreserveKey failed.
  _UninitPreservedKey();
  if (_preservedKeyAvailableCount)
    return FALSE;
  if (_pThreadMgr && SUCCEEDED(_pThreadMgr->QueryInterface(&_pPreservedKeyMgr))) {
    _preservedKeyActive = true;
    _SyncPreservedKey();
  }
  return TRUE;
}

bool WeaselTSF::_SyncPreservedKey() {
  if (!_preservedKeyActive || !_pThreadMgr)
    return false;
  DWORD modifier = 0;
  com_ptr<ITfDocumentMgr> document;
  com_ptr<ITfContext> context;
  if (_keyEventFocused && _status.composing && !_status.ascii_mode &&
      _IsKeyboardOpen() && !_IsKeyboardDisabled() &&
      SUCCEEDED(_pThreadMgr->GetFocus(&document)) && document &&
      SUCCEEDED(document->GetTop(&context)) && context &&
      context == _pEditSessionContext) {
    modifier = nova::letter_jump_modifier();
  }
  // shortcut: settings notify only the server; re-read on the next TSF event.
  // Add a UI-thread notification hook before promising immediate hot switching.
  _SetPreservedKeyRegistration(modifier);
  return modifier != 0;
}

void WeaselTSF::_SetPreservedKeyRegistration(DWORD selectedModifier) {
  if (!_pPreservedKeyMgr)
    return;
  for (unsigned modifier = 0; modifier < 3; ++modifier) {
    const bool wanted = selectedModifier == kLetterJumpModifiers[modifier];
    for (unsigned letter = 0; letter < 26; ++letter) {
      bool& registered = _preservedKeysRegistered[modifier][letter];
      if (registered == wanted)
        continue;
      TF_PRESERVEDKEY key = {};
      key.uVKey = static_cast<UINT>('A' + letter);
      key.uModifiers = PreservedKeyModifiers(kLetterJumpModifiers[modifier]);
      const HRESULT hr = wanted
          ? _pPreservedKeyMgr->PreserveKey(
                _tfClientId, kPreservedKeyGuids[modifier][letter], &key, L"", 0)
          : _pPreservedKeyMgr->UnpreserveKey(
                kPreservedKeyGuids[modifier][letter], &key);
      if (SUCCEEDED(hr) || (!wanted && hr == CONNECT_E_NOCONNECTION)) {
        registered = wanted;
        if (wanted)
          ++_preservedKeyAvailableCount;
        else
          --_preservedKeyAvailableCount;
      } else {
        wchar_t message[160] = {};
        wsprintfW(message,
                  L"WeaselTSF: preserved key update failed (register=%u, vkey=%u, modifiers=%lu, hr=0x%08lX)\n",
                  static_cast<unsigned>(wanted), key.uVKey, key.uModifiers,
                  static_cast<unsigned long>(hr));
        OutputDebugStringW(message);
      }
    }
  }
}

void WeaselTSF::_UninitPreservedKey() {
  _preservedKeyActive = false;
  _SetPreservedKeyRegistration(0);
  if (!_preservedKeyAvailableCount)
    _pPreservedKeyMgr = nullptr;
}
