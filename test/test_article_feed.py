import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = r"""
#include "util/ArticleFeed.h"
#include <cassert>

int main() {
  using namespace articlequeue;
  Issue issue;
  const std::string start = R"(<?xml version="1.0"?><rss version="2.0"><channel><title>Saved articles</title><link>http://reader:8786/queue</link><description>Unread</description>)";
  const std::string end = "</channel></rss>";
  assert(parseFeed(start + end, issue) && issue.ids.empty() && issue.length == 0);
  auto feed = [&](std::string ids, std::string path, std::string length) {
    return start + R"(<item><title>Saved articles</title><guid isPermaLink="false">)" + ids +
           R"(</guid><enclosure url=")" + path + R"(" length=")" + length + R"(" type="application/epub+zip"/></item>)" + end;
  };
  const std::string path = "http://reader:8786/queue/0123456789abcdef.epub";
  const auto good = feed("4.12.7", path, "4096");
  assert(parseFeed(good, issue) && issue.length == 4096 && issue.revision == "0123456789abcdef");
  assert((issue.ids == Ids{4, 12, 7}) && joinIds(issue.ids) == "4.12.7");
  assert(!parseFeed(good.substr(0, good.size() - 1), issue));
  assert(!parseFeed(feed("4.12.7", path, "4194305"), issue));
  assert(!parseFeed(feed("4.12.7", path, "0"), issue));
  assert(!parseFeed(feed("", path, "4096"), issue));
  assert(!parseFeed(feed("4..7", path, "4096"), issue));
  assert(!parseFeed(feed("4.", path, "4096"), issue));
  assert(!parseFeed(feed("4.x", path, "4096"), issue));
  assert(!parseFeed(feed("4", "http://reader:8786/queue/../../etc.epub", "4096"), issue));
  assert(!parseFeed(feed("4", "https://example.com/0123456789abcdef.epub", "4096"), issue));
  assert(!parseFeed(start + "<item/>" + end, issue));
  std::string many = "1";
  for (int i = 2; i <= 31; i++) many += "." + std::to_string(i);
  assert(!parseFeed(feed(many, path, "4096"), issue));

  auto lands = [](Ids from, int chapter, Ids to, int index, bool same) {
    const Chapter moved = moveChapter(from, chapter, to);
    return moved.index == index && moved.same == same;
  };
  assert(lands({1, 2, 3}, 1, {1, 2, 3, 4}, 1, true));
  assert(lands({1, 2, 3}, 2, {3, 4}, 0, true));
  assert(lands({1, 2, 3}, 1, {1, 3, 4}, 1, false));
  assert(lands({1, 2, 3}, 2, {1, 4, 5}, 1, false));
  assert(lands({1, 2, 3}, 2, {1, 2}, 0, false));
  assert(lands({}, 0, {7, 8}, 0, false));
}
"""
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "daily"
    subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", str(root / "src"),
                    "-x", "c++", "-", "-o", str(exe)], input=source, text=True, check=True)
    subprocess.run([exe], check=True)
