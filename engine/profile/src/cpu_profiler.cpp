#include <irreden/ir_profile.hpp>

#include <irreden/profile/cpu_profiler.hpp>

namespace IRProfile {

CPUProfiler &CPUProfiler::instance() {
    static CPUProfiler instance;
    return instance;
}

CPUProfiler::CPUProfiler() {
    EASY_PROFILER_ENABLE;
}

CPUProfiler::~CPUProfiler() {
    stopAndDump();
}

std::optional<std::uint32_t> CPUProfiler::stopAndDump() {
    if (m_shutdown) {
        return std::nullopt;
    }
    m_shutdown = true;
    EASY_PROFILER_DISABLE;
    if (!m_enabled) {
        return std::nullopt;
    }
    return profiler::dumpBlocksToFile("profiler_dump.prof");
}

void CPUProfiler::setEnabled(bool enabled) {
    m_enabled = enabled;
    if (m_enabled) {
        EASY_PROFILER_ENABLE;
    } else {
        EASY_PROFILER_DISABLE;
    }
}

bool CPUProfiler::isEnabled() const {
    return m_enabled;
}

void CPUProfiler::shutdown() {
    if (const auto res = stopAndDump()) {
        IRE_LOG_INFO("Dumped profiling blocks, result={}", *res);
    }
}

void CPUProfiler::mainThread() {
    if (!m_enabled) {
        return;
    }
    EASY_MAIN_THREAD;
}

} // namespace IRProfile
