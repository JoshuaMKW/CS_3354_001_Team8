// Course class times: weekly lecture meetings and fixed study time per course. They show on
// the calendar as fixed blocks and every plan and edit has to leave them free.

#include <gmock/gmock.h>

#include <filesystem>

#include "common/Json.h"
#include "tests/ApiFixture.h"

namespace cramberry {
namespace {

using namespace cramberry::testing;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;

const CourseMeeting kMonLecture{{Day::Mon, hm(16), hm(17, 15)}, MeetingKind::Lecture};
const CourseMeeting kWedLecture{{Day::Wed, hm(16), hm(17, 15)}, MeetingKind::Lecture};
const CourseMeeting kThuStudy{{Day::Thu, hm(16), hm(21)}, MeetingKind::Study};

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
    {
        const auto db = data::Database::open(config);
        db->exec("ALTER TABLE courses DROP COLUMN meetings");
        db->exec("INSERT INTO students (id, name, email, password_hash, created_at) VALUES ('s1', 'A', 'a@utd.edu', 'x', 0)");
        db->exec("INSERT INTO courses (id, student_id, name, code, term) VALUES ('c1', 's1', 'Algorithms', 'CS 4349', '')");
    }
    for (int open = 0; open < 2; ++open) {
        const auto db = data::Database::open(config);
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
    std::filesystem::remove(path);
}

}  // namespace
}  // namespace cramberry
