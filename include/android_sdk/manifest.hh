// SPDX-License-Identifier: AGPL-3.0-or-later
// Google's repository manifest: fetch with a 24 hour cache, keep the Linux packages of this CPU.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "android_sdk/error.hh"
#include "android_sdk/http.hh"
#include "android_sdk/util.hh"
#include "android_sdk/xml.hh"

namespace sdk {

inline constexpr const char* kRepoUrl = "https://dl.google.com/android/repository/repository2-3.xml";
inline constexpr const char* kRepoBase = "https://dl.google.com/android/repository/";
inline constexpr int kManifestTtlSeconds = 24 * 3600;

struct Archive {
  std::string path;      // "ndk;30.0.16248370"
  std::string version;   // "30.0.16248370" (the path itself when it has no ';')
  std::string url;       // absolute
  std::uint64_t size = 0;
  std::string sha1;
};

// Package table keyed by path that keeps insertion order (like a Python dict): a repeated path replaces the
// value in its old position.
class Packages {
 public:
  void set(Archive a);
  const Archive* find(const std::string& path) const;
  const std::vector<Archive>& items() const { return items_; }
  bool empty() const { return items_.empty(); }
 private:
  std::vector<Archive> items_;
  std::unordered_map<std::string, std::size_t> index_;
};

// Reads cache (fetching when missing, older than 24 h or refresh) and returns the parsed root.
// Progress text goes to events.log. Throws DownloadError, NetError, XmlError.
xml::Node fetch_manifest(const std::filesystem::path& cache, bool refresh, Http& http,
                         const Events& events = {}, const std::string& url = kRepoUrl);

// All Linux packages of the manifest for `arch` ("x64"/"aarch64"; nullopt: no filtering by CPU).
// Throws ManifestError when a size is not a number.
Packages load_archives(const xml::Node& root, const std::optional<std::string>& arch);
inline Packages load_archives(const xml::Node& root) { return load_archives(root, host_arch()); }

}  // namespace sdk
