#ifndef UTF8_H
#define UTF8_H

#include <cstddef>
#include <string_view>

namespace IRRender {

char32_t decodeUtf8(std::string_view text, std::size_t &index);

} // namespace IRRender

#endif /* UTF8_H */
