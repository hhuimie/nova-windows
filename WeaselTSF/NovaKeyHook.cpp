// NovaKeyHook.cpp
//
// 最高优先级模式的实现。设计约束见 include/NovaKeyHook.h。
//
// 关键点:
//   * 钩子只在「有候选框」的窗口期存在;
//   * 回调里只读原子快照 + 纯判定,不写文件、不写日志;
//   * 任何异常一律放行(fail open);
//   * 组合键动作交给宿主线程注册的回调处理(与普通按键路径同一线程)。
#include "stdafx.h"

#include "NovaKeyHook.h"

#include <cstdint>

namespace nova {
namespace keyhook {
namespace {

// 钩子实例的代次:换手时新实例的代次更大,旧实例发现自己过期就立刻放行。
std::atomic<unsigned long long> g_generation{0};

// 当前有效的钩子句柄与它所属的代次。
std::atomic<HHOOK> g_hook{nullptr};
std::atomic<unsigned long long> g_hook_generation{0};

// 已经被吞掉、等待配对抬起的字母位图。
std::atomic<unsigned> g_held_letters{0};

// 已经被吞掉按下边的修饰键位图(kCtrl / kAlt 各一位)。
std::atomic<unsigned> g_held_modifiers{0};

ChordHandler g_chord_handler = nullptr;
Snapshot g_state;

// ---------------------------------------------------------------------------
// 修饰键与按键的归类
// ---------------------------------------------------------------------------

bool IsModifierVk(unsigned vk) {
  switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_LWIN:
    case VK_RWIN:
      return true;
    default:
      return false;
  }
}

// 这个 vk 属于哪一组修饰键(kCtrl / kAlt);Shift 与 Win 不参与定位组合。
unsigned ModifierGroupOf(unsigned vk) {
  switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
      return kCtrl;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
      return kAlt;
    default:
      return kNone;
  }
}

bool IsRightAlt(unsigned vk, bool extended) {
  if (vk == VK_RMENU)
    return true;
  // 有些宿主用 VK_MENU + extended 表示右 Alt。
  return vk == VK_MENU && extended;
}

// 读取当前的物理修饰键集合(与 WeaselTSF/KeyEventSink.cpp 的
// _LetterJumpPhysicalModifiers() 语义保持一致:右 Alt + Ctrl 记为 AltGr)。
unsigned PhysicalModifiers() {
  unsigned modifiers = 0;
  if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)
    modifiers |= kCtrl;
  if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0)
    modifiers |= kAlt;
  if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0)
    modifiers |= kShift;
  if ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 ||
      (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0)
    modifiers |= kWin;
  const bool rightAlt = (GetAsyncKeyState(VK_RMENU) & 0x8000) != 0;
  if (rightAlt && (modifiers & kCtrl) != 0)
    modifiers |= kAltGr;
  return modifiers;
}

// 开关:HKCU\Software\Nova\NovaLetterJumpPriority = 1 才启用。
bool PriorityEnabled() {
  for (REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Nova", 0,
                      KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS)
      continue;
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    const LSTATUS status2 =
        RegQueryValueExW(key, L"NovaLetterJumpPriority", nullptr, &type,
                         reinterpret_cast<LPBYTE>(&value), &size);
    RegCloseKey(key);
    if (status2 == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(value))
      return value == 1;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// 纯判定
// ---------------------------------------------------------------------------

Decision Decide(const Event& event, const Snapshot& state, unsigned heldMask) {
  Decision decision;
  if (!state.armed.load(std::memory_order_relaxed))
    return decision;

  const unsigned configured = state.configured.load(std::memory_order_relaxed);

  // 修饰键边沿:只吞「配置里的那个修饰键」,而且物理集合必须是配置集合的子集
  // (多按 Shift / Win / AltGr 一律放行)。
  if (IsModifierVk(event.vk)) {
    const unsigned group = ModifierGroupOf(event.vk);
    if (group == kNone || (configured & group) == 0)
      return decision;  // 不是配置的修饰键 → 放行
    if (group == kAlt && IsRightAlt(event.vk, event.extended) &&
        (event.physical & kCtrl) != 0)
      return decision;  // AltGr → 放行
    const unsigned withKey = event.physical | group;
    if ((withKey & ~configured) != 0)
      return decision;  // 多了别的修饰键 → 放行
    decision.swallow = true;
    decision.modifier = group;
    decision.release = event.keyUp;
    return decision;
  }

  // 字母键
  if (event.vk >= 'A' && event.vk <= 'Z') {
    const unsigned index = event.vk - 'A';
    const unsigned bit = 1u << index;
    if (event.keyUp) {
      // 只有按下被吞过,抬起才一起吞,避免应用收到孤立的抬起。
      if ((heldMask & bit) == 0)
        return decision;
      decision.swallow = true;
      decision.letter = true;
      decision.release = true;
      decision.index = static_cast<int>(index);
      return decision;
    }
    if (event.physical != configured)
      return decision;  // 修饰键必须精确等于配置值
    const unsigned scope = state.scope.load(std::memory_order_relaxed);
    const bool inCandidateSet =
        (state.candidateMask.load(std::memory_order_relaxed) & bit) != 0;
    if (scope == 0 && !inCandidateSet)
      return decision;  // scope=0 只接管候选集合内的字母
    decision.swallow = true;
    decision.letter = true;
    decision.index = static_cast<int>(index);
    decision.modifier = configured;
    // 只有集合内的字母才是真正的定位目标;scope=1 的"无命中"只吞键不动作。
    decision.chord = inCandidateSet;
    return decision;
  }

  return decision;
}

// ---------------------------------------------------------------------------
// 钩子
// ---------------------------------------------------------------------------

namespace {

LRESULT CALLBACK HookProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code < 0)
    return CallNextHookEx(nullptr, code, wParam, lParam);

  // 已经过期(被换手取代)的实例:立刻放行,不参与任何处理。
  const unsigned long long myGeneration = g_hook_generation.load(std::memory_order_relaxed);
  if (myGeneration != g_generation.load(std::memory_order_relaxed))
    return CallNextHookEx(nullptr, code, wParam, lParam);

  const int message = static_cast<int>(wParam);
  if (message != WM_KEYDOWN && message != WM_SYSKEYDOWN &&
      message != WM_KEYUP && message != WM_SYSKEYUP)
    return CallNextHookEx(nullptr, code, wParam, lParam);

  Event event;
  event.vk = static_cast<unsigned>(LOWORD(lParam));
  event.extended = (lParam & 0x01000000u) != 0;
  event.keyUp = (lParam & 0x80000000u) != 0;
  event.repeat = (lParam & 0x40000000u) != 0;
  event.physical = PhysicalModifiers();

  const unsigned heldLetters = g_held_letters.load(std::memory_order_relaxed);
  const Decision decision = Decide(event, g_state, heldLetters);

  if (!decision.swallow)
    return CallNextHookEx(nullptr, code, wParam, lParam);

  if (decision.letter) {
    const unsigned bit = 1u << static_cast<unsigned>(decision.index);
    if (decision.release)
      g_held_letters.fetch_and(~bit, std::memory_order_relaxed);
    else
      g_held_letters.fetch_or(bit, std::memory_order_relaxed);
    if (decision.chord && g_chord_handler != nullptr)
      g_chord_handler(decision.index, decision.modifier);
  } else if (decision.modifier != kNone) {
    const unsigned bit = decision.modifier & (kCtrl | kAlt);
    if (decision.release)
      g_held_modifiers.fetch_and(~bit, std::memory_order_relaxed);
    else
      g_held_modifiers.fetch_or(bit, std::memory_order_relaxed);
  }

  // 吞掉:不再传给后面的钩子,应用与其它全局钩子都收不到。
  return 1;
}

}  // namespace

void SetChordHandler(ChordHandler handler) {
  g_chord_handler = handler;
}

Snapshot& State() {
  return g_state;
}

bool Install() {
  if (!PriorityEnabled())
    return false;
  if (g_hook.load(std::memory_order_relaxed) != nullptr)
    return true;  // 已经装上了
  const unsigned long long generation =
      g_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                          reinterpret_cast<LPCWSTR>(&HookProc), &module))
    return false;
  HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, module, 0);
  if (hook == nullptr)
    return false;
  g_hook_generation.store(generation, std::memory_order_relaxed);
  g_hook.store(hook, std::memory_order_relaxed);
  return true;
}

void Uninstall() {
  HHOOK hook = g_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr)
    UnhookWindowsHookEx(hook);
  g_held_letters.store(0, std::memory_order_relaxed);
  g_held_modifiers.store(0, std::memory_order_relaxed);
}

void Rearm() {
  if (!PriorityEnabled())
    return;
  if (g_hook.load(std::memory_order_relaxed) == nullptr)
    return;
  // 先装新的、再卸旧的:中间没有空窗期。旧实例靠 generation 过期自我失效。
  const unsigned long long generation =
      g_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                          reinterpret_cast<LPCWSTR>(&HookProc), &module))
    return;
  HHOOK fresh = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, module, 0);
  if (fresh == nullptr)
    return;  // 装不上就保持旧钩子继续工作
  g_hook_generation.store(generation, std::memory_order_relaxed);
  const HHOOK old = g_hook.exchange(fresh, std::memory_order_acq_rel);
  if (old != nullptr)
    UnhookWindowsHookEx(old);
}

void UpdateArmed(bool armed, unsigned configuredModifier, unsigned scope,
                 unsigned candidateMask) {
  g_state.configured.store(configuredModifier, std::memory_order_relaxed);
  g_state.scope.store(scope, std::memory_order_relaxed);
  g_state.candidateMask.store(candidateMask, std::memory_order_relaxed);
  g_state.armed.store(armed, std::memory_order_relaxed);
  if (armed)
    Install();
  else
    Uninstall();
}

}  // namespace keyhook
}  // namespace nova
