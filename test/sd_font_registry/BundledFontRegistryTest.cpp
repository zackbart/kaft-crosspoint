#include <BundledFonts.h>
#include <HalStorage.h>
#include <SdCardFontRegistry.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>

namespace {
constexpr uint8_t FONT[] = {0};
constexpr BundledFontFile FILES[] = {{FONT, sizeof(FONT), 0}};
constexpr BundledFontFamily FAMILIES[] = {{"Lexend", FILES, true}, {"Static", FILES, false}};

void addFont(const std::string& path) {
  const char bytes[12] = {'\x01', '\x90', '\0'};
  fake::add(path, std::string(bytes, sizeof(bytes)));
}

class BundledFontRegistryTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
  void TearDown() override { fake::reset(); }
  SdCardFontRegistry registry;
};
}  // namespace

std::span<const BundledFontFamily> bundledFontFamilies() { return FAMILIES; }

TEST_F(BundledFontRegistryTest, ListedWithoutAnyFontsOnTheCard) {
  ASSERT_TRUE(registry.discover());
  ASSERT_EQ(registry.getFamilyCount(), 2);
  const auto* lexend = registry.findFamily("Lexend");
  ASSERT_NE(lexend, nullptr);
  EXPECT_TRUE(lexend->isBundled());
  EXPECT_TRUE(lexend->vector);
  EXPECT_TRUE(lexend->variable);
  EXPECT_FALSE(registry.findFamily("Static")->variable);
}

TEST_F(BundledFontRegistryTest, SortedAmongCardFamilies) {
  addFont("/fonts/Alpha.ttf");
  addFont("/fonts/Middle.ttf");
  ASSERT_TRUE(registry.discover());
  const auto& families = registry.getFamilies();
  ASSERT_EQ(families.size(), 4u);
  EXPECT_TRUE(std::is_sorted(families.begin(), families.end(),
                             [](const auto& a, const auto& b) { return a.name < b.name; }));
  EXPECT_FALSE(registry.findFamily("Alpha")->isBundled());
}

TEST_F(BundledFontRegistryTest, CardFamilyReplacesBundledFamilyOfTheSameName) {
  addFont("/fonts/Lexend/Lexend-Regular.ttf");
  ASSERT_TRUE(registry.discover());
  EXPECT_EQ(registry.getFamilyCount(), 2);
  EXPECT_FALSE(registry.findFamily("Lexend")->isBundled());
}

TEST_F(BundledFontRegistryTest, KeptWhenTheCardFillsTheFamilyLimit) {
  for (int i = 0; i <= SdCardFontRegistry::MAX_SD_FAMILIES; ++i) addFont("/fonts/A" + std::to_string(i) + ".ttf");
  ASSERT_TRUE(registry.discover());
  EXPECT_EQ(registry.getFamilyCount(), SdCardFontRegistry::MAX_SD_FAMILIES + 2);
  EXPECT_NE(registry.findFamily("Lexend"), nullptr);
}

TEST_F(BundledFontRegistryTest, StandsInForAnUnreadableCardFamily) {
  fake::add("/fonts/Lexend/Lexend-Regular.ttf", "");
  SdCardFontRegistry::SavedFamilies saved{"Lexend", ""};
  ASSERT_TRUE(registry.discover(&saved));
  EXPECT_TRUE(registry.findFamily("Lexend")->isBundled());
  EXPECT_FALSE(saved.readerUnavailable);
}
