#ifndef RUN_VERDICT_H
#define RUN_VERDICT_H

#include <string>
#include <string_view>
#include <vector>

namespace IREngine {

enum class ScriptErrorPolicy : int {
    LOG = 0,
    FAIL_RUN = 1,
    FAIL_LOAD = 2,
};

class RunVerdict {
  public:
    void fail(std::string reason);
    bool expect(std::string name);
    bool pass(std::string_view name);
    void finish();
    int finalize();

    bool failed() const {
        return !m_failureReason.empty();
    }
    int exitStatus() const {
        return failed() ? 1 : 0;
    }
    const std::string &failureReason() const {
        return m_failureReason;
    }

  private:
    std::string m_failureReason;
    std::vector<std::string> m_armedChecks;
    bool m_touched = false;
    bool m_finalized = false;
};

} // namespace IREngine

#endif /* RUN_VERDICT_H */
