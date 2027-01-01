"""Runs homeserver::fetch against a scripted connection that drops, fails and recovers."""

import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

STUBS = {
    'KOReaderCredentialStore.h': '''#pragma once
#include <string>
struct {
  std::string getServerUrl() const { return ""; }
  bool hasCredentials() const { return false; }
  std::string getBasicAuthorization() const { return ""; }
} static KOREADER_STORE;''',
    'OpdsServerStore.h': '''#pragma once
#include <string>
#include <vector>
struct Server { std::string url, username, password; };
struct { std::vector<Server> servers{{"https://home.test/opds", "u", "p"}};
  const std::vector<Server>& getServers() const { return servers; } } static OPDS_STORE;''',
    'PluginHttp.h': '''#pragma once
#include <string>
namespace pluginhttp { inline std::string urlEncodeQuery(const std::string& text) { return text; } }''',
    'base64.h': '''#pragma once
#include <string>
namespace base64 { inline std::string encode(const char* text) { return text; } }''',
    'Logging.h': '#define LOG_ERR(...)',
    'TrustedTime.h': '''#pragma once
inline int clockSyncs = 0;
namespace trustedtime { inline bool syncNow(unsigned) { clockSyncs++; return true; } }''',
    'WiFi.h': '''#pragma once
constexpr int WL_CONNECTED = 3;
inline unsigned long now = 0, downUntil = 0;
inline unsigned long millis() { return now; }
inline void delay(int ms) { now += ms; }
struct { int status() const { return now >= downUntil ? WL_CONNECTED : 0; } } static WiFi;''',
    'network/WifiPowerSaveGuard.h': '''#pragma once
struct WifiPowerSaveGuard { ~WifiPowerSaveGuard() {} };''',
    'ResumableFetch.h': '''#pragma once
#include <WiFi.h>
#include <cassert>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace freeink {
struct SecureHttpClient {
  bool verified = false;
  void setCACert(const char*) { verified = true; }
  void setTimeout(int) {}
  void setUserAgent(const char*) {}
  void addHeader(const char*, const std::string&) {}
};
struct FetchOptions { size_t startOffset = 0; };
struct FetchSink { std::function<bool(const uint8_t*, size_t)> write; };
struct FetchResult { int status = 0; size_t bytes = 0; bool complete = false, stopped = false; };
struct Attempt { int status; size_t reaches; unsigned long wifiDownMs; };
inline std::vector<Attempt> plan;
inline std::string file;
inline size_t attempts = 0;
inline FetchResult fetchResumable(const std::string&, const FetchOptions& options,
                                  const std::function<void(SecureHttpClient&, bool)>& configure, const FetchSink& sink) {
  assert(WiFi.status() == WL_CONNECTED);
  SecureHttpClient http;
  configure(http, true);
  assert(http.verified);
  const Attempt attempt = plan.at(attempts++);
  FetchResult result{attempt.status, options.startOffset};
  if (attempt.status / 100 == 2) {
    result.stopped = !sink.write(reinterpret_cast<const uint8_t*>(file.data()) + result.bytes, attempt.reaches - result.bytes);
    if (result.stopped) return result;
    result.bytes = attempt.reaches;
    result.complete = result.bytes == file.size();
  }
  downUntil = now + attempt.wifiDownMs;
  return result;
}
}  // namespace freeink''',
}

TEST = '''
#include <ResumableFetch.h>
#include <TrustedTime.h>
#include <cstdio>
#include "HomeServer.h"
using namespace freeink;

static std::string got;
static bool fetch(std::vector<Attempt> attemptsPlanned, bool accept = true) {
  plan = attemptsPlanned;
  attempts = clockSyncs = 0;
  got.clear();
  return homeserver::fetch("firmware/x", [&](const uint8_t* data, size_t size) {
    got.append(reinterpret_cast<const char*>(data), size);
    return accept;
  });
}

int main() {
  file = std::string(1000, 'a') + std::string(1000, 'b');
  assert(fetch({{200, 2000, 0}}) && got == file);
  assert(fetch({{200, 700, 8000}, {-1, 0, 3000}, {206, 1500, 0}, {502, 0, 0}, {206, 2000, 0}}) && got == file && !clockSyncs);
  assert(!fetch({{-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}}) && attempts == 3 && clockSyncs);
  assert(!fetch({{404, 0, 0}}) && attempts == 1);
  assert(!fetch({{200, 2000, 0}}, false) && attempts == 1);
  puts("ok");
}
'''

with tempfile.TemporaryDirectory() as directory:
    temp = pathlib.Path(directory)
    (temp / 'network').mkdir()
    for name, text in STUBS.items():
        (temp / name).write_text(text)
    for name in ('HomeServer.cpp', 'HomeServer.h', 'ReaderRoot.h'):
        (temp / name).write_text((ROOT / 'src/util' / name).read_text())
    (temp / 'test.cpp').write_text(TEST)
    subprocess.run([
        'c++', '-std=c++20', '-I', temp, '-DSIMULATOR', '-DKAFT_HOME_SERVER="https://home.test"',
        '-DKAFT_READER_CATALOG_ID=2', temp / 'test.cpp', temp / 'HomeServer.cpp', '-o', temp / 'test',
    ], check=True)
    subprocess.run([temp / 'test'], check=True)
