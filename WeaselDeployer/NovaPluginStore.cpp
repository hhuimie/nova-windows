#include "stdafx.h"
#include "NovaPluginStore.h"
#include <NovaOptions.h>
#include <WeaselUtility.h>
#include <algorithm>
#include <vector>

namespace fs = std::filesystem;
namespace np = nova_plugins;

namespace nova_store {

fs::path builtin_dir() {
  return WeaselSharedDataPath() / L"plugins";
}

fs::path user_dir() {
  return WeaselUserDataPath() / L"plugins";
}

std::vector<np::Plugin> scan() {
  return np::scan(builtin_dir(), user_dir());
}

std::vector<np::Plugin> usable(const std::vector<np::Plugin>& all,
                               const std::string& type) {
  std::vector<np::Plugin> out;
  for (const auto& p : all)
    if (p.type == type && p.usable())
      out.push_back(p);
  return out;
}

const np::Plugin* find(const std::vector<np::Plugin>& all,
                       const std::string& id,
                       const std::string& type) {
  for (const auto& p : all)
    if (p.type == type && p.usable() && p.id == id)
      return &p;
  return nullptr;
}

static std::map<std::string, bool> choices_map() {
  std::map<std::string, bool> out;
  for (const auto& kv : nova::plugin_choices())
    out[wtou8(kv.first)] = kv.second;
  return out;
}

bool is_enabled(const np::Plugin& p) {
  return np::is_enabled(choices_map(), p.id, p.builtin);
}

std::vector<np::Plugin> choices(const std::vector<np::Plugin>& all,
                                const std::string& type,
                                const std::string& current) {
  const auto map = choices_map();
  std::vector<np::Plugin> out;
  for (const auto& p : usable(all, type))
    if (np::is_enabled(map, p.id, p.builtin) || p.id == current)
      out.push_back(p);
  return out;
}

std::string current_layout(const std::vector<np::Plugin>& all) {
  const std::string id = wtou8(nova::layout());
  if (id == "zrm" || id == "quanpin" || find(all, id, "shuangpin") ||
      find(all, id, "table"))
    return id;
  return "zrm";
}

std::string current_aux(const std::vector<np::Plugin>& all) {
  const std::string id = wtou8(nova::aux());
  if (find(all, id, "aux"))
    return id;
  return wtou8(std::wstring(nova::kNativeAux));
}

bool in_use(const np::Plugin& p,
            const std::vector<np::Plugin>& all,
            const std::string& building_aux) {
  if (!p.usable())
    return false;
  if (p.type == "shuangpin" || p.type == "table")
    return current_layout(all) == p.id;
  if (p.type == "aux")
    return current_aux(all) == p.id || building_aux == p.id;
  return false;
}

// MARK: - 导入

namespace {

// 跑一个命令行，收集标准输出。返回退出码，起不来时返回 -1。
int run(const std::wstring& exe, const std::wstring& args, std::string* out) {
  SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
  HANDLE read_end = NULL, write_end = NULL;
  if (!CreatePipe(&read_end, &write_end, &sa, 0))
    return -1;
  SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si = {sizeof(si)};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = NULL;
  si.hStdOutput = write_end;
  si.hStdError = write_end;
  PROCESS_INFORMATION pi = {};
  std::wstring cmd = L"\"" + exe + L"\" " + args;
  std::vector<wchar_t> line(cmd.begin(), cmd.end());
  line.push_back(0);
  const BOOL started = CreateProcessW(exe.c_str(), line.data(), NULL, NULL,
                                      TRUE, CREATE_NO_WINDOW, NULL, NULL, &si,
                                      &pi);
  CloseHandle(write_end);
  if (!started) {
    CloseHandle(read_end);
    return -1;
  }
  char buf[4096];
  DWORD n = 0;
  while (ReadFile(read_end, buf, sizeof(buf), &n, NULL) && n > 0)
    out->append(buf, n);
  CloseHandle(read_end);
  WaitForSingleObject(pi.hProcess, 60000);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return (int)code;
}

std::wstring tar_exe() {
  wchar_t dir[MAX_PATH] = {0};
  GetSystemDirectoryW(dir, MAX_PATH);
  return std::wstring(dir) + L"\\tar.exe";
}

// zip 里有 .. 或绝对路径就不解（和 Mac 版一样先列一遍再解）。
// 用 Windows 自带的 tar.exe（bsdtar，Windows 10 1803 起都有）解 zip。
bool unzip(const fs::path& zip, const fs::path& dir, std::vector<std::string>* problems,
           std::string* failure) {
  const std::wstring tar = tar_exe();
  std::error_code ec;
  if (!fs::exists(tar, ec)) {
    *failure = u8"系统里没有 tar.exe，解不开 zip。请先解压，再选解开后的文件夹。";
    return false;
  }
  return np::extract_windows_plugin_archive(
      zip, dir, [&](const std::wstring& args, std::string* out) { return run(tar, args, out); },
      problems, failure);
}

fs::path temp_dir() {
  wchar_t buf[MAX_PATH + 1] = {0};
  GetTempPathW(MAX_PATH, buf);
  return fs::path(buf) / fs::u8path("nova-plugin-" + np::random_suffix());
}

std::optional<np::BaseChars> load_base() {
  std::string data;
  if (!np::read_file(WeaselSharedDataPath() / L"nova_aux" / L"nova_wx.base.txt",
                     &data))
    return std::nullopt;
  return np::BaseChars(data);
}

}  // namespace

ImportOutcome import_plugin(const fs::path& chosen) {
  ImportOutcome out;
  fs::path source = chosen;
  // 「导入插件…」里选了解开的文件夹里的 manifest.yaml：导入那个文件夹。
  if (np::lower(source.filename().u8string()) == "manifest.yaml")
    source = source.parent_path();
  const std::wstring shown = source.filename().wstring();
  auto fail = [&](const std::string& why) {
    out.message = L"没有导入 " + shown + L"：\n" + u8tow(why);
    return out;
  };
  std::error_code ec;
  if (!fs::exists(source, ec))
    return fail(u8"找不到 " + source.u8string());

  const auto all = scan();
  std::vector<np::Plugin> builtins;
  for (const auto& p : all)
    if (p.builtin)
      builtins.push_back(p);
  const auto syllables =
      np::load_syllables(WeaselSharedDataPath() / L"nova_quanpin.txt");

  fs::path temp;
  fs::path root = source;
  if (!fs::is_directory(source, ec)) {
    temp = temp_dir();
    fs::create_directories(temp, ec);
    std::vector<std::string> problems;
    std::string failure;
    if (!unzip(source, temp, &problems, &failure)) {
      fs::remove_all(temp, ec);
      return fail(failure.empty() ? np::join(problems, "\n") : failure);
    }
    root = np::plugin_root(temp);
  }
  const auto r = np::install_folder(root, user_dir(), builtins,
                                    syllables ? &*syllables : nullptr, load_base);
  if (!temp.empty())
    fs::remove_all(temp, ec);
  if (!r.ok)
    return fail(r.message());

  // 导入的插件默认开着（重新导入以前关掉的也一样）。
  nova::set_plugin_enabled(u8tow(r.plugin.id), true);
  nova::bump_plugins_gen();
  out.ok = true;
  out.plugin = r.plugin;
  std::string text = u8"已导入「" + r.plugin.name + u8"」（" + r.plugin.type_name() + u8"）。";
  if (!r.warnings.empty())
    text += "\n" + np::join(r.warnings, "\n");
  out.message = u8tow(text);
  LOG(INFO) << "Nova: imported plugin " << r.plugin.id << " from " << source.u8string();
  return out;
}

bool delete_plugin(const np::Plugin& p, std::wstring* message) {
  if (p.builtin)
    return false;
  std::error_code ec;
  fs::remove_all(p.dir, ec);
  if (ec) {
    *message = L"删除失败：" + u8tow(ec.message());
    return false;
  }
  bool has_builtin = false;
  for (const auto& other : scan())
    has_builtin = has_builtin || (other.builtin && other.id == p.id);
  if (!has_builtin)
    nova::forget_plugin(u8tow(p.id));
  nova::bump_plugins_gen();
  *message = L"已删除「" + u8tow(p.name) + L"」。";
  LOG(INFO) << "Nova: deleted plugin " << p.id;
  return true;
}

}  // namespace nova_store
