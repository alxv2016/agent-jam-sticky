// The RTC's time as UTC seconds, with no ESP-IDF in it, so the host tests build it: the PCF8563 keeps UTC (STICKY_HARDWARE_SPECS
// §4; STICKY_AGENT_DECK §11), and newlib has no timegm() to turn its calendar reading back into seconds.

#pragma once

#include <cstdint>
#include <ctime>

namespace devices {

// A time before this is no time at all: the system's own from power-on, before the RTC or the person set it (2023-11-14).
inline constexpr time_t kKnownAfter = 1700000000;

// Days from 1970-01-01 to the civil date (Howard Hinnant's days_from_civil), any year of the proleptic Gregorian calendar.
constexpr int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2 ? 1 : 0;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const auto yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// A UTC calendar reading as seconds since 1970, as timegm() would give: tm_year from 1900, tm_mon from 0.
constexpr time_t UtcSeconds(const std::tm &t)
{
    const int64_t days = DaysFromCivil(1900 + static_cast<int64_t>(t.tm_year), static_cast<unsigned>(t.tm_mon + 1),
                                       static_cast<unsigned>(t.tm_mday));
    return static_cast<time_t>(days * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec);
}

}  // namespace devices
