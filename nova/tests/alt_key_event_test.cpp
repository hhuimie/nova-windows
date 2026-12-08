// Compile the actual TSF key translator and exercise Win32 left/right Alt virtual keys.
#include "../../WeaselTSF/KeyEvent.cpp"
#include <cstdio>

int main() {
  struct AltCase { UINT vk; BYTE side; UINT expected; };
  constexpr AltCase cases[] = {{VK_LMENU, VK_LMENU, ibus::Alt_L},
                               {VK_RMENU, VK_RMENU, ibus::Alt_R}};
  int checks = 0;
  for (const auto& item : cases) {
    BYTE state[256] = {};
    state[VK_MENU] = state[item.side] = 0x80;
    weasel::KeyEvent event;
    if (!ConvertKeyEvent(item.vk, KeyInfo(0), state, event) ||
        event.keycode != item.expected || event.mask != ibus::ALT_MASK) {
      std::fprintf(stderr, "Alt down translation failed: vk=%u code=%u mask=%u\n",
                   item.vk, event.keycode, event.mask);
      return 1;
    }
    ++checks;
    state[VK_CONTROL] = 0x80;
    if (!ConvertKeyEvent(item.vk, KeyInfo(0), state, event) ||
        event.keycode != item.expected ||
        event.mask != (ibus::ALT_MASK | ibus::CONTROL_MASK)) {
      std::fprintf(stderr, "Ctrl+Alt translation failed: vk=%u code=%u mask=%u\n",
                   item.vk, event.keycode, event.mask);
      return 1;
    }
    ++checks;
  }
  std::printf("Production left/right Alt translation: %d checks passed\n", checks);
  return 0;
}
