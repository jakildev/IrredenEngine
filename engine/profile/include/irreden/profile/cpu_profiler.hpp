#ifndef CPU_PROFILER_H
#define CPU_PROFILER_H

#include <easy/profiler.h>

#include <cstdint>
#include <optional>

namespace IRProfile {
class CPUProfiler {
  public:
    ~CPUProfiler();
    static CPUProfiler &instance();
    void setEnabled(bool enabled);
    bool isEnabled() const;
    void mainThread();
    void shutdown();
  private:
    CPUProfiler();
    // Stops the profiler and dumps its blocks once; nullopt when already
    // stopped or disabled. Never logs, so the destructor can call it during
    // static destruction.
    std::optional<std::uint32_t> stopAndDump();
    bool m_enabled = true;
    bool m_shutdown = false;
};

} // namespace IRProfile

#endif /* CPU_PROFILER_H */
