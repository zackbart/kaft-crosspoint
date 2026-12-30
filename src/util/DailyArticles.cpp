#include "DailyArticles.h"

#if defined(KAFT_HOME_SERVER) && defined(KAFT_READER_CATALOG_ID)
#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <base64.h>

#include "BooksFolder.h"
#include "DailyFeed.h"
#include "OpdsServerStore.h"
#include "PluginHttp.h"
#include "ReaderRoot.h"

namespace dailyarticles {
namespace {
constexpr char STATE[] = "/.crosspoint/daily-articles";
constexpr char TEMP[] = "/.crosspoint/daily-articles.part";
constexpr char HOME[] = KAFT_HOME_SERVER;
static_assert(std::string_view(HOME).starts_with("https://") && KAFT_READER_CATALOG_ID > 0);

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

uint32_t localDay() {
  struct tm date{};
  if (!halClock.localTime(date) || date.tm_year < 125) {
    const time_t now = trustedtime::trustedNow();
    if (!now || !localtime_r(&now, &date)) return 0;
  }
  if (date.tm_year < 125 || date.tm_year > 200) return 0;
  return (date.tm_year + 1900) * 10000 + (date.tm_mon + 1) * 100 + date.tm_mday;
}

bool enoughHeap() {
  const auto heap = HalMemory::getInternalHeap();
  return heap.freeBytes >= HttpDownloader::MIN_TLS_FREE_HEAP &&
         heap.largestBlockBytes >= HttpDownloader::MIN_TLS_MAX_ALLOC;
}

bool validBook(const char* path, size_t length) {
  HalFile file;
  char header[4];
  return Storage.openFileForRead("DAILY", path, file) && file.size() == length &&
         file.read(header, sizeof(header)) == sizeof(header) && memcmp(header, "PK\003\004", 4) == 0;
}

bool get(const std::string& url, const std::string& auth, const freeink::SecureHttpClient::DataCallback& onData,
         const freeink::SecureHttpClient::AbortCallback& expired) {
  if (expired() || !enoughHeap()) return false;
  freeink::SecureHttpClient client;
  client.setCACert(ROOT_CA);
  client.setTimeout(10000);
  client.setUserAgent("CrossPoint");
  if (!client.begin(url) || !client.connect(expired)) return false;
  client.addHeader("Authorization", auth);
  return client.GET(onData, expired) == 200 && client.responseComplete();
}

bool download(const std::string& url, const std::string& auth, size_t length,
              const freeink::SecureHttpClient::AbortCallback& expired) {
  HalFile file;
  if (!Storage.openFileForWrite("DAILY", TEMP, file)) return false;
  auto write = [&](const uint8_t* bytes, size_t size) {
    if (size > length || file.write(bytes, size) != size) return false;
    length -= size;
    return true;
  };
  if (!get(url, auth, write, expired) || length != 0) return false;
  file.flush();
  return true;
}

bool fetch(uint64_t& after, const std::string& auth) {
  const auto start = millis();
  const auto expired = [start] { return millis() - start >= 25000; };
  const std::string url = KAFT_HOME_SERVER "/opds/" + std::to_string(KAFT_READER_CATALOG_ID) +
                          "?u=" + pluginhttp::urlEncodeQuery(std::string(ROOT) + std::to_string(after));
  Issue issue;
  {
    String feed;
    auto append = [&](const uint8_t* data, size_t size) {
      return size <= 1024 - feed.length() && feed.concat(reinterpret_cast<const char*>(data), size);
    };
    if (!get(url + ".rss", auth, append, expired) || !parseFeed({feed.c_str(), feed.length()}, after, issue))
      return false;
  }
  if (!issue.length) return true;
  std::string dest = booksFolderOnCard();
  if (dest.empty() || dest.back() != '/') dest += '/';
  dest += "Saved articles " + std::to_string(issue.through) + ".epub";
  if (Storage.exists(dest.c_str())) {
    if (!validBook(dest.c_str(), issue.length)) return false;
  } else {
    const std::string book = url + "-" + std::to_string(issue.through) + ".epub";
    if (!download(book, auth, issue.length, expired) || !validBook(TEMP, issue.length) ||
        !Storage.rename(TEMP, dest.c_str())) {
      Storage.remove(TEMP);
      return false;
    }
  }
  if (!library::persistLibraryIndexDirty()) return false;
  after = issue.through;
  return true;
}
}  // namespace

void refresh(bool (*joinWifi)()) {
  uint64_t after = 0;
  uint32_t lastDay = 0;
  constexpr char BACKUP[] = "/.crosspoint/daily-articles.bak";
  const char* path = Storage.exists(STATE) ? STATE : BACKUP;
  if (Storage.exists(path)) {
    std::string record;
    if (!Storage.readFileToString("DAILY", path, 32, record)) return;
    const auto split = record.find(' ');
    const std::string_view line(record);
    if (split == record.npos || !number(line.substr(0, split), lastDay) || !number(line.substr(split + 1), after))
      return;
  }
  const auto day = localDay();
  if (day && lastDay == day) return;
  const auto auth = authorization();
  if (auth.empty() || !joinWifi()) return;
  const auto today = day ? day : localDay();
  if (!today || today == lastDay) return;
  if (!fetch(after, auth)) {
    LOG_ERR("DAILY", "Saved articles unavailable, retry on next sleep");
    return;
  }
  const auto record = std::to_string(today) + " " + std::to_string(after);
  if (!Storage.writeFile(STATE, String(record.c_str()))) {
    LOG_ERR("DAILY", "Could not store last refresh");
  }
}
}  // namespace dailyarticles
#endif
