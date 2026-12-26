// SPDX-License-Identifier: AGPL-3.0-or-later
// Errors and the event callbacks that replace print() and SystemExit of the former Python core.
#pragma once
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>

namespace sdk {

struct Error : std::runtime_error {
  using std::runtime_error::runtime_error;
};
struct XmlError : Error { using Error::Error; };
struct ManifestError : Error { using Error::Error; };
// Replaces SystemExit raised by resolve(): unknown version, empty family. The text is the former message.
struct ResolveError : Error { using Error::Error; };
struct DownloadError : Error { using Error::Error; };
struct ExtractError : Error { using Error::Error; };
// Transport failure below HTTP (DNS, TLS, reset, timeout). HTTP status codes are not errors for Http::get.
struct NetError : Error { using Error::Error; };

// What the Python core printed. Every member may be empty; the core checks before calling.
struct Events {
  std::function<void(const std::string&)> log;                              // one line, no trailing newline
  std::function<void(std::uint64_t done, std::uint64_t total, double elapsed_s)> progress;
  std::function<void(int seconds)> sleep;                                   // retry back-off; default: really sleep

  void say(const std::string& line) const { if (log) log(line); }
};

}  // namespace sdk
