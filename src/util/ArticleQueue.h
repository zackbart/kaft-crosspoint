#pragma once

#include <string>

// The "Saved articles" book: one EPUB with a chapter per unread article, kept in step with the
// Reader service. A sync reports the finished articles and swaps in the current book.
#if defined(KAFT_HOME_SERVER) && defined(KAFT_READER_CATALOG_ID)
#define KAFT_ARTICLE_QUEUE 1
#else
#define KAFT_ARTICLE_QUEUE 0
#endif

namespace articlequeue {
enum class Result { Updated, Unchanged, Failed };

#if KAFT_ARTICLE_QUEUE
bool isQueueBook(const std::string& bookPath);

// The reader turned past the last page of a chapter. The next sync drops that article.
void noteFinished(const std::string& bookPath, int chapter);

// Never call these while the queue book is open: they replace its file.
Result sync();
// On the way into sleep: once a day, and whenever an article was finished.
void syncIfDue();
#else
inline bool isQueueBook(const std::string&) { return false; }
inline void noteFinished(const std::string&, int) {}
#endif
}  // namespace articlequeue

#if KAFT_ARTICLE_QUEUE
// Joins a saved network without asking anything (src/main.cpp). False below 20% battery.
bool joinSavedWifi();
#endif
