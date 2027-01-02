#ifndef STARTUP_H
#define STARTUP_H

#include <chrono>
#include <cstddef>
#include <memory>
#include <string_view>

namespace IRRender::detail {

class ShaderSources;

// Owned by World. The render thread can share sources and report work from
// pipeline constructors until finish() releases the boot-only state.
class Startup {
  public:
    Startup();
    ~Startup();
    Startup(const Startup &) = delete;
    Startup &operator=(const Startup &) = delete;

    static Startup *active();
    void open(bool visible);
    void phase(int progress, std::string_view message);
    void pipeline(bool present, std::size_t completed, std::size_t total);
    void showFailure(std::string_view reason);
    void finish(bool renderFirstFrame = true);
    void trace(const char *phase) const;
    bool timing() const {
        return m_timing;
    }
    void shader(std::string_view file);
    ShaderSources &shaderSources();

  private:
    using Clock = std::chrono::steady_clock;
    struct State;
    Clock::time_point m_started = Clock::now();
    bool m_timing;
    std::unique_ptr<State> m_state;
};

} // namespace IRRender::detail

#endif /* STARTUP_H */
