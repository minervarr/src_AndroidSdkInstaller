// SPDX-License-Identifier: AGPL-3.0-or-later
#include "android_sdk/resolve.hh"

#include <algorithm>
#include <limits>
#include <regex>

namespace sdk {
namespace {
const std::regex& unstable_re() {
  static const std::regex re("-(alpha|beta|rc|canary|preview|dev)[0-9]*", std::regex::icase);
  return re;
}
bool all_digits(const std::string& s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}
bool starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
}  // namespace

std::vector<long long> sort_key(const std::string& version) {
  std::vector<long long> key;
  std::size_t pos = 0;
  while (pos <= version.size()) {
    std::size_t end = version.find_first_of(".-", pos);
    if (end == std::string::npos) end = version.size();
    std::string part = version.substr(pos, end - pos);
    if (all_digits(part)) {
      long long v = 0;
      for (char c : part) {
        if (v > (std::numeric_limits<long long>::max() - 9) / 10) { v = std::numeric_limits<long long>::max(); break; }
        v = v * 10 + (c - '0');
      }
      key.push_back(v);
    } else {
      key.push_back(-1);
    }
    pos = end + 1;
  }
  return key;
}

bool is_stable(const Archive& archive) {
  return !std::regex_search(archive.version, unstable_re()) && !std::regex_search(archive.url, unstable_re());
}

std::vector<Archive> family(const Packages& pkgs, const std::string& prefix) {
  std::vector<Archive> out;
  for (const Archive& a : pkgs.items())
    if (starts_with(a.path, prefix) && a.path != prefix + "latest" && is_stable(a)) out.push_back(a);
  std::vector<std::pair<std::vector<long long>, std::size_t>> keyed;
  for (std::size_t i = 0; i < out.size(); ++i) keyed.emplace_back(sort_key(out[i].version), i);
  std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<Archive> sorted;
  for (const auto& k : keyed) sorted.push_back(out[k.second]);
  return sorted;
}

std::optional<Archive> resolve(const Packages& pkgs, const std::string& prefix, const std::optional<std::string>& want_in) {
  if (want_in && *want_in == "none") return std::nullopt;
  if (!want_in || *want_in == "latest") {
    if (const Archive* alias = pkgs.find(prefix + "latest")) return *alias;
    auto candidates = family(pkgs, prefix);
    if (candidates.empty()) {
      std::string p = prefix;
      while (!p.empty() && p.back() == ';') p.pop_back();
      throw ResolveError("error: no " + p + " package in manifest");
    }
    return candidates.front();
  }

  std::string want = trim(*want_in);
  if (prefix == "platforms;" && all_digits(want)) want = "android-" + want;
  static const std::regex ndk_name("r[0-9]+[a-z]?");
  if (prefix == "ndk;" && std::regex_match(want, ndk_name)) {
    for (const Archive& a : pkgs.items())
      if (starts_with(a.path, prefix) && a.url.find("-" + want + "-linux") != std::string::npos) return a;
    throw ResolveError("error: no NDK release named " + want);
  }

  if (const Archive* a = pkgs.find(prefix + want)) return *a;
  std::string available;
  auto fam = family(pkgs, prefix);
  for (std::size_t i = 0; i < fam.size() && i < 12; ++i) available += (i ? ", " : "") + fam[i].version;
  throw ResolveError("error: " + prefix + want + " not in manifest\navailable: " + available);
}

}  // namespace sdk
