#include <irreden/render/startup.hpp>

#include <irreden/ir_math.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_utility.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/render/async_texture.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/shader_sources.hpp>
#if defined(IR_GRAPHICS_OPENGL)
#include <irreden/render/ir_gl_api.hpp>
#else
#include <irreden/render/metal/metal_cocoa_bridge.hpp>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace IRRender::detail {
namespace {

thread_local Startup *t_startup = nullptr;

// The normal text, canvas and presentation programs are themselves startup work.
// Both backends can present a small CPU image before any shaders are ready.
using Pixel = std::array<unsigned char, 4>;
constexpr Pixel kBackground{16, 16, 24, 255};
constexpr Pixel kInk{244, 242, 250, 255};
constexpr Pixel kMuted{172, 169, 190, 255};
constexpr Pixel kAccent{237, 67, 210, 255};
constexpr int kWidth = 512;
constexpr int kHeight = 224;

class LoadingScreen {
  public:
    explicit LoadingScreen(const DecodedImage &icon) {
        auto font = loadBdf("data/fonts/irreden_mono/irreden_mono_8x16.bdf");
        if (font) {
            m_font = std::move(*font);
        }
        constexpr int side = 88;
        if (!icon.pixels_.empty()) {
            for (int y = 0; y < side; ++y) {
                for (int x = 0; x < side; ++x) {
                    const int row = (2 * y + 1) * icon.height_ / (2 * side);
                    const int col = (2 * x + 1) * icon.width_ / (2 * side);
                    const auto *rgba = &icon.pixels_[4 * (row * icon.width_ + col)];
                    auto &pixel = m_pixels[y * kWidth + (kWidth - side) / 2 + x];
                    for (int c = 0; c < 3; ++c) {
                        pixel[c] = (rgba[c] * rgba[3] + pixel[c] * (255 - rgba[3])) / 255;
                    }
                }
            }
        }
        text("I R R E D E N", kWidth / 2, 126, kInk, 2, Align::CENTER);
        text("E N G I N E", kWidth / 2, 150, kMuted, 1, Align::CENTER);
    }

    void show(int progress, std::string_view message, std::size_t programs) {
        auto &window = IRWindow::getWindow();
        window.pollEvents();
        int width, height;
        window.getFramebufferSize(width, height);
        if (width <= 0 || height <= 0 || window.isCloseRequested()) {
            return;
        }
        std::fill(m_pixels.begin() + 160 * kWidth, m_pixels.end(), kBackground);
        constexpr int inset = 8;
        constexpr int length = kWidth - 2 * inset;
        for (int y = 177; y < 183; ++y) {
            auto begin = m_pixels.begin() + y * kWidth + inset;
            std::fill_n(begin, length, Pixel{54, 51, 70, 255});
            std::fill_n(begin, length * progress / 100, kAccent);
        }
        text(message.substr(0, 46), inset, 211, kInk, 1, Align::LEFT);
        const std::string detail =
            programs == 0 ? (IRPlatform::kIsOpenGL ? "OpenGL" : "Metal")
                          : (IRPlatform::kIsOpenGL ? "GLSL #" : "MSL #") + std::to_string(programs);
        text(detail, kWidth - inset, 211, kMuted, 1, Align::RIGHT);

        const int scale = IRMath::max(1, IRMath::min(width / 900, height / 500));
        const float fit = IRMath::min(float(width) / kWidth, float(height) / kHeight);
        const float factor = IRMath::min(float(scale), fit);
        const int w = static_cast<int>(kWidth * factor);
        const int h = static_cast<int>(kHeight * factor);
#if defined(IR_GRAPHICS_OPENGL)
        const int left = (width - w) / 2;
        const int bottom = (height - h) / 2;

        GLuint texture, framebuffer;
        ENG_API->glCreateTextures(GL_TEXTURE_2D, 1, &texture);
        ENG_API->glTextureStorage2D(texture, 1, GL_RGBA8, kWidth, kHeight);
        ENG_API->glTextureSubImage2D(
            texture,
            0,
            0,
            0,
            kWidth,
            kHeight,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            m_pixels.data()
        );
        ENG_API->glCreateFramebuffers(1, &framebuffer);
        ENG_API->glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture, 0);
        const GLfloat clear[] =
            {kBackground[0] / 255.f, kBackground[1] / 255.f, kBackground[2] / 255.f, 1.f};
        ENG_API->glClearNamedFramebufferfv(0, GL_COLOR, 0, clear);
        ENG_API->glBlitNamedFramebuffer(
            framebuffer,
            0,
            0,
            0,
            kWidth,
            kHeight,
            left,
            bottom + h,
            left + w,
            bottom,
            GL_COLOR_BUFFER_BIT,
            GL_NEAREST
        );
        ENG_API->glDeleteFramebuffers(1, &framebuffer);
        ENG_API->glDeleteTextures(1, &texture);
#else
        showMetalLoadingScreen(
            window.getRawWindow(),
            m_pixels.front().data(),
            kWidth,
            kHeight,
            w,
            h
        );
#endif
        window.swapBuffers();
    }

  private:
    enum class Align { LEFT, CENTER, RIGHT };
    void text(std::string_view line, int x, int baseline, Pixel color, int scale, Align align) {
        if (align != Align::LEFT) {
            int width = 0;
            for (char c : line) {
                if (const auto *glyph = std::as_const(m_font).glyph(c)) {
                    width += glyph->advance_ * scale;
                }
            }
            x -= align == Align::RIGHT ? width : width / 2;
        }
        for (char c : line) {
            const auto *glyph = std::as_const(m_font).glyph(c);
            if (!glyph) {
                continue;
            }
            const auto bitmap = m_font.bitmap(*glyph);
            const int left = x + glyph->bearingX_ * scale;
            const int top = baseline - glyph->bearingY_ * scale;
            for (int y = 0; y < glyph->height_ * scale; ++y) {
                for (int i = 0; i < glyph->width_ * scale; ++i) {
                    if (left + i >= 0 && left + i < kWidth && top + y >= 0 && top + y < kHeight &&
                        bitmap[(y / scale) * glyph->width_ + i / scale]) {
                        m_pixels[(top + y) * kWidth + left + i] = color;
                    }
                }
            }
            x += glyph->advance_ * scale;
        }
    }

    FontStrike m_font;
    std::vector<Pixel> m_pixels = std::vector<Pixel>(kWidth * kHeight, kBackground);
};
} // namespace

struct Startup::State {
    AsyncTextureHandle icon_ = loadImageAsync("data/images/irreden_engine_logo_v6_alpha.png");
    ShaderSources sources_;
    std::unique_ptr<LoadingScreen> screen_;
    Clock::time_point lastDraw_{};
    std::size_t programs_ = 0;
    int progress_ = 0;
};

Startup::Startup()
    : m_timing(IRUtility::envFlagSet("IR_STARTUP_TIMING"))
    , m_state(std::make_unique<State>()) {
    IR_ASSERT(!t_startup, "Only one world can initialize on the render thread");
    t_startup = this;
}

Startup::~Startup() {
    if (t_startup == this) {
        t_startup = nullptr;
    }
}

Startup *Startup::active() {
    return t_startup;
}

void Startup::trace(const char *phase) const {
    if (m_timing) {
        const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - m_started);
        std::fprintf(stderr, "STARTUP %s %.3f ms\n", phase, elapsed.count());
    }
}

void Startup::open(bool visible) {
    trace("window");
    auto icon = m_state->icon_.take();
    GLFWimage image{icon.width_, icon.height_, icon.pixels_.data()};
    IRWindow::getWindow().setWindowIcon(&image);
    if (visible) {
        m_state->screen_ = std::make_unique<LoadingScreen>(icon);
        phase(8, "Allocating voxel canvases");
        trace("loading-screen");
    }
}

void Startup::phase(int progress, std::string_view message) {
    if (m_state && m_state->screen_) {
        m_state->progress_ = IRMath::clamp(progress, m_state->progress_, 100);
        m_state->screen_->show(m_state->progress_, message, m_state->programs_);
        m_state->lastDraw_ = Clock::now();
    }
}

void Startup::pipeline(bool present, std::size_t completed, std::size_t total) {
    if (m_state && m_state->screen_ && total && completed <= total) {
        // Reserve a range for each standard suite. Optional rows change the
        // denominator, and a custom creation may skip or repeat either suite.
        const int progress = present ? 78 + 16 * completed / total : 30 + 48 * completed / total;
        m_state->progress_ = IRMath::clamp(progress, m_state->progress_, 100);
    }
}

ShaderSources &Startup::shaderSources() {
    return m_state->sources_;
}

void Startup::shader(std::string_view file) {
    if (!m_state->screen_) {
        return;
    }
    ++m_state->programs_;
    // Keep fast cache hits from turning into a swap per program. Expensive
    // lighting links still get their own label before entering the driver.
    if (Clock::now() - m_state->lastDraw_ < std::chrono::milliseconds(50) &&
        !file.contains("sun_shadow") && !file.contains("lighting")) {
        return;
    }
    file.remove_prefix(file.find_last_of("/\\") + 1);
    if (auto dot = file.find_last_of('.'); dot != file.npos) {
        file = file.substr(0, dot);
    }
    if (file.size() > 2 && file[1] == '_') {
        file.remove_prefix(2);
    }
    std::string label(file);
    std::replace(label.begin(), label.end(), '_', ' ');
    phase(30, (IRPlatform::kIsOpenGL ? "Linking " : "Compiling ") + label);
}

void Startup::finish() {
    phase(98, "Rendering first frame");
    trace("start");
    if (t_startup == this) {
        t_startup = nullptr;
    }
    m_state.reset();
}

} // namespace IRRender::detail
