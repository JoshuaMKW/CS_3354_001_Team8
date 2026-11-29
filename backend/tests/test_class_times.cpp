// Course class times: weekly lecture meetings and fixed study time per course. They show on
// the calendar as fixed blocks and every plan and edit has to leave them free.

#include <gmock/gmock.h>

#include <chrono>
#include <filesystem>
#include <thread>

#include "agent/AgentController.h"
#include "common/Json.h"
#include "schedule/ScheduleController.h"
#include "tests/ApiFixture.h"

namespace cramberry {
namespace {

using namespace cramberry::testing;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;

const CourseMeeting kMonLecture{{Day::Mon, hm(16), hm(17, 15)}, MeetingKind::Lecture};
const CourseMeeting kWedLecture{{Day::Wed, hm(16), hm(17, 15)}, MeetingKind::Lecture};
const CourseMeeting kThuStudy{{Day::Thu, hm(16), hm(21)}, MeetingKind::Study};

void expectClearOf(const std::vector<StudyBlock>& blocks, const std::vector<CourseMeeting>& meetings) {
    for (const auto& b : blocks) {
        for (const auto& m : meetings) {
            EXPECT_FALSE(b.time.overlaps(m.time)) << toString(b.time) << " overlaps " << toString(m.time);
        }
    }
}

// ---------------------------------------------------------------- JSON and validation

TEST(ClassTimesJson, RoundTripAndReportBadFields) {
    std::string error;
    const auto parsed = json::parse(
        R"([{"day":"Mon","start":"10:00","end":"11:15","kind":"lecture"},
            {"day":"Thu","start":"14:00","end":"16:00","kind":"study"}])");
    ASSERT_TRUE(parsed);
    const auto meetings = json::meetingsFromJson(*parsed, error);
    ASSERT_TRUE(meetings) << error;
    EXPECT_THAT(*meetings, ElementsAre(CourseMeeting{{Day::Mon, hm(10), hm(11, 15)}, MeetingKind::Lecture},
                                       CourseMeeting{{Day::Thu, hm(14), hm(16)}, MeetingKind::Study}));
    EXPECT_EQ(json::meetingsFromJson(json::toJson(*meetings), error), meetings);

    EXPECT_FALSE(json::meetingsFromJson(*json::parse(R"({"day":"Mon"})"), error));
    EXPECT_EQ(error, "meetings must be a list");
    EXPECT_FALSE(json::meetingsFromJson(
        *json::parse(R"([{"day":"Funday","start":"10:00","end":"11:00","kind":"lecture"}])"), error));
    EXPECT_EQ(error, "meetings: day must be one of Mon, Tue, Wed, Thu, Fri, Sat, Sun");
    EXPECT_FALSE(json::meetingsFromJson(
        *json::parse(R"([{"day":"Mon","start":"10:00","end":"11:00","kind":"lab"}])"), error));
    EXPECT_EQ(error, "meetings: kind must be lecture or study");
    EXPECT_FALSE(json::meetingsFromJson(*json::parse(R"([{"day":"Mon","start":"10:00","kind":"study"}])"), error));
    EXPECT_THAT(error, HasSubstr("day, start and end"));
}

class ClassTimes : public ApiFixture {
protected:
    std::string alice = addStudent("alice@utd.edu");
    std::string bob = addStudent("bob@utd.edu");

    Course addCourse(const std::string& studentId, std::vector<CourseMeeting> meetings) {
        auto course = tasks.createCourse(studentId, {"Software Engineering", "CS 3354", "Fall 2026", meetings});
        EXPECT_TRUE(course.ok()) << (course.ok() ? "" : course.error().message);
        return course.value();
    }
};

TEST_F(ClassTimes, RangesMustEndAfterTheyStart) {
    const CourseMeeting backwards{{Day::Mon, hm(11, 15), hm(10)}, MeetingKind::Lecture};
    const auto created = tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {backwards}});
    ASSERT_FALSE(created.ok());
    EXPECT_EQ(created.error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(created.error().message, "Class time must end after it starts");

    const auto course = addCourse(alice, {kMonLecture});
    const auto updated = tasks.updateCourse(alice, course.id, {course.name, course.code, course.term, {backwards}});
    EXPECT_EQ(updated.error().code, ErrorCode::InvalidInput);
    EXPECT_THAT(tasks.listCourses(alice).at(0).meetings, ElementsAre(kMonLecture)) << "a rejected edit saves nothing";

    const CourseMeeting toMidnight{{Day::Fri, hm(22), kMinutesPerDay}, MeetingKind::Study};
    EXPECT_TRUE(tasks.updateCourse(alice, course.id, {course.name, course.code, course.term, {toMidnight}}).ok());
}

TEST_F(ClassTimes, AreStoredWithTheCourse) {
    const auto course = addCourse(alice, {kMonLecture, kThuStudy});
    EXPECT_THAT(tasks.listCourses(alice).at(0).meetings, ElementsAre(kMonLecture, kThuStudy));
    EXPECT_THAT(taskRepo.findCourse(alice, course.id)->meetings, ElementsAre(kMonLecture, kThuStudy));
    EXPECT_THAT(tasks.listCourses(bob), IsEmpty());

    ASSERT_TRUE(tasks.updateCourse(alice, course.id, {course.name, course.code, course.term, {kWedLecture}}).ok());
    EXPECT_THAT(tasks.listCourses(alice).at(0).meetings, ElementsAre(kWedLecture));
}

// A database made before class times existed gets the column, and opening it again is harmless.
TEST(ClassTimesMigration, AddsTheColumnToAnExistingCoursesTable) {
    const auto path = (std::filesystem::temp_directory_path() / "cramberry-class-times-migration.db").string();
    std::filesystem::remove(path);
    data::DatabaseConfig config;
    config.sqlitePath = path;
    // Each connection stays open until the test ends. Drogon closes a SQLite client on its
    // own thread, and closing one and reopening the file right away crashed now and then.
    std::vector<std::shared_ptr<data::Database>> connections;
    {
        const auto& db = connections.emplace_back(data::Database::open(config));
        db->exec("ALTER TABLE courses DROP COLUMN meetings");
        db->exec("INSERT INTO students (id, name, email, password_hash, created_at) VALUES ('s1', 'A', 'a@utd.edu', 'x', 0)");
        db->exec("INSERT INTO courses (id, student_id, name, code, term) VALUES ('c1', 's1', 'Algorithms', 'CS 4349', '')");
    }
    for (int open = 0; open < 2; ++open) {
        const auto& db = connections.emplace_back(data::Database::open(config));
        SqlTaskRepository repo(*db);
        const auto course = repo.findCourse("s1", "c1");
        ASSERT_TRUE(course);
        EXPECT_EQ(course->name, "Algorithms");
        if (open == 0) {
            EXPECT_THAT(course->meetings, IsEmpty());
            auto withMeetings = *course;
            withMeetings.meetings = {kMonLecture};
            repo.saveCourse(withMeetings);
        } else {
            EXPECT_THAT(course->meetings, ElementsAre(kMonLecture));
        }
    }
    connections.clear();
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------- planning around class time

class ClassTimePlanning : public ClassTimes {
protected:
    class ScriptedAi : public IAiClient {
    public:
        std::vector<StudyBlock> reply;
        std::vector<StudyBlock> proposeSchedule(const StudyPreferences&, const std::vector<Assignment>&) override {
            return reply;
        }
    };

    ScriptedAi ai;
    AgentController withAi{users, taskRepo, settings, schedules, agentRuns, &ai, nullptr};
    AgentController localOnly{users, taskRepo, settings, schedules, agentRuns, nullptr, nullptr};
    ScheduleController editor{schedules, settings, taskRepo, users};
};

TEST_F(ClassTimePlanning, LocalPlannerNeverPlacesABlockInClassTime) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));  // Mon-Fri 16:00-21:00
    const std::vector<CourseMeeting> meetings = {kMonLecture, kWedLecture, kThuStudy};
    addCourse(alice, meetings);
    addTask(alice, "Project report", kNow + 5 * kDay, 6 * 60);
    addTask(alice, "Exam review", kNow + 3 * kDay, 4 * 60);

    const auto plan = localOnly.generate(alice, std::nullopt, kNow);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().engine, "local");
    ASSERT_FALSE(plan.value().blocks.empty());
    expectClearOf(plan.value().blocks, meetings);
    expectClearOf(schedules.getActiveStudyItems(alice), meetings);

    // The evening right after Monday's lecture is still used.
    EXPECT_THAT(plan.value().blocks,
                Contains(::testing::Field(&StudyBlock::time, ::testing::Field(&TimeRange::day, Day::Mon))));
    EXPECT_THAT(settings.find(alice)->personalTime, IsEmpty()) << "class times are never written into preferences";
}

TEST_F(ClassTimePlanning, AiPlanThatOverlapsClassTimeIsRejected) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(alice, {kMonLecture});
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay, 60);
    ai.reply = {{"Essay", essay.id, {Day::Mon, hm(16, 30), hm(17, 30)}}};  // during the lecture

    const auto plan = withAi.generate(alice, std::nullopt, kNow);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().engine, "local") << "the AI's answer is not saved";
    EXPECT_THAT(plan.value().warnings, Contains(HasSubstr("overlaps CS 3354 lecture Mon 4:00 PM-5:15 PM")));
    expectClearOf(schedules.getActiveStudyItems(alice), {kMonLecture});

    // Without the course the same AI answer is fine, so the class time is what rejected it.
    ASSERT_TRUE(tasks.deleteCourse(alice, tasks.listCourses(alice).at(0).id).ok());
    const auto again = withAi.generate(alice, std::nullopt, kNow);
    ASSERT_TRUE(again.ok());
    EXPECT_EQ(again.value().engine, "gemini");
}

TEST_F(ClassTimePlanning, BlocksCannotBeMovedOntoClassTime) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(alice, {kWedLecture});
    const auto essay = addTask(alice, "Essay", kNow + 4 * kDay, 60);
    const TimeRange monday{Day::Mon, hm(18), hm(19)};
    schedules.replace(alice, {{"Essay", essay.id, monday}});

    const auto onLecture = editor.moveBlock(alice, {essay.id, monday, {Day::Wed, hm(17), hm(18)}, ""}, kNow);
    ASSERT_FALSE(onLecture.ok());
    EXPECT_EQ(onLecture.error().code, ErrorCode::Unprocessable);
    EXPECT_THAT(onLecture.error().details, Contains(HasSubstr("overlaps CS 3354 lecture")));
    EXPECT_THAT(onLecture.error().details, Not(Contains(HasSubstr("personal time"))));
    EXPECT_EQ(schedules.getActiveStudyItems(alice).at(0).time, monday);

    const auto afterLecture = editor.moveBlock(alice, {essay.id, monday, {Day::Wed, hm(17, 30), hm(18, 30)}, ""}, kNow);
    EXPECT_TRUE(afterLecture.ok()) << afterLecture.error().message;
}

TEST_F(ClassTimePlanning, OverlapsNameTheKindOfClassTimeAndKeepPersonalTimeWording) {
    auto prefs = weekdayEvenings();
    prefs.personalTime = {{Day::Tue, hm(18), hm(19)}};
    ASSERT_TRUE(settings.save(alice, prefs));
    taskRepo.saveCourse({"c-math", alice, "Calculus", "", "", {kThuStudy}});  // no code: use the name
    const auto essay = addTask(alice, "Essay", kNow + 4 * kDay, 60);
    const TimeRange monday{Day::Mon, hm(18), hm(19)};
    schedules.replace(alice, {{"Essay", essay.id, monday}});

    const auto onStudy = editor.moveBlock(alice, {essay.id, monday, {Day::Thu, hm(17), hm(18)}, ""}, kNow);
    ASSERT_FALSE(onStudy.ok());
    EXPECT_THAT(onStudy.error().details, Contains(HasSubstr("overlaps Calculus study time")));

    const auto onPersonal = editor.moveBlock(alice, {essay.id, monday, {Day::Tue, hm(18), hm(19)}, ""}, kNow);
    ASSERT_FALSE(onPersonal.ok());
    EXPECT_THAT(onPersonal.error().details, Contains(HasSubstr("overlaps personal time")));
}

TEST_F(ClassTimePlanning, BlocksOnANewClassTimeAreRemoved) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    const TimeRange onLecture{Day::Mon, hm(16, 30), hm(17, 30)};
    const TimeRange tuesday{Day::Tue, hm(18), hm(19)};
    schedules.replace(alice, {{"Essay", "t1", onLecture}, {"Lab", "t2", tuesday}});
    schedules.replace(bob, {{"Essay", "t3", onLecture}});

    EXPECT_EQ(localOnly.removeBlocksOnClassTime(alice), 0u) << "no class times yet";
    addCourse(alice, {kMonLecture});
    EXPECT_EQ(localOnly.removeBlocksOnClassTime(alice), 1u);
    EXPECT_THAT(schedules.getActiveStudyItems(alice), ElementsAre(StudyBlock{"Lab", "t2", tuesday}));
    EXPECT_EQ(schedules.getActiveStudyItems(bob).size(), 1u) << "other students keep their blocks";
    EXPECT_EQ(localOnly.removeBlocksOnClassTime(alice), 0u);
}

// A re-plan that can't make a new plan (here: no tasks left to plan) still takes old blocks
// off a class time the student just added, and says so.
TEST_F(ClassTimePlanning, ReplanThatCannotPlanStillClearsClassTime) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    const TimeRange onLecture{Day::Mon, hm(16, 30), hm(17, 30)};
    const TimeRange tuesday{Day::Tue, hm(18), hm(19)};
    schedules.replace(alice, {{"Essay", "t1", onLecture}, {"Lab", "t2", tuesday}});
    addCourse(alice, {kMonLecture});

    trantor::ConcurrentTaskQueue queue(1, "test-replan");
    BackgroundRegenerator regenerator(localOnly, queue);
    const auto ticket = regenerator.request(alice);
    auto status = regenerator.status(alice, ticket);
    for (int i = 0; i < 500 && status.state == ReplanStatus::State::Pending; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        status = regenerator.status(alice, ticket);
    }
    queue.stop();

    EXPECT_EQ(status.state, ReplanStatus::State::Skipped);
    EXPECT_THAT(status.details, Contains("Removed 1 study block that now overlaps class time."));
    EXPECT_THAT(schedules.getActiveStudyItems(alice), ElementsAre(StudyBlock{"Lab", "t2", tuesday}));
}

TEST_F(ClassTimePlanning, OtherStudentsClassTimesDoNotBlockYou) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(bob, {kMonLecture});
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay, 60);
    ai.reply = {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}};
    const auto plan = withAi.generate(alice, std::nullopt, kNow);
    ASSERT_TRUE(plan.ok());
    EXPECT_THAT(plan.value().warnings, Not(Contains(HasSubstr("overlaps"))));
    EXPECT_EQ(plan.value().engine, "gemini");
}

}  // namespace
}  // namespace cramberry
