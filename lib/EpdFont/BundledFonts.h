#pragma once

#include <VectorFontSupport.h>

#if KAFT_BUNDLED_FONTS && !CROSSPOINT_VECTOR_FONTS
#error "KAFT_BUNDLED_FONTS needs PSRAM: the fonts are drawn by the vector font engine"
#endif

#if KAFT_BUNDLED_FONTS

#include <cstddef>
#include <cstdint>
#include <span>

struct BundledFontFile {
  const uint8_t* data;
  uint32_t size;
  uint8_t role;  // 0=regular, 1=bold, 2=italic, 3=bold-italic
};

struct BundledFontFamily {
  const char* name;
  std::span<const BundledFontFile> files;
  bool variable;
};

std::span<const BundledFontFamily> bundledFontFamilies();

#endif  // KAFT_BUNDLED_FONTS
