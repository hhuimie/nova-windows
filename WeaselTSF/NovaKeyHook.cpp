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

// 钩子路径的键不会进入应用队列,TSF 层的 trace 看不到它们 —— 不在这里记,
// 这条路在日志里就是完全不可见的(实测踩过)。
//
// 代价:被吞掉的组合键会在回调里写一行日志(几十微秒,只发生在真正接管的键上,
// 普通打字不写)。宿主卡死时系统仍会按 LowLevelHooksTimeout 自动摘钩子,不会挂住输入。
#include <NovaLetterJumpTrace.h>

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

ChordHandler g_chord_handler = nullptr;
void* g_chord_context = nullptr;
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

// 这两个常量在部分 SDK/目标版本组合下不会自动暴露(取决于 _WIN32_WINNT),
// 它们是稳定的 ABI 值,这里兜底定义,避免测试构建与 SDK 版本不一致时编译失败。
#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
#ifndef KEY_WOW64_32KEY
#define KEY_WOW64_32KEY 0x0200
#endif

// 开关:HKCU\Software\Nova\NovaLetterJumpPriority = 1 才启用。
bool PriorityEnabled() {
  const DWORD views[2] = {KEY_WOW64_64KEY, KEY_WOW64_32KEY};
  for (int i = 0; i < 2; ++i) {
    const DWORD view = views[i];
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

  // 修饰键边沿**不由钩子处理**:武装状态下 TSF 层已经吞掉了配置修饰键的
  // down/up(应用看不到 Alt,不会弹菜单栏)。钩子如果再吞抬起,TSF 层那边
  // 「我吞了 down」的闩锁就会悬空,下一次按同一修饰键会被误判成同一次按下的
  // 延续。这里一律放行,交给 TSF 层。
  if (IsModifierVk(event.vk))
    return decision;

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

  if (!decision.swallow) {
    // 武装状态下带着修饰键却被放行:记下**具体原因**和当时的修饰键数值,
    // 否则"钩子没接管"只能靠猜。
    if (g_state.armed.load(std::memory_order_relaxed)) {
      const unsigned configured = g_state.configured.load(std::memory_order_relaxed);
      const unsigned scope = g_state.scope.load(std::memory_order_relaxed);
      const char* reason = "other";
      if (IsModifierVk(event.vk))
        reason = "modifier_edge";
      else if (event.vk == 0xE5)
        reason = "process_key";  // TSF 已经接管这个键,钩子只能看到 VK_PROCESSKEY
      else if (event.vk < 'A' || event.vk > 'Z')
        reason = "not_letter";
      else if (event.keyUp)
        reason = "keyup_unheld";
      else if (event.physical != configured)
        reason = "physical_mismatch";
      else if (scope == 0 &&
               (g_state.candidateMask.load(std::memory_order_relaxed) &
                (1u << (event.vk - 'A'))) == 0)
        reason = "scope0_miss";
      nova::trace::Hook(reason, event.vk >= 'A' && event.vk <= 'Z' ? "letter"
                                                                  : "other",
                        configured, event.physical);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
  }

  if (decision.letter) {
    const unsigned bit = 1u << static_cast<unsigned>(decision.index);
    if (decision.release)
      g_held_letters.fetch_and(~bit, std::memory_order_relaxed);
    else
      g_held_letters.fetch_or(bit, std::memory_order_relaxed);
    if (!decision.release)
      nova::trace::Hook(decision.chord ? "chord" : "swallow_no_target",
                        "letter",
                        g_state.configured.load(std::memory_order_relaxed),
                        event.physical);
    if (decision.chord && g_chord_handler != nullptr)
      g_chord_handler(g_chord_context, decision.index, decision.modifier);
  }

  // 吞掉:不再传给后面的钩子,应用与其它全局钩子都收不到。
  return 1;
}

}  // namespace

void SetChordHandler(ChordHandler handler, void* context) {
  g_chord_context = context;
  g_chord_handler = handler;
}

Snapshot& State() {
  return g_state;
}

bool Install() {
  if (!PriorityEnabled()) {
    nova::trace::Decision("hook_install_skipped_disabled", false, false, false);
    return false;
  }
  if (g_hook.load(std::memory_order_relaxed) != nullptr)
    return true;  // 已经装上了
  const unsigned long long generation =
      g_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                          reinterpret_cast<LPCWSTR>(&HookProc), &module))
    return false;
  HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, module, 0);
  if (hook == nullptr) {
    nova::trace::Decision("hook_install_failed", true, false, false);
    return false;
  }
  g_hook_generation.store(generation, std::memory_order_relaxed);
  g_hook.store(hook, std::memory_order_relaxed);
  nova::trace::Decision("hook_install_ok", true, true, false);
  return true;
}

void Uninstall() {
  HHOOK hook = g_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) {
    UnhookWindowsHookEx(hook);
    nova::trace::Decision("hook_uninstall", true, true, false);
  }
  g_held_letters.store(0, std::memory_order_relaxed);
}

void Rearm() {
  if (!PriorityEnabled())
    return;
  if (g_hook.load(std::memory_order_relaxed) == nullptr)
    return;
  // 必须先卸再装:对**同一个 hook proc** 重复调用 SetWindowsHookEx 时,Windows
  // 会复用已有的钩子条目,链位置不变 —— 那样"重新抢位"就是空操作,后装的全局
  // 钩子(例如 AutoHotkey 每次 Reload 都重装)永远排在我们前面。现场日志正是这样:
  // 我们装了、也 rearm 了,但被 AHK 热键占用的字母一个都没到我们面前。
  // 代价是卸到装之间有一个微秒级空窗,期间按下的键不受我们影响。
  const unsigned long long generation =
      g_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                          reinterpret_cast<LPCWSTR>(&HookProc), &module))
    return;
  const HHOOK old = g_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (old != nullptr)
    UnhookWindowsHookEx(old);
  HHOOK fresh = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, module, 0);
  if (fresh == nullptr) {
    nova::trace::Decision("hook_rearm_failed", true, false, false);
    // 装不回去就恢复旧钩子,保持"在场"。
    fresh = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, module, 0);
    if (fresh != nullptr) {
      g_hook_generation.store(generation, std::memory_order_relaxed);
      g_hook.store(fresh, std::memory_order_relaxed);
    }
    return;
  }
  g_hook_generation.store(generation, std::memory_order_relaxed);
  g_hook.store(fresh, std::memory_order_relaxed);
  nova::trace::Decision("hook_rearm_ok", true, true, false);
}

void UpdateArmed(bool armed, unsigned configuredModifier, unsigned scope,
                 unsigned candidateMask) {
  g_state.configured.store(configuredModifier, std::memory_order_relaxed);
  g_state.scope.store(scope, std::memory_order_relaxed);
  g_state.candidateMask.store(candidateMask, std::memory_order_relaxed);
  g_state.armed.store(armed, std::memory_order_relaxed);
  // 武装(候选框在)时装上钩子:现场日志显示组字会频繁中止,如果只在"按下修饰键"
  // 时装,字母到达时钩子往往已经被拆掉了 —— 那样一个字母都吞不到。
  // 修饰键按下时仍会 Rearm() 抢回链首,所以"在候选框期常驻 + 每次按下换手"最稳。
  // 组字结束 / 失焦 → 立刻拆掉,系统上不留 Nova 的全局钩子。
  if (armed)
    Install();
  else
    Uninstall();
}

void OnModifierPressed() {
  if (!PriorityEnabled()) {
    nova::trace::Decision("hook_trigger_skipped_disabled", false, false, false);
    return;
  }
  nova::trace::Decision("hook_trigger", true, true, false);
  if (g_hook.load(std::memory_order_relaxed) == nullptr) {
    // 第一次:此刻装上的钩子就是最新安装的,天然排在更早的全局钩子之前。
    Install();
    return;
  }
  // 已经有:重新装一次抢回顺序(别的全局钩子可能刚刚重装过)。
  Rearm();
}

}  // namespace keyhook
}  // namespace nova
