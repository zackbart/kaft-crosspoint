#include "HomeServer.h"

#if KAFT_ARTICLE_QUEUE
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <ResumableFetch.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <base64.h>

#include <string_view>

#include "OpdsServerStore.h"
#include "PluginHttp.h"
#include "ReaderRoot.h"
#include "network/WifiPowerSaveGuard.h"

#ifndef SIMULATOR
#ifndef WOLFSSL_SHA384
#error "The home server's certificate chain needs -DWOLFSSL_SHA512 -DWOLFSSL_SHA384, see docs/fork-updates.md"
#endif
#endif

namespace homeserver {
namespace {
constexpr char HOME[] = KAFT_HOME_SERVER;
constexpr char READER[] = "http://reader:8786/";
static_assert(std::string_view(HOME).starts_with("https://") && KAFT_READER_CATALOG_ID > 0);
}  // namespace

std::string authorization() {
  for (const auto& server : OPDS_STORE.getServers()) {
    if ((server.url == KAFT_HOME_SERVER "/opds" || server.url == KAFT_HOME_SERVER "/opds/") &&
        !server.username.empty() && !server.password.empty()) {
      return std::string("Basic ") + base64::encode((server.username + ":" + server.password).c_str()).c_str();
    }
  }
  if (KOREADER_STORE.getServerUrl() == HOME && KOREADER_STORE.hasCredentials())
    return KOREADER_STORE.getBasicAuthorization();
  return {};
}

std::string address(const std::string& path) {
  return std::string(HOME) + "/opds/" + std::to_string(KAFT_READER_CATALOG_ID) +
         "?u=" + pluginhttp::urlEncodeQuery(READER + path);
}

bool fetch(const std::string& path, const std::function<bool(const uint8_t* data, size_t len)>& onData) {
  const std::string auth = authorization();
  if (auth.empty()) {
    LOG_ERR("HOME", "Not signed in to the home server");
    return false;
  }
  WifiPowerSaveGuard fullSpeed;
  const std::string url = address(path);
  freeink::FetchSink sink;
  sink.write = onData;
  freeink::FetchOptions options;
  // fetchResumable() retries a cut body but not a failed reconnect.
  for (int failures = 0;;) {
    const freeink::FetchResult result = freeink::fetchResumable(
        url, options,
        [&auth](freeink::SecureHttpClient& http, const bool sameOrigin) {
          http.setCACert(ROOT_CA);
          http.setTimeout(30000);
          http.setUserAgent("CrossPoint");
          if (sameOrigin) http.addHeader("Authorization", auth);
        },
        sink);
    if (result.complete) return true;
    LOG_ERR("HOME", "Fetch stopped: status %d after %zu bytes", result.status, result.bytes);
    if (result.stopped || (result.status >= 300 && result.status < 500)) return false;
    failures = result.bytes > options.startOffset ? 1 : failures + 1;
    if (failures == 3) return false;
    options.startOffset = result.bytes;
    delay(failures * 3000);  // the server may be restarting
    const unsigned long deadline = millis() + 20000;
    while (WiFi.status() != WL_CONNECTED && millis() < deadline) delay(200);
    // Certificate dates need a right clock, which a power loss can take.
    if (result.bytes == 0) trustedtime::syncNow(8000);
  }
}
}  // namespace homeserver
#endif
