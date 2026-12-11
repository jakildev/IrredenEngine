#include <irreden/world/run_verdict.hpp>

#include <irreden/ir_profile.hpp>

#include <algorithm>
#include <utility>

namespace IREngine {

void RunVerdict::fail(std::string reason) {
    IR_ASSERT(!reason.empty(), "A run failure reason must not be empty");
    m_touched = true;
    if (failed()) {
        IRE_LOG_DEBUG(
            "Ignoring later run failure reason '{}' because '{}' was recorded first",
            reason,
            m_failureReason
        );
        return;
    }
    m_failureReason = std::move(reason);
    IRE_LOG_ERROR("[run-verdict] FAIL reason={}", m_failureReason);
}

bool RunVerdict::expect(std::string name) {
    IR_ASSERT(!name.empty(), "A run check name must not be empty");
    m_touched = true;
    if (std::ranges::find(m_armedChecks, name) != m_armedChecks.end()) {
        return false;
    }
    m_armedChecks.push_back(std::move(name));
    return true;
}

bool RunVerdict::pass(std::string_view name) {
    const auto check = std::ranges::find(m_armedChecks, name);
    if (check == m_armedChecks.end()) {
        return false;
    }
    m_touched = true;
    m_armedChecks.erase(check);
    return true;
}

void RunVerdict::finish() {
    m_touched = true;
}

int RunVerdict::finalize() {
    if (m_finalized) {
        return exitStatus();
    }
    for (const std::string &name : m_armedChecks) {
        fail("unresolved check: " + name);
    }
    m_armedChecks.clear();
    if (m_touched && !failed()) {
        IRE_LOG_INFO("[run-verdict] PASS");
    }
    m_finalized = true;
    return exitStatus();
}

} // namespace IREngine
