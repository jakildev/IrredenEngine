#ifndef IR_LAUNCHER_FORMAT_TIME_HPP
#define IR_LAUNCHER_FORMAT_TIME_HPP

#include <chrono>
#include <string>

#include <fmt/format.h>

namespace IRLauncher {

/// @p seconds since the Unix epoch as `YYYY-MM-DD HH:MM UTC`, or `?` when it
/// is not a positive time.
inline std::string formatTime(double seconds) {
    if (!(seconds > 0.0)) {
        return "?";
    }
    using namespace std::chrono;
    const sys_seconds point{std::chrono::seconds{static_cast<long long>(seconds)}};
    const sys_days day = floor<days>(point);
    const year_month_day date{day};
    const hh_mm_ss time{point - day};
    return fmt::format(
        "{:04}-{:02}-{:02} {:02}:{:02} UTC",
        static_cast<int>(date.year()),
        static_cast<unsigned>(date.month()),
        static_cast<unsigned>(date.day()),
        time.hours().count(),
        time.minutes().count()
    );
}

} // namespace IRLauncher

#endif /* IR_LAUNCHER_FORMAT_TIME_HPP */
