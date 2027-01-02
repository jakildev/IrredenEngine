#ifndef STARTUP_FAILURE_H
#define STARTUP_FAILURE_H

#include <cstddef>
#include <string_view>
#include <vector>

namespace IRRender::detail {

std::vector<std::string_view> startupFailureLines(std::string_view reason, std::size_t columns);

} // namespace IRRender::detail

#endif /* STARTUP_FAILURE_H */
