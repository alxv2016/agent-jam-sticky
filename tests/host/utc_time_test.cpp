// Host test of the RTC's calendar as UTC seconds (components/devices/include/utc_time.h): the RTC keeps UTC, newlib has no timegm(),
// so the deck turns the reading back into seconds itself — checked against Python's calendar.timegm on the epoch, a leap day, the
// century's last minute and kKnownAfter's own instant (STICKY_AGENT_DECK §11).
// Build and run: bash tests/host/run.sh utc_time

#include <cstdio>
#include <ctime>
#include <string>

#include "utc_time.h"

namespace {

int s_failures = 0;
int s_checks = 0;

void Check(bool ok, const std::string &what)
{
    ++s_checks;
    if (!ok) {
        ++s_failures;
        std::printf("FAIL  %s\n", what.c_str());
    }
}

std::tm Utc(int year, int month, int day, int hour, int minute, int second)
{
    std::tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    return t;
}

}  // namespace

int main()
{
    using devices::UtcSeconds;
    Check(UtcSeconds(Utc(1970, 1, 1, 0, 0, 0)) == 0, "the epoch is 0");
    Check(UtcSeconds(Utc(2000, 3, 1, 0, 0, 0)) == 951868800, "the day after 2000's leap day");
    Check(UtcSeconds(Utc(2024, 2, 29, 23, 59, 59)) == 1709251199, "a leap day's last second");
    Check(UtcSeconds(Utc(2026, 11, 26, 22, 10, 0)) == 1795731000, "a minute of this year");
    Check(UtcSeconds(Utc(2099, 12, 31, 23, 59, 0)) == 4102444740, "the last minute the PCF8563's century holds");
    Check(UtcSeconds(Utc(2023, 11, 14, 22, 13, 20)) == devices::kKnownAfter, "kKnownAfter is 2023-11-14 22:13:20 UTC");
    Check(UtcSeconds(Utc(2001, 1, 4, 17, 22, 0)) < devices::kKnownAfter, "a never-set RTC's January date is before kKnownAfter: unknown");
    std::printf("%d checks, %d failed\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
