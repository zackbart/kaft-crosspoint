import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = r"""
#include "util/DailyFeed.h"
#include <cassert>

int main() {
  using namespace dailyarticles;
  Issue issue;
  const std::string start = R"(<rss version="2.0"><channel><title>Saved articles</title><link>http://reader:8786/daily/0.xml</link><description>New saves</description>)";
  const std::string end = "</channel></rss>";
  assert(parseFeed(start + end, 0, issue) && issue.length == 0);
  auto withBook = [&](std::string path, std::string length) {
    return start + R"(<item><enclosure url=")" + path + R"(" length=")" + length +
           R"(" type="application/epub+zip"/></item>)" + end;
  };
  const std::string path = "http://reader:8786/daily/0-1798439847507.epub";
  const auto good = withBook(path, "4096");
  assert(parseFeed(good, 0, issue) && issue.length == 4096 && issue.through == 1798439847507ULL);
  assert(!parseFeed(good, 1, issue));
  assert(!parseFeed(good.substr(0, good.size()-1), 0, issue));
  assert(!parseFeed(withBook(path, "4194305"), 0, issue));
  assert(!parseFeed(withBook(path, "0"), 0, issue));
  assert(!parseFeed(withBook("https://example.com/0-1798439847507.epub", "1024"), 0, issue));
  assert(!parseFeed(start + "<item/>" + end, 0, issue));
}
"""
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "daily"
    subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", str(root / "src"),
                    "-x", "c++", "-", "-o", str(exe)], input=source, text=True, check=True)
    subprocess.run([exe], check=True)
