#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace articlequeue {
constexpr size_t MAX_BOOK = 4 * 1024 * 1024;
constexpr size_t MAX_ARTICLES = 30;
constexpr size_t REVISION_LENGTH = 16;
constexpr std::string_view ROOT = "http://reader:8786/queue";

using Ids = std::vector<uint32_t>;  // one per chapter, in book order

// The book the server offers. Without articles there is no book and `length` is 0.
struct Issue {
  std::string revision;
  Ids ids;
  size_t length = 0;
};

// Where a saved place lands after the book was replaced.
struct Chapter {
  int index = -1;
  bool same = false;  // false: another article took its place, so start at its first page
};

template <typename T>
bool number(std::string_view text, T& out) {
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, out);
  return result.ec == std::errc{} && result.ptr == end;
}

inline std::string joinIds(const Ids& ids) {
  std::string text;
  for (const uint32_t id : ids) {
    if (!text.empty()) text += '.';
    text += std::to_string(id);
  }
  return text;
}

inline bool parseIds(std::string_view text, Ids& ids) {
  ids.clear();
  while (!text.empty()) {
    const size_t dot = text.find('.');
    uint32_t id = 0;
    if (ids.size() == MAX_ARTICLES || !number(text.substr(0, dot), id) || id == 0) return false;
    ids.push_back(id);
    if (dot == text.npos) return true;
    text.remove_prefix(dot + 1);
  }
  return false;
}

inline bool isRevision(std::string_view text) {
  return text.size() == REVISION_LENGTH &&
         std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// The text between `open` and `close`, removed from the front of `xml` with everything before it.
inline bool take(std::string_view& xml, std::string_view open, std::string_view close, std::string_view& out) {
  const size_t start = xml.find(open);
  if (start == xml.npos) return false;
  const size_t end = xml.find(close, start + open.size());
  if (end == xml.npos) return false;
  out = xml.substr(start + open.size(), end - start - open.size());
  xml.remove_prefix(end + close.size());
  return true;
}

inline bool parseFeed(std::string_view xml, Issue& issue) {
  issue = {};
  std::string_view link;
  if (!xml.ends_with("</channel></rss>") || !take(xml, "<link>", "</link>", link) || link != ROOT) return false;
  if (xml.find("<item") == xml.npos) return true;
  std::string_view ids, revision, length;
  const std::string enclosure = "<enclosure url=\"" + std::string(ROOT) + "/";
  if (!take(xml, "<guid isPermaLink=\"false\">", "</guid>", ids) ||
      !take(xml, enclosure, ".epub\" length=\"", revision) ||
      !take(xml, "", "\" type=\"application/epub+zip\"/></item>", length))
    return false;
  if (!parseIds(ids, issue.ids) || !isRevision(revision) || !number(length, issue.length) || issue.length < 58 ||
      issue.length > MAX_BOOK)
    return false;
  issue.revision = revision;
  return true;
}

inline int indexOf(const Ids& ids, uint32_t id) {
  const auto at = std::find(ids.begin(), ids.end(), id);
  return at == ids.end() ? -1 : static_cast<int>(at - ids.begin());
}

// The same article if it is still there, else the next one that is, else the first new one.
inline Chapter moveChapter(const Ids& from, int chapter, const Ids& to) {
  const int count = static_cast<int>(from.size());
  for (int i = std::max(chapter, 0); i < count; i++) {
    const int index = indexOf(to, from[i]);
    if (index >= 0) return {index, i == chapter};
  }
  for (size_t i = 0; i < to.size(); i++) {
    if (indexOf(from, to[i]) < 0) return {static_cast<int>(i), false};
  }
  return {0, false};
}
}  // namespace articlequeue
