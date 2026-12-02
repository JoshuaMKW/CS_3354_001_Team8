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

ToolCall call(const std::string& id, const std::string& name, const char* arguments) {
    const auto parsed = json::parse(arguments);
    EXPECT_TRUE(parsed) << arguments;
    return {id, name, parsed ? *parsed : Json::Value()};
}

ModelTurn act(const std::string& note, std::vector<ToolCall> calls) { return {note, std::move(calls)}; }
ModelTurn say(const std::string& text) { return {text, {}}; }

// Plays the model: answers each call with the next scripted turn (the last one repeats) and
// remembers every request it got.
class ScriptedChat : public IChatModel {
public:
    std::vector<ModelTurn> script = {say("OK.")};
    int failAt = -1;  // this call (0-based) throws, as a network failure would
    bool tools = true;
    std::vector<std::vector<ChatMessage>> seen;
    std::vector<std::vector<ToolDeclaration>> toolsSeen;

    ModelTurn complete(const std::vector<ChatMessage>& messages, const std::vector<ToolDeclaration>& offered) override {
        seen.push_back(messages);
        toolsSeen.push_back(offered);
        const auto i = seen.size() - 1;
        if (static_cast<int>(i) == failAt) throw std::runtime_error("network down");
        return script[std::min(i, script.size() - 1)];
    }
    bool supportsTools() const override { return tools; }

    // The tool results sent with request `i`, parsed.
    std::vector<std::pair<std::string, Json::Value>> toolResults(std::size_t i) const {
        std::vector<std::pair<std::string, Json::Value>> out;
        for (const auto& m : seen.at(i)) {
            if (m.role == ChatMessage::Role::Tool) out.emplace_back(m.toolCallId, json::parse(m.text).value_or(Json::Value()));
        }
        return out;
    }
};

std::vector<std::string> strings(const Json::Value& list) {
    std::vector<std::string> out;
    for (const auto& item : list) out.push_back(item.asString());
    return out;
}

const ToolDeclaration* offered(const std::vector<ToolDeclaration>& tools, const std::string& name) {
    for (const auto& tool : tools) {
        if (tool.name == name) return &tool;
    }
    return nullptr;
}

std::vector<ChatStep::State> states(const ChatRun& run) {
    std::vector<ChatStep::State> out;
    for (const auto& step : run.steps) out.push_back(step.state);
    return out;
}

using State = ChatStep::State;

class ChatTest : public ApiFixture {
protected:
    std::string alice = addStudent("alice@utd.edu", -360);  // Monday 6:00 AM local at kNow
    ScheduleController schedule{schedules, settings, taskRepo, users};
    AgentController planner{users, taskRepo, settings, schedules, agentRuns, nullptr};
    ScriptedChat model;
    int hookCalls = 0;
    TasksChanged hook = [this](const std::string&) { return static_cast<std::uint64_t>(++hookCalls); };
    ChatAssistant assistant{users, taskRepo, tasks, schedule, planner, model, hook};
    std::vector<ChatRun> published;

    ChatRun send(const std::string& message, const std::vector<ChatHistoryEntry>& history = {}) {
        return sendWith(assistant, message, history);
    }
    ChatRun sendWith(ChatAssistant& chat, const std::string& message, const std::vector<ChatHistoryEntry>& history = {}) {
        published.clear();
        return chat.run(alice, message, kNow, history, [this](const ChatRun& run) { published.push_back(run); });
    }

    Course addCourse(const std::string& code, std::vector<CourseMeeting> meetings = {}) {
        auto course = tasks.createCourse(alice, {"Software Engineering", code, "Fall 2026", std::move(meetings)});
        EXPECT_TRUE(course.ok());
        return course.value();
    }

    TaskStatus statusOf(const Task& task) { return taskRepo.findTask(alice, task.id)->status; }
};

TEST_F(ChatTest, APlainQuestionIsOneThinkStepAndWritesNothing) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    const std::vector<StudyBlock> blocks = {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}};
    schedules.replace(alice, blocks);
    model.script = {say("Your **Essay** is due Wednesday.")};

    const auto run = send("When is my essay due?");
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_EQ(run.reply, "Your **Essay** is due Wednesday.");
    ASSERT_THAT(run.steps, SizeIs(1));
    EXPECT_EQ(run.steps[0].kind, ChatStep::Kind::Think);
    EXPECT_EQ(run.steps[0].title, "Reading your week");
    EXPECT_EQ(run.steps[0].state, State::Done);
    EXPECT_TRUE(run.steps[0].ms);
    EXPECT_FALSE(run.tasksTouched || run.scheduleTouched || run.replanTicket);
    EXPECT_EQ(hookCalls, 0);
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_EQ(schedules.getActiveStudyItems(alice), blocks);
    EXPECT_THAT(model.toolsSeen[0], Not(IsEmpty())) << "the model could have acted";
}

TEST_F(ChatTest, AddsATaskInTheStudentsLocalTimeThenAnswers) {
    const auto course = addCourse("CS 3354");
    model.script = {act("Friday is Nov 27. I'll add the quiz.",
                        {call("c1", "create_task", R"({"title":"CS 3354 Quiz","course":"CS 3354","type":"exam",
                              "due":{"date":"2026-11-27","time":"10:00"},"estimatedMinutes":120,"priority":1})")}),
                    say("Added your **CS 3354 Quiz** for Friday at 10:00 AM.")};

    const auto run = send("I have a CS 3354 quiz Friday at 10am, about 2 hours of prep. Add it.");
    const auto saved = taskRepo.listTasks(alice, {});
    ASSERT_THAT(saved, SizeIs(1));
    EXPECT_EQ(saved[0].dueAt, makeTimestamp(2026, 11, 27, 16, 0)) << "Fri 10:00 AM at UTC-6 is 16:00 UTC";
    EXPECT_EQ(saved[0].courseId, course.id);
    EXPECT_EQ(saved[0].type, TaskType::Exam);
    EXPECT_EQ(saved[0].estimatedMinutes, 120);
    EXPECT_EQ(saved[0].priority, 1);

    ASSERT_THAT(run.steps, SizeIs(3));
    EXPECT_EQ(run.steps[0].thought, "Friday is Nov 27. I'll add the quiz.");
    EXPECT_EQ(run.steps[1].kind, ChatStep::Kind::Tool);
    EXPECT_EQ(run.steps[1].title, "Add CS 3354 Quiz, due Fri Nov 27, 10:00 AM");
    EXPECT_EQ(run.steps[1].state, State::Done);
    EXPECT_EQ(run.steps[1].detail, "CS 3354 exam, 120 min of study");
    EXPECT_EQ(run.steps[2].title, "Thinking");
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_EQ(run.reply, "Added your **CS 3354 Quiz** for Friday at 10:00 AM.");
    EXPECT_TRUE(run.tasksTouched);
    EXPECT_FALSE(run.scheduleTouched);
    EXPECT_EQ(hookCalls, 1) << "a task change re-plans in the background, as on the Tasks page";
    EXPECT_EQ(run.replanTicket, 1u);

    const auto results = model.toolResults(1);
    ASSERT_THAT(results, SizeIs(1));
    EXPECT_EQ(results[0].first, "c1");
    EXPECT_TRUE(results[0].second["ok"].asBool());
    EXPECT_EQ(results[0].second["task"].asString(), "T1");
    EXPECT_THAT(results[0].second["result"].asString(), HasSubstr("due Fri Nov 27, 10:00 AM"));
    EXPECT_THAT(strings(offered(model.toolsSeen[1], "set_task_status")->parameters["properties"]["task"]["enum"]),
                ElementsAre("T1"))
        << "the new task's handle is offered from the next round on";

    // DEF-NK-02: the next request sees the deadline in local time, never as UTC.
    model.seen.clear();
    model.script = {say("Friday at 10.")};
    send("When is the quiz?");
    const std::string& system = model.seen[0][0].text;
    EXPECT_THAT(system, HasSubstr("T1: [NOT_STARTED] CS 3354 Quiz (CS 3354), exam, due Fri Nov 27, 10:00 AM"));
    EXPECT_THAT(system, HasSubstr("Fri Nov 27 = 2026-11-27"));
    EXPECT_THAT(system, Not(HasSubstr("16:00")));
    EXPECT_THAT(system, Not(HasSubstr("UTC")));
}

TEST_F(ChatTest, HandlesTheModelLetsSlipAreKeptFromTheStudent) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    schedules.replace(alice, {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}});
    model.script = {act("Marking T1 done.", {call("a", "set_task_status", R"({"task":"T1","status":"COMPLETED"})")}),
                    say("Marked Essay (T1) done. B1 at 4:00 PM stays; T9 and B12 vitamins aren't yours.")};

    const auto run = send("mark the essay done");
    EXPECT_EQ(run.steps[0].thought, "Marking Essay done.");
    EXPECT_EQ(run.reply, "Marked Essay done. Essay study task at 4:00 PM stays; T9 and B12 vitamins aren't yours.");
}

// Not knowing, the model told the student "you may want to rebuild your week" after a run that
// had already queued the rebuild.
TEST_F(ChatTest, MarkingATaskDoneTellsTheModelTheWeekIsRebuiltInTheBackground) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    model.script = {act("", {call("a", "set_task_status", R"({"task":"T1","status":"COMPLETED"})")}), say("Done.")};
    const auto done = send("mark the essay done");
    EXPECT_EQ(done.replanTicket, 1u);
    EXPECT_THAT(model.toolResults(1)[0].second["result"].asString(), HasSubstr("rebuilds this week's plan in the background"));

    model.seen.clear();
    model.script = {act("", {call("b", "set_task_status", R"({"task":"T1","status":"COMPLETED"})")}), say("Done.")};
    const auto again = send("mark the essay done");
    EXPECT_FALSE(again.replanTicket) << "already done, so the plan's inputs didn't change";
    EXPECT_THAT(model.toolResults(1)[0].second["result"].asString(), Not(HasSubstr("background")));
    EXPECT_EQ(statusOf(essay), TaskStatus::Completed);
}

TEST_F(ChatTest, AMoveOntoClassTimeFailsAndTheModelsNextTurnEndsTheRun) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse("CS 3354", {{{Day::Thu, hm(18), hm(19, 15)}, MeetingKind::Lecture}});
    const auto essay = addTask(alice, "Essay", kNow + 5 * kDay);
    const std::vector<StudyBlock> blocks = {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}};
    schedules.replace(alice, blocks);
    model.script = {act("Moving it.", {call("m1", "move_block", R"({"block":"B1","day":"Thu","start":"18:00"})")}),
                    say("I couldn't move it: Thursday at 6 PM is your CS 3354 lecture.")};

    const auto run = send("move my essay block to Thursday 6pm");
    ASSERT_THAT(run.steps, SizeIs(3));
    const ChatStep& move = run.steps[1];
    EXPECT_EQ(move.title, "Move Essay study task to Thu 6:00 PM");
    EXPECT_EQ(move.state, State::Failed);
    EXPECT_EQ(move.detail, "That change doesn't fit your study preferences");
    EXPECT_THAT(move.details, Contains(HasSubstr("CS 3354")));

    ASSERT_THAT(model.seen, SizeIs(2));
    const auto results = model.toolResults(1);
    ASSERT_THAT(results, SizeIs(1));
    EXPECT_FALSE(results[0].second["ok"].asBool());
    EXPECT_EQ(results[0].second["error"].asString(), "That change doesn't fit your study preferences");
    EXPECT_THAT(strings(results[0].second["details"]), Contains(HasSubstr("CS 3354")));

    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_EQ(run.reply, "I couldn't move it: Thursday at 6 PM is your CS 3354 lecture.");
    EXPECT_EQ(schedules.getActiveStudyItems(alice), blocks);
    EXPECT_FALSE(run.tasksTouched || run.scheduleTouched || run.replanTicket);

    const auto json = json::toJson(run);
    EXPECT_EQ(json["status"].asString(), "done");
    EXPECT_EQ(json["steps"][1]["kind"].asString(), "tool");
    EXPECT_EQ(json["steps"][1]["state"].asString(), "failed");
    EXPECT_THAT(json["steps"][1]["details"][0].asString(), HasSubstr("CS 3354"));
    EXPECT_EQ(json["steps"][0]["thought"].asString(), "Moving it.");
    EXPECT_FALSE(json["steps"][2].isMember("thought"));
    EXPECT_TRUE(json["steps"][2]["ms"].isInt());
    EXPECT_FALSE(json["touched"]["schedule"].asBool());
    EXPECT_TRUE(json["replanTicket"].isNull());
}

// Without a real time to offer, the model offered "a different time on Friday", so the
// student's "Yes, do that." had nothing to refer to.
TEST_F(ChatTest, ARefusedMoveTellsTheModelTheNearestOpenTimes) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse("CS 3354", {{{Day::Thu, hm(18), hm(19, 15)}, MeetingKind::Lecture}});
    const auto essay = addTask(alice, "Essay", kNow + 5 * kDay);
    schedules.replace(alice, {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}});
    model.script = {act("Moving it.", {call("m1", "move_block", R"({"block":"B1","day":"Thu","start":"18:00"})")}),
                    say("That's your lecture. Want Thursday at 5:00 PM instead?")};

    const auto run = send("move my essay block to Thursday 6pm");
    const auto results = model.toolResults(1);
    ASSERT_THAT(results, SizeIs(1));
    EXPECT_FALSE(results[0].second["ok"].asBool());
    const auto open = strings(results[0].second["openTimes"]);
    ASSERT_THAT(open, SizeIs(3));
    EXPECT_EQ(open[0], "Thu Nov 26, 5:00 PM-6:00 PM") << "the nearest hour that ends as the lecture starts";
    EXPECT_THAT(run.steps[1].details, Not(Contains(HasSubstr("5:00 PM")))) << "the student's step shows only why";
}

TEST_F(ChatTest, OpenTimesAreMovesTheScheduleAccepts) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addCourse("CS 3354", {{{Day::Thu, hm(18), hm(19, 15)}, MeetingKind::Lecture}});
    const auto essay = addTask(alice, "Essay", kNow + 5 * kDay);
    const auto lab = addTask(alice, "Lab", kNow + 5 * kDay);
    const TimeRange monday{Day::Mon, hm(16), hm(17)};
    const std::vector<StudyBlock> blocks = {{"Essay", essay.id, monday}, {"Lab", lab.id, {Day::Thu, hm(16), hm(17)}}};
    schedules.replace(alice, blocks);
    const TimeRange lecture{Day::Thu, hm(18), hm(19)};

    const auto open = schedule.openTimes(alice, {essay.id, monday}, lecture, kNow, 3);
    ASSERT_THAT(open, SizeIs(3));
    for (const auto& to : open) {
        EXPECT_EQ(to.length(), 60) << toString(to);
        EXPECT_TRUE(schedule.moveBlock(alice, {essay.id, monday, to, ""}, kNow).ok()) << toString(to);
        schedules.replace(alice, blocks);
    }
    EXPECT_EQ(open[0], (TimeRange{Day::Thu, hm(19, 15), hm(20, 15)}))
        << "Thu 5:00 PM is 15 min after the Lab block, under the break; 7:15 PM is the next nearest";
    EXPECT_FALSE(open[0].overlaps(open[1]) || open[0].overlaps(open[2]) || open[1].overlaps(open[2]))
        << "distinct choices, not 7:15, 7:30 and 7:45 PM";

    const auto inPlace = schedule.openTimes(alice, {lab.id, blocks[1].time}, lecture, kNow, 7 * 96);
    EXPECT_THAT(inPlace, Not(Contains(blocks[1].time))) << "never offer the block's own time";

    const Timestamp thursday1730 = makeTimestamp(2026, 11, 26, 23, 30);  // 5:30 PM local
    const auto later = schedule.openTimes(alice, {essay.id, monday}, lecture, thursday1730, 7 * 96);
    ASSERT_THAT(later, Not(IsEmpty()));
    for (const auto& to : later) {
        EXPECT_TRUE(to.day > Day::Thu || (to.day == Day::Thu && to.start >= hm(17, 30))) << "already past: " << toString(to);
    }
    EXPECT_THAT(schedule.openTimes(alice, {"no-such-task", monday}, lecture, kNow, 3), IsEmpty());
}

TEST_F(ChatTest, EveryToolCallGetsExactlyOneToolResult) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    model.script = {act("", {call("a", "set_task_status", R"({"task":"T1","status":"COMPLETED"})"),
                             ToolCall{"b", "set_task_status", Json::Value()},
                             call("c", "launch_rockets", "{}"),
                             call("d", "set_task_status", R"({"task":"T1","status":"IN_PROGRESS"})")}),
                    say("Marked it done.")};

    const auto run = send("mark the essay done");
    EXPECT_THAT(states(run), ElementsAre(State::Done, State::Done, State::Failed, State::Skipped, State::Skipped,
                                         State::Done));
    EXPECT_EQ(run.steps[2].detail, "The action's arguments weren't valid JSON.");
    EXPECT_EQ(run.steps[4].detail, "An earlier action in this turn failed.");
    EXPECT_EQ(statusOf(essay), TaskStatus::Completed) << "the call after the failure didn't run";

    ASSERT_THAT(model.seen, SizeIs(2));
    std::vector<std::string> answered;
    for (const auto& [id, result] : model.toolResults(1)) {
        answered.push_back(id);
        EXPECT_TRUE(result.isMember("ok")) << id;
    }
    EXPECT_THAT(answered, ElementsAre("a", "b", "c", "d"));
    const auto& messages = model.seen[1];
    EXPECT_EQ(messages[2].role, ChatMessage::Role::Assistant);
    EXPECT_THAT(messages[2].toolCalls, SizeIs(4));
    EXPECT_THAT(messages, SizeIs(2 + 1 + 4)) << "system, user, the tool calls, one result each";
}

TEST_F(ChatTest, AnUnknownHandleOrToolIsRejectedBeforeAnyControllerRuns) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    model.script = {act("", {call("x", "set_task_status", R"({"task":"T9","status":"COMPLETED"})")}),
                    act("", {call("y", "launch_rockets", "{}")}),
                    say("I can't find a task called Physics.")};

    const auto run = send("mark physics done");
    ASSERT_THAT(run.steps, SizeIs(5));
    EXPECT_EQ(run.steps[1].title, "Change a deadline's status");
    EXPECT_EQ(run.steps[1].state, State::Failed);
    EXPECT_EQ(run.steps[1].detail, "There's no deadline T9 on the student's list.");
    EXPECT_EQ(run.steps[3].title, "Use an unknown action (launch_rockets)");
    EXPECT_EQ(run.steps[3].state, State::Failed);
    EXPECT_EQ(model.toolResults(1)[0].second["error"].asString(), "There's no deadline T9 on the student's list.");
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
    EXPECT_FALSE(run.tasksTouched || run.scheduleTouched);
    EXPECT_EQ(run.reply, "I can't find a task called Physics.");
}

TEST_F(ChatTest, TheRoundCapStopsTheRun) {
    addTask(alice, "Essay", kNow + 2 * kDay);
    model.script = {act("Again.", {call("r", "set_task_status", R"({"task":"T1","status":"IN_PROGRESS"})")})};

    const auto run = send("keep going");
    EXPECT_THAT(model.seen, SizeIs(5));
    EXPECT_THAT(run.steps, SizeIs(10));
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_THAT(*run.reply, HasSubstr("Here's what happened:\n- Marked **Essay** in progress"));
}

TEST_F(ChatTest, TheToolCapStopsTheRun) {
    addTask(alice, "Essay", kNow + 2 * kDay);
    std::vector<ToolCall> calls;
    for (int i = 0; i < 10; ++i) {
        calls.push_back(call("t" + std::to_string(i), "set_task_status",
                             i % 2 ? R"({"task":"T1","status":"NOT_STARTED"})" : R"({"task":"T1","status":"IN_PROGRESS"})"));
    }
    model.script = {act("", calls), say("Done.")};

    const auto run = send("toggle it ten times");
    EXPECT_THAT(model.seen, SizeIs(1)) << "no model call after the cap refused an action";
    ASSERT_THAT(run.steps, SizeIs(11));
    const auto all = states(run);
    EXPECT_EQ(std::count(all.begin(), all.end(), State::Done), 9);  // the think step + 8 actions
    EXPECT_EQ(run.steps[9].state, State::Skipped);
    EXPECT_EQ(run.steps[9].detail, "This request already used its 8 actions.");
    EXPECT_EQ(run.steps[10].state, State::Skipped);
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_THAT(*run.reply, HasSubstr("Here's what happened:"));
}

TEST_F(ChatTest, NoNewModelCallAfterTheTimeBudget) {
    ChatAssistant hurried{users, taskRepo, tasks, schedule, planner, model, hook, {5, 8, std::chrono::milliseconds(0)}};
    model.script = {act("", {call("q", "create_task", R"({"title":"Quiz","course":"none","type":"exam",
                                  "due":{"date":"2026-11-27","time":"10:00"},"estimatedMinutes":60,"priority":2})")}),
                    say("Added.")};

    const auto run = sendWith(hurried, "add a quiz friday 10am");
    EXPECT_THAT(model.seen, SizeIs(1));
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_EQ(run.reply, "Here's what happened:\n- Added **Quiz**, due Fri Nov 27, 10:00 AM");
}

TEST_F(ChatTest, TheModelFailingAfterAWriteStillEndsDoneWithTheBackendsSummary) {
    model.script = {act("", {call("q", "create_task", R"({"title":"Quiz","course":"none","type":"exam",
                                  "due":{"date":"2026-11-27","time":"10:00"},"estimatedMinutes":60,"priority":2})")})};
    model.failAt = 1;

    const auto run = send("add a quiz friday 10am");
    EXPECT_EQ(run.status, ChatRun::Status::Done);
    EXPECT_EQ(run.reply, "Here's what happened:\n- Added **Quiz**, due Fri Nov 27, 10:00 AM");
    EXPECT_THAT(states(run), ElementsAre(State::Done, State::Done, State::Failed));
    EXPECT_EQ(run.steps[2].detail, "The AI didn't answer");
    EXPECT_THAT(taskRepo.listTasks(alice, {}), SizeIs(1));
    EXPECT_TRUE(run.tasksTouched);
}

TEST_F(ChatTest, TheModelFailingBeforeAnyWriteFailsTheRun) {
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    model.failAt = 0;
    const auto run = send("mark the essay done");
    EXPECT_EQ(run.status, ChatRun::Status::Failed);
    EXPECT_EQ(run.reply, "The AI assistant is unavailable right now. Your deadlines and schedule are unaffected.");
    EXPECT_THAT(states(run), ElementsAre(State::Failed));
    EXPECT_EQ(statusOf(essay), TaskStatus::NotStarted);
}

TEST_F(ChatTest, ReplanWeekRunsTheRealPlannerAtMostOnce) {
    ASSERT_TRUE(settings.save(alice, weekdayEvenings()));
    addTask(alice, "Physics lab", kNow + 3 * kDay);
    model.script = {act("Rebuilding.", {call("r1", "replan_week", "{}"), call("r2", "replan_week", "{}")}),
                    act("", {call("r3", "replan_week", "{}")}),
                    say("Your week is rebuilt.")};

    const auto run = send("replan my week");
    EXPECT_THAT(agentRuns.recent(alice, 5), SizeIs(1));
    EXPECT_THAT(states(run), ElementsAre(State::Done, State::Done, State::Skipped, State::Done, State::Skipped,
                                         State::Done));
    EXPECT_EQ(run.steps[1].title, "Rebuild this week's plan");
    EXPECT_EQ(run.steps[1].detail, "1 study task");
    EXPECT_EQ(run.steps[2].detail, "This week's plan was already rebuilt in this request.");
    const auto blocks = schedules.getActiveStudyItems(alice);
    ASSERT_THAT(blocks, SizeIs(1));
    EXPECT_EQ(blocks[0].title, "Physics lab");
    const auto results = model.toolResults(1);
    EXPECT_THAT(results[0].second["blocks"][0].asString(), HasSubstr("B1: Mon Nov 23, 4:00 PM-5:00 PM: Physics lab"));
    EXPECT_TRUE(results[1].second["skipped"].asBool());
    EXPECT_TRUE(run.scheduleTouched);
    EXPECT_EQ(hookCalls, 0) << "the week was just rebuilt, so no background re-plan";
}

TEST_F(ChatTest, TheTimelineIsPublishedAsItGrows) {
    model.script = {act("Adding it.", {call("q", "create_task", R"({"title":"Quiz","course":"none","type":"exam",
                                            "due":{"date":"2026-11-27","time":"10:00"},"estimatedMinutes":60,"priority":2})")}),
                    say("Added.")};
    const auto run = send("add a quiz friday 10am");

    ASSERT_THAT(published, Not(IsEmpty()));
    EXPECT_THAT(published.front().steps, SizeIs(1));
    EXPECT_EQ(published.front().steps[0].state, State::Running);
    std::map<int, std::vector<State>> seen;
    for (std::size_t i = 0; i < published.size(); ++i) {
        const auto& snapshot = published[i];
        if (i > 0) EXPECT_GE(snapshot.steps.size(), published[i - 1].steps.size());
        const bool last = i + 1 == published.size();
        EXPECT_EQ(snapshot.status == ChatRun::Status::Running, !last);
        EXPECT_EQ(snapshot.reply.has_value(), last);
        for (const auto& step : snapshot.steps) {
            auto& history = seen[step.id];
            if (history.empty() || history.back() != step.state) history.push_back(step.state);
        }
    }
    for (const auto& [id, history] : seen) {
        EXPECT_LE(history.size(), 2u) << "step " << id << " changed state more than once";
        if (history.size() == 2) EXPECT_EQ(history[0], State::Running) << "step " << id;
    }
    EXPECT_EQ(published.back().steps.size(), run.steps.size());
}

TEST_F(ChatTest, TheToolsOfferExactlyTheStudentsHandles) {
    addCourse("CS 3354");
    const auto essay = addTask(alice, "Essay", kNow + 2 * kDay);
    addTask(alice, "Lab report", kNow + 3 * kDay);
    schedules.replace(alice, {{"Essay", essay.id, {Day::Mon, hm(16), hm(17)}}});
    send("hi");

    const auto& tools = model.toolsSeen[0];
    std::vector<std::string> names;
    for (const auto& t : tools) names.push_back(t.name);
    EXPECT_THAT(names, ElementsAre("create_task", "set_task_status", "move_block", "remove_block", "replan_week"));
    EXPECT_THAT(strings(offered(tools, "set_task_status")->parameters["properties"]["task"]["enum"]), ElementsAre("T1", "T2"));
    EXPECT_THAT(strings(offered(tools, "move_block")->parameters["properties"]["block"]["enum"]), ElementsAre("B1"));
    EXPECT_THAT(strings(offered(tools, "create_task")->parameters["properties"]["course"]["enum"]),
                ElementsAre("CS 3354", "none"));
    const std::string& system = model.seen[0][0].text;
    EXPECT_THAT(system, HasSubstr("T1: [NOT_STARTED] Essay"));
    EXPECT_THAT(system, HasSubstr("T2: [NOT_STARTED] Lab report"));
    EXPECT_THAT(system, HasSubstr("B1: Mon Nov 23, 4:00 PM-5:00 PM: Essay"));
    EXPECT_THAT(system, Not(HasSubstr("can't change")));

    schedules.replace(alice, {});
    for (const auto& t : taskRepo.listTasks(alice, {})) ASSERT_TRUE(tasks.deleteTask(alice, t.id).ok());
    send("hi");
    names.clear();
    for (const auto& t : model.toolsSeen[1]) names.push_back(t.name);
    EXPECT_THAT(names, ElementsAre("create_task", "replan_week")) << "no empty handle enums";
}

TEST_F(ChatTest, WithoutToolSupportItOnlyAnswers) {
    model.tools = false;
    model.script = {say("Your essay is due Wednesday.")};
    const auto run = send("move my essay to Thursday");
    EXPECT_THAT(model.toolsSeen[0], IsEmpty());
    EXPECT_THAT(model.seen[0][0].text, HasSubstr("you only answer"));
    EXPECT_THAT(run.steps, SizeIs(1));
    EXPECT_EQ(run.reply, "Your essay is due Wednesday.");
}

// Every message after the system prompt, as (role, text).
std::vector<std::pair<ChatMessage::Role, std::string>> turns(const std::vector<ChatMessage>& messages) {
    std::vector<std::pair<ChatMessage::Role, std::string>> out;
    for (std::size_t i = 1; i < messages.size(); ++i) out.emplace_back(messages[i].role, messages[i].text);
    return out;
}

// In the system prompt, the model read earlier turns as a transcript about "the student" and
// sometimes answered "Yes, do that." with its own third-person deliberation.
TEST_F(ChatTest, EarlierTurnsReachTheModelAsTheConversationItself) {
    using Role = ChatMessage::Role;
    const std::vector<ChatHistoryEntry> history = {
        {ChatHistoryEntry::Role::Student, "Move my essay block to Thursday at 6 PM"},
        {ChatHistoryEntry::Role::Assistant, "That's your CS 3354 lecture. Want me to move it to Thursday at 5:00 PM?"}};
    send("Yes, do that.", history);

    using ::testing::Pair;
    ASSERT_THAT(model.seen, SizeIs(1));
    const auto& messages = model.seen[0];
    ASSERT_THAT(messages, SizeIs(4));
    EXPECT_EQ(messages[0].role, Role::System);
    EXPECT_THAT(turns(messages),
                ElementsAre(Pair(Role::User, "Move my essay block to Thursday at 6 PM"),
                            Pair(Role::Assistant, "That's your CS 3354 lecture. Want me to move it to Thursday at 5:00 PM?"),
                            Pair(Role::User, "Yes, do that.")));
    EXPECT_THAT(messages[0].text, Not(HasSubstr("Move my essay block")));
    EXPECT_THAT(messages[0].text, Not(HasSubstr("5:00 PM?")));
}

TEST_F(ChatTest, OnlyTheLastSixHistoryEntriesAreSentEachCutTo2000Characters) {
    using Role = ChatMessage::Role;
    std::vector<ChatHistoryEntry> history;
    for (const char* word : {"alpha", "bravo", "charlie", "delta", "echo", "foxtrot", "golf"}) {
        history.push_back({ChatHistoryEntry::Role::Student, word});
    }
    history.push_back({ChatHistoryEntry::Role::Assistant, std::string(3000, 'x')});
    send("actually make it Thursday", history);

    using ::testing::Pair;
    const auto& messages = model.seen[0];
    EXPECT_THAT(turns(messages),
                ElementsAre(Pair(Role::User, "charlie"), Pair(Role::User, "delta"), Pair(Role::User, "echo"),
                            Pair(Role::User, "foxtrot"), Pair(Role::User, "golf"),
                            Pair(Role::Assistant, std::string(2000, 'x')),
                            Pair(Role::User, "actually make it Thursday")));
}

TEST_F(ChatTest, ChecksTheMessageAndTheAccount) {
    EXPECT_EQ(ChatAssistant::checkMessage("   ").error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(ChatAssistant::checkMessage(std::string(2001, 'a')).error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(ChatAssistant::checkMessage("  hi \n").value(), "hi");

    const auto run = assistant.run("nobody", "hi", kNow);
    EXPECT_EQ(run.status, ChatRun::Status::Failed);
    EXPECT_THAT(model.seen, IsEmpty());
}

}  // namespace
}  // namespace cramberry
