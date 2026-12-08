#include <gtest/gtest.h>

#include <irreden/render/utf8.hpp>

#include <string_view>
#include <vector>

namespace {

std::vector<char32_t> decode(std::string_view text) {
    std::vector<char32_t> result;
    std::size_t index = 0;
    while (index < text.size()) {
        result.push_back(IRRender::decodeUtf8(text, index));
    }
    return result;
}

TEST(Utf8, DecodesOneThroughFourByteSequences) {
    EXPECT_EQ(
        decode("A\xC2\xA2\xE2\x82\xAC\xF0\x90\x8D\x88"),
        (std::vector<char32_t>{U'A', U'\u00A2', U'\u20AC', U'\U00010348'})
    );
}

TEST(Utf8, ReplacesOverlongSequences) {
    EXPECT_EQ(decode("\xC0\xAF"), (std::vector<char32_t>{0xFFFD}));
}

TEST(Utf8, ReplacesTruncatedSequencesAndAdvances) {
    EXPECT_EQ(decode("\xE2\x82"), (std::vector<char32_t>{0xFFFD}));
}

TEST(Utf8, ReplacesSurrogates) {
    EXPECT_EQ(decode("\xED\xA0\x80"), (std::vector<char32_t>{0xFFFD}));
}

} // namespace
