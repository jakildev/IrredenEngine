#ifndef IR_TEST_SCOPED_TEMP_DIR_H
#define IR_TEST_SCOPED_TEMP_DIR_H

// PURPOSE: A uniquely named directory under a chosen parent, created on
//   construction and removed on destruction, so two test processes (two
//   worktrees running the suite on one host, or two ctest jobs) never share or
//   delete each other's files. The name is `ir-<label>-<pid>-<stamp>-<n>`.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace IRTest {

class ScopedTempDir {
  public:
    /// @p label names the directory for whoever inspects a leftover; keep it
    /// to filename-safe characters.
    explicit ScopedTempDir(
        const std::string &label = "test",
        const std::filesystem::path &parent = std::filesystem::temp_directory_path()
    )
        : m_path(parent / uniqueName(label)) {
        std::filesystem::create_directories(m_path);
    }

    ~ScopedTempDir() {
        std::error_code error;
        std::filesystem::remove_all(m_path, error);
    }

    ScopedTempDir(const ScopedTempDir &) = delete;
    ScopedTempDir &operator=(const ScopedTempDir &) = delete;

    const std::filesystem::path &path() const {
        return m_path;
    }

    /// The path of @p relative inside this directory (nothing is created).
    std::filesystem::path operator/(const std::filesystem::path &relative) const {
        return m_path / relative;
    }

    /// Writes @p text to @p relative, creating parent directories; returns the
    /// full path.
    std::filesystem::path
    write(const std::filesystem::path &relative, const std::string &text) const {
        const std::filesystem::path full = m_path / relative;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream output(full, std::ios::binary);
        output << text;
        return full;
    }

    /// Contents of @p relative, or an empty string when it cannot be opened.
    std::string read(const std::filesystem::path &relative) const {
        std::ifstream input(m_path / relative, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    }

  private:
    static std::string uniqueName(const std::string &label) {
        static std::atomic<std::uint64_t> counter{0};
#if defined(_WIN32)
        const auto pid = static_cast<long long>(_getpid());
#else
        const auto pid = static_cast<long long>(::getpid());
#endif
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        std::ostringstream name;
        name << "ir-" << label << "-" << pid << "-" << stamp << "-" << counter.fetch_add(1);
        return name.str();
    }

    std::filesystem::path m_path;
};

} // namespace IRTest

#endif /* IR_TEST_SCOPED_TEMP_DIR_H */
