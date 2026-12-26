// SPDX-License-Identifier: AGPL-3.0-or-later
// Version picking: stable versus pre-release, package families, user-written version names.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "android_sdk/manifest.hh"

namespace sdk {

// "30.0.16248370" -> {30,0,16248370}; non-numeric parts count as -1 (Python sort_key).
std::vector<long long> sort_key(const std::string& version);
// False for alpha/beta/rc/canary/preview/dev in the version or in the archive URL.
bool is_stable(const Archive& archive);
// Stable releases of one package family, newest first (the "<prefix>latest" alias is left out).
std::vector<Archive> family(const Packages& pkgs, const std::string& prefix);
// want: nullopt or "latest" (alias or newest stable), "none" (-> nullopt), a version, "36" for platforms,
// "r27c" for the NDK. Throws ResolveError with the message the Python core gave to SystemExit.
std::optional<Archive> resolve(const Packages& pkgs, const std::string& prefix,
                               const std::optional<std::string>& want);

}  // namespace sdk
