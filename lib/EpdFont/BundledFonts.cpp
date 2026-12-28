#include "BundledFonts.h"

#if KAFT_BUNDLED_FONTS

#include "BundledFontData.generated.h"

std::span<const BundledFontFamily> bundledFontFamilies() { return BUNDLED_FONT_FAMILIES; }

#endif  // KAFT_BUNDLED_FONTS
