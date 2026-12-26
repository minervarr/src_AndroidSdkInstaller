// SPDX-License-Identifier: AGPL-3.0-or-later
#include "android_sdk/download.hh"

#include <chrono>
#include <fstream>
#include <memory>
#include <thread>

#include "android_sdk/util.hh"

namespace sdk {
namespace fs = std::filesystem;

namespace {
std::uint64_t file_size_or_zero(const fs::path& p) {
  std::error_code ec;
  if (!fs::is_regular_file(p, ec)) return 0;
  auto n = fs::file_size(p, ec);
  return ec ? 0 : static_cast<std::uint64_t>(n);
}
void backoff(const Events& ev, int seconds) {
  if (ev.sleep) ev.sleep(seconds);
  else std::this_thread::sleep_for(std::chrono::seconds(seconds));
}
}  // namespace

fs::path download(Http& http, const std::string& url, const fs::path& dest, const std::string& sha1,
                  std::uint64_t size, bool force, const Events& events) {
  fs::create_directories(dest.parent_path().empty() ? fs::path(".") : dest.parent_path());
  std::error_code ec;
  if (!force && fs::is_regular_file(dest, ec) && sha1_file(dest) == sha1) {
    events.say("  cached  " + dest.filename().string());
    return dest;
  }

  fs::path part = dest;
  part += ".part";
  if (force) fs::remove(part, ec);

  const auto started = std::chrono::steady_clock::now();
  constexpr int kAttempts = 5;
  for (int attempt = 1; attempt <= kAttempts; ++attempt) {
    std::uint64_t have = file_size_or_zero(part);
    if (size && have == size) break;
    if (size && have > size) { fs::remove(part, ec); have = 0; }

    std::unique_ptr<std::ofstream> out;
    std::uint64_t written = have;
    std::uint64_t total = size;
    long status = 0;
    try {
      status = http.get(
          url, have,
          [&](long st, long long content_length) {
            if (st >= 400) return;
            std::uint64_t base = have;
            if (base && st != 206) base = 0;                      // server ignored Range
            if (!total) total = (content_length > 0 ? static_cast<std::uint64_t>(content_length) : 0) + base;
            written = base;
            out = std::make_unique<std::ofstream>(part, base ? std::ios::binary | std::ios::app
                                                             : std::ios::binary | std::ios::trunc);
            if (!*out) throw DownloadError("cannot write " + part.string());
          },
          [&](const char* d, std::size_t n) {
            if (!out) return;
            out->write(d, static_cast<std::streamsize>(n));
            written += n;
            if (events.progress)
              events.progress(written, total,
                              std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
          });
      if (out) {
        out->close();
        if (!*out) throw DownloadError("cannot write " + part.string());
      }
    } catch (const NetError& e) {
      if (out) out->close();
      if (attempt == kAttempts) throw DownloadError(url + ": " + e.what());
      events.say("  retry " + std::to_string(attempt) + "/5 after " + e.what());
      backoff(events, 2 * attempt);
      continue;
    }
    if (status >= 400) {
      if (status == 416 && size && file_size_or_zero(part) == size) break;
      if (attempt == kAttempts) throw DownloadError(url + ": HTTP " + std::to_string(status));
      events.say("  retry " + std::to_string(attempt) + "/5 after HTTP " + std::to_string(status));
      backoff(events, 2 * attempt);
      continue;
    }
    if (size && file_size_or_zero(part) < size) {
      events.say("  short read (" + human(static_cast<double>(file_size_or_zero(part))) + " of " +
                 human(static_cast<double>(size)) + "), resuming");
      continue;
    }
    break;
  }

  std::string actual = sha1_file(part);
  if (!sha1.empty() && actual != sha1) {
    fs::remove(part, ec);
    throw DownloadError(dest.filename().string() + ": sha1 mismatch (expected " + sha1 + ", got " + actual + ")");
  }
  fs::rename(part, dest);
  events.say("  saved   " + dest.filename().string() + "  (" +
             human(static_cast<double>(fs::file_size(dest))) + ", sha1 ok)");
  return dest;
}

}  // namespace sdk
