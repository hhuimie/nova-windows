// key_hook_decision_test.cpp
//
// 最高优先级模式的判定单测:直接编译生产实现(WeaselTSF/NovaKeyHook.cpp),
// 不安装任何真实钩子。
#include <cstdio>
#include <cstring>

#include "NovaKeyHook.h"

// 生产实现(带 stdafx.h 依赖,用构建目录里的空桩头解析)。
#include "NovaKeyHook.cpp"

using nova::keyhook::Decision;
using nova::keyhook::Event;
using nova::keyhook::Snapshot;

static int g_failures = 0;

static void Check(const char* what, bool ok) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++g_failures;
  }
}

static void MakeState(Snapshot& s, bool armed, unsigned configured,
                       unsigned scope, unsigned mask) {
  s.armed.store(armed, std::memory_order_relaxed);
  s.configured.store(configured, std::memory_order_relaxed);
  s.scope.store(scope, std::memory_order_relaxed);
  s.candidateMask.store(mask, std::memory_order_relaxed);
}

static Event Key(unsigned vk, bool keyUp, unsigned physical, bool extended = false) {
  Event e;
  e.vk = vk;
  e.keyUp = keyUp;
  e.physical = physical;
  e.extended = extended;
  return e;
}

int main() {
  using namespace nova::keyhook;
  const unsigned ctrl = kCtrl;
  const unsigned alt = kAlt;
  const unsigned ctrlAlt = kCtrl | kAlt;
  const unsigned maskW = 1u << ('W' - 'A');
  const unsigned maskY = 1u << ('Y' - 'A');

  // 1. 未武装:什么都不吞
  {
    Snapshot s; MakeState(s, false, ctrl, 0, maskW);
    Decision d = Decide(Key('W', false, ctrl), s, 0);
    Check("unarmed: letter passes", !d.swallow);
    d = Decide(Key(VK_CONTROL, false, ctrl), s, 0);
    Check("unarmed: modifier passes", !d.swallow);
  }

  // 2. 武装 + 修饰键精确匹配 + 字母在集合内 → 吞并触发跳转
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Decision d = Decide(Key('W', false, ctrl), s, 0);
    Check("armed+ctrl+W in set: swallowed", d.swallow);
    Check("armed+ctrl+W: chord", d.chord);
    Check("armed+ctrl+W: index", d.index == ('W' - 'A'));
    Check("armed+ctrl+W: modifier", d.modifier == ctrl);
  }

  // 3. 没有修饰键 → 放行
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Decision d = Decide(Key('W', false, 0), s, 0);
    Check("no modifier: passes", !d.swallow);
  }

  // 4. 修饰键不精确(多了 Shift / Win)→ 放行
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Check("ctrl+shift: passes",
          !Decide(Key('W', false, ctrl | kShift), s, 0).swallow);
    Check("ctrl+win: passes",
          !Decide(Key('W', false, ctrl | kWin), s, 0).swallow);
    Check("shift only: passes",
          !Decide(Key('W', false, kShift), s, 0).swallow);
  }

  // 5. AltGr(右 Alt + Ctrl)→ 放行
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Check("altgr: passes",
          !Decide(Key('W', false, ctrl | alt | kAltGr), s, 0).swallow);
    Check("altgr modifier edge: passes",
          !Decide(Key(VK_RMENU, false, ctrl | alt | kAltGr, true), s, 0).swallow);
  }

  // 6. scope=0 集合外的字母放行;scope=1 全部吞
  {
    Snapshot s0; MakeState(s0, true, ctrl, 0, maskW);
    Check("scope0: letter outside set passes",
          !Decide(Key('Y', false, ctrl), s0, 0).swallow);
    Snapshot s1; MakeState(s1, true, ctrl, 1, maskW);
    Decision d = Decide(Key('Y', false, ctrl), s1, 0);
    Check("scope1: letter outside set swallowed", d.swallow);
    Check("scope1: no chord action for miss", !d.chord);
  }

  // 7. 修饰键边沿:配置里的那个才吞;别的修饰键放行
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Decision d = Decide(Key(VK_CONTROL, false, ctrl), s, 0);
    Check("configured modifier edge swallowed", d.swallow);
    Check("configured modifier edge is not a chord", !d.chord);
    Check("alt edge not swallowed when ctrl configured",
          !Decide(Key(VK_MENU, false, alt), s, 0).swallow);
    Snapshot sAlt; MakeState(sAlt, true, alt, 0, maskW);
    Check("shift edge not swallowed", !Decide(Key(VK_SHIFT, false, kShift), s, 0).swallow);
    Decision d2 = Decide(Key(VK_MENU, false, alt), sAlt, 0);
    Check("alt edge swallowed when alt configured", d2.swallow);
  }

  // 8. 抬起必须与被吞下的按下配对
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Check("letter up without held down: passes",
          !Decide(Key('W', true, ctrl), s, 0).swallow);
    Decision d = Decide(Key('W', true, ctrl), s, maskW);
    Check("letter up with held down: swallowed", d.swallow);
    Check("letter up is a release", d.release);
    Check("letter up is not a chord", !d.chord);
  }

  // 9. 配置 Ctrl+Alt 时,Ctrl 与 Alt 的边沿都属于配置集合
  {
    Snapshot s; MakeState(s, true, ctrlAlt, 0, maskW);
    Check("ctrl+alt: ctrl edge swallowed", Decide(Key(VK_CONTROL, false, ctrl), s, 0).swallow);
    Check("ctrl+alt: alt edge swallowed", Decide(Key(VK_MENU, false, alt), s, 0).swallow);
    Check("ctrl+alt: letter swallowed", Decide(Key('W', false, ctrlAlt), s, 0).swallow);
    Check("ctrl+alt: extra shift passes",
          !Decide(Key('W', false, ctrlAlt | kShift), s, 0).swallow);
  }

  // 10. 左右两侧等价:右 Ctrl(extended)与左 Ctrl 走同一条判定
  {
    Snapshot s; MakeState(s, true, ctrl, 0, maskW);
    Check("right ctrl letter swallowed", Decide(Key('W', false, ctrl), s, 0).swallow);
    Check("right ctrl modifier edge swallowed",
          Decide(Key(VK_RCONTROL, false, ctrl, true), s, 0).swallow);
    Check("left ctrl modifier edge swallowed",
          Decide(Key(VK_LCONTROL, false, ctrl), s, 0).swallow);
  }

  if (g_failures == 0) {
    std::printf("PASS: key hook decision covers armed/unarmed, exact modifier match, "
                "AltGr, scope 0/1, modifier edges, release pairing, Ctrl+Alt and left/right symmetry\n");
    return 0;
  }
  std::printf("FAILED: %d checks\n", g_failures);
  return 1;
}
