#include "tasks/ClassTimes.h"

#include <algorithm>
#include <tuple>

namespace cramberry {

namespace {

std::string label(const Course& course, MeetingKind kind) {
    return (course.code.empty() ? course.name : course.code) +
           (kind == MeetingKind::Lecture ? " lecture" : " study time");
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
                                          const std::vector<Course>& courses) {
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
    const auto taken = classTimes(others);
    for (const auto& m : meetings) {
        for (const auto& t : taken) {
            if (m.time.overlaps(t.time)) {
                return toString(m.time) + " overlaps " + t.label + " " + toString(t.time);
            }
        }
    }
    return std::nullopt;
}

}  // namespace cramberry
