// SPDX-License-Identifier: AGPL-3.0-or-later
#include "arc/sha1.hh"
#include "android_sdk/util.hh"

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "android_sdk/error.hh"

extern char** environ;

namespace sdk {
namespace fs = std::filesystem;

std::string human(double n) {
  static const char* units[] = {"B", "KiB", "MiB", "GiB"};
  char buf[64];
  for (int i = 0; i < 4; ++i) {
    if (n < 1024 || i == 3) {
      std::snprintf(buf, sizeof buf, i == 0 ? "%.0f %s" : "%.1f %s", n, units[i]);
      return buf;
    }
    n /= 1024;
  }
  return buf;
}

std::optional<std::string> host_arch() {
  struct utsname u;
  if (uname(&u) != 0) return std::nullopt;
  std::string m = u.machine;
  std::transform(m.begin(), m.end(), m.begin(), [](unsigned char c) { return std::tolower(c); });
  if (m == "x86_64" || m == "amd64") return "x64";
  if (m == "aarch64" || m == "arm64") return "aarch64";
  return std::nullopt;
}

std::string trim(std::string_view s) {
  auto sp = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!s.empty() && sp(s.front())) s.remove_prefix(1);
  while (!s.empty() && sp(s.back())) s.remove_suffix(1);
  return std::string(s);
}

std::optional<std::string> which(const std::string& name) {
  if (name.find('/') != std::string::npos) {
    std::error_code ec;
    if (fs::is_regular_file(name, ec) && access(name.c_str(), X_OK) == 0) return name;
    return std::nullopt;
  }
  const char* path = std::getenv("PATH");
  std::string p = path ? path : "/usr/local/bin:/usr/bin:/bin";
  std::size_t pos = 0;
  while (pos <= p.size()) {
    std::size_t end = p.find(':', pos);
    if (end == std::string::npos) end = p.size();
    std::string dir = p.substr(pos, end - pos);
    if (dir.empty()) dir = ".";
    std::string cand = dir + "/" + name;
    std::error_code ec;
    if (fs::is_regular_file(cand, ec) && access(cand.c_str(), X_OK) == 0) return cand;
    pos = end + 1;
  }
  return std::nullopt;
}

fs::path expand_user(const std::string& path) {
  if (path.empty() || path[0] != '~') return path;
  std::size_t slash = path.find('/');
  std::string user = path.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
  std::string rest = slash == std::string::npos ? "" : path.substr(slash);
  std::string home;
  if (user.empty()) {
    if (const char* h = std::getenv("HOME")) home = h;
    else if (struct passwd* pw = getpwuid(getuid())) home = pw->pw_dir;
  } else if (struct passwd* pw = getpwnam(user.c_str())) {
    home = pw->pw_dir;
  }
  if (home.empty()) return path;
  while (home.size() > 1 && home.back() == '/') home.pop_back();
  return home + rest;
}

std::string path_text(const fs::path& p) {
  std::string s = p.string();
  bool absolute = !s.empty() && s[0] == '/';
  std::string out;
  std::size_t pos = 0;
  while (pos <= s.size()) {
    std::size_t end = s.find('/', pos);
    if (end == std::string::npos) end = s.size();
    std::string part = s.substr(pos, end - pos);
    if (!part.empty() && part != ".") out += (out.empty() ? "" : "/") + part;
    pos = end + 1;
  }
  if (absolute) return "/" + out;
  return out.empty() ? "." : out;
}

ProcessResult run_process(const std::vector<std::string>& argv, int timeout_s) {
  ProcessResult res;
  if (argv.empty()) return res;
  int po[2], pe[2];
  if (pipe2(po, O_CLOEXEC) != 0) return res;
  if (pipe2(pe, O_CLOEXEC) != 0) { close(po[0]); close(po[1]); return res; }
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&fa, po[1], 1);
  posix_spawn_file_actions_adddup2(&fa, pe[1], 2);
  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  pid_t pid = 0;
  int rc = posix_spawnp(&pid, argv[0].c_str(), &fa, nullptr, args.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  close(po[1]);
  close(pe[1]);
  if (rc != 0) { close(po[0]); close(pe[0]); return res; }
  res.started = true;

  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_s);
  struct pollfd fds[2] = {{po[0], POLLIN, 0}, {pe[0], POLLIN, 0}};
  int open_fds = 2;
  char buf[4096];
  while (open_fds > 0) {
    int wait_ms = -1;
    if (timeout_s > 0) {
      auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
      if (left.count() <= 0) { res.timed_out = true; break; }
      wait_ms = static_cast<int>(left.count());
    }
    int pr = poll(fds, 2, wait_ms);
    if (pr < 0) continue;
    if (pr == 0) { res.timed_out = true; break; }
    for (int i = 0; i < 2; ++i) {
      if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
      ssize_t n = read(fds[i].fd, buf, sizeof buf);
      if (n > 0) (i == 0 ? res.out : res.err).append(buf, static_cast<std::size_t>(n));
      else { close(fds[i].fd); fds[i].fd = -1; --open_fds; }
    }
  }
  for (auto& f : fds) if (f.fd >= 0) close(f.fd);
  if (res.timed_out) kill(pid, SIGKILL);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  if (!res.timed_out && WIFEXITED(status)) res.exit_code = WEXITSTATUS(status);
  return res;
}

// ---- SHA-1 ---------------------------------------------------------------------------------------------------
// Implemented by src_ArchiveEngine (arc::Sha1: SHA-NI / ARMv8 crypto when the CPU has them, portable otherwise).

Sha1::Sha1() = default;
void Sha1::update(const void* data, std::size_t len) { impl_.update(data, len); }
std::string Sha1::hex_digest() { return impl_.hex(); }

std::string sha1_hex(std::string_view data) { return arc::sha1_hex(data); }

std::string sha1_file(const fs::path& path) {
  auto r = arc::sha1_file_hex(path.string());
  if (!r) throw Error("cannot read " + path.string());
  return r.take();
}

}  // namespace sdk
