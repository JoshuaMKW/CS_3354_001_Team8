#pragma once

#include <string>
#include <vector>

#include "agent/Planning.h"
#include "common/Outcome.h"
#include "schedule/Schedule.h"
#include "settings/SettingsRepository.h"
#include "tasks/ClassTimes.h"
#include "tasks/Task.h"
#include "user/User.h"

namespace cramberry {

// SOW "Student Dashboard": upcoming work, priorities and the generated plan.
struct Dashboard {
    Student student;
    PlanningWeek week;
    Day today = Day::Mon;
    bool hasPreferences = false;
    std::vector<StudyBlock> todaysBlocks;
    std::vector<StudyBlock> schedule;
    std::vector<ClassTime> classes;  // the whole week
    std::vector<Task> upcoming;  // unfinished, due in the next 14 days, highest priority first
    std::vector<Task> overdue;   // shown as overdue on Home
    int notStarted = 0;
    int inProgress = 0;
    int completedThisWeek = 0;
};

struct BlockMove {
    std::string assignmentId;
    TimeRange from;
    TimeRange to;
    std::string title;  // empty keeps the current title
};

struct BlockRef {
    std::string assignmentId;
    TimeRange time;
};

// UC-4 View Schedule, UC-6 Modify AI Schedule, UC-8 Export Schedule.
class ScheduleController {
public:
    ScheduleController(IScheduleRepository& schedules, const ISettingsRepository& settings,
                       const ITaskRepository& tasks, const IUserRepository& users)
        : schedules_(schedules), settings_(settings), tasks_(tasks), users_(users) {}

    Outcome<PlanningWeek> week(const std::string& studentId, Timestamp now) const;
    std::vector<StudyBlock> current(const std::string& studentId) const;
    // Moves one block; the result must still follow every study preference.
    Outcome<std::vector<StudyBlock>> moveBlock(const std::string& studentId, const BlockMove& move,
                                               Timestamp now);
    // Up to `count` times this week the block could move to instead, nearest to `wanted` first:
    // the block's length, still ahead of `now`, not where it is now, and each one passing
    // exactly the checks moveBlock makes.
    std::vector<TimeRange> openTimes(const std::string& studentId, const BlockRef& block, const TimeRange& wanted,
                                     Timestamp now, std::size_t count) const;
    // Removes one block. Fewer study blocks can't break a preference, so nothing is re-checked.
    Outcome<std::vector<StudyBlock>> removeBlock(const std::string& studentId, const BlockRef& block);
    void clear(const std::string& studentId);
    // This week's class times, for GET /api/schedule (`classes`).
    std::vector<ClassTime> classTimes(const std::string& studentId) const;
    // iCalendar (RFC 5545) with this week's class times, study blocks and upcoming deadlines.
    Outcome<std::string> exportIcs(const std::string& studentId, Timestamp now) const;
    Outcome<Dashboard> dashboard(const std::string& studentId, Timestamp now) const;

private:
    // What a moved block is checked against.
    struct MoveRules {
        StudyPreferences prefs;
        std::vector<Assignment> assignments;
        PlanningWeek week;
    };
    Outcome<MoveRules> moveRules(const std::string& studentId, const std::vector<StudyBlock>& blocks,
                                 Timestamp now) const;

    IScheduleRepository& schedules_;
    const ISettingsRepository& settings_;
    const ITaskRepository& tasks_;
    const IUserRepository& users_;
};

}  // namespace cramberry
