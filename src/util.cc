// SPDX-License-Identifier: AGPL-3.0-or-later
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

namespace {
inline std::uint32_t rol(std::uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }
}

Sha1::Sha1() : h_{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u} {}

void Sha1::block(const unsigned char* p) {
  std::uint32_t w[80];
  for (int i = 0; i < 16; ++i)
    w[i] = (std::uint32_t(p[4 * i]) << 24) | (std::uint32_t(p[4 * i + 1]) << 16) |
           (std::uint32_t(p[4 * i + 2]) << 8) | std::uint32_t(p[4 * i + 3]);
  for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
  for (int i = 0; i < 80; ++i) {
    std::uint32_t f, k;
    if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
    else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
    else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
    else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
    std::uint32_t t = rol(a, 5) + f + e + k + w[i];
    e = d; d = c; c = rol(b, 30); b = a; a = t;
  }
  h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e;
}

void Sha1::update(const void* data, std::size_t len) {
  const auto* p = static_cast<const unsigned char*>(data);
  total_ += len;
  while (len > 0) {
    std::size_t n = std::min(len, sizeof buf_ - buf_len_);
    std::memcpy(buf_ + buf_len_, p, n);
    buf_len_ += n; p += n; len -= n;
    if (buf_len_ == 64) { block(buf_); buf_len_ = 0; }
  }
}

std::string Sha1::hex_digest() {
  std::uint64_t bits = total_ * 8;
  unsigned char pad = 0x80;
  update(&pad, 1);
  unsigned char zero = 0;
  while (buf_len_ != 56) update(&zero, 1);
  unsigned char lenb[8];
  for (int i = 0; i < 8; ++i) lenb[i] = static_cast<unsigned char>(bits >> (56 - 8 * i));
  update(lenb, 8);
  char out[41];
  for (int i = 0; i < 5; ++i) std::snprintf(out + 8 * i, 9, "%08x", h_[i]);
  return out;
}

std::string sha1_hex(std::string_view data) {
  Sha1 s;
  s.update(data.data(), data.size());
  return s.hex_digest();
}

std::string sha1_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw Error("cannot read " + path.string());
  Sha1 s;
  std::vector<char> chunk(1 << 20);
  while (in) {
    in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    s.update(chunk.data(), static_cast<std::size_t>(in.gcount()));
  }
  return s.hex_digest();
}

}  // namespace sdk
