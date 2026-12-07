// Run run_letter_jump_engine.bat [data-dir user-temp-dir] from an x64 VS prompt.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <rime_api.h>
#include <NovaLetterJump.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
static int checks = 0;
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
                       size_t cursor) {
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
      require(cursor > from && cursor <= to,
              "tree focus does not contain letter target: " + tree);
      require(fields.size() > 5, "focused tree has no alternatives: " + tree);
    }
    end = to;
  }
  require(end == length, "tree is incomplete: " + tree);
  require(focused == (cursor ? 1 : 0), "unexpected tree focus: " + tree);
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

    const std::string pins = property(api, session, "nova_pins");
    // h exists only in original full pinyin; n repeats in native double pinyin.
    const int letter = quanpin ? 'h' : 'n';
    const size_t raw_targets[] = {5u, quanpin ? 2u : 1u, 5u};
    const size_t code_targets[] = {quanpin ? 3u : 5u, 1u, quanpin ? 3u : 5u};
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
int main(int argc, char** argv) {
  HMODULE dll = nullptr;
  RimeApi* api = nullptr;
  bool initialized = false;
  int result = 1;
  try {
    require(argc == 3, "usage: letter_jump_engine_test data-dir fresh-user-temp-dir");
    const fs::path data = fs::absolute(fs::u8path(argv[1]));
    const fs::path user = fs::absolute(fs::u8path(argv[2]));
    const fs::path binary = fs::absolute("output/rime.dll");
    require(fs::is_regular_file(data / "build/nova.schema.yaml"), "compiled nova schema missing");
    require(fs::is_regular_file(binary), "this build's output/rime.dll missing");
    require(!fs::exists(user), "user-temp-dir must be fresh; refusing an existing directory");
    fs::create_directories(user);
    dll = LoadLibraryExW(binary.c_str(), nullptr,
                         LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    require(dll != nullptr, "cannot load output/rime.dll; Windows error " + std::to_string(GetLastError()));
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
    for (unsigned modifier : {4u, 8u, 12u}) {
      run_case(api, true, modifier);
      run_case(api, false, modifier);
    }
    std::printf("%d checks, 0 failures (real output/rime.dll)\n", checks);
    result = 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL after %d checks: %s\n", checks, error.what());
  }
  if (initialized) api->finalize();
  if (dll) FreeLibrary(dll);
  return result;
}
