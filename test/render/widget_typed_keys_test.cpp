#include <gtest/gtest.h>

#include <irreden/render/widget_typed_keys.hpp>

#include <cctype>
#include <climits>
#include <set>

namespace {

TEST(WidgetTypedKeysTest, EveryAcceptedCharacterRoundTrips) {
    int acceptedCharacters = 0;
    for (int value = CHAR_MIN; value <= CHAR_MAX; ++value) {
        const char character = static_cast<char>(value);
        const auto key = IRPrefab::Widget::keyForCharacter(character);
        if (!key)
            continue;

        ++acceptedCharacters;
        EXPECT_EQ(IRPrefab::Widget::typedCharacter(key->first, key->second), character);
    }

    EXPECT_EQ(acceptedCharacters, 74);
    EXPECT_FALSE(IRPrefab::Widget::keyForCharacter('\n'));
}

TEST(WidgetTypedKeysTest, EveryPrintableCandidateHasACanonicalInverse) {
    int candidates = 0;
    std::set<char> characters;
    for (const bool shift : {false, true}) {
        for (const IRInput::KeyMouseButtons key : IRPrefab::Widget::kTypedKeys) {
            ++candidates;
            const char character = IRPrefab::Widget::typedCharacter(key, shift);
            ASSERT_NE(std::isprint(static_cast<unsigned char>(character)), 0);
            characters.insert(character);

            const auto inverse = IRPrefab::Widget::keyForCharacter(character);
            ASSERT_TRUE(inverse);
            EXPECT_EQ(IRPrefab::Widget::typedCharacter(inverse->first, inverse->second), character);
            if (IRPrefab::Widget::typedCharacter(key, false) == character)
                EXPECT_FALSE(inverse->second);
        }
    }

    EXPECT_EQ(candidates, 90);
    EXPECT_EQ(characters.size(), 74u);
}

} // namespace
