#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace cramberry {

enum class Day { Mon, Tue, Wed, Thu, Fri, Sat, Sun };

constexpr int kMinutesPerDay = 24 * 60;

// Minutes since midnight, e.g. hm(18, 30) == 6:30 PM.
constexpr int hm(int hour, int minute = 0) { return hour * 60 + minute; }

// A weekly time slot such as "Tue 6:00 PM-7:30 PM". start/end are minutes since midnight.
struct TimeRange {
    Day day{};
    int start = 0;
    int end = 0;

    int length() const { return end - start; }
    // Starts no earlier than midnight, ends by the next midnight (24:00), and has a length.
    bool isValid() const { return start >= 0 && end <= kMinutesPerDay && start < end; }
    bool contains(const TimeRange& other) const {
        return day == other.day && start <= other.start && other.end <= end;
    }
    bool overlaps(const TimeRange& other) const {
        return day == other.day && start < other.end && other.start < end;
    }
    bool operator==(const TimeRange&) const = default;
};

inline std::string dayName(Day day) {
    static const char* const names[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    return names[static_cast<int>(day)];
}

inline std::string clock12(int minutesSinceMidnight) {
    const int hour = minutesSinceMidnight / 60;
    const int minute = minutesSinceMidnight % 60;
    const int hour12 = hour % 12 == 0 ? 12 : hour % 12;
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d %s", hour12, minute, hour < 12 ? "AM" : "PM");
    return buf;
}

inline std::string toString(const TimeRange& range) {
    return dayName(range.day) + " " + clock12(range.start) + "-" + clock12(range.end);
}

// Absolute point in time: minutes since the Unix epoch (UTC).
using Timestamp = std::int64_t;

inline Timestamp makeTimestamp(int year, unsigned month, unsigned day, int hour, int minute) {
    using namespace std::chrono;
    const sys_days date = year_month_day{std::chrono::year{year}, std::chrono::month{month},
                                         std::chrono::day{day}};
    return duration_cast<minutes>(date.time_since_epoch()).count() + hm(hour, minute);
}

// "2026-11-21 12:10 UTC"
inline std::string formatTimestamp(Timestamp t) {
    using namespace std::chrono;
    const sys_time<minutes> tp{minutes{t}};
    const sys_days date = floor<days>(tp);
    const year_month_day ymd{date};
    const auto sinceMidnight = (tp - date).count();
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u %02d:%02d UTC", static_cast<int>(ymd.year()),
                  static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()),
                  static_cast<int>(sinceMidnight / 60), static_cast<int>(sinceMidnight % 60));
    return buf;
}

struct LocalDate {
    int year = 1970;
    unsigned month = 1;
    unsigned day = 1;

    bool isValid() const {
        return std::chrono::year_month_day{std::chrono::year{year}, std::chrono::month{month},
                                           std::chrono::day{day}}
            .ok();
    }
    bool operator==(const LocalDate&) const = default;
};

// The student's wall clock: the one place a task's UTC time becomes what the student reads
// ("Fri Dec 4, 11:59 PM") and a local date and time they typed becomes UTC.
struct LocalClock {
    int utcOffsetMinutes = 0;

    // Local date + minutes since local midnight -> UTC.
    Timestamp toUtc(LocalDate date, int minute) const {
        return makeTimestamp(date.year, date.month, date.day, 0, 0) + minute - utcOffsetMinutes;
    }
    LocalDate dateOf(Timestamp utc) const {
        using namespace std::chrono;
        const year_month_day ymd{floor<days>(sys_time<minutes>{minutes{utc + utcOffsetMinutes}})};
        return {static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                static_cast<unsigned>(ymd.day())};
    }
    Day weekdayOf(Timestamp utc) const {
        using namespace std::chrono;
        const weekday wd{floor<days>(sys_time<minutes>{minutes{utc + utcOffsetMinutes}})};
        return static_cast<Day>(wd.iso_encoding() - 1);
    }
    int minuteOf(Timestamp utc) const {
        const Timestamp local = utc + utcOffsetMinutes;
        return static_cast<int>(((local % kMinutesPerDay) + kMinutesPerDay) % kMinutesPerDay);
    }
    // "Fri Dec 4"
    std::string formatDate(Timestamp utc) const {
        static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const LocalDate date = dateOf(utc);
        return dayName(weekdayOf(utc)) + " " + months[date.month - 1] + " " + std::to_string(date.day);
    }
    // "Fri Dec 4, 11:59 PM"
    std::string format(Timestamp utc) const { return formatDate(utc) + ", " + clock12(minuteOf(utc)); }
};

}  // namespace cramberry
