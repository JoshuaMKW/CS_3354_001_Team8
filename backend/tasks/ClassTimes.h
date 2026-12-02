#pragma once

// Course class times as every surface shows them: the planner's blocked time and its overlap
// messages, the calendars, the .ics export and a shared schedule. They all come from
// classTimes(), the only place that knows the label wording.

#include <optional>
#include <string>
#include <vector>

#include "tasks/Task.h"

namespace cramberry {

struct ClassTime {
    std::string courseId;
    std::string label;  // "CS 3354 lecture", "Calculus study time"
    MeetingKind kind = MeetingKind::Lecture;
    TimeRange time;     // weekly, in the student's local time

    bool operator==(const ClassTime&) const = default;
};

// Every meeting of every course, labelled with the course code (or name when there is no code)
// and its kind, sorted by day, start, end, then course.
std::vector<ClassTime> classTimes(const std::vector<Course>& courses);

// Why `meetings` can't be saved as the class times of course `courseId` (empty for a new
// course), or nothing. No two of a student's class times may overlap, whatever their kind,
// within the course or against `courses` (the student's courses; the stored copy of
// `courseId` is skipped), and none may overlap the student's `personalTime`. Back-to-back
// times are fine.
std::optional<std::string> classTimeClash(const std::vector<CourseMeeting>& meetings,
                                          const std::string& courseId,
                                          const std::vector<Course>& courses,
                                          const std::vector<TimeRange>& personalTime);

// Why `personalTime` can't be saved next to the class times of `courses`, or nothing.
// Back-to-back times are fine.
std::optional<std::string> personalTimeClash(const std::vector<TimeRange>& personalTime,
                                             const std::vector<Course>& courses);

}  // namespace cramberry
