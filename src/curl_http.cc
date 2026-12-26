// SPDX-License-Identifier: AGPL-3.0-or-later
// libcurl transport. Compiled only when find_package(CURL) succeeded (SDK_HAVE_CURL).
#include "android_sdk/http.hh"

#ifdef SDK_HAVE_CURL
#include <curl/curl.h>

#include <strings.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <cstring>
#include <exception>

#include "android_sdk/error.hh"

namespace sdk {
namespace {

struct Transfer {
  CURL* curl = nullptr;
  const std::function<void(long, long long)>* on_headers = nullptr;
  const std::function<void(const char*, std::size_t)>* on_body = nullptr;
  long status = 0;
  long long content_length = -1;
  bool headers_done = false;
  std::exception_ptr error;
};

std::size_t header_cb(char* buf, std::size_t size, std::size_t nitems, void* user) {
  auto* t = static_cast<Transfer*>(user);
  std::size_t n = size * nitems;
  std::string line(buf, n);
  if (line.compare(0, 5, "HTTP/") == 0) {           // a new response (redirect hop): forget the old headers
    t->content_length = -1;
  } else if (line.size() > 15 && strncasecmp(line.c_str(), "content-length:", 15) == 0) {
    t->content_length = std::strtoll(line.c_str() + 15, nullptr, 10);
  }
  return n;
}

std::size_t body_cb(char* data, std::size_t size, std::size_t nmemb, void* user) {
  auto* t = static_cast<Transfer*>(user);
  std::size_t n = size * nmemb;
  try {
    if (!t->headers_done) {
      t->headers_done = true;
      curl_easy_getinfo(t->curl, CURLINFO_RESPONSE_CODE, &t->status);
      if (*t->on_headers) (*t->on_headers)(t->status, t->content_length);
    }
    if (t->status < 400 && *t->on_body) (*t->on_body)(data, n);
  } catch (...) {
    t->error = std::current_exception();
    return 0;  // abort the transfer
  }
  return n;
}

class CurlHttp : public Http {
 public:
  CurlHttp() { curl_global_init(CURL_GLOBAL_DEFAULT); }
  ~CurlHttp() override { curl_global_cleanup(); }

  long get(const std::string& url, unsigned long long range_from,
           const std::function<void(long, long long)>& on_headers,
           const std::function<void(const char*, std::size_t)>& on_body) override {
    CURL* c = curl_easy_init();
    if (!c) throw NetError("curl_easy_init failed");
    struct Cleanup { CURL* c; ~Cleanup() { curl_easy_cleanup(c); } } cleanup{c};
    Transfer t;
    t.curl = c;
    t.on_headers = &on_headers;
    t.on_body = &on_body;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 60L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);   // 60 s without a byte = timeout, like urlopen(timeout=60)
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, &t);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, body_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &t);
    // A plain header instead of CURLOPT_RANGE: curl would turn a server that ignores Range (status 200) into an
    // error, while the core wants to restart from byte 0 in that case.
    struct curl_slist* hdrs = nullptr;
    if (range_from) hdrs = curl_slist_append(hdrs, ("Range: bytes=" + std::to_string(range_from) + "-").c_str());
    struct Free { curl_slist* l; ~Free() { curl_slist_free_all(l); } } free_hdrs{hdrs};
    if (hdrs) curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);

    CURLcode rc = curl_easy_perform(c);
    if (t.error) std::rethrow_exception(t.error);
    if (rc != CURLE_OK) throw NetError(curl_easy_strerror(rc));
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if (!t.headers_done && on_headers) on_headers(status, t.content_length);   // empty body
    return status;
  }
};

}  // namespace

std::unique_ptr<Http> make_curl_http() { return std::make_unique<CurlHttp>(); }

}  // namespace sdk
#else
namespace sdk {
std::unique_ptr<Http> make_curl_http() { return nullptr; }
}  // namespace sdk
#endif
