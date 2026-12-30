#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace dailyarticles {
constexpr size_t MAX_BOOK = 4 * 1024 * 1024;
constexpr std::string_view ROOT = "http://reader:8786/daily/";

struct Issue {
  uint64_t through = 0;
  size_t length = 0;
};

template <typename T>
bool number(std::string_view text, T& out) {
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, out);
  return result.ec == std::errc{} && result.ptr == end;
}

inline bool parseFeed(std::string_view xml, uint64_t after, Issue& issue) {
  const std::string prefix = std::string(ROOT) + std::to_string(after);
  const std::string link = "<link>" + prefix + ".xml</link>";
  constexpr std::string_view END = "</channel></rss>";
  if (xml.find("<rss version=\"2.0\"><channel>") == xml.npos || xml.find(link) == xml.npos || !xml.ends_with(END))
    return false;
  xml.remove_suffix(END.size());
  if (xml.ends_with("</description>") && xml.find("<item") == xml.npos) {
    issue = {after, 0};
    return true;
  }
  const std::string enclosure = "<enclosure url=\"" + prefix + "-";
  const auto start = xml.find(enclosure);
  if (start == xml.npos) return false;
  xml.remove_prefix(start + enclosure.size());
  constexpr std::string_view LENGTH = ".epub\" length=\"";
  constexpr std::string_view TYPE = "\" type=\"application/epub+zip\"/></item>";
  if (xml.find(LENGTH) != 13 || !xml.ends_with(TYPE)) return false;
  if (!number(xml.substr(0, 13), issue.through) || issue.through <= after) return false;
  xml.remove_prefix(13 + LENGTH.size());
  if (xml.size() <= TYPE.size()) return false;
  xml.remove_suffix(TYPE.size());
  return number(xml, issue.length) && issue.length >= 58 && issue.length <= MAX_BOOK;
}
}  // namespace dailyarticles
