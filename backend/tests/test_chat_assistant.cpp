// UC-7 Interact with AI Chatbot: the assistant answers and acts through the real controllers.

#include <gmock/gmock.h>

#include <stdexcept>

#include "agent/AgentController.h"
#include "agent/ChatAssistant.h"
#include "agent/ChatRun.h"
#include "common/Json.h"
#include "common/Time.h"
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
using ::testing::SizeIs;

// ---------------------------------------------------------------- LocalClock

TEST(LocalClock, ShowsAUtcDeadlineInTheStudentsLocalTime) {
    const LocalClock central{-360};
    // Sunday 11:59 PM in Dallas is Monday 05:59 UTC (DEF-NK-02 printed the UTC one).
    const Timestamp due = makeTimestamp(2026, 11, 30, 5, 59);
    EXPECT_EQ(central.format(due), "Sun Nov 29, 11:59 PM");
    EXPECT_EQ(central.dateOf(due), (LocalDate{2026, 11, 29}));
    EXPECT_EQ(central.weekdayOf(due), Day::Sun);
    EXPECT_EQ(LocalClock{}.format(due), "Mon Nov 30, 5:59 AM");
}

TEST(LocalClock, TurnsALocalDateAndTimeIntoUtc) {
    const LocalClock central{-360};
    EXPECT_EQ(central.toUtc({2026, 12, 4}, hm(10)), makeTimestamp(2026, 12, 4, 16, 0));
    EXPECT_EQ(central.toUtc({2026, 12, 31}, hm(23, 59)), makeTimestamp(2027, 1, 1, 5, 59));
    const LocalClock tokyo{540};
    EXPECT_EQ(tokyo.toUtc({2026, 12, 1}, hm(8)), makeTimestamp(2026, 11, 30, 23, 0));
    EXPECT_EQ(tokyo.format(makeTimestamp(2026, 11, 30, 23, 0)), "Tue Dec 1, 8:00 AM");
}

TEST(LocalClock, KnowsWhichDatesExist) {
    EXPECT_TRUE((LocalDate{2028, 2, 29}).isValid());
    EXPECT_FALSE((LocalDate{2026, 2, 30}).isValid());
    EXPECT_FALSE((LocalDate{2026, 13, 1}).isValid());
}

// ---------------------------------------------------------------- ChatRuns

TEST(ChatRuns, OnlyTheOwnerCanReadARunAndItExpiresFifteenMinutesAfterItFinishes) {
    using namespace std::chrono_literals;
    ChatRuns runs;
    const ChatRuns::Clock::time_point t0{};
    const std::string id = runs.start("alice", t0);
    const std::string other = runs.start("alice", t0);
    EXPECT_NE(id, other);
    EXPECT_GE(id.size(), 32u) << "run ids are unguessable";

    ASSERT_TRUE(runs.find("alice", id, t0));
    EXPECT_EQ(runs.find("alice", id, t0)->status, ChatRun::Status::Running);
    EXPECT_FALSE(runs.find("bob", id, t0)) << "another student's run is not found";
    EXPECT_FALSE(runs.find("alice", "no-such-run", t0));

    ChatRun running;
    running.steps.push_back({1, ChatStep::Kind::Think, "Reading your week"});
    runs.publish(id, running, t0 + 1h);
    EXPECT_TRUE(runs.find("alice", id, t0 + 2h)) << "a running run never expires";
    EXPECT_THAT(runs.find("alice", id, t0 + 2h)->steps, SizeIs(1));

    ChatRun done = running;
    done.status = ChatRun::Status::Done;
    done.reply = "All set.";
    runs.publish(id, done, t0 + 2h);
    EXPECT_EQ(runs.find("alice", id, t0 + 2h + 14min)->reply, "All set.");
    EXPECT_FALSE(runs.find("alice", id, t0 + 2h + 15min));
    runs.start("bob", t0 + 3h);
    EXPECT_FALSE(runs.find("alice", id, t0 + 2h)) << "starting a run purges expired ones";
    EXPECT_TRUE(runs.find("alice", other, t0 + 3h)) << "an unfinished run is kept";
}

// ---------------------------------------------------------------- ChatAssistant

// Plays the model: returns a fixed answer and remembers what it was asked.
class ScriptedChat : public IChatModel {
public:
    std::string answer = R"({"note":"","replan":false,"actions":[]})";
    bool fail = false;
    int calls = 0;
    std::string lastInstruction;
    Json::Value lastSchema;

    std::string respond(const std::string& instruction, const std::string&, const Json::Value& schema) override {
        ++calls;
        lastInstruction = instruction;
        lastSchema = schema;
        if (fail) throw std::runtime_error("network down");
        return answer;
    }
};

std::vector<std::string> strings(const Json::Value& list) {
    std::vector<std::string> out;
    for (const auto& item : list) out.push_back(item.asString());
    return out;
}

// The anyOf alternative for one action kind in the response schema, or null if it isn't offered.
const Json::Value* offered(const Json::Value& schema, const std::string& kind) {
    for (const auto& alternative : schema["properties"]["actions"]["items"]["anyOf"]) {
        if (alternative["properties"]["kind"]["enum"][0].asString() == kind) return &alternative;
    }
    return nullptr;
}

class ChatTest : public ApiFixture {
protected:
    std::string alice = addStudent("alice@utd.edu", -360);  // Monday 6:00 AM local at kNow
    ScheduleController schedule{schedules, settings, taskRepo, users};
    AgentController planner{users, taskRepo, settings, schedules, agentRuns, nullptr};
    ScriptedChat model;
    int hookCalls = 0;
    ChatAssistant assistant{users, taskRepo, tasks, schedule, planner, model,
                            [this](const std::string&) { return static_cast<std::uint64_t>(++hookCalls); }};

    ChatTurn send(const std::string& message, const std::vector<ChatHistoryEntry>& history = {}) {
        auto turn = assistant.respond(alice, message, kNow, history);
        EXPECT_TRUE(turn.ok()) << (turn.ok() ? "" : turn.error().message);
        return turn.ok() ? turn.value() : ChatTurn{};
    }

    Course addCourse(const std::string& code, std::vector<CourseMeeting> meetings = {}) {
        auto course = tasks.createCourse(alice, {"Software Engineering", code, "Fall 2026", std::move(meetings)});
        EXPECT_TRUE(course.ok());
        return course.value();
    }

    TaskStatus statusOf(const Task& task) { return taskRepo.findTask(alice, task.id)->status; }
};

TEST_F(ChatTest, APlainQuestionWritesNothing) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    const std::vector<StudyBlock> blocks = {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}};
    schedules.replace(alice, blocks);
    model.answer = R"({"note":"Your Essay is due Wednesday.","replan":false,"actions":[]})";

    const auto turn = send("When is my essay due?");
    EXPECT_EQ(turn.reply, "Your Essay is due Wednesday.");
    EXPECT_THAT(turn.changes, IsEmpty());
    EXPECT_FALSE(turn.tasksTouched || turn.scheduleTouched || turn.replanTicket);
    EXPECT_EQ(hookCalls, 0);
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_THAT(taskRepo.listTasks(alice, {}), SizeIs(1));
    EXPECT_EQ(schedules.getActiveStudyItems(alice), blocks);
}

TEST_F(ChatTest, AnAnswerThatIsNotAPlanIsShownAsTheReply) {
    model.answer = "You have nothing due this week.";
    const auto turn = send("What's due?");
    EXPECT_EQ(turn.reply, "You have nothing due this week.");
    EXPECT_THAT(turn.changes, IsEmpty());
}

TEST_F(ChatTest, CreatesATaskDueAtTheStudentsLocalTimeAndShowsItBackInLocalTime) {
    const auto course = addCourse("CS 3354");
    model.answer = R"({"note":"","replan":false,"actions":[{"kind":"createTask","title":"CS 3354 quiz",
        "course":"CS 3354","type":"exam","due":{"date":"2026-11-27","time":"10:00"},
        "estimatedMinutes":120,"priority":1}]})";

    const auto turn = send("I have a CS 3354 quiz Friday at 10am, about 2 hours of prep");
    const auto saved = taskRepo.listTasks(alice, {});
    ASSERT_THAT(saved, SizeIs(1));
    EXPECT_EQ(saved[0].title, "CS 3354 quiz");
    EXPECT_EQ(saved[0].dueAt, makeTimestamp(2026, 11, 27, 16, 0)) << "Fri 10:00 AM at UTC-6 is 16:00 UTC";
    EXPECT_EQ(saved[0].courseId, course.id);
    EXPECT_EQ(saved[0].type, TaskType::Exam);
    EXPECT_EQ(saved[0].estimatedMinutes, 120);
    ASSERT_THAT(turn.changes, SizeIs(1));
    EXPECT_EQ(turn.changes[0].state, ChangeResult::State::Applied);
    EXPECT_THAT(turn.reply, HasSubstr("Added CS 3354 quiz (CS 3354 exam, due Fri Nov 27, 10:00 AM, 120 min)"));
    EXPECT_TRUE(turn.tasksTouched);
    EXPECT_EQ(hookCalls, 1) << "a task change re-plans in the background, as on the Tasks page";
    EXPECT_EQ(turn.replanTicket, 1u);

    // DEF-NK-02: the next question sees the deadline in local time, never as UTC.
    send("When is the quiz?");
    EXPECT_THAT(model.lastInstruction, HasSubstr("CS 3354 quiz (CS 3354), exam, due Fri Nov 27, 10:00 AM"));
    EXPECT_THAT(model.lastInstruction, HasSubstr("Fri Nov 27 = 2026-11-27"));
    EXPECT_THAT(model.lastInstruction, Not(HasSubstr("16:00")));
    EXPECT_THAT(model.lastInstruction, Not(HasSubstr("UTC")));
}

TEST_F(ChatTest, MarksTheTaskTheHandleNames) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    const auto lab = addTask(alice, "Lab report", kNow + 3 * kDay);
    model.answer = R"({"note":"","replan":false,"actions":[{"kind":"setTaskStatus","task":"T2","status":"COMPLETED"}]})";

    const auto turn = send("mark the lab report done");
    EXPECT_EQ(statusOf(lab), TaskStatus::Completed);
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_THAT(turn.reply, HasSubstr("Marked Lab report completed"));
    EXPECT_THAT(strings((*offered(model.lastSchema, "setTaskStatus"))["properties"]["task"]["enum"]),
                ElementsAre("T1", "T2"));
}

TEST_F(ChatTest, AMoveOntoClassTimeFailsWithTheControllersReasonAndStopsThePlan) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse("CS 3354", {{{Day::Thu, hm(18), hm(19, 15)}, MeetingKind::Lecture}});
    const auto essay = addTask(alice, "Essay", kNow + 5 * kDay);
    const std::vector<StudyBlock> blocks = {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}};
    schedules.replace(alice, blocks);
    model.answer = R"({"note":"All done!","replan":true,"actions":[
        {"kind":"moveBlock","block":"B1","to":{"day":"Thu","start":"18:00"}},
        {"kind":"setTaskStatus","task":"T1","status":"COMPLETED"}]})";

    const auto turn = send("move my essay block to Thursday 6pm and mark it done");
    ASSERT_THAT(turn.changes, SizeIs(3));
    EXPECT_EQ(turn.changes[0].state, ChangeResult::State::Failed);
    EXPECT_EQ(turn.changes[0].error->message, "That change doesn't fit your study preferences");
    EXPECT_THAT(turn.changes[0].error->details, Contains(HasSubstr("CS 3354")));
    EXPECT_EQ(turn.changes[1].state, ChangeResult::State::Skipped);
    EXPECT_EQ(turn.changes[2].kind, ChangeResult::Kind::Replan);
    EXPECT_EQ(turn.changes[2].state, ChangeResult::State::Skipped);
    EXPECT_THAT(turn.reply, HasSubstr("Couldn't move Essay from Mon 4:00 PM-5:00 PM to Thu 6:00 PM-7:00 PM"));
    EXPECT_THAT(turn.reply, HasSubstr("CS 3354"));
    EXPECT_THAT(turn.reply, Not(HasSubstr("All done")));
    EXPECT_EQ(schedules.getActiveStudyItems(alice), blocks);
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_THAT(agentRuns.recent(alice, 5), IsEmpty()) << "no re-plan after a failed step";
    EXPECT_EQ(hookCalls, 0);

    const auto json = json::toJson(turn);
    EXPECT_FALSE(json["changes"][0]["ok"].asBool());
    EXPECT_EQ(json["changes"][0]["error"].asString(), "That change doesn't fit your study preferences");
    EXPECT_TRUE(json["changes"][1]["skipped"].asBool());
    EXPECT_FALSE(json["touched"]["schedule"].asBool());
    EXPECT_TRUE(json["replanTicket"].isNull());
}

TEST_F(ChatTest, OneUnusableActionMeansNothingIsWritten) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    model.answer = R"({"note":"Done.","replan":false,"actions":[
        {"kind":"setTaskStatus","task":"T1","status":"COMPLETED"},
        {"kind":"createTask","title":"Quiz","course":"none","type":"exam",
         "due":{"date":"2026-02-30","time":"10:00"},"estimatedMinutes":60,"priority":2}]})";

    const auto turn = send("mark the essay done and add a quiz on Feb 30");
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_THAT(taskRepo.listTasks(alice, {}), SizeIs(1));
    EXPECT_THAT(turn.changes, IsEmpty());
    EXPECT_THAT(turn.reply, HasSubstr("I didn't change anything"));
    EXPECT_THAT(turn.reply, HasSubstr("2026-02-30"));

    model.answer = R"({"note":"","replan":false,"actions":[{"kind":"setTaskStatus","task":"T7","status":"COMPLETED"}]})";
    EXPECT_THAT(send("mark it done").reply, HasSubstr("I didn't change anything"));
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
}

TEST_F(ChatTest, ReplanRunsTheRealPlannerOnceAfterTheActions) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    model.answer = R"({"note":"","replan":true,"actions":[{"kind":"createTask","title":"Physics lab",
        "course":"none","type":"assignment","due":{"date":"2026-11-26","time":"23:59"},
        "estimatedMinutes":60,"priority":2}]})";

    const auto turn = send("add a physics lab due Thursday and replan my week");
    ASSERT_THAT(turn.changes, SizeIs(2));
    EXPECT_EQ(turn.changes[1].kind, ChangeResult::Kind::Replan);
    EXPECT_EQ(turn.changes[1].state, ChangeResult::State::Applied);
    const auto runs = agentRuns.recent(alice, 5);
    ASSERT_THAT(runs, SizeIs(1));
    const auto blocks = schedules.getActiveStudyItems(alice);
    ASSERT_THAT(blocks, SizeIs(1));
    EXPECT_EQ(blocks[0].title, "Physics lab");
    EXPECT_THAT(turn.reply, HasSubstr("Rebuilt this week's schedule: 1 study block"));
    EXPECT_TRUE(turn.tasksTouched && turn.scheduleTouched);
    EXPECT_EQ(hookCalls, 0) << "the week was just rebuilt, so no background re-plan";
    EXPECT_FALSE(turn.replanTicket);
}

TEST_F(ChatTest, TheSchemaOffersExactlyTheStudentsHandles) {
    addCourse("CS 3354");
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    addTask(alice, "Lab report", kNow + 3 * kDay);
    schedules.replace(alice, {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}});
    send("hi");

    const auto& schema = model.lastSchema;
    EXPECT_THAT(strings((*offered(schema, "setTaskStatus"))["properties"]["task"]["enum"]), ElementsAre("T1", "T2"));
    EXPECT_THAT(strings((*offered(schema, "moveBlock"))["properties"]["block"]["enum"]), ElementsAre("B1"));
    EXPECT_THAT(strings((*offered(schema, "removeBlock"))["properties"]["block"]["enum"]), ElementsAre("B1"));
    EXPECT_THAT(strings((*offered(schema, "createTask"))["properties"]["course"]["enum"]), ElementsAre("CS 3354", "none"));
    EXPECT_THAT(model.lastInstruction, HasSubstr("T1: [NOT_STARTED] Essay"));
    EXPECT_THAT(model.lastInstruction, HasSubstr("T2: [NOT_STARTED] Lab report"));
    EXPECT_THAT(model.lastInstruction, HasSubstr("B1: Mon Nov 23, 4:00 PM-5:00 PM: Essay"));

    schedules.replace(alice, {});
    for (const auto& t : taskRepo.listTasks(alice, {})) ASSERT_TRUE(tasks.deleteTask(alice, t.id).ok());
    send("hi");
    EXPECT_THAT(model.lastSchema["properties"]["actions"]["items"]["anyOf"], SizeIs(1))
        << "only createTask: no empty handle enums";
    EXPECT_TRUE(offered(model.lastSchema, "createTask"));
}

TEST_F(ChatTest, KeepsTheLastSixHistoryEntriesInThePrompt) {
    std::vector<ChatHistoryEntry> history;
    for (const char* word : {"alpha", "bravo", "charlie", "delta", "echo", "foxtrot", "golf"}) {
        history.push_back({ChatHistoryEntry::Role::Student, word});
    }
    history.push_back({ChatHistoryEntry::Role::Assistant, std::string(3000, 'x')});
    send("actually make it Thursday", history);
    EXPECT_THAT(model.lastInstruction, Not(HasSubstr("bravo")));
    EXPECT_THAT(model.lastInstruction, HasSubstr("Student: charlie"));
    EXPECT_THAT(model.lastInstruction, HasSubstr("Cramberry: " + std::string(2000, 'x') + "\n"));
    EXPECT_THAT(model.lastInstruction, Not(HasSubstr(std::string(2001, 'x'))));
}

TEST_F(ChatTest, RejectsBadMessagesAndReportsAModelOutage) {
    EXPECT_EQ(assistant.respond(alice, "   ", kNow).error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(assistant.respond(alice, std::string(2001, 'a'), kNow).error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(assistant.respond("nobody", "hi", kNow).error().code, ErrorCode::NotFound);
    EXPECT_EQ(model.calls, 0);

    model.fail = true;
    addTask(alice, "Essay", kNow + 2 * kDay);
    const auto turn = assistant.respond(alice, "mark the essay done", kNow);
    ASSERT_FALSE(turn.ok());
    EXPECT_EQ(turn.error().code, ErrorCode::Unavailable);
    EXPECT_EQ(taskRepo.listTasks(alice, {})[0].status, TaskStatus::NotStarted);
}

}  // namespace
}  // namespace cramberry
