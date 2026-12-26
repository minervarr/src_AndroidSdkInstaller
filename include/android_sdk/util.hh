// SPDX-License-Identifier: AGPL-3.0-or-later
// Small helpers shared by the core: formatting, host detection, PATH lookup, process capture, hashing.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sdk {

// "512 B", "1.5 KiB", "2.0 GiB": same text as human() of the Python core.
std::string human(double n);
// "x64" or "aarch64" for this machine, nullopt for any other.
std::optional<std::string> host_arch();
std::string trim(std::string_view s);
// Absolute path of an executable found in PATH.
std::optional<std::string> which(const std::string& name);
// Python's Path(...).expanduser() for "~" and "~/x" and "~user/x".
std::filesystem::path expand_user(const std::string& path);
// Path text the way Python's str(Path(p)) prints it: duplicate slashes, "." parts and trailing slash removed.
std::string path_text(const std::filesystem::path& p);

struct ProcessResult {
  int exit_code = -1;          // -1: could not start or killed by a signal
  bool started = false;
  bool timed_out = false;
  std::string out, err;
};
// Run argv[0] (looked up in PATH), capturing stdout and stderr (stdin closed). timeout_s <= 0: no timeout.
ProcessResult run_process(const std::vector<std::string>& argv, int timeout_s);

// SHA-1 (own implementation, no library). Lowercase hex.
class Sha1 {
 public:
  Sha1();
  void update(const void* data, std::size_t len);
  std::string hex_digest();     // finishes the hash
 private:
  void block(const unsigned char* p);
  std::uint32_t h_[5];
  unsigned char buf_[64];
  std::size_t buf_len_ = 0;
  std::uint64_t total_ = 0;
};
std::string sha1_hex(std::string_view data);
// Throws Error if the file cannot be read.
std::string sha1_file(const std::filesystem::path& path);

}  // namespace sdk
