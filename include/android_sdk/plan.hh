// SPDX-License-Identifier: AGPL-3.0-or-later
// Install plan, installed markers, env.sh and JDK detection.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "android_sdk/manifest.hh"

namespace sdk {

inline constexpr const char* kDefaultPlatform = "android-36";
inline constexpr const char* kDefaultBuildTools = "36.0.0";
// AGP 9.x requires JDK 17+; 21 is the LTS inside every supported combination.
inline constexpr int kMinJava = 17;
inline constexpr int kMaxJava = 27;
inline constexpr int kRecommendedJava = 21;

// What the user asked for (the argparse namespace of the Python core). nullopt means "latest".
struct Options {
  std::string home = "~/Android/Sdk";
  std::optional<std::string> tools;          // cmdline-tools
  bool no_platform_tools = false;
  std::string api;                           // "36" -> platforms;android-36 (wins over platform); empty: unset
  std::string platform;                      // empty: kDefaultPlatform
  std::optional<std::string> build_tools = std::string(kDefaultBuildTools);
  std::optional<std::string> ndk;
};

struct Step {
  std::string kind;                          // cmdline-tools, platform-tools, platforms, build-tools, ndk
  std::filesystem::path dest;
  Archive archive;
};

// Throws ResolveError.
std::vector<Step> build_plan(const Options& options, const Packages& pkgs);
// File that proves an installed directory (bin/sdkmanager, adb, aapt2, android.jar, ndk-build) for a step kind.
std::string marker_for(const std::string& kind);
bool is_installed(const Step& step);
// Writes home/env.sh (ANDROID_HOME, ANDROID_SDK_ROOT, optional NDK variables, PATH); returns its path.
std::filesystem::path write_env(const std::filesystem::path& home, const std::string& ndk_version);

struct JavaInfo {
  std::string exe;
  int major = 0;                             // 0: could not be read
};
std::optional<JavaInfo> java_details();
// Major version out of the text of `java -version` ("1.8.0" -> 8); 0 if there is none.
int parse_java_major(const std::string& text);

}  // namespace sdk
