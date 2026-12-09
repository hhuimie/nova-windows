// NovaKeyHook.h
//
// 最高优先级模式:用低层键盘钩子(WH_KEYBOARD_LL)在别的全局钩子(例如
// AutoHotkey 的 Alt+字母热键)之前拿到定位组合键,并把它完全吞掉 —— 应用和
// 其它全局钩子都收不到,定位动作由输入法自己驱动。
//
// 生命周期(关键):
//   * 没有候选框时,系统上**不存在** Nova 的全局钩子;
//   * **armed 窗口内用户按下配置的那个修饰键时**才安装 WH_KEYBOARD_LL —— 此刻它
//     是最新安装的,天然排在更早安装的全局钩子之前(所以 AHK 的 Alt+字母拿不到);
//   * armed 窗口内每次按下修饰键都重新安装一次以抢回顺序(先装新的、再卸旧的,
//     并用 generation 计数让旧实例立刻自我失效,避免空窗与重复处理);
//   * 组字结束 / 失焦 / 关闭 IME / 进程退出时卸载。
//
// 所有权划分(重要):
//   * **修饰键边沿归 TSF 层**:TSF 层在武装状态下吞掉配置修饰键的 down/up,应用
//     看不到 Alt,所以不会弹菜单栏;
//   * **字母归钩子**:钩子吞掉字母的 down/up,并直接驱动定位动作。键被吞掉后
//     TSF 路径再也看不到它,所以跳转必须由钩子路径发起;
//   * 因此钩子**不吞修饰键边沿** —— 否则 TSF 层那边「我吞了 down」的闩锁会悬空,
//     下一次按同一修饰键会被误判成同一次按下的延续。
//
// 设计约束:
//   * 默认关闭(HKCU\Software\Nova\NovaLetterJumpPriority = 1 才启用);
//   * 任何异常一律放行(fail open),绝不能让用户打不了字;
//   * 钩子回调里只做「读原子快照 + 纯判定 + 必要时吞键」,不写文件、不写日志;
//   * 吞掉的组合通过回调交给宿主线程处理(回调与普通按键路径在同一线程)。
//
// 隐私:不记录任何字母、文本或候选内容;只处理「该不该吞」这个判定。
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>

namespace nova {
namespace keyhook {

// 修饰键掩码(tsf 空间,与 include/NovaLetterJumpTSF.h 的 LetterJumpModifier 一致)
enum ModifierMask : unsigned {
  kNone = 0,
  kCtrl = 1,
  kAlt = 2,
  kShift = 4,
  kWin = 8,
  kAltGr = 16,
};

// TSF 层写入、钩子只读的共享快照。
struct Snapshot {
  std::atomic<bool> armed{false};       // 是否有候选框
  std::atomic<unsigned> configured{0};   // 配置的修饰键掩码(kCtrl/kAlt/两者)
  std::atomic<unsigned> scope{0};        // 0=只接管候选集合内字母,1=接管全部 A-Z
  std::atomic<unsigned> candidateMask{0};// 26 位候选集合
};

// 一次键事件(钩子回调里填好)。
struct Event {
  unsigned vk = 0;      // 虚拟键码
  bool extended = false; // lParam bit24:右侧修饰键
  bool keyUp = false;    // lParam bit31
  bool repeat = false;   // lParam bit30
  unsigned physical = 0; // 事件发生时的物理修饰键集合
};

// 判定结果。
struct Decision {
  bool swallow = false;   // 是否吞掉这个键
  bool letter = false;    // 是否是字母键
  bool release = false;   // 是否是抬起
  int index = -1;         // 字母下标 0..25
  unsigned modifier = 0;  // 该组合键的修饰键掩码
  bool chord = false;     // 字母按下且应触发定位动作
};

// 纯判定函数:不碰任何全局状态,便于单元测试。
// heldMask:已经被吞掉(等待配对抬起)的字母位图。
Decision Decide(const Event& event, const Snapshot& state, unsigned heldMask);

// 组合键动作回调:在钩子判定吞掉字母按下时调用(与普通按键路径同一线程)。
// 回调带一个不透明上下文指针:TSF 实例由注册方传入,钩子本身不持有全局状态。
using ChordHandler = void (*)(void* context, int letterIndex,
                              unsigned modifierMask);

// 注册/注销组合键处理函数(由 TSF 层在初始化时调用)。
void SetChordHandler(ChordHandler handler, void* context = nullptr);

// 共享快照(TSF 层写,钩子读)。
Snapshot& State();

// 钩子生命周期。幂等、并发安全;失败一律保持"放行"。
bool Install();
void Uninstall();
void Rearm();

// TSF 层在武装状态下吞掉配置修饰键的 down 时调用:装上钩子(还没装)或重新装一次
// 抢回顺序(已经装过)。这样钩子只在真正要用的那一下存在。
void OnModifierPressed();

// 供 TSF 层使用的便捷接口:刷新快照并按需装/拆钩子。
void UpdateArmed(bool armed, unsigned configuredModifier, unsigned scope,
                 unsigned candidateMask);

}  // namespace keyhook
}  // namespace nova
