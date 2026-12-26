// SPDX-License-Identifier: AGPL-3.0-or-later
// Resumable download (".part" file, up to 5 attempts) that verifies the SHA-1 Google publishes.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

#include "android_sdk/error.hh"
#include "android_sdk/http.hh"

namespace sdk {

// A cached file with the right hash is kept unless force. sha1 empty: no verification. size 0: unknown.
// Throws DownloadError (HTTP/transport failure after 5 attempts, or hash mismatch; the bad file is removed).
std::filesystem::path download(Http& http, const std::string& url, const std::filesystem::path& dest,
                               const std::string& sha1, std::uint64_t size, bool force = false,
                               const Events& events = {});

}  // namespace sdk
