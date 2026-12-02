#include "tasks/ClassTimes.h"

#include <algorithm>
#include <tuple>

namespace cramberry {

namespace {

std::string label(const Course& course, MeetingKind kind) {
    return (course.code.empty() ? course.name : course.code) +
           (kind == MeetingKind::Lecture ? " lecture" : " study time");
}

// Time the student has already given to something, named the way overlap messages name it.
struct TakenTime {
    std::string label;  // "CS 3354 lecture", "personal time"
    TimeRange time;
};

std::vector<TakenTime> taken(const std::vector<Course>& courses) {
    std::vector<TakenTime> out;
    for (const auto& c : classTimes(courses)) out.push_back({c.label, c.time});
    return out;
}

// "<what> <range> overlaps <label> <range>" for the first of `wanted` that overlaps `busy`.
std::optional<std::string> firstOverlap(const std::string& what, const std::vector<TimeRange>& wanted,
                                        const std::vector<TakenTime>& busy) {
    for (const auto& w : wanted) {
        for (const auto& b : busy) {
            if (w.overlaps(b.time)) {
                return what + toString(w) + " overlaps " + b.label + " " + toString(b.time);
            }
        }
    }
    return std::nullopt;
}

}  // namespace

std::vector<ClassTime> classTimes(const std::vector<Course>& courses) {
    std::vector<ClassTime> out;
    for (const auto& course : courses) {
        for (const auto& m : course.meetings) out.push_back({course.id, label(course, m.kind), m.kind, m.time});
    }
    std::sort(out.begin(), out.end(), [](const ClassTime& a, const ClassTime& b) {
        return std::tie(a.time.day, a.time.start, a.time.end, a.courseId) <
               std::tie(b.time.day, b.time.start, b.time.end, b.courseId);
    });
    return out;
}

std::optional<std::string> classTimeClash(const std::vector<CourseMeeting>& meetings,
                                          const std::string& courseId,
                                          const std::vector<Course>& courses,
                                          const std::vector<TimeRange>& personalTime) {
    for (std::size_t i = 0; i < meetings.size(); ++i) {
        for (std::size_t j = i + 1; j < meetings.size(); ++j) {
            if (meetings[i].time.overlaps(meetings[j].time)) {
                return toString(meetings[i].time) + " overlaps another class time in this course (" +
                       toString(meetings[j].time) + ")";
            }
        }
    }
    std::vector<Course> others;
    std::copy_if(courses.begin(), courses.end(), std::back_inserter(others),
                 [&](const Course& c) { return courseId.empty() || c.id != courseId; });
    auto busy = taken(others);
    for (const auto& p : personalTime) busy.push_back({"personal time", p});
    std::vector<TimeRange> wanted;
    for (const auto& m : meetings) wanted.push_back(m.time);
    return firstOverlap("", wanted, busy);
}

std::optional<std::string> personalTimeClash(const std::vector<TimeRange>& personalTime,
                                             const std::vector<Course>& courses) {
    return firstOverlap("Personal time ", personalTime, taken(courses));
}

}  // namespace cramberry
