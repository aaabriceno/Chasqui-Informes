#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace informes {

enum class TimeUnit { Seconds, Milliseconds, Microseconds, Nanoseconds };

// Acepta "s", "ms", "us", "ns" (y "µs").
std::optional<TimeUnit> parse_time_unit(std::string_view text);
std::string time_unit_name(TimeUnit unit);
double seconds_to_unit(double seconds, TimeUnit unit);
double unit_to_seconds(double value, TimeUnit unit);

} // namespace informes
