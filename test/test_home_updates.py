"""Runs the private build's updater against a fake home server and a fake flash partition."""

import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

STUBS = {
    'HttpDownloader.h': '''#pragma once
#include <cstdint>
#include <functional>
#include <string>
struct HttpDownloader { using DataCallback = std::function<bool(const uint8_t*, size_t)>; };''',
    'BoardConfig.h': '#pragma once',
    'Logging.h': '''#pragma once
#define LOG_DBG(...)
#define LOG_ERR(...)
#define LOG_INF(...)''',
    'esp_ota_ops.h': '''#pragma once
#include <cstddef>
using esp_err_t = int;
using esp_ota_handle_t = int;
struct esp_partition_t {};
constexpr int ESP_OK = 0;
constexpr size_t OTA_SIZE_UNKNOWN = 0;
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*);
int esp_ota_begin(const esp_partition_t*, size_t, int*);
int esp_ota_write(int, const void*, size_t);
int esp_ota_end(int);
int esp_ota_abort(int);
int esp_ota_set_boot_partition(const esp_partition_t*);
const char* esp_err_to_name(int);''',
    'FirmwareFlasher.h': '''#pragma once
#include <cstdint>
namespace firmware_flash { inline uint16_t runningPartitionChipId() { return 0xFFFF; } }''',
}

TEST = '''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include "esp_ota_ops.h"
#include "network/OtaUpdater.h"
#include "util/HomeServer.h"

static std::string tag, image, flash, lastUrl;
static bool booted = false, aborted = false, cut = false;
static esp_partition_t partition;

const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return &partition; }
int esp_ota_begin(const esp_partition_t*, size_t, int*) { flash.clear(); booted = aborted = false; return 0; }
int esp_ota_write(int, const void* data, size_t size) { flash.append(static_cast<const char*>(data), size); return 0; }
int esp_ota_end(int) { return 0; }
int esp_ota_abort(int) { aborted = true; return 0; }
int esp_ota_set_boot_partition(const esp_partition_t*) { booted = true; return 0; }
const char* esp_err_to_name(int) { return ""; }

namespace homeserver {
std::string authorization() { return "Basic x"; }
bool fetch(const std::string& url, const std::function<bool(const uint8_t*, size_t)>& onData) {
  lastUrl = url;
  std::string body = image;
  if (url.ends_with(".json")) {
    const std::string name = "kaft-" + tag + "-metalio_eink4_plus.bin";
    body = "{\\"tag_name\\":\\"" + tag + "\\",\\"assets\\":[{\\"name\\":\\"" + name + "\\",\\"browser_download_url\\":\\"firmware/" +
           name + "\\",\\"size\\":" + std::to_string(image.size()) + "}]}";
  }
  for (size_t at = 0; at < body.size(); at += 700) {
    if (cut && at > body.size() / 2) return false;
    const std::string part = body.substr(at, 700);
    if (!onData(reinterpret_cast<const uint8_t*>(part.data()), part.size())) return false;
  }
  return true;
}
}  // namespace homeserver

static bool newer(const char* version) {
  tag = version;
  OtaUpdater updater;
  assert(updater.checkForUpdate() == OtaUpdater::OK);
  assert(lastUrl == "firmware/metalio_eink4_plus.json");
  return updater.isUpdateNewer();
}

int main() {
  image = std::string(30000, 'k') + "CROSSPOINT-BOARD-V1:metalio_eink4_plus;" + std::string(3000, 'z');
  assert(newer("1.2.2-dev.2080"));
  assert(newer("1.2.2-dev.10000"));
  assert(newer("1.3.0-dev.5"));
  assert(!newer("1.2.2-dev.2079"));
  assert(!newer("1.2.2-dev.999"));
  assert(!newer("1.2.1-dev.9999"));

  tag = "1.2.2-dev.2080";
  OtaUpdater updater;
  assert(updater.checkForUpdate() == OtaUpdater::OK);
  assert(updater.installUpdate() == OtaUpdater::OK);
  assert(lastUrl == "firmware/kaft-1.2.2-dev.2080-metalio_eink4_plus.bin");
  assert(flash == image && booted && !aborted);

  cut = true;
  assert(updater.installUpdate() == OtaUpdater::HTTP_ERROR && aborted && !booted);
  cut = false;
  image = "CROSSPOINT-BOARD-V1:otherboard;" + std::string(3000, 'z');
  assert(updater.installUpdate() == OtaUpdater::WRONG_DEVICE_ERROR && aborted && !booted);
  puts("ok");
}
'''

INCLUDES = ['src', 'lib/JsonParser', 'lib/Memory', 'freeink-sdk/libs/network/JsonSax/include']
SOURCES = ['lib/JsonParser/ReleaseJsonParser.cpp', 'freeink-sdk/libs/network/JsonSax/src/StreamingJsonParser.cpp']

with tempfile.TemporaryDirectory() as directory:
    temp = pathlib.Path(directory)
    for name, text in STUBS.items():
        (temp / name).write_text(text)
    for name in ('OtaUpdater.cpp', 'FirmwareBoardTag.cpp', 'FirmwareBoardTag.h'):
        (temp / name).write_text(next((ROOT / 'src').rglob(name)).read_text())
    (temp / 'OtaUpdater.h').write_text('#include "network/OtaUpdater.h"')
    (temp / 'test.cpp').write_text(TEST)
    program = temp / 'test'
    subprocess.run([
        'c++', '-std=c++20', '-I', temp, *[flag for path in INCLUDES for flag in ('-I', ROOT / path)],
        '-DKAFT_HOME_SERVER="https://home.test"', '-DKAFT_READER_CATALOG_ID=2', '-DFREEINK_DEVICE_METALIO_EINK4_PLUS=1',
        '-DCROSSPOINT_VERSION="1.2.2-dev.2079-60d0f76a"', temp / 'test.cpp', temp / 'OtaUpdater.cpp',
        temp / 'FirmwareBoardTag.cpp', *[ROOT / path for path in SOURCES], '-o', program,
    ], check=True)
    subprocess.run([program], check=True)
