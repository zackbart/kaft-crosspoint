#include "ArticleQueue.h"

#if KAFT_ARTICLE_QUEUE
#include <Epub.h>
#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <base64.h>

#include "ArticleFeed.h"
#include "BookCacheUtils.h"
#include "BookmarkFile.h"
#include "BooksFolder.h"
#include "ClippingStore.h"
#include "CrossPointState.h"
#include "OpdsServerStore.h"
#include "PluginHttp.h"
#include "ReadStateStore.h"
#include "ReaderRoot.h"
#include "RecentBooksStore.h"
#include "SleepClock.h"
#include "activities/reader/ProgressFile.h"
#include "network/HttpDownloader.h"

#ifndef SIMULATOR
#ifndef WOLFSSL_SHA384
#error "The Reader certificate chain needs -DWOLFSSL_SHA512 -DWOLFSSL_SHA384, see docs/fork-updates.md"
#endif
#endif

namespace articlequeue {
namespace {
constexpr char STATE[] = "/.crosspoint/article-queue";
constexpr char FINISHED[] = "/.crosspoint/article-queue-finished";
constexpr char TEMP[] = "/.crosspoint/article-queue.part";
constexpr char BOOK_NAME[] = "/Saved articles.epub";
constexpr char SWAPPING[] = "0000000000000000";  // revision of a book that was being replaced
constexpr char HOME[] = KAFT_HOME_SERVER;
static_assert(std::string_view(HOME).starts_with("https://") && KAFT_READER_CATALOG_ID > 0);

struct State {
  uint32_t day = 0;      // local date of the last sync, YYYYMMDD
  std::string revision;  // empty: no book on the card
  Ids ids;
};

std::string queueBookPath() {
  std::string path = booksFolderOnCard();
  if (!path.empty() && path.back() == '/') path.pop_back();
  return path + BOOK_NAME;
}

State loadState() {
  State state;
  std::string text;
  if (!Storage.exists(STATE) || !Storage.readFileToString("ARTQ", STATE, 512, text)) return state;
  const std::string_view line(text);
  const size_t first = line.find(' ');
  if (first == line.npos || !number(line.substr(0, first), state.day)) return {};
  const size_t second = line.find(' ', first + 1);
  if (second == line.npos) return state;
  const auto revision = line.substr(first + 1, second - first - 1);
  if (isRevision(revision) && parseIds(line.substr(second + 1), state.ids)) state.revision = revision;
  return state;
}

bool saveState(const State& state) {
  const std::string text = std::to_string(state.day) + " " +
                           (state.revision.empty() ? std::string() : state.revision + " " + joinIds(state.ids));
  return Storage.writeFile(STATE, String(text.c_str()));
}

Ids loadFinished() {
  Ids ids;
  std::string text;
  if (Storage.exists(FINISHED) && Storage.readFileToString("ARTQ", FINISHED, 512, text)) parseIds(text, ids);
  return ids;
}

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
  return Storage.openFileForRead("ARTQ", path, file) && file.size() == length &&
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
  if (!Storage.openFileForWrite("ARTQ", TEMP, file)) return false;
  auto write = [&](const uint8_t* bytes, size_t size) {
    if (size > length || file.write(bytes, size) != size) return false;
    length -= size;
    return true;
  };
  if (!get(url, auth, write, expired) || length != 0) return false;
  file.flush();
  return true;
}

// Reading position as progress.bin stores it: chapter, page, page count, and a text offset.
struct Place {
  int chapter = -1;
  uint8_t bytes[10] = {};
  size_t size = 0;
};

Place loadPlace(const std::string& book) {
  Place place;
  HalFile file;
  if (!Storage.openFileForRead("ARTQ", Epub::findCachePath(book, "/.crosspoint") + "/progress.bin", file)) return place;
  const int size = file.read(place.bytes, sizeof(place.bytes));
  if (size != 6 && size != 10) return place;
  place.size = size;
  place.chapter = place.bytes[0] | (place.bytes[1] << 8);
  return place;
}

void savePlace(const std::string& book, const Place& old, const Ids& from, const Ids& to) {
  if (old.size == 0 || from.empty()) return;
  Place place;
  const int last = static_cast<int>(from.size()) - 1;
  // One past the last chapter means the last page of the book was on screen.
  const bool atEnd = old.chapter > last;
  const Chapter chapter = moveChapter(from, std::min(old.chapter, last), to);
  int index = chapter.index;
  place.size = 6;
  if (chapter.same && !atEnd) {
    place = old;
  } else if (chapter.same && index == static_cast<int>(to.size()) - 1) {
    index++;
  } else if (chapter.same) {
    place.size = 10;  // an offset past the text opens the chapter on its last page
    memset(place.bytes + 6, 0xFF, 4);
  }
  place.bytes[0] = index & 0xFF;
  place.bytes[1] = (index >> 8) & 0xFF;
  const std::string cache = Epub::findCachePath(book, "/.crosspoint");
  Storage.mkdir(cache.c_str());
  if (!ProgressFile::writeAtomic(cache, place.bytes, place.size)) LOG_ERR("ARTQ", "Could not keep the place");
}

// Bookmarks follow their article and leave with it. Highlights keep their text after it is gone.
void moveMarks(const std::string& book, const Ids& from, const Ids& to) {
  if (from.empty()) return;
  const auto move = [&](const int chapter) {
    return chapter >= 0 && chapter < static_cast<int>(from.size()) ? indexOf(to, from[chapter]) : -1;
  };
  std::vector<BookmarkEntry> bookmarks;
  if (BookmarkFile::load(book, bookmarks) && !bookmarks.empty()) {
    Epub epub(book, "/.crosspoint");
    const bool loaded = !to.empty() && epub.load();
    std::erase_if(bookmarks, [&](BookmarkEntry& bookmark) {
      const int index = move(bookmark.computedSpineIndex);
      if (index < 0) return true;
      constexpr std::string_view FRAGMENT = "/body/DocFragment[";
      const size_t close = bookmark.xpath.find(']');
      if (index != bookmark.computedSpineIndex && bookmark.xpath.starts_with(FRAGMENT) && close != std::string::npos) {
        bookmark.xpath.replace(FRAGMENT.size(), close - FRAGMENT.size(), std::to_string(index + 1));
        bookmark.synced = false;
      }
      bookmark.computedSpineIndex = index;
      if (loaded) {
        const int lastPage = std::max(1, bookmark.computedChapterPageCount - 1);
        bookmark.percentage =
            epub.calculateProgress(index, std::min(1.0f, static_cast<float>(bookmark.computedChapterProgress) / lastPage));
      }
      return false;
    });
    if (!BookmarkFile::save(book, bookmarks)) LOG_ERR("ARTQ", "Could not move the bookmarks");
  }
  if (!ClippingStore::moveChapters(book, "Saved articles", "epub", move))
    LOG_ERR("ARTQ", "Could not move the highlights");
}

void removeBook(const std::string& book, const State& state) {
  moveMarks(book, state.ids, {});
  clearBookCache(book);
  Storage.remove(book.c_str());
  RECENT_BOOKS.removeByPath(book);
  READ_STATE.markUnread(book);
  if (APP_STATE.openEpubPath == book) {
    APP_STATE.openEpubPath.clear();
    APP_STATE.lastSleepFromReader = false;
    APP_STATE.saveToFile();
  }
}

bool replaceBook(const std::string& book, State& state, const Issue& issue) {
  Place place;
  // After a power cut during the swap, the old ids still place the marks but no longer name the chapters.
  if (!state.ids.empty() && !saveState({0, SWAPPING, state.ids})) return false;
  if (Storage.exists(book.c_str())) {
    place = loadPlace(book);
    clearBookCache(book);
    Storage.remove(book.c_str());
  }
  if (!Storage.rename(TEMP, book.c_str())) return false;
  savePlace(book, place, state.ids, issue.ids);
  moveMarks(book, state.ids, issue.ids);
  READ_STATE.markUnread(book);
  state.revision = issue.revision;
  state.ids = issue.ids;
  return true;
}

Result fetch(State& state, const std::string& auth) {
  const auto start = millis();
  const auto expired = [start] { return millis() - start >= 25000 || sleepclock::wakeRequested(); };
  const std::string proxy = KAFT_HOME_SERVER "/opds/" + std::to_string(KAFT_READER_CATALOG_ID) + "?u=";
  const auto address = [&](const std::string& path) {
    return proxy + pluginhttp::urlEncodeQuery(std::string(ROOT) + "/" + path);
  };
  const Ids finished = loadFinished();
  Issue issue;
  {
    String feed;
    auto append = [&](const uint8_t* data, size_t size) {
      return size <= 1024 - feed.length() && feed.concat(reinterpret_cast<const char*>(data), size);
    };
    if (!get(address((finished.empty() ? "0" : joinIds(finished)) + ".rss"), auth, append, expired) ||
        !parseFeed({feed.c_str(), feed.length()}, issue))
      return Result::Failed;
  }
  const std::string book = queueBookPath();
  const bool onCard = Storage.exists(book.c_str());
  Result result = Result::Updated;
  if (issue.ids.empty()) {
    if (onCard) removeBook(book, state);
    result = onCard ? Result::Updated : Result::Unchanged;
    state.revision.clear();
    state.ids.clear();
  } else if (onCard && issue.revision == state.revision) {
    result = Result::Unchanged;
  } else if (!download(address(issue.revision + ".epub"), auth, issue.length, expired) ||
             !validBook(TEMP, issue.length) || !replaceBook(book, state, issue)) {
    Storage.remove(TEMP);
    return Result::Failed;
  }
  Storage.remove(FINISHED);
  if (result == Result::Updated) library::persistLibraryIndexDirty();
  return result;
}
}  // namespace

bool isQueueBook(const std::string& bookPath) { return bookPath.ends_with(BOOK_NAME) && bookPath == queueBookPath(); }

void noteFinished(const std::string& bookPath, const int chapter) {
  if (!isQueueBook(bookPath)) return;
  const State state = loadState();
  if (state.revision == SWAPPING || chapter < 0 || chapter >= static_cast<int>(state.ids.size())) return;
  Ids finished = loadFinished();
  if (finished.size() >= MAX_ARTICLES || indexOf(finished, state.ids[chapter]) >= 0) return;
  finished.push_back(state.ids[chapter]);
  if (!Storage.writeFile(FINISHED, String(joinIds(finished).c_str()))) LOG_ERR("ARTQ", "Could not note the article");
}

Result sync() {
  const auto auth = authorization();
  if (auth.empty() || !joinSavedWifi()) return Result::Failed;
  State state = loadState();
  const Result result = fetch(state, auth);
  if (result == Result::Failed) {
    LOG_ERR("ARTQ", "Articles unavailable");
    return result;
  }
  state.day = localDay();
  if (!saveState(state)) {
    LOG_ERR("ARTQ", "Could not store the queue");
    return Result::Failed;
  }
  return result;
}

void syncIfDue() {
  const auto day = localDay();
  if (day && day == loadState().day && !Storage.exists(FINISHED)) return;
  sync();
}
}  // namespace articlequeue
#endif
