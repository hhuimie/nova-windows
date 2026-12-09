// Run nova/tests/run_letter_jump.bat in a VS Developer Command Prompt.
#include <NovaLetterJump.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <initializer_list>
#include <utility>

struct FakeRime {
  std::string input = "nihknimf";
  std::map<std::string, std::string> props = {{"nova_tree", "tree"},
                                              {"nova_pins", "chosen"},
                                              {"nova_alt_page", "2"}};
  bool ascii = false, refresh_result = true;
  int refreshes = 0, writes = 0, last_key = 0, last_mask = -1;
  std::string clicked;
  bool get_option(int, const char*) { return ascii; }
  const char* get_input(int) { return input.c_str(); }
  bool get_property(int, const char* name, char* buffer, size_t size) {
    auto it = props.find(name);
    if (it == props.end())
      return false;
    const size_t copied =
        it->second.size() < size ? it->second.size() + 1 : size;
    std::memcpy(buffer, it->second.c_str(), copied);
    return true;
  }
  void set_property(int, const char* name, const char* value) {
    props[name] = value;
    ++writes;
  }
  bool process_key(int, int key, int mask) {
    ++refreshes;
    last_key = key;
    last_mask = mask;
    clicked = props["nova_qp_click"];
    return refresh_result;
  }
};

static int failures = 0, checks = 0;
#define EXPECT(cond)                                      \
  do {                                                    \
    ++checks;                                             \
    if (!(cond)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond); \
      ++failures;                                         \
    }                                                     \
  } while (0)
static bool jump(FakeRime& r,
                 int letter,
                 unsigned mask = 4,
                 unsigned modifier = 4,
                 unsigned mode = 0) {
  return nova::HandleLetterJump(&r, 1, letter, mask, modifier, mode);
}
static FakeRime quanpin() {
  FakeRime r;
  r.input = "nini";
  r.props["nova_qp_raw"] = "nini";
  r.props["nova_qp_map"] = "0,0,2,2,4";
  return r;
}
int main() {
  {
    FakeRime r;
    EXPECT(jump(r, 'n') && r.props["nova_cursor"] == "1");
    EXPECT(r.refreshes == 1 && r.last_key == 0xffd1 && r.last_mask == 0);
    EXPECT(r.input == "nihknimf" && r.props["nova_pins"] == "chosen");
    EXPECT(r.props["nova_alt_page"].empty() &&
           r.props["nova_qp_caret"].empty());
    EXPECT(jump(r, 'n') && r.props["nova_cursor"] == "5");
    EXPECT(jump(r, 'n') && r.props["nova_cursor"] == "1");
    EXPECT(jump(r, 'f') && r.props["nova_cursor"] == "8");
    EXPECT(jump(r, 'N') && r.props["nova_cursor"] == "1");
  }
  {
    FakeRime r;
    EXPECT(jump(r, 'f') &&
           r.props["nova_cursor"] == "8");  // Last letter on first jump.
    r.props["nova_cursor"] = "0";
    EXPECT(jump(r, 'f') && r.props["nova_cursor"] == "8");
    r.input = "n";
    r.props["nova_cursor"] = "";
    EXPECT(jump(r, 'n') && r.props["nova_cursor"] == "1");
    EXPECT(jump(r, 'n') && r.props["nova_cursor"] == "1");
  }
  {
    FakeRime r;
    EXPECT(jump(r, 'x') && r.writes == 0 && r.refreshes == 0);
    EXPECT(jump(r, 'k') &&
           r.props["nova_cursor"] == "4");  // Replaces Ctrl+K deletion.
    EXPECT(!jump(r, 'n', 0));      // Plain letters continue to the engine.
    EXPECT(!jump(r, 'n', 4 | 1));  // Ctrl+Shift is not Ctrl.
    EXPECT(!jump(r, 'n', 4 | (1 << 14)));  // Key release.
    EXPECT(!jump(r, 'n', 8));              // Alt is not Ctrl.
    EXPECT(!jump(r, 'n', 12));             // Ctrl+Alt is not Ctrl.
    EXPECT(!jump(r, 'n', 4, 0));           // Disabled.
    EXPECT(!jump(r, 'n', 4, 99));          // Invalid preference.
    EXPECT(!jump(r, 0xff51));
    r.ascii = true;
    EXPECT(!jump(r, 'n'));
    r.ascii = false;
    r.input.clear();
    EXPECT(!jump(r, 'n'));
    r.input = "ni";
    r.props.erase("nova_tree");
    EXPECT(!jump(r, 'n'));
    r.props["nova_tree"] = "";
    EXPECT(!jump(r, 'n'));
  }
  {
    auto r = quanpin();
    EXPECT(jump(r, 'i') && r.clicked == "2");
    EXPECT(r.props["nova_qp_click"].empty());
    r.props["nova_cursor"] = "4";
    r.props["nova_qp_caret"] = "4:4";
    EXPECT(jump(r, 'i') && r.clicked == "2");
    r.props["nova_cursor"] = "1";
    r.props["nova_qp_caret"] = "1:1";
    EXPECT(jump(r, 'n') &&
           r.clicked == "3");  // Repeated raw letters sharing a code span.
    r.props["nova_qp_caret"] = "4:4";  // Stale after another cursor action.
    EXPECT(jump(r, 'n') && r.clicked == "1");
  }
  {
    auto r = quanpin();
    r.input = "uiui";
    r.props["nova_qp_raw"] = "shishi";
    r.props["nova_qp_map"] = "0,0,3,3,6";
    EXPECT(jump(r, 'h') &&
           r.clicked == "2");  // Find original pinyin, not converted code.
    r.props["nova_cursor"] = "3";
    r.props["nova_qp_caret"] = "5:3";
    EXPECT(jump(r, 'h') && r.clicked == "2");
    r.props["nova_qp_raw"] =
        "uuuu";  // Another double-pinyin layout's actual keys.
    r.props["nova_qp_map"] = "0,0,2,2,4";
    r.props["nova_cursor"] = "";
    EXPECT(jump(r, 'u') && r.clicked == "1");
  }
  {
    // 真机 nihcabc 的树:真候选覆盖 [0,4),字面量行(标志位带 t)占住 [4,7)。
    // 字面量行不覆盖,它自己就是「块」;块内只有首字母可定位,
    // 音节前落在块首,音节后落在块尾(不能在假音节 ab 之后停住)。
    FakeRime r;
    r.input = "nihkabk";
    r.props["nova_qp_raw"] = "nihcabc";
    r.props["nova_qp_map"] = "0,0,2,2,4,5,5,7";
    r.props["nova_tree"] = std::string("0sa0") + "\t0\t4\tnihk\t你好" + "\n" +
                           std::string("0tua0") + "\t4\t7\tabk\tabk";
    r.props["nova_cursor"] = "";
    EXPECT(jump(r, 'a', 4, 4, 1) && r.clicked == "4");
    r.props["nova_cursor"] = "";
    EXPECT(jump(r, 'a', 4, 4, 2) && r.clicked == "7");
    // 块内非首字母:不移动(nova_cursor 与点击都保持不变)。
    r.props["nova_qp_click"] = "";
    r.props["nova_cursor"] = "";
    r.clicked.clear();
    EXPECT(jump(r, 'b', 4, 4, 2) && r.clicked.empty() &&
           r.props["nova_cursor"] == "");
    r.clicked.clear();
    EXPECT(jump(r, 'c', 4, 4, 1) && r.clicked.empty() &&
           r.props["nova_cursor"] == "");
  }
  {
    FakeRime r;
    EXPECT(jump(r, 'n', 8, 8) && r.props["nova_cursor"] == "1");
    EXPECT(jump(r, 'n', 8 | 2, 8) &&
           r.props["nova_cursor"] == "5");  // CapsLock allowed.
    EXPECT(jump(r, 'n', 12, 12) && r.props["nova_cursor"] == "1");
    EXPECT(!jump(r, 'n', 12 | 1, 12));
    EXPECT(jump(r, 'n', 4 | 2, 4) && r.props["nova_cursor"] == "5");
    // Left/right variants are normalized to these same masks by
    // ConvertKeyEvent.
  }
  {
    FakeRime r;
    r.props["nova_cursor"] = "2";
    r.props["nova_qp_caret"] = "old";
    const auto before = r.props;
    r.refresh_result = false;
    EXPECT(jump(r, 'n'));
    EXPECT(r.props["nova_cursor"] == before.at("nova_cursor"));
    EXPECT(r.props["nova_qp_caret"] == before.at("nova_qp_caret"));
    EXPECT(r.props["nova_alt_page"] == before.at("nova_alt_page"));
  }
  for (unsigned mode : {1u, 2u}) {
    FakeRime r;
    r.input = "zfmele";
    EXPECT(jump(r, 'f', 4, 4, mode) && r.writes == 0);
    EXPECT(jump(r, 'z', 4, 4, mode));
    EXPECT(r.props["nova_cursor"] == (mode == 1 ? "0" : "2"));
    EXPECT(r.props["nova_jump_before"] == (mode == 1 ? "zfmele|0" : ""));
    r = FakeRime();
    r.input = "kjkj";
    for (const char* expected :
         (mode == 1 ? std::initializer_list<const char*>{"0", "2", "0"}
                    : std::initializer_list<const char*>{"2", "4", "2"})) {
      EXPECT(jump(r, 'k', 4, 4, mode));
      EXPECT(r.props["nova_cursor"] == expected);
    }
    r = quanpin();
    r.input = "vsgo";
    r.props["nova_qp_raw"] = "zhongguo";
    r.props["nova_qp_map"] = "0,0,5,5,8";
    EXPECT(jump(r, 'h', 4, 4, mode) && r.writes == 0);
    EXPECT(jump(r, 'v', 4, 4, mode) && r.writes == 0);
    EXPECT(jump(r, 'z', 4, 4, mode));
    EXPECT(r.clicked == (mode == 1 ? "0" : "5"));
    r = FakeRime();
    r.input = "niREhk";
    EXPECT(jump(r, 'r', 4, 4, mode) && r.writes == 0);
    EXPECT(jump(r, 'h', 4, 4, mode));
    EXPECT(r.props["nova_cursor"] == (mode == 1 ? "4" : "6"));
  }
  {
    auto r = quanpin();
    r.props["nova_qp_raw"] = "ni'ni";
    r.props["nova_qp_map"] = "0,0,2,3,5";
    for (const char* expected : {"0", "3", "0"}) {
      EXPECT(jump(r, 'n', 4, 4, 1));
      EXPECT(r.clicked == expected);
      if (r.clicked != expected)
        std::printf("Apostrophe before-focus: expected raw=%s, got raw=%s\n",
                    expected, r.clicked.c_str());
      // Emulate the Lua raw-click refresh response for this two-syllable fixture.
      r.props["nova_cursor"] = r.clicked == "0" ? "0" : "2";
      r.props["nova_qp_caret"] = r.clicked + ":" + r.props["nova_cursor"];
    }
    EXPECT(r.input == "nini" && r.props["nova_qp_raw"] == "ni'ni");
    EXPECT(r.props["nova_pins"] == "chosen");
  }
  for (unsigned mode : {0u, 1u, 2u}) {
    auto r = quanpin();
    r.input = "ni";
    r.props["nova_qp_raw"] = "ni'";
    r.props["nova_qp_map"] = "0,0,2";
    EXPECT(jump(r, 'n', 4, 4, mode));
    EXPECT(r.clicked == (mode == 1 ? "0" : mode == 0 ? "1" : "2") &&
           r.refreshes == 1);
    for (const char* raw : {"nix", "ni'x", "ni x"}) {
      r = quanpin();
      r.input = "ni";
      r.props["nova_qp_raw"] = raw;
      r.props["nova_qp_map"] = "0,0,2";
      EXPECT(jump(r, 'n', 4, 4, mode) && r.writes == 0 && r.refreshes == 0);
    }
  }
  {
    auto r = quanpin();
    r.props["nova_cursor"] = "1";
    r.props["nova_qp_caret"] = "2:1";
    EXPECT(jump(r, 'n'));
    EXPECT(r.clicked == "1");  // Equal next-map endpoint across letters is stale.
  }
  for (const char* map :
       {"", "0,0,2", "0,0,2,2,4,4", "0,0,2,2,4,", "0,3,2,2,4", "1,1,2,2,4",
        "0,0,2,2,5", "0,x,2,2,4", "0,0,2,2,9999999999999999999999"}) {
    auto r = quanpin();
    r.props["nova_qp_map"] = map;
    EXPECT(jump(r, 'n') && r.writes == 0 && r.refreshes == 0);
  }
  for (const char* cursor : {"-1", "9", "bad", "9999999999999999999999"}) {
    FakeRime r;
    r.props["nova_cursor"] = cursor;
    EXPECT(jump(r, 'n') && r.writes == 0);
  }
  for (unsigned modifier : {4u, 8u, 12u}) {
    for (int letter = 'a'; letter <= 'z'; ++letter) {
      FakeRime r;
      EXPECT(jump(r, letter, modifier,
                  modifier));  // All letters, including application shortcuts.
      EXPECT(r.input == "nihknimf" && r.props["nova_pins"] == "chosen");
    }
  }
  {
    auto r = quanpin();
    r.props["nova_qp_map"] = std::string(16384, '1');
    EXPECT(jump(r, 'n') && r.writes == 0);
    r = quanpin();
    r.refresh_result = false;
    EXPECT(jump(r, 'n') &&
           r.props["nova_qp_click"]
               .empty());  // No deferred click after failed refresh.
  }
  for (unsigned modifier : {4u, 8u, 12u}) {
    auto r = quanpin();
    r.input = "wzufme";
    r.props["nova_qp_raw"] = "wwufme";
    r.props["nova_qp_map"] = "0,0,2,2,4,4,6";
    for (const char* clicked : {"1", "2", "1"}) {
      EXPECT(jump(r, 'w', modifier, modifier, 0));
      EXPECT(r.clicked == clicked);
      r.props["nova_cursor"] = clicked;
      r.props["nova_qp_caret"] = std::string(clicked) + ":" + clicked;
    }
    for (unsigned mode : {1u, 2u}) {
      r = quanpin();
      r.input = "wzufme";
      r.props["nova_qp_raw"] = "wwufme";
      r.props["nova_qp_map"] = "0,0,2,2,4,4,6";
      EXPECT(jump(r, 'w', modifier, modifier, mode));
      EXPECT(r.clicked == (mode == 1 ? "0" : "2"));
      r.props["nova_cursor"] = mode == 1 ? "0" : "2";
      r.props["nova_qp_caret"] = mode == 1 ? "0:0" : "2:2";
      for (const char* initial : {"u", "m"}) {
        EXPECT(jump(r, *initial, modifier, modifier, mode));
        const char* target = initial[0] == 'u' ? (mode == 1 ? "2" : "4")
                                               : (mode == 1 ? "4" : "6");
        EXPECT(r.clicked == target);
        r.props["nova_cursor"] = target;
        r.props["nova_qp_caret"] = std::string(target) + ":" + target;
      }
    }
  }
  {
    auto r = quanpin();
    r.input = "wzufwu";
    r.props["nova_qp_raw"] = "wwufwu";
    r.props["nova_qp_map"] = "0,0,2,2,4,4,6";
    for (const char* clicked : {"0", "4", "0"}) {
      EXPECT(jump(r, 'w', 4, 4, 1));
      EXPECT(r.clicked == clicked);  // A later syllable with the same initial cycles.
      r.props["nova_cursor"] = clicked;
      r.props["nova_qp_caret"] = std::string(clicked) + ":" + clicked;
    }
  }
  {
    auto r = quanpin();
    r.input = "wzufmeb";
    r.props["nova_qp_raw"] = "wwufmeb";
    r.props["nova_qp_map"] = "0,0,2,2,4,4,6,7";
    EXPECT(jump(r, 'b', 4, 4, 1) && r.clicked == "6");
    r = quanpin();
    r.input = "wzBufme";
    r.props["nova_qp_raw"] = "wwufme";
    r.props["nova_qp_map"] = "0,0,2,2,2,4,4,6";
    EXPECT(jump(r, 'u', 4, 4, 1) && r.clicked == "2");  // Xiaohe auxiliary code.
  }
  std::printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
