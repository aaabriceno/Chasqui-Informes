#include "informes/units.hpp"

namespace informes {

std::optional<TimeUnit> parse_time_unit(std::string_view t) {
    if (t == "s") return TimeUnit::Seconds;
    if (t == "ms") return TimeUnit::Milliseconds;
    if (t == "us" || t == "\xC2\xB5s") return TimeUnit::Microseconds;
    if (t == "ns") return TimeUnit::Nanoseconds;
    return std::nullopt;
}

std::string time_unit_name(TimeUnit u) {
    switch (u) {
    case TimeUnit::Seconds: return "s";
    case TimeUnit::Milliseconds: return "ms";
    case TimeUnit::Microseconds: return "us";
    case TimeUnit::Nanoseconds: return "ns";
    }
    return "s";
}

static double factor(TimeUnit u) {
    switch (u) {
    case TimeUnit::Seconds: return 1.0;
    case TimeUnit::Milliseconds: return 1e3;
    case TimeUnit::Microseconds: return 1e6;
    case TimeUnit::Nanoseconds: return 1e9;
    }
    return 1.0;
}

double seconds_to_unit(double s, TimeUnit u) { return s * factor(u); }
double unit_to_seconds(double v, TimeUnit u) { return v / factor(u); }

} // namespace informes
