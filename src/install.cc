// SPDX-License-Identifier: AGPL-3.0-or-later
#include "android_sdk/install.hh"

#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "android_sdk/util.hh"

namespace sdk {
namespace fs = std::filesystem;

void CommandUnzipper::extract(const fs::path& archive, const fs::path& target) {
  std::vector<std::string> cmd;
  if (which("unzip")) cmd = {"unzip", "-q", "-o", archive.string(), "-d", target.string()};
  else if (which("bsdtar")) cmd = {"bsdtar", "-xf", archive.string(), "-C", target.string()};
  else throw ExtractError("error: need `unzip` or `bsdtar` to extract (a plain zip reader would break NDK symlinks)");
  ProcessResult r = run_process(cmd, 0);
  if (!r.started || r.exit_code != 0)
    throw ExtractError(cmd[0] + " failed (exit " + std::to_string(r.exit_code) + ") on " + archive.string() +
                       (r.err.empty() ? "" : ": " + trim(r.err)));
}

void install(Unzipper& unzipper, const fs::path& archive, const fs::path& dest) {
  fs::path parent = dest.parent_path().empty() ? fs::path(".") : dest.parent_path();
  fs::create_directories(parent);
  std::string tmpl = (parent / ("." + dest.filename().string() + "-XXXXXX")).string();
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  if (!mkdtemp(buf.data())) throw ExtractError("cannot create a staging directory in " + parent.string());
  fs::path staging = buf.data();
  std::error_code ec;
  try {
    unzipper.extract(archive, staging);
    std::vector<fs::path> entries;
    for (const auto& e : fs::directory_iterator(staging))
      if (e.path().filename() != "__MACOSX") entries.push_back(e.path());
    fs::path source = (entries.size() == 1 && fs::is_directory(entries[0])) ? entries[0] : staging;
    if (fs::is_symlink(dest, ec) || fs::exists(dest, ec)) {
      if (fs::is_directory(dest, ec) && !fs::is_symlink(dest, ec)) fs::remove_all(dest);
      else fs::remove(dest);
    }
    fs::rename(source, dest);
  } catch (...) {
    fs::remove_all(staging, ec);
    throw;
  }
  fs::remove_all(staging, ec);
}

}  // namespace sdk
