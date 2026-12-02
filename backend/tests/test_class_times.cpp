// Course class times: weekly lecture meetings and fixed study time per course. They show on
// the calendar as fixed blocks and every plan and edit has to leave them free.

#include <gmock/gmock.h>

#include <chrono>
#include <filesystem>
#include <thread>

#include "agent/AgentController.h"
#include "common/Json.h"
#include "schedule/ScheduleController.h"
#include "schedule/ScheduleShareRepository.h"
#include "schedule/ScheduleSharing.h"
#include "tasks/ClassTimes.h"
#include "tests/ApiFixture.h"
#include "tests/Fakes.h"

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

// ---------------------------------------------------------------- the one projection

Course course(std::string id, std::string name, std::string code, std::vector<CourseMeeting> meetings) {
    return {std::move(id), "s1", std::move(name), std::move(code), "", std::move(meetings)};
}

TEST(ClassTimeProjection, LabelsWithCodeOrNameAndSortsByWeek) {
    const CourseMeeting ethicsMon{{Day::Mon, hm(9), hm(10)}, MeetingKind::Lecture};
    const auto times = classTimes({course("c1", "Software Engineering", "CS 3354", {kWedLecture, kThuStudy, kMonLecture}),
                                   course("c2", "Ethics", "", {ethicsMon}),
                                   course("c3", "Empty", "X 1", {})});
    EXPECT_THAT(times, ElementsAre(ClassTime{"c2", "Ethics lecture", MeetingKind::Lecture, ethicsMon.time},
                                   ClassTime{"c1", "CS 3354 lecture", MeetingKind::Lecture, kMonLecture.time},
                                   ClassTime{"c1", "CS 3354 lecture", MeetingKind::Lecture, kWedLecture.time},
                                   ClassTime{"c1", "CS 3354 study time", MeetingKind::Study, kThuStudy.time}));
}

TEST(ClassTimeProjection, SerializesOneShapeForEveryPayload) {
    const auto v = json::toJson(classTimes({course("c1", "Software Engineering", "CS 3354", {kMonLecture})}));
    ASSERT_TRUE(v.isArray());
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0]["courseId"].asString(), "c1");
    EXPECT_EQ(v[0]["label"].asString(), "CS 3354 lecture");
    EXPECT_EQ(v[0]["kind"].asString(), "lecture");
    EXPECT_EQ(v[0]["day"].asString(), "Mon");
    EXPECT_EQ(v[0]["start"].asString(), "16:00");
    EXPECT_EQ(v[0]["end"].asString(), "17:15");
    EXPECT_TRUE(json::toJson(std::vector<ClassTime>{}).isArray());
}

TEST(ClassTimeClash, EveryKindClashesWithAnotherCoursesClassTime) {
    const auto discrete = course("c2", "Discrete Math", "CS 2305", {{{Day::Mon, hm(17), hm(18)}, MeetingKind::Study}});
    EXPECT_EQ(classTimeClash({kMonLecture}, "", {discrete}, {}),
              "Mon 4:00 PM-5:15 PM overlaps CS 2305 study time Mon 5:00 PM-6:00 PM");
    const CourseMeeting studyOnIt{{Day::Mon, hm(17, 30), hm(18)}, MeetingKind::Study};
    EXPECT_TRUE(classTimeClash({studyOnIt}, "", {discrete}, {}).has_value());
}

TEST(ClassTimeClash, BackToBackIsFine) {
    const CourseMeeting next{{Day::Mon, hm(17, 15), hm(18)}, MeetingKind::Lecture};
    EXPECT_EQ(classTimeClash({kMonLecture, next}, "", {}, {}), std::nullopt);
    EXPECT_EQ(classTimeClash({next}, "", {course("c1", "SE", "CS 3354", {kMonLecture})}, {}), std::nullopt);
}

TEST(ClassTimeClash, TheEditedCourseIsNotComparedWithItsStoredSelf) {
    const auto stored = course("c1", "SE", "CS 3354", {kMonLecture});
    const CourseMeeting later{{Day::Mon, hm(16, 30), hm(17, 45)}, MeetingKind::Lecture};
    EXPECT_EQ(classTimeClash({later}, "c1", {stored}, {}), std::nullopt);
}

const TimeRange kTueGym{Day::Tue, hm(18), hm(19)};

TEST(ClassTimeClash, AMeetingOnPersonalTimeNamesThePersonalTime) {
    const CourseMeeting tueEvening{{Day::Tue, hm(18, 30), hm(19, 30)}, MeetingKind::Lecture};
    EXPECT_EQ(classTimeClash({tueEvening}, "", {}, {kTueGym}),
              "Tue 6:30 PM-7:30 PM overlaps personal time Tue 6:00 PM-7:00 PM");
    const CourseMeeting afterGym{{Day::Tue, hm(19), hm(20)}, MeetingKind::Lecture};
    EXPECT_EQ(classTimeClash({afterGym}, "", {}, {kTueGym}), std::nullopt);
}

TEST(PersonalTimeClash, NamesBothSides) {
    const auto se = course("c1", "SE", "CS 3354", {{{Day::Mon, hm(10), hm(11, 15)}, MeetingKind::Lecture}});
    EXPECT_EQ(personalTimeClash({kTueGym, {Day::Mon, hm(10, 30), hm(11, 30)}}, {se}),
              "Personal time Mon 10:30 AM-11:30 AM overlaps CS 3354 lecture Mon 10:00 AM-11:15 AM");
}

TEST(PersonalTimeClash, BackToBackIsFine) {
    const auto se = course("c1", "SE", "CS 3354", {{{Day::Mon, hm(10), hm(11, 15)}, MeetingKind::Lecture}});
    EXPECT_EQ(personalTimeClash({{Day::Mon, hm(9), hm(10)}, {Day::Mon, hm(11, 15), hm(12)}}, {se}), std::nullopt);
    EXPECT_EQ(personalTimeClash({}, {se}), std::nullopt);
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

TEST_F(ClassTimes, CreateRejectsAnOverlapAndSavesNothing) {
    const CourseMeeting overlapping{{Day::Mon, hm(17), hm(18)}, MeetingKind::Study};
    const auto created = tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {kMonLecture, overlapping}});
    ASSERT_FALSE(created.ok());
    EXPECT_EQ(created.error().code, ErrorCode::InvalidInput);
    EXPECT_THAT(created.error().message, HasSubstr("overlaps another class time in this course"));
    EXPECT_THAT(tasks.listCourses(alice), IsEmpty());
}

TEST_F(ClassTimes, UpdateRejectsAnOverlapWithAnotherCourseAndKeepsTheStoredTimes) {
    addCourse(alice, {kMonLecture});
    const auto other = tasks.createCourse(alice, {"Discrete Math", "CS 2305", "", {kWedLecture}});
    ASSERT_TRUE(other.ok());
    const CourseMeeting onTheLecture{{Day::Mon, hm(17), hm(18)}, MeetingKind::Lecture};
    const auto updated = tasks.updateCourse(alice, other.value().id, {"Discrete Math", "CS 2305", "", {onTheLecture}});
    ASSERT_FALSE(updated.ok());
    EXPECT_EQ(updated.error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(updated.error().message, "Mon 5:00 PM-6:00 PM overlaps CS 3354 lecture Mon 4:00 PM-5:15 PM");
    EXPECT_THAT(taskRepo.findCourse(alice, other.value().id)->meetings, ElementsAre(kWedLecture));
}

// A course saved with overlapping times before the rule existed can still be renamed, and
// re-saving the same times works; changing its times asks the student to fix the clash.
TEST_F(ClassTimes, StoredOverlapSurvivesARenameButNotATimeEdit) {
    const CourseMeeting overlapping{{Day::Mon, hm(17), hm(18)}, MeetingKind::Study};
    taskRepo.saveCourse({"c-old", alice, "Software Engineering", "CS 3354", "", {kMonLecture, overlapping}});
    EXPECT_TRUE(tasks.updateCourse(alice, "c-old", {"Software Eng.", "CS 3354", "Fall", {kMonLecture, overlapping}}).ok());
    EXPECT_TRUE(tasks.updateCourse(alice, "c-old", {"Software Eng.", "CS 3354", "Fall", {kMonLecture, overlapping}}).ok());
    const auto edited = tasks.updateCourse(alice, "c-old", {"Software Eng.", "CS 3354", "Fall", {kMonLecture, overlapping, kWedLecture}});
    EXPECT_EQ(edited.error().code, ErrorCode::InvalidInput);
}

TEST_F(ClassTimes, CreateOnPersonalTimeIsRejectedAndSavesNothing) {
    StudyPreferences prefs = weekdayEvenings();
    prefs.personalTime = {kTueGym};
    ASSERT_TRUE(settings.save(alice, prefs));
    const CourseMeeting onGym{{Day::Tue, hm(18, 30), hm(19, 30)}, MeetingKind::Lecture};
    const auto created = tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {onGym}});
    ASSERT_FALSE(created.ok());
    EXPECT_EQ(created.error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(created.error().message, "Tue 6:30 PM-7:30 PM overlaps personal time Tue 6:00 PM-7:00 PM");
    EXPECT_THAT(tasks.listCourses(alice), IsEmpty());

    const CourseMeeting afterGym{{Day::Tue, hm(19), hm(20)}, MeetingKind::Lecture};
    EXPECT_TRUE(tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {afterGym}}).ok());
}

TEST_F(ClassTimes, UpdateOntoPersonalTimeIsRejectedAndKeepsTheStoredTimes) {
    StudyPreferences prefs = weekdayEvenings();
    prefs.personalTime = {kTueGym};
    ASSERT_TRUE(settings.save(alice, prefs));
    const auto course = addCourse(alice, {kMonLecture});
    const CourseMeeting onGym{{Day::Tue, hm(17), hm(18, 15)}, MeetingKind::Study};
    const auto updated = tasks.updateCourse(alice, course.id, {course.name, course.code, course.term, {kMonLecture, onGym}});
    ASSERT_FALSE(updated.ok());
    EXPECT_EQ(updated.error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(updated.error().message, "Tue 5:00 PM-6:15 PM overlaps personal time Tue 6:00 PM-7:00 PM");
    EXPECT_THAT(taskRepo.findCourse(alice, course.id)->meetings, ElementsAre(kMonLecture));
}

TEST_F(ClassTimes, OtherStudentsPersonalTimeNeverClashes) {
    StudyPreferences prefs = weekdayEvenings();
    prefs.personalTime = {kMonLecture.time};
    ASSERT_TRUE(settings.save(bob, prefs));
    EXPECT_TRUE(tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {kMonLecture}}).ok());
}

TEST_F(ClassTimes, OtherStudentsClassTimesNeverClash) {
    addCourse(bob, {kMonLecture});
    EXPECT_TRUE(tasks.createCourse(alice, {"Software Engineering", "CS 3354", "", {kMonLecture}}).ok());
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
    AgentController withAi{users, taskRepo, settings, schedules, agentRuns, &ai};
    AgentController localOnly{users, taskRepo, settings, schedules, agentRuns, nullptr};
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

// ---------------------------------------------------------------- export, sharing, payloads

TEST_F(ClassTimePlanning, IcsHasAnEventPerClassTimeWithItsKind) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(alice, {kMonLecture, kThuStudy});
    const auto ics = editor.exportIcs(alice, kNow);
    ASSERT_TRUE(ics.ok());
    const auto& text = ics.value();
    EXPECT_THAT(text, HasSubstr("DTSTART:20261123T160000Z\r\nDTEND:20261123T171500Z\r\nSUMMARY:CS 3354 lecture\r\n"
                                "CATEGORIES:LECTURE\r\n"));
    EXPECT_THAT(text, HasSubstr("DTSTART:20261126T160000Z\r\nDTEND:20261126T210000Z\r\nSUMMARY:CS 3354 study time\r\n"
                                "CATEGORIES:STUDY\r\n"));

    const auto uids = [](const std::string& t) {
        std::vector<std::string> out;
        for (auto at = t.find("UID:"); at != std::string::npos; at = t.find("UID:", at + 1)) {
            out.push_back(t.substr(at, t.find("\r\n", at) - at));
        }
        return out;
    };
    const auto first = uids(text);
    ASSERT_EQ(first.size(), 2u);
    EXPECT_NE(first[0], first[1]);
    EXPECT_EQ(uids(editor.exportIcs(alice, kNow + 60).value()), first) << "UIDs are stable across exports";
}

TEST_F(ClassTimePlanning, CoursesWithoutClassTimesAddNoEvents) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(alice, {});
    EXPECT_THAT(editor.exportIcs(alice, kNow).value(), Not(HasSubstr("BEGIN:VEVENT")));
}

TEST_F(ClassTimePlanning, ScheduleAndDashboardCarryClassTimes) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse(alice, {kMonLecture, kThuStudy});
    const auto expected = classTimes(taskRepo.listCourses(alice));
    ASSERT_EQ(expected.size(), 2u);
    EXPECT_EQ(editor.classTimes(alice), expected);
    const auto dashboard = editor.dashboard(alice, kNow);
    ASSERT_TRUE(dashboard.ok());
    EXPECT_EQ(dashboard.value().classes, expected);
    EXPECT_THAT(editor.classTimes(bob), IsEmpty());
}

TEST_F(ClassTimePlanning, RecipientSeesTheOwnersClassTimesLive) {
    SqlScheduleShareRepository shareRepo{*db};
    RecordingGateway gateway;
    ScheduleSharingController sharing{shareRepo, schedules, taskRepo, users, gateway};
    addCourse(bob, {kThuStudy});  // the recipient's own class times are never shown
    const auto course = addCourse(alice, {kMonLecture});
    const auto share = sharing.shareWith(alice, "bob@utd.edu", kNow);
    ASSERT_TRUE(share.ok());

    const auto first = sharing.viewShared(bob, share.value().id);
    ASSERT_TRUE(first.ok());
    EXPECT_EQ(first.value().classes, classTimes(taskRepo.listCourses(alice)));

    ASSERT_TRUE(tasks.updateCourse(alice, course.id, {course.name, course.code, course.term, {kWedLecture}}).ok());
    const auto again = sharing.viewShared(bob, share.value().id);
    ASSERT_EQ(again.value().classes.size(), 1u);
    EXPECT_EQ(again.value().classes[0].time, kWedLecture.time);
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
