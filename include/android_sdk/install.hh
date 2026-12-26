// SPDX-License-Identifier: AGPL-3.0-or-later
// Extraction behind an interface (the NDK needs symlinks and permissions kept, which a plain zip reader
// would lose). CommandUnzipper runs `unzip` (or `bsdtar`) like the Python core did.
#pragma once
#include <filesystem>

#include "android_sdk/error.hh"

namespace sdk {

class Unzipper {
 public:
  virtual ~Unzipper() = default;
  // Extract archive into the existing directory target. Throws ExtractError.
  virtual void extract(const std::filesystem::path& archive, const std::filesystem::path& target) = 0;
};

class CommandUnzipper : public Unzipper {
 public:
  void extract(const std::filesystem::path& archive, const std::filesystem::path& target) override;
};

// Extract into a staging directory next to dest, drop the single top-level directory (and __MACOSX), replace
// dest by the result.
void install(Unzipper& unzipper, const std::filesystem::path& archive, const std::filesystem::path& dest);

}  // namespace sdk
