// SPDX-License-Identifier: AGPL-3.0-or-later
#include "android_sdk/manifest.hh"

#include <chrono>
#include <fstream>
#include <system_error>

namespace sdk {
namespace fs = std::filesystem;

void Packages::set(Archive a) {
  auto it = index_.find(a.path);
  if (it != index_.end()) { items_[it->second] = std::move(a); return; }
  index_.emplace(a.path, items_.size());
  items_.push_back(std::move(a));
}

const Archive* Packages::find(const std::string& path) const {
  auto it = index_.find(path);
  return it == index_.end() ? nullptr : &items_[it->second];
}

namespace {
bool cache_is_fresh(const fs::path& cache) {
  std::error_code ec;
  if (!fs::is_regular_file(cache, ec)) return false;
  auto mtime = fs::last_write_time(cache, ec);
  if (ec) return false;
  auto age = std::chrono::file_clock::now() - mtime;
  return age < std::chrono::seconds(kManifestTtlSeconds);
}
}  // namespace

xml::Node fetch_manifest(const fs::path& cache, bool refresh, Http& http, const Events& events,
                         const std::string& url) {
  if (cache.has_parent_path()) fs::create_directories(cache.parent_path());
  if (refresh || !cache_is_fresh(cache)) {
    fs::path part = cache;
    part += ".part";
    events.say("manifest: fetching " + url);
    {
      std::ofstream out(part, std::ios::binary | std::ios::trunc);
      if (!out) throw DownloadError("cannot write " + part.string());
      long status = http.get(url, 0, nullptr, [&](const char* d, std::size_t n) {
        out.write(d, static_cast<std::streamsize>(n));
      });
      out.close();
      if (status >= 400 || !out) {
        std::error_code ec;
        fs::remove(part, ec);
        throw DownloadError(url + ": HTTP " + std::to_string(status));
      }
    }
    fs::rename(part, cache);
  }
  return xml::parse_file(cache.string());
}

Packages load_archives(const xml::Node& root, const std::optional<std::string>& arch) {
  Packages out;
  for (const xml::Node* pkg : root.find_all("remotePackage")) {
    if (pkg->attr("obsolete") == std::optional<std::string>("true")) continue;
    auto path = pkg->attr("path");
    if (!path) continue;
    for (const xml::Node* entry : pkg->find_all("archives/archive")) {
      auto os = entry->find_text("host-os");
      if (os && *os != "linux") continue;
      auto entry_arch = entry->find_text("host-arch");
      if (entry_arch && !entry_arch->empty() && arch && *entry_arch != *arch) continue;
      const xml::Node* complete = entry->find("complete");
      if (!complete) continue;
      auto url = complete->find_text("url");
      const xml::Node* checksum = complete->find("checksum");
      if (!url || url->empty() || !checksum || checksum->attr("type") != std::optional<std::string>("sha1")) continue;
      Archive a;
      a.path = *path;
      auto semi = path->find(';');
      a.version = semi == std::string::npos ? *path : path->substr(semi + 1);
      a.url = std::string(kRepoBase) + *url;
      std::string size_text = trim(complete->find_text("size").value_or(""));
      if (!size_text.empty()) {
        try {
          std::size_t used = 0;
          long long v = std::stoll(size_text, &used);
          if (used != size_text.size() || v < 0) throw std::invalid_argument("size");
          a.size = static_cast<std::uint64_t>(v);
        } catch (const std::exception&) {
          throw ManifestError("bad <size> '" + size_text + "' for " + *path);
        }
      }
      a.sha1 = trim(checksum->text);
      out.set(std::move(a));
      break;
    }
  }
  return out;
}

}  // namespace sdk
