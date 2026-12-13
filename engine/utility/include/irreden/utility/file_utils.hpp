#ifndef IR_UTILITY_FILE_UTILS_H
#define IR_UTILITY_FILE_UTILS_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace IRUtility {

std::optional<std::string> readFile(const std::filesystem::path &path);
std::string readFileAsString(const std::string &filepath);

std::string
replaceFile(const std::filesystem::path &temporary, const std::filesystem::path &target);
std::string writeFileAtomic(const std::filesystem::path &path, std::span<const std::uint8_t> bytes);
std::string writeFileAtomic(const std::filesystem::path &path, std::string_view text);

} // namespace IRUtility

#endif /* IR_UTILITY_FILE_UTILS_H */
