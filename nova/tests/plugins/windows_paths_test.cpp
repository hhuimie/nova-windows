// Standalone Windows filesystem regression: no registry, service or IME installation.
#include <NovaPlugins.h>
#include "NovaAuxGen.h"
#include <cstdlib>
#include <iostream>

namespace np = nova_plugins;
namespace fs = std::filesystem;
static int checks = 0;
#define CHECK(expr) do { ++checks; if (!(expr)) { std::cerr << "line " << __LINE__ << ": " #expr " failed\n"; return 1; } } while (false)

int main(int argc, char** argv) {
  CHECK(argc == 2);
  const fs::path root = fs::u8path(argv[1]);
  CHECK(np::disk_file_name("aux.tsv") == "_aux.tsv");
  CHECK(np::logical_file_name("_aux.tsv") == "aux.tsv");
  CHECK(np::disk_file_name("keys.tsv") == "keys.tsv");
  CHECK(np::valid_file_name("aux.tsv"));
  for (const auto* name : {"AUX.tsv", "aux.txt", "CON", "con.tsv", "nul.yaml", "PRN.txt", "COM1.tsv", "lpt9.txt", "file."})
    CHECK(!np::valid_file_name(name));
  for (const auto* id : {"con", "aux", "nul", "prn", "com1", "lpt9"})
    CHECK(!np::valid_id(id));
  CHECK(np::valid_id("aux-flypy"));
  CHECK(np::valid_file_name("auxiliary.tsv"));
  CHECK(np::valid_file_name("com10.tsv"));

  // Invalid listings must stop before invoking extraction, including normalized aliases.
  for (const auto* listing : {"aux.tsv\n_aux.tsv\n", "aux.tsv\n./_aux.tsv\n", "CON.txt\n",
                              "wrapper/aux.tsv/\n", "../aux.tsv\n", "C:/aux.tsv\n",
                              "wrapper/NUL.txt\n", "a*/aux.tsv\n"}) {
    int calls = 0;
    std::vector<std::string> problems;
    std::string failure;
    auto fake = [&](const std::wstring&, std::string* out) {
      ++calls;
      *out = listing;
      return 0;
    };
    CHECK(!np::extract_windows_plugin_archive(root / "invalid.zip", root, fake, &problems, &failure));
    CHECK(calls == 1 && !problems.empty());
  }
  for (int fail_call : {2, 3}) {
    int calls = 0;
    std::vector<std::string> problems;
    std::string failure;
    const fs::path output = root / ("failed-" + std::to_string(fail_call));
    fs::create_directory(output);
    auto failing_tar = [&](const std::wstring&, std::string* out) {
      ++calls;
      *out = calls == 1 ? "wrapper/aux.tsv\n" : "partial tar output";
      return calls == fail_call ? 1 : 0;
    };
    CHECK(!np::extract_windows_plugin_archive(root / "invalid.zip", output, failing_tar,
                                               &problems, &failure));
    CHECK(calls == fail_call && !failure.empty());
    CHECK(!fs::exists(np::data_path(output / "wrapper", "aux.tsv")));
    CHECK(!fs::exists(root / "user"));
  }
  const std::string payload = u8"你\tab\n好\tcd\n";
  for (const auto* zip_name : {"root.zip", "wrapped.zip"}) {
    const fs::path extracted = root / (std::string(zip_name) + ".out");
    fs::create_directory(extracted);
    std::vector<std::string> problems;
    std::string failure;
    auto run = [](const std::wstring& args, std::string* out) {
      const std::wstring command = L"tar.exe " + args + L" 2>&1";
      FILE* pipe = _wpopen(command.c_str(), L"rb");
      if (!pipe) return -1;
      char buffer[1024];
      size_t n;
      while ((n = std::fread(buffer, 1, sizeof(buffer), pipe)) != 0)
        out->append(buffer, n);
      return _pclose(pipe);
    };
    CHECK(np::extract_windows_plugin_archive(root / zip_name, extracted, run, &problems, &failure));
    CHECK(problems.empty() && failure.empty());
    const fs::path folder = np::plugin_root(extracted);
    const auto loaded = np::read_folder(folder);
    CHECK(loaded.errors.empty());
    CHECK(loaded.manifest.has_value());
    CHECK(loaded.files.size() == 1);
    CHECK(loaded.files.at("aux.tsv") == payload);
    CHECK(fs::is_regular_file(folder / "_aux.tsv"));
    const auto installed = np::install_folder(folder, root / "user", {}, nullptr, {});
    if (!installed.ok) std::cerr << installed.message() << "\n";
    CHECK(installed.ok && installed.plugin.usable());
    const fs::path target = root / "user" / "aux-test";
    CHECK(fs::is_regular_file(target / "_aux.tsv"));
    std::string manifest;
    CHECK(np::read_file(target / "manifest.yaml", &manifest));
    CHECK(manifest == *loaded.manifest);
    const auto scan = np::scan({}, root / "user");
    CHECK(scan.size() == 1 && scan[0].usable());
    CHECK(np::find_usable({}, root / "user", "aux-test", "aux").has_value());
    CHECK(np::write_file(root / "base.txt", u8"你好\tniha\t10\n"));
    std::string error, generated;
    CHECK(nova_aux::generate(root / "base.txt", np::data_path(target, "aux.tsv"), "test",
                            root / "main.yaml", root / "jp.yaml", [](double) {}, &error));
    CHECK(np::read_file(root / "main.yaml", &generated));
    CHECK(generated.find(u8"你好\tni;ab ha;cd\t10") != std::string::npos);
    CHECK(np::write_file(target / "_aux.tsv", payload + u8"字\tef\n"));
    CHECK(!np::load_plugin(target, false)->usable());
  }
  std::cout << "Windows plugin paths: " << checks << " checks passed\n";
  return 0;
}
