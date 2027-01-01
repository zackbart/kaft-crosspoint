#pragma once

#include <string>

#include "HomeServer.h"

// The "Saved articles" book: one EPUB with a chapter per unread article, kept in step with the
// Reader service. A sync reports the finished articles and swaps in the current book.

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
