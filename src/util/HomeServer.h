#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// The Reader service behind the home server's catalog proxy. Private builds get their saved
// articles and their firmware updates from it.
#if defined(KAFT_HOME_SERVER) && defined(KAFT_READER_CATALOG_ID)
#define KAFT_ARTICLE_QUEUE 1
#else
#define KAFT_ARTICLE_QUEUE 0
#endif

namespace homeserver {
// The value of the Authorization header, or empty when nobody is signed in to the home server.
std::string authorization();

// A Reader path such as "queue/0.rss", as an address this device can open.
std::string address(const std::string& path);

// Streams the file at a Reader path. Verifies the server, and carries on after a lost connection.
bool fetch(const std::string& path, const std::function<bool(const uint8_t* data, size_t len)>& onData);
}  // namespace homeserver
