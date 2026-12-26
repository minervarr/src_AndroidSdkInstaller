// SPDX-License-Identifier: AGPL-3.0-or-later
// Transport interface of the core. The essential code never links a network library by itself:
// a host passes an implementation (CurlHttp is provided when libcurl was found at configure time).
#pragma once
#include <functional>
#include <memory>
#include <string>

namespace sdk {

class Http {
 public:
  virtual ~Http() = default;
  // GET url, asking for "Range: bytes=range_from-" when range_from > 0 (redirects are followed).
  // on_headers(status, content_length) is called once, content_length -1 when unknown. on_body receives
  // the body only when status < 400. Returns the final HTTP status. Throws NetError on transport failure.
  // Any exception thrown by a callback aborts the transfer and propagates.
  virtual long get(const std::string& url, unsigned long long range_from,
                   const std::function<void(long status, long long content_length)>& on_headers,
                   const std::function<void(const char* data, std::size_t len)>& on_body) = 0;
};

constexpr const char* kUserAgent = "android-sdk-setup/1.0 (+cpp)";

// nullptr when the library was built without libcurl.
std::unique_ptr<Http> make_curl_http();

}  // namespace sdk
