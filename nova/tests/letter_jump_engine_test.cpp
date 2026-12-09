// Run run_letter_jump_engine.bat [data-dir user-temp-dir runtime-dir] from an x64 VS prompt.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <rime_api.h>
#include <NovaLetterJump.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
static int checks = 0;
static std::string custom_keymap;
static void require(bool ok, const std::string& message) {
  ++checks;
  if (!ok) throw std::runtime_error(message);
}
static std::string property(RimeApi* api, RimeSessionId session,
                            const char* name) {
  char buffer[16384] = {};
  api->get_property(session, name, buffer, sizeof(buffer));
  require(buffer[sizeof(buffer) - 1] == 0, std::string(name) + " truncated");
  return buffer;
}
static std::string input(RimeApi* api, RimeSessionId session) {
  const char* value = api->get_input(session);
  require(value != nullptr, "get_input returned null");
  return value;
}
static void no_commit(RimeApi* api, RimeSessionId session) {
  RIME_STRUCT(RimeCommit, commit);
  const bool committed = !!api->get_commit(session, &commit);
  const std::string text = committed && commit.text ? commit.text : "";
  if (committed) api->free_commit(&commit);
  require(!committed, "unexpected commit: " + text);
}
static void candidates(RimeApi* api, RimeSessionId session) {
  // Rime translations are lazy; force the menu before reading nova_tree.
  RIME_STRUCT(RimeContext, context);
  require(!!api->get_context(session, &context), "get_context failed");
  const bool populated = context.menu.num_candidates > 0 &&
                         context.menu.candidates[0].text &&
                         *context.menu.candidates[0].text;
  api->free_context(&context);
  require(populated, "nova has no candidates (inspect Rime logs)");
}
static std::vector<std::string> split(const std::string& text, char delimiter) {
  std::vector<std::string> parts;
  std::istringstream stream(text);
  std::string part;
  while (std::getline(stream, part, delimiter)) parts.push_back(part);
  return parts;
}
static void tree_focus(RimeApi* api, RimeSessionId session, size_t length,
                       size_t cursor, bool before = false) {
  const std::string tree = property(api, session, "nova_tree");
  require(!tree.empty(), "nova_tree missing (Lua/schema initialization failed)");
  size_t end = 0;
  int focused = 0;
  for (const auto& line : split(tree, '\n')) {
    const auto fields = split(line, '\t');
    require(fields.size() >= 5, "malformed tree row: " + line);
    const size_t from = std::stoul(fields[1]), to = std::stoul(fields[2]);
    require(from == end && to > from && to <= length,
            "tree does not cover complete input: " + tree);
    require(!fields[3].empty() && !fields[4].empty(), "empty tree key/text");
    if (fields[0].find('f') != std::string::npos) {
      ++focused;
      require(before ? from <= cursor && cursor < to : cursor > from && cursor <= to,
              "tree focus does not contain letter target: " + tree);
      require(fields.size() > 5, "focused tree has no alternatives: " + tree);
    }
    end = to;
  }
  require(end == length, "tree is incomplete: " + tree);
  require(focused == (before || cursor ? 1 : 0), "unexpected tree focus: " + tree);
}
// Engine-only probe: this does not exercise TSF delivery or the host Alt menu.
static void modifier_keys_preserve_composition(RimeApi* api, RimeSessionId session) {
  const char* names[] = {"nova_tree", "nova_cursor", "nova_qp_raw", "nova_qp_map", "nova_pins"};
  const std::string saved_input = input(api, session);
  std::vector<std::string> saved;
  for (const char* name : names) saved.push_back(property(api, session, name));
  constexpr unsigned release = 1u << 14;
  struct Key { int code; unsigned mask; };
  for (int alt : {0xffe9, 0xffea}) {
    const std::vector<Key> sequences[] = {
        {{alt, 8}, {alt, release}},
        {{0xffe3, 4}, {alt, 12}, {alt, 4 | release}, {0xffe3, release}},
        {{alt, 8}, {0xffe3, 12}, {0xffe3, 8 | release}, {alt, release}}};
    for (const auto& sequence : sequences) for (const auto& key : sequence) {
      api->process_key(session, key.code, key.mask);
      candidates(api, session);
      require(input(api, session) == saved_input, "bare modifier changed engine input");
      for (size_t i = 0; i < saved.size(); ++i)
        require(property(api, session, names[i]) == saved[i],
                std::string("bare modifier changed ") + names[i]);
      no_commit(api, session);
    }
  }
  std::printf("PASS Alt_L/R and Ctrl+Alt key orders preserve engine composition (Rime only)\n");
}
static void run_case(RimeApi* api, bool quanpin, unsigned modifier) {
  const char* layout = quanpin ? "quanpin" : "zrm";
  const RimeSessionId session = api->create_session();
  require(session != 0, "create_session failed");
  try {
    require(!!api->select_schema(session, "nova"), "select_schema(nova) failed");
    char schema[64] = {};
    require(!!api->get_current_schema(session, schema, sizeof(schema)) &&
                std::string(schema) == "nova", "wrong current schema");
    api->set_option(session, "zrm", !quanpin);
    api->set_option(session, "quanpin", quanpin);
    for (const char* option : {"flypy", "mspy", "sogou", "ascii_mode",
                              "sp_abbrev", "quanpin_partial", "english"})
      api->set_option(session, option, False);
    api->set_property(session, "nova_layout", layout);
    api->set_property(session, "nova_layout_type", "shuangpin");
    require(!!api->get_option(session, "quanpin") == quanpin &&
                !!api->get_option(session, "zrm") == !quanpin &&
                !api->get_option(session, "ascii_mode"), "wrong layout options");
    require(input(api, session).empty(), "new session is not empty");
    require(!nova::HandleLetterJump(api, session, 'n', modifier, modifier),
            "empty input must pass through");
    no_commit(api, session);

    const std::string raw = quanpin ? "shishinini" : "nihknimf";
    const std::string code = quanpin ? "uiuinini" : raw;
    for (unsigned char key : raw)
      require(!!api->process_key(session, key, 0), "input key was rejected");
    candidates(api, session);
    require(input(api, session) == code, "unexpected internal input: " + input(api, session));
    require(property(api, session, "nova_qp_raw") == (quanpin ? raw : ""),
            "raw input publication differs from layout");
    require(property(api, session, "nova_cursor").empty(), "input started focused");
    tree_focus(api, session, code.size(), 0);
    no_commit(api, session);

    modifier_keys_preserve_composition(api, session);
    const std::string pins = property(api, session, "nova_pins");
    // h exists only in original full pinyin; n repeats in native double pinyin.
    const int letter = quanpin ? 'h' : 'n';
    const size_t raw_targets[] = {quanpin ? 2u : 1u, 5u, quanpin ? 2u : 1u};
    const size_t code_targets[] = {1u, quanpin ? 3u : 5u, 1u};
    for (size_t i = 0; i < 3; ++i) {
      require(nova::HandleLetterJump(api, session, letter, modifier, modifier),
              "letter shortcut was not consumed");
      candidates(api, session);
      require(property(api, session, "nova_cursor") == std::to_string(code_targets[i]),
              "wrong internal cursor: " + property(api, session, "nova_cursor"));
      const std::string caret = quanpin ? std::to_string(raw_targets[i]) + ":" +
                                              std::to_string(code_targets[i]) : "";
      require(property(api, session, "nova_qp_caret") == caret,
              "wrong raw caret: " + property(api, session, "nova_qp_caret"));
      require(property(api, session, "nova_qp_click").empty(), "pending raw click leaked");
      require(input(api, session) == code, "letter jump changed engine input");
      require(property(api, session, "nova_qp_raw") == (quanpin ? raw : ""),
              "letter jump changed raw pinyin");
      require(property(api, session, "nova_pins") == pins, "letter jump changed pins");
      require(api->get_caret_pos(session) == code.size(), "Rime caret moved from end");
      tree_focus(api, session, code.size(), code_targets[i]);
      no_commit(api, session);
      std::printf("PASS %s modifier=%u jump=%zu raw=%zu cursor=%zu\n", layout,
                  modifier, i + 1, raw_targets[i], code_targets[i]);
    }
    modifier_keys_preserve_composition(api, session);
    api->set_option(session, "ascii_mode", True);
    const std::string before = input(api, session);
    const std::string before_tree = property(api, session, "nova_tree");
    const std::string before_cursor = property(api, session, "nova_cursor");
    no_commit(api, session);
    require(!nova::HandleLetterJump(api, session, letter, modifier, modifier),
            "ASCII mode must pass through");
    require(input(api, session) == before &&
                property(api, session, "nova_tree") == before_tree &&
                property(api, session, "nova_cursor") == before_cursor,
            "ASCII pass-through mutated composition");
    no_commit(api, session);
  } catch (...) {
    std::fprintf(stderr, "CASE %s modifier=%u input=%s cursor=%s raw=%s caret=%s\ntree:\n%s\n",
                 layout, modifier, input(api, session).c_str(),
                 property(api, session, "nova_cursor").c_str(),
                 property(api, session, "nova_qp_raw").c_str(),
                 property(api, session, "nova_qp_caret").c_str(),
                 property(api, session, "nova_tree").c_str());
    api->destroy_session(session);
    throw;
  }
  api->destroy_session(session);
}
// The raw caret and the candidate syllable are separate contracts in mode 1.
static void syllable_focus(RimeApi* api, RimeSessionId session,
                           size_t length, size_t from, size_t to, unsigned mode,
                           size_t cursor = static_cast<size_t>(-1)) {
  if (cursor == static_cast<size_t>(-1)) cursor = mode == 1 ? from : to;
  tree_focus(api, session, length, cursor, mode == 1);
  const std::string tree = property(api, session, "nova_tree");
  for (const auto& line : split(tree, '\n')) {
    const auto fields = split(line, '\t');
    if (fields[0].find('f') == std::string::npos) continue;
    require(std::stoul(fields[1]) <= from && std::stoul(fields[2]) >= to,
            "focused block misses target syllable: " + tree);
    if (mode != 0) {
      // First single-character alternatives must replace the target, even inside a word.
      const auto alt = split(fields[5], '\x1f');
      require(alt.size() >= 4 && !alt[0].empty() &&
                std::stoul(alt[2]) == to && std::stoul(alt[3]) == from,
              "first alternative belongs to another syllable: " + tree);
    }
  }
}
static void layout(RimeApi* api, RimeSessionId session, const fs::path& data,
                   const std::string& id) {
  api->clear_composition(session);
  for (const char* option : {"flypy", "mspy", "sogou", "ascii_mode",
                            "sp_abbrev", "quanpin_partial", "english"})
    api->set_option(session, option, False);
  api->set_option(session, "zrm", id == "zrm");
  api->set_option(session, "quanpin", id == "quanpin");
  api->set_property(session, "nova_layout", id.c_str());
  api->set_property(session, "nova_layout_type", "shuangpin");
  const std::string dir = id == "quanpin" ? "" :
      (data / "plugins" / id).u8string() + "/";
  if (!dir.empty()) require(fs::is_regular_file(fs::u8path(dir) / "keys.tsv"),
                            "layout plugin missing: " + dir);
  api->set_property(session, "nova_layout_dir", dir.c_str());
  api->set_property(session, "nova_plugins_gen", "letter-jump-test");
  require(!!api->get_option(session, "quanpin") == (id == "quanpin") &&
              !!api->get_option(session, "zrm") == (id == "zrm"),
          "layout options differ from frontend");
}
static void compose(RimeApi* api, RimeSessionId session, const std::string& id,
                    const std::string& raw, const std::string& code,
                    const std::string& map) {
  api->clear_composition(session);
  require(input(api, session).empty(), "clear_composition failed");
  for (unsigned char key : raw)
    require(!!api->process_key(session, key, 0), "input key rejected: " + raw);
  candidates(api, session);
  require(input(api, session) == code, "wrong converted code: " + input(api, session));
  require(property(api, session, "nova_qp_raw") == (id == "zrm" ? "" : raw),
          "wrong raw publication for " + id);
  require(property(api, session, "nova_qp_map") == (id == "zrm" ? "" : map),
          "wrong syllable boundaries: " + property(api, session, "nova_qp_map"));
  require(property(api, session, "nova_cursor").empty(), "fresh input has stale focus");
  tree_focus(api, session, code.size(), 0);
  no_commit(api, session);
}
static void jump(RimeApi* api, RimeSessionId session, int letter,
                 unsigned modifier, unsigned mode, size_t raw_target,
                 size_t from, size_t to,
                 size_t expected_cursor = static_cast<size_t>(-1)) {
  const std::string code = input(api, session);
  const std::string raw = property(api, session, "nova_qp_raw");
  const std::string map = property(api, session, "nova_qp_map");
  const std::string pins = property(api, session, "nova_pins");
  require(nova::HandleLetterJump(api, session, letter, modifier, modifier, mode),
          "syllable shortcut not consumed");
  candidates(api, session);
  const size_t cursor = expected_cursor == static_cast<size_t>(-1) ?
      (mode == 1 ? from : to) : expected_cursor;
  require(property(api, session, "nova_cursor") == std::to_string(cursor),
          "wrong code caret: " + property(api, session, "nova_cursor"));
  require(property(api, session, "nova_qp_caret") ==
              (raw.empty() ? "" : std::to_string(raw_target) + ":" + std::to_string(cursor)),
          "wrong raw caret: " + property(api, session, "nova_qp_caret"));
  if (raw.empty()) require(raw_target == cursor, "native raw/code caret differs");
  require(property(api, session, "nova_jump_before") ==
              (mode == 1 ? code + "|" + std::to_string(cursor) : ""),
          "before-focus marker missing or stale");
  require(property(api, session, "nova_qp_click").empty(), "raw click leaked");
  require(input(api, session) == code && property(api, session, "nova_qp_raw") == raw &&
              property(api, session, "nova_qp_map") == map &&
              property(api, session, "nova_pins") == pins,
          "jump mutated composition or pins");
  require(api->get_caret_pos(session) == code.size(), "real Rime caret moved");
  syllable_focus(api, session, code.size(), from, to, mode, cursor);
  no_commit(api, session);
  std::printf("PASS mode=%u key=%c modifier=%u raw=%zu code=%zu focus=%zu..%zu\n",
              mode, letter, modifier, raw_target, cursor, from, to);
}
static void no_match(RimeApi* api, RimeSessionId session, int letter,
                     unsigned modifier, unsigned mode) {
  const char* names[] = {"nova_cursor", "nova_qp_caret", "nova_tree", "nova_qp_raw",
                         "nova_qp_map", "nova_pins", "nova_jump_before", "nova_alt_page"};
  std::vector<std::string> saved;
  for (const char* name : names) saved.push_back(property(api, session, name));
  const std::string code = input(api, session);
  require(nova::HandleLetterJump(api, session, letter, modifier, modifier, mode),
          "noninitial letter must still be consumed");
  candidates(api, session);
  require(input(api, session) == code, "no-match changed input");
  for (size_t i = 0; i < saved.size(); ++i)
    require(property(api, session, names[i]) == saved[i],
            std::string("no-match changed ") + names[i]);
  no_commit(api, session);
}
static void run_xiaohe(RimeApi* api, const fs::path& data, unsigned modifier) {
  const RimeSessionId session = api->create_session();
  require(session != 0, "xiaohe create_session failed");
  try {
    require(!!api->select_schema(session, "nova"), "xiaohe select_schema failed");
    layout(api, session, data, "flypy");
    const std::string flypy_map = "0,0,2,2,4,4,6";
    compose(api, session, "flypy", "wwufme", "wzufme", flypy_map);
    require(input(api, session) == "wzufme" &&
                property(api, session, "nova_qp_map") == flypy_map,
            "flypy wwufme did not map to natural-code wzufme");
    no_match(api, session, 'x', modifier, 0);  // No match consumes without changing focus.
    jump(api, session, 'w', modifier, 0, 1, 0, 2, 1);
    // Mode 0 accepts every raw letter: f/e are raw chars 3/5, inside code syllables 2..4/4..6.
    jump(api, session, 'f', modifier, 0, 4, 2, 4);
    jump(api, session, 'e', modifier, 0, 6, 4, 6);
    std::printf("PASS flypy wwufme mode=0 modifier=%u raw chars=w/f/e offsets=0/3/5 carets=1/4/6\n", modifier);
    for (unsigned mode : {1u, 2u}) {
      compose(api, session, "flypy", "wwufme", "wzufme", flypy_map);
      no_match(api, session, 'x', modifier, mode);
      jump(api, session, 'w', modifier, mode, mode == 1 ? 0u : 2u, 0, 2);
      jump(api, session, 'u', modifier, mode, mode == 1 ? 2u : 4u, 2, 4);
      jump(api, session, 'm', modifier, mode, mode == 1 ? 4u : 6u, 4, 6);
      compose(api, session, "flypy", "wwufwu", "wzufwu", "0,0,2,2,4,4,6");
      for (size_t target : {0u, 4u, 0u})
        jump(api, session, 'w', modifier, mode,
             mode == 1 ? target : target + 2, target, target + 2);
      std::printf("PASS flypy wwufme mode=%u modifier=%u initials=w/u/m raw=0/2/4\n",
                  mode, modifier);
    }
    compose(api, session, "flypy", "wwufme", "wzufme", flypy_map);
    require(!!api->process_key(session, 'b', 0), "trailing pending b rejected");
    candidates(api, session);
    require(input(api, session) == "wzufmeb" &&
                property(api, session, "nova_qp_raw") == "wwufmeb" &&
                property(api, session, "nova_qp_map") == "0,0,2,2,4,4,6,7",
            "trailing pending b changed flypy code/raw/map unexpectedly");
    // Double-pinyin pending b is not a candidate syllable until its final arrives.
    tree_focus(api, session, 6, 0);
    no_commit(api, session);
    std::printf("PASS xiaohe layout=flypy raw=wwufme code=wzufme map=%s modifier=%u modes=0/1/2\n",
                flypy_map.c_str(), modifier);
  } catch (...) {
    std::fprintf(stderr, "XIAOHE CASE modifier=%u input=%s cursor=%s tree:\n%s\n", modifier,
                 input(api, session).c_str(), property(api, session, "nova_cursor").c_str(),
                 property(api, session, "nova_tree").c_str());
    api->destroy_session(session);
    throw;
  }
  api->destroy_session(session);
}
static void run_modes(RimeApi* api, const fs::path& data, const std::string& id,
                      unsigned modifier, unsigned mode) {
  const RimeSessionId session = api->create_session();
  require(session != 0, "create_session failed");
  try {
    require(!!api->select_schema(session, "nova"), "select_schema failed");
    // Reuse one session across a real layout change; never reset Lua properties by hand.
    const std::string previous = id == "flypy" ? "quanpin" : "flypy";
    layout(api, session, data, previous);
    compose(api, session, previous, previous == "quanpin" ? "nihao" : "nihc",
            "nihk", previous == "quanpin" ? "0,0,2,2,5" : "0,0,2,2,4");
    jump(api, session, 'n', modifier, mode, mode == 1 ? 0u : 2u, 0, 2);
    layout(api, session, data, id);
    const bool qp = id == "quanpin";
    if (qp && mode == 1) {
      compose(api, session, id, "ni'ni", "nini", "0,0,2,3,5");
      for (size_t target : {0u, 1u, 0u})
        jump(api, session, 'n', modifier, 1, target == 0 ? 0u : 3u,
             target * 2, target * 2 + 2);
      std::printf("PASS quanpin apostrophe before-focus wraps raw 0 -> 3 -> 0\n");
    }
    if (qp) {
      // The Lua delimiter unit publishes raw "'" but no code/map entry.
      compose(api, session, id, "ni'", "ni", "0,0,2");
      jump(api, session, 'n', modifier, mode, mode == 1 ? 0u : 2u, 0, 2);
      std::printf("PASS trailing quanpin apostrophe publishes raw ni', code ni, map 0,0,2\n");
    }
    const std::string pair_map = qp ? "0,0,3,3,6" : "0,0,2,2,4";
    compose(api, session, id, qp ? "kankan" : "kjkj", "kjkj", pair_map);
    for (size_t target : {0u, 1u, 0u}) {
      jump(api, session, 'k', modifier, mode,
           (target + (mode == 2 ? 1u : 0u)) * (qp ? 3u : 2u), target * 2, target * 2 + 2);
      if (mode == 1 && target == 1) {
        const std::string caret = property(api, session, "nova_qp_caret");
        const std::string marker = property(api, session, "nova_jump_before");
        for (int key : {0xff56, 0xff55}) {
          require(!!api->process_key(session, key, 0), "candidate paging rejected");
          candidates(api, session);
          // The baseline may clamp a page; only focus retention is under test.
          require(input(api, session) == "kjkj" &&
                      property(api, session, "nova_cursor") == "2" &&
                      property(api, session, "nova_qp_caret") == caret &&
                      property(api, session, "nova_jump_before") == marker,
                  "paging changed second-syllable caret or before focus");
          tree_focus(api, session, 4, 2, true);
          if (key == 0xff55) syllable_focus(api, session, 4, 2, 4, mode);
          no_commit(api, session);
        }
        std::printf("PASS mode=1 second-syllable PageDown/PageUp focus retained\n");
      }
    }
    no_match(api, session, 'j', modifier, mode);  // A final/code letter is not an initial.

    compose(api, session, id, qp ? "zenmele" : "zfmele", "zfmele",
            qp ? "0,0,3,3,5,5,7" : "0,0,2,2,4,4,6");
    no_match(api, session, 'f', modifier, mode);  // User example: flypy zfmele.
    jump(api, session, 'z', modifier, mode, mode == 1 ? 0u : (qp ? 3u : 2u), 0, 2);
    jump(api, session, 'm', modifier, mode, mode == 1 ? (qp ? 3u : 2u) : (qp ? 5u : 4u), 2, 4);
    jump(api, session, 'l', modifier, mode, mode == 1 ? (qp ? 5u : 4u) : (qp ? 7u : 6u), 4, 6);
    no_match(api, session, 'f', modifier, mode);

    const std::string raw = qp ? "qingguo" : id == "mspy" || id == "sogou" ? "q;go" :
                            id == "flypy" ? "qkgo" : "qygo";
    compose(api, session, id, raw, "qygo", qp ? "0,0,4,4,7" : "0,0,2,2,4");
    no_match(api, session, 'y', modifier, mode);  // Internal zrm code must not leak into matching.
    jump(api, session, 'g', modifier, mode, mode == 1 ? (qp ? 4u : 2u) : raw.size(), 2, 4);
    // Switching mode in-place must clear the old right-hand focus and cycle state.
    const unsigned other = mode == 1 ? 2u : 1u;
    jump(api, session, 'q', modifier, other, other == 1 ? 0u : (qp ? 4u : 2u), 0, 2);

    compose(api, session, id, qp ? "zhongguo" : "vsgo", "vsgo",
            qp ? "0,0,5,5,8" : "0,0,2,2,4");
    no_match(api, session, qp ? 'v' : 'z', modifier, mode);
    jump(api, session, qp ? 'z' : 'v', modifier, mode,
         mode == 1 ? 0u : (qp ? 5u : 2u), 0, 2);
    jump(api, session, 'g', modifier, mode,
         mode == 1 ? (qp ? 5u : 2u) : (qp ? 8u : 4u), 2, 4);
    if (mode == 1) {
      compose(api, session, id, qp ? "zenmele" : "zfmele", "zfmele",
              qp ? "0,0,3,3,5,5,7" : "0,0,2,2,4,4,6");
      jump(api, session, 'm', modifier, 1, qp ? 3u : 2u, 2, 4);
      require(!!api->process_key(session, 0xff54, 0), "candidate cycle rejected");
      candidates(api, session);
      require(!property(api, session, "nova_cycle").empty() &&
                  !property(api, session, "nova_cycle_alts").empty(),
              "Down did not create candidate cycle state");
      jump(api, session, 'z', modifier, 2, qp ? 3u : 2u, 0, 2);
      require(property(api, session, "nova_cycle").empty() &&
                  property(api, session, "nova_cycle_alts").empty(),
              "same-cursor mode switch retained previous syllable cycle cache");

      compose(api, session, id, qp ? "zenmele" : "zfmele", "zfmele",
              qp ? "0,0,3,3,5,5,7" : "0,0,2,2,4,4,6");
      jump(api, session, 'm', modifier, 1, qp ? 3u : 2u, 2, 4);
      api->set_property(session, "nova_keymap_dirs", custom_keymap.c_str());
      for (int key : {',', '.'}) {
        require(!!api->process_key(session, key, 8), "custom letter navigation rejected");
        candidates(api, session);
        require(property(api, session, "nova_jump_before").empty(),
                "custom keymap retained or revived before-focus marker");
        require(input(api, session) == "zfmele", "custom navigation changed input");
        require(property(api, session, "nova_cursor") == (key == ',' ? "1" : "2"),
                "custom keymap moved to wrong code cursor");
        no_commit(api, session);
      }
      syllable_focus(api, session, 6, 0, 2, 2);
      api->set_property(session, "nova_keymap_dirs", "");
      std::printf("PASS same-cursor mode switch clears cycle; custom navigation cannot revive before focus\n");
    }
    std::printf("PASS layout=%s modifier=%u mode=%u (same-session switch, wrap, alternatives)\n",
                id.c_str(), modifier, mode);
  } catch (...) {
    std::fprintf(stderr, "CASE %s modifier=%u mode=%u input=%s raw=%s map=%s cursor=%s caret=%s before=%s\ntree:\n%s\n",
                 id.c_str(), modifier, mode, input(api, session).c_str(),
                 property(api, session, "nova_qp_raw").c_str(),
                 property(api, session, "nova_qp_map").c_str(),
                 property(api, session, "nova_cursor").c_str(),
                 property(api, session, "nova_qp_caret").c_str(),
                 property(api, session, "nova_jump_before").c_str(),
                 property(api, session, "nova_tree").c_str());
    api->destroy_session(session);
    throw;
  }
  api->destroy_session(session);
}
// Baseline behavior regression only: no Space implementation is patched.
static std::string sentence(RimeApi* api, RimeSessionId session) {
  std::string text;
  for (const auto& line : split(property(api, session, "nova_tree"), '\n')) {
    const auto fields = split(line, '\t');
    require(fields.size() >= 5, "malformed sentence tree: " + line);
    const auto current = split(fields[4], '\x1f');
    require(!current.empty() && !current[0].empty(), "empty sentence block: " + line);
    text += current[0];
  }
  require(!text.empty(), "current sentence missing");
  return text;
}
static std::string committed_text(RimeApi* api, RimeSessionId session) {
  RIME_STRUCT(RimeCommit, commit);
  const bool committed = !!api->get_commit(session, &commit);
  const std::string text = committed && commit.text ? commit.text : "";
  if (committed) api->free_commit(&commit);
  require(committed && !text.empty(), "expected a nonempty commit");
  return text;
}
static void run_focused_space(RimeApi* api, const fs::path& data,
                              const std::string& id, unsigned mode) {
  const RimeSessionId session = api->create_session();
  require(session != 0, "space create_session failed");
  try {
    require(!!api->select_schema(session, "nova"), "space select_schema failed");
    layout(api, session, data, id);
    const bool qp = id == "quanpin";
    for (bool single : {true, false}) for (bool paged : {false, true}) {
      compose(api, session, id, single ? (qp ? "kan" : "kj") : (qp ? "kankan" : "kjkj"),
              single ? "kj" : "kjkj", single ?
              (qp ? "0,0,3" : "0,0,2") : (qp ? "0,0,3,3,6" : "0,0,2,2,4"));
      jump(api, session, 'k', 4, mode, mode == 1 ? 0u : (qp ? 3u : 2u), 0, 2);
      if (!single)
        jump(api, session, 'k', 4, mode, mode == 1 ? (qp ? 3u : 2u) : (qp ? 6u : 4u), 2, 4);
      const std::string current = sentence(api, session);
      if (paged) {
        require(!!api->process_key(session, 0xff56, 0), "space PageDown rejected");
        candidates(api, session);
        require(sentence(api, session) == current, "paging changed current sentence");
        no_commit(api, session);
      }
      require(!property(api, session, "nova_cursor").empty(), "Space fixture lost focus");
      require(!!api->process_key(session, ' ', 0), "focused Space rejected");
      require(committed_text(api, session) == current,
              "focused Space selected an alternative instead of current sentence");
      require(input(api, session).empty() && property(api, session, "nova_pins").empty() &&
                  property(api, session, "nova_cursor").empty() && property(api, session, "nova_tree").empty() &&
                  property(api, session, "nova_jump_before").empty(),
              "focused Space failed to clear composition");
      no_commit(api, session);
      std::printf("PASS Space layout=%s mode=%u single=%d paged=%d commits-current-sentence-and-clears\n",
                  id.c_str(), mode, single, paged);
    }
  } catch (...) {
    std::fprintf(stderr, "SPACE CASE layout=%s mode=%u input=%s pins=%s page=%s\ntree:\n%s\n",
                 id.c_str(), mode, input(api, session).c_str(), property(api, session, "nova_pins").c_str(),
                 property(api, session, "nova_alt_page").c_str(), property(api, session, "nova_tree").c_str());
    api->destroy_session(session);
    throw;
  }
  api->destroy_session(session);
}
int main(int argc, char** argv) {
  HMODULE dll = nullptr;
  RimeApi* api = nullptr;
  bool initialized = false;
  int result = 1;
  try {
    require(argc == 4,
            "usage: letter_jump_engine_test data-dir fresh-user-temp-dir runtime-dir");
    const fs::path data = fs::absolute(fs::u8path(argv[1]));
    const fs::path user = fs::absolute(fs::u8path(argv[2]));
    const fs::path runtime = fs::absolute(fs::u8path(argv[3]));
    const fs::path binary = fs::is_regular_file(runtime / "rime.dll") ?
        runtime / "rime.dll" : runtime / "output/rime.dll";
    require(fs::is_regular_file(data / "build/nova.schema.yaml"), "compiled nova schema missing");
    require(fs::is_regular_file(binary), "runtime rime.dll missing");
    require(!fs::exists(user), "user-temp-dir must be fresh; refusing an existing directory");
    fs::create_directories(user);
    const fs::path keymap = user / "test-keymap";
    fs::create_directory(keymap);
    std::ofstream keys(keymap / "keys.yaml", std::ios::binary);
    keys << "bindings:\n  Alt+comma: letter:-1\n  Alt+period: letter:1\n";
    keys.close();
    require(!keys.fail(), "cannot write isolated custom keymap fixture");
    custom_keymap = keymap.u8string();
    dll = LoadLibraryExW(binary.c_str(), nullptr,
                         LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    require(dll != nullptr, "cannot load isolated rime.dll; Windows error " + std::to_string(GetLastError()));
    const FARPROC symbol = GetProcAddress(dll, "rime_get_api");
    require(symbol != nullptr, "rime_get_api export missing");
    // FARPROC and this exported function have the same ABI (avoid MSVC C4191).
    RimeApi* (*get_api)() = nullptr;
    static_assert(sizeof(get_api) == sizeof(symbol), "function pointer size");
    std::memcpy(&get_api, &symbol, sizeof(get_api));
    api = get_api();
    require(RIME_API_AVAILABLE(api, get_caret_pos) && RIME_API_AVAILABLE(api, find_module),
            "required Rime API unavailable");
    const std::string shared = data.u8string(), temp = user.u8string();
    const char* modules[] = {"default", "lua", "octagram", "nova_lm", nullptr};
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared.c_str();
    traits.user_data_dir = temp.c_str();
    traits.log_dir = temp.c_str();
    traits.app_name = "rime.nova-letter-jump-test";
    traits.distribution_name = "Nova integration test";
    traits.distribution_code_name = "nova-letter-jump-test";
    traits.distribution_version = "1";
    traits.modules = modules;
    // Match the frontend: prebuilt defaults to shared/build; staging to user/build.
    api->setup(&traits);
    for (const char* module : {"lua", "octagram", "nova_lm"}) {
      require(api->find_module(module) != nullptr, std::string("missing built-in module: ") + module);
      std::printf("MODULE registered: %s\n", module);
    }
    api->initialize(nullptr);
    initialized = true;
    if (api->start_maintenance(False)) api->join_maintenance_thread();
    int failures = 0;
    auto checked = [&](auto test) {
      try { test(); }
      catch (const std::exception& error) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", error.what());
      }
    };
    for (unsigned modifier : {4u, 8u, 12u}) {
      checked([&] { run_case(api, true, modifier); });
      checked([&] { run_case(api, false, modifier); });
      checked([&] { run_xiaohe(api, data, modifier); });
      for (const char* id : {"quanpin", "zrm", "flypy", "mspy", "sogou"})
        for (unsigned mode : {1u, 2u})
          checked([&] { run_modes(api, data, id, modifier, mode); });
    }
    for (const char* id : {"quanpin", "zrm", "flypy", "mspy", "sogou"})
      for (unsigned mode : {1u, 2u})
        checked([&] { run_focused_space(api, data, id, mode); });
    std::printf("%d checks, %d failures (isolated real rime.dll)\n", checks, failures);
    result = failures ? 1 : 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL after %d checks: %s\n", checks, error.what());
  }
  if (initialized) api->finalize();
  if (dll) FreeLibrary(dll);
  return result;
}
