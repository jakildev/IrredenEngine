#ifndef STARTUP_FAILURE_H
#define STARTUP_FAILURE_H

#include <cstddef>
#include <string_view>
#include <vector>

namespace IRRender::detail {

inline constexpr int kStartupScreenWidth = 512;
inline constexpr int kStartupScreenHeight = 224;
inline constexpr int kStartupFailureMinWidth = 320;
inline constexpr int kStartupFailureMinHeight = 128;
inline constexpr int kStartupFailureInset = 16;
inline constexpr int kStartupFailureHeader = 46;
inline constexpr int kStartupFailureFooter = 32;

struct StartupFailureLayout {
    int width_ = 0;
    int height_ = 0;
    int columns_ = 0;
    int rows_ = 0;
};

enum class StartupFailureScroll { NONE, LINE_UP, LINE_DOWN, PAGE_UP, PAGE_DOWN, START, END };

std::vector<std::string_view> startupFailureLines(std::string_view reason, std::size_t columns);

// Width and height are in unscaled bitmap pixels. The result never grows with
// the message, so it stays inside every texture limit.
StartupFailureLayout startupFailureLayout(int width, int height, int advance, int lineHeight);

// Returns the new first visible line, clamped so the last page stays full.
std::size_t startupFailureScroll(
    StartupFailureScroll scroll, std::size_t first, std::size_t lines, std::size_t rows
);

} // namespace IRRender::detail

#endif /* STARTUP_FAILURE_H */
