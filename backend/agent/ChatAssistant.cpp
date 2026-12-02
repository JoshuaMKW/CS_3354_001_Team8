#include "agent/ChatAssistant.h"

#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <regex>
#include <variant>

#include "agent/Planning.h"
#include "common/Json.h"

namespace cramberry {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t kMaxMessage = 2000;
constexpr std::size_t kMaxHistory = 6;
constexpr std::size_t kOpenTimes = 3;
constexpr int kDateTableDays = 14;
constexpr const char* kNoCourse = "none";
constexpr const char* kUnavailable =
    "The AI assistant is unavailable right now. Your deadlines and schedule are unaffected.";

constexpr const char* kInstruction =
    "You are Cramberry's study assistant. You answer the student's questions about their deadlines and "
    "schedule below, and you change them with your tools when they ask. Each tool goes through the "
    "app's own checks and tells you what happened.\n"
    "- Words: a deadline is something the student enters with a due date (an assignment, exam, quiz or "
    "project) and the study time it needs. A study task is a block of study time on this week's calendar, "
    "scheduled for one deadline. Say deadline and study task to the student; never call a deadline a task.\n"
    "- Act on a clear request without asking for confirmation. Only do what the student asks in this "
    "message.\n"
    "- When you call tools, first write one short sentence for the student saying what you're about to "
    "do, such as \"I'll add your quiz, then rebuild your week.\" Call every tool you need in the same turn "
    "when you can; they run in the order given.\n"
    "- In tool calls, refer to deadlines and study tasks only by their handles (T1, B1) and to courses by "
    "their codes, from the lists below or from tool results. If the student names a deadline or study task "
    "that isn't listed, don't call a tool for it: say you can't find it, using the name they gave. If a "
    "request is ambiguous, ask instead.\n"
    "- If a tool fails, don't try the same change again. Tell the student why in plain words, using the "
    "reason the tool gave. When a refused move lists openTimes, offer the first one by day and time and ask "
    "if you should move it there.\n"
    "- When you're done, answer in one to three short sentences (markdown lists and **bold** are fine). "
    "Mention only changes a tool result confirmed, and don't list every study task.\n"
    "- The student never sees handles, so never write T1, B1 or any other handle, and don't say which "
    "handle is which. Name deadlines by title and study tasks by day and time.\n"
    "Every time you read or write is the student's local time. Look dates up in the Dates list; don't "
    "work them out.";

constexpr const char* kReadOnlyInstruction =
    "You are Cramberry's study assistant. Answer the student's questions about their deadlines and the "
    "study tasks scheduled for them below, short and practical (markdown lists and **bold** are fine). In "
    "this setup you only answer: for a change, tell them which page does it (Create Schedule for "
    "deadlines, Edit Schedule for study tasks). Never call a deadline a task. Every time below is the "
    "student's local time.";

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// Cuts to at most `limit` bytes without splitting a UTF-8 character.
std::string cut(std::string text, std::size_t limit) {
    if (text.size() <= limit) return text;
    while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) --limit;
    text.resize(limit);
    return text;
}

std::string lowerFirst(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[0])));
    return text;
}

std::string isoDate(LocalDate date) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u", date.year, date.month, date.day);
    return buf;
}

std::optional<LocalDate> parseIsoDate(const std::string& text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;
    for (const std::size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (!std::isdigit(static_cast<unsigned char>(text[i]))) return std::nullopt;
    }
    const LocalDate date{std::stoi(text.substr(0, 4)), static_cast<unsigned>(std::stoi(text.substr(5, 2))),
                         static_cast<unsigned>(std::stoi(text.substr(8, 2)))};
    if (!date.isValid()) return std::nullopt;
    return date;
}

std::string statusWords(TaskStatus status) {
    switch (status) {
        case TaskStatus::NotStarted: return "not started";
        case TaskStatus::InProgress: return "in progress";
        case TaskStatus::Completed: return "done";
    }
    return "not started";
}

// Everything one run knows about the student. The model sees only handles (T1, B1). Handles are
// append-only: a write that creates or moves something hands out the next one, and an old
// handle never changes meaning, so a stale one fails safely at the controller.
struct ChatSnapshot {
    Student student;
    LocalClock clock;
    PlanningWeek week;
    Timestamp now = 0;
    std::vector<Task> tasks;         // index i <-> "T{i+1}"
    std::vector<StudyBlock> blocks;  // index i <-> "B{i+1}"
    std::map<std::string, std::string> courseIdByCode;
    std::map<std::string, std::string> courseCodeById;

    static std::string handle(char prefix, std::size_t index) { return prefix + std::to_string(index + 1); }

    template <typename T>
    static std::vector<std::string> handles(char prefix, const std::vector<T>& items) {
        std::vector<std::string> out;
        for (std::size_t i = 0; i < items.size(); ++i) out.push_back(handle(prefix, i));
        return out;
    }

    template <typename T>
    static T* find(char prefix, std::vector<T>& items, const std::string& wanted) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (handle(prefix, i) == wanted) return &items[i];
        }
        return nullptr;
    }

    Task* task(const std::string& wanted) { return find('T', tasks, wanted); }
    const StudyBlock* block(const std::string& wanted) { return find('B', blocks, wanted); }

    std::string addTask(Task task) {
        tasks.push_back(std::move(task));
        return handle('T', tasks.size() - 1);
    }
    std::string addBlock(StudyBlock block) {
        blocks.push_back(std::move(block));
        return handle('B', blocks.size() - 1);
    }

    // The model's text with any handle it let slip ("Quiz (T3)", "B1 at 4:00 PM") taken out or
    // named, since the student never sees handles.
    std::string withoutHandles(const std::string& text) const {
        static const std::regex handlePattern(R"((\s?\()?\b([TB])([0-9]+)\b(\))?)");
        std::string out;
        auto last = text.cbegin();
        for (std::sregex_iterator it(text.begin(), text.end(), handlePattern), end; it != end; ++it) {
            const auto& m = *it;
            const std::size_t i = std::stoul(m[3].str()) - 1;
            const bool task = m[2].str() == "T";
            if (i >= (task ? tasks.size() : blocks.size())) continue;
            out.append(last, m[0].first);
            if (!(m[1].matched && m[4].matched)) {
                out += m[1].str() + (task ? tasks[i].title : blocks[i].title + " study task") + m[4].str();
            }
            last = m[0].second;
        }
        out.append(last, text.cend());
        return out;
    }

    std::string courseOf(const Task& t) const {
        const auto it = courseCodeById.find(t.courseId);
        return it == courseCodeById.end() ? "" : it->second;
    }

    // "Wed Dec 2, 4:00 PM-5:00 PM"
    std::string blockTime(const TimeRange& time) const {
        return clock.formatDate(week.toUtc(time.day, time.start)) + ", " + clock12(time.start) + "-" +
               clock12(time.end);
    }

    // "T7: [NOT_STARTED] CS 3354 Quiz (CS 3354), exam, due Fri Dec 4, 10:00 AM, 120 min of study, priority 1"
    std::string taskLine(std::size_t i) const {
        const Task& t = tasks[i];
        std::string text = handle('T', i) + ": [" + toString(t.status) + "] " + t.title;
        if (const auto course = courseOf(t); !course.empty()) text += " (" + course + ")";
        return text + ", " + toString(t.type) + ", due " + clock.format(t.dueAt) + ", " +
               std::to_string(t.estimatedMinutes) + " min of study, priority " + std::to_string(t.priority) +
               (t.isOverdue(now) ? ", OVERDUE" : "");
    }

    std::string blockLine(std::size_t i) const {
        const StudyBlock& b = blocks[i];
        const bool past = week.toUtc(b.time.day, b.time.end) <= now;
        return handle('B', i) + ": " + blockTime(b.time) + ": " + b.title + (past ? " (already past)" : "");
    }

    std::string contextText() const {
        std::string text = "Student: " + student.name + "\nNow: " + clock.format(now) + "\n";
        text += "Dates (look dates up here; don't work them out):\n";
        for (int i = 0; i < kDateTableDays; ++i) {
            const Timestamp day = now + static_cast<Timestamp>(i) * kMinutesPerDay;
            text += "- " + clock.formatDate(day) + " = " + isoDate(clock.dateOf(day)) +
                    (i == 0 ? " (today)" : i == 1 ? " (tomorrow)" : "") + "\n";
        }
        text += "Course codes:";
        for (const auto& [code, id] : courseIdByCode) text += " " + code + ";";
        text += courseIdByCode.empty() ? " none yet\n" : "\n";

        text += "Deadlines (handle: [status] title (course), type, due, study time needed, priority 1=high):\n";
        for (std::size_t i = 0; i < tasks.size(); ++i) text += "- " + taskLine(i) + "\n";
        if (tasks.empty()) text += "- none\n";

        text += "This week's study tasks (handle: when, the deadline it is for):\n";
        for (std::size_t i = 0; i < blocks.size(); ++i) text += "- " + blockLine(i) + "\n";
        if (blocks.empty()) text += "- none\n";
        return text;
    }
};

ChatSnapshot makeSnapshot(const Student& student, const ITaskRepository& taskRepo,
                          const ScheduleController& schedule, Timestamp now) {
    ChatSnapshot snap;
    snap.student = student;
    snap.clock = {student.utcOffsetMinutes};
    snap.week = planningWeek(now, student.utcOffsetMinutes);
    snap.now = now;
    for (const auto& c : taskRepo.listCourses(student.id)) {
        const std::string code = c.code.empty() ? c.name : c.code;
        snap.courseIdByCode[code] = c.id;
        snap.courseCodeById[c.id] = code;
    }
    for (auto& t : taskRepo.listTasks(student.id, {})) {
        if (t.status == TaskStatus::Completed && t.dueAt < now - 7 * kMinutesPerDay) continue;
        snap.tasks.push_back(std::move(t));
    }
    snap.blocks = schedule.current(student.id);
    std::sort(snap.blocks.begin(), snap.blocks.end(), [](const StudyBlock& a, const StudyBlock& b) {
        return std::pair(a.time.day, a.time.start) < std::pair(b.time.day, b.time.start);
    });
    return snap;
}

// ---------------------------------------------------------------- tools

struct CreateTask {
    Task draft;  // dueAt already UTC, courseId resolved
};
struct SetTaskStatus {
    std::string handle;
    TaskStatus to;
};
struct MoveBlock {
    std::string handle;
    StudyBlock block;
    TimeRange to;  // same length as block.time
};
struct RemoveBlock {
    std::string handle;
    StudyBlock block;
};
struct ReplanWeek {};
using ChatAction = std::variant<CreateTask, SetTaskStatus, MoveBlock, RemoveBlock, ReplanWeek>;

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

Error unusable(std::string message) { return {ErrorCode::Unprocessable, std::move(message), {}}; }

Json::Value stringField() {
    Json::Value v;
    v["type"] = "string";
    return v;
}

Json::Value integerField() {
    Json::Value v;
    v["type"] = "integer";
    return v;
}

Json::Value enumField(const std::vector<std::string>& values) {
    Json::Value v = stringField();
    for (const auto& value : values) v["enum"].append(value);
    return v;
}

Json::Value patternField(const char* pattern) {
    Json::Value v = stringField();
    v["pattern"] = pattern;
    return v;
}

Json::Value clockField() { return patternField("^([01][0-9]|2[0-3]):[0-5][0-9]$"); }

Json::Value dayField() { return enumField({"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"}); }

Json::Value objectField(const std::vector<std::pair<std::string, Json::Value>>& properties) {
    Json::Value v;
    v["type"] = "object";
    v["additionalProperties"] = false;
    v["properties"] = Json::objectValue;
    v["required"] = Json::arrayValue;
    for (const auto& [name, schema] : properties) {
        v["properties"][name] = schema;
        v["required"].append(name);
    }
    return v;
}

std::string text(const Json::Value& args, const char* name) {
    return args[name].isString() ? trim(args[name].asString()) : "";
}

// One row per tool. The tool declarations the model sees and the argument parser are both
// derived from this table, so they can't drift.
struct ToolSpec {
    const char* name;
    const char* description;
    const char* title;  // the step's title when the arguments are unusable
    Json::Value (*parameters)(const ChatSnapshot&);
    Outcome<ChatAction> (*parse)(const Json::Value&, ChatSnapshot&);
    bool (*available)(const ChatSnapshot&);  // no deadlines -> no set_task_status, so no empty enums
};

const ToolSpec kTools[] = {
    {"create_task",
     "Add a deadline. due.date comes from the Dates list and due.time is 24-hour \"HH:MM\", both the "
     "student's local time; with no time given use \"23:59\". course is one of the course codes, or "
     "\"none\". type is exam for quizzes, tests and exams. estimatedMinutes is the study time the deadline "
     "needs, 60 by default; priority is 1 high, 2 medium (default) or 3 low.",
     "Add a deadline",
     [](const ChatSnapshot& snap) {
         std::vector<std::string> courses;
         for (const auto& [code, id] : snap.courseIdByCode) courses.push_back(code);
         courses.push_back(kNoCourse);
         return objectField({{"title", stringField()},
                             {"course", enumField(courses)},
                             {"type", enumField({"assignment", "exam", "other"})},
                             {"due", objectField({{"date", patternField("^[0-9]{4}-[0-9]{2}-[0-9]{2}$")},
                                                  {"time", clockField()}})},
                             {"estimatedMinutes", integerField()},
                             {"priority", integerField()}});
     },
     [](const Json::Value& args, ChatSnapshot& snap) -> Outcome<ChatAction> {
         Task draft;
         draft.title = text(args, "title");
         if (draft.title.empty()) return unusable("The new deadline had no title.");
         const std::string course = text(args, "course");
         if (!course.empty() && course != kNoCourse) {
             const auto it = snap.courseIdByCode.find(course);
             if (it == snap.courseIdByCode.end()) return unusable("There's no course called " + course + ".");
             draft.courseId = it->second;
         }
         const auto type = parseTaskType(text(args, "type").empty() ? "assignment" : text(args, "type"));
         if (!type) return unusable("\"" + text(args, "type") + "\" isn't a deadline type.");
         draft.type = *type;
         const auto date = parseIsoDate(text(args["due"], "date"));
         const auto minute = json::parseClock(text(args["due"], "time").empty() ? "23:59" : text(args["due"], "time"));
         if (!date || !minute) {
             return unusable("The due date (" + text(args["due"], "date") + " " + text(args["due"], "time") +
                             ") isn't a real date and time.");
         }
         draft.dueAt = snap.clock.toUtc(*date, *minute);
         draft.estimatedMinutes = args["estimatedMinutes"].isInt() ? args["estimatedMinutes"].asInt() : 60;
         draft.priority = args["priority"].isInt() ? args["priority"].asInt() : 2;
         return ChatAction{CreateTask{std::move(draft)}};
     },
     [](const ChatSnapshot&) { return true; }},

    {"set_task_status", "Set a deadline's status: COMPLETED for done or finished, IN_PROGRESS for started.",
     "Change a deadline's status",
     [](const ChatSnapshot& snap) {
         return objectField({{"task", enumField(ChatSnapshot::handles('T', snap.tasks))},
                             {"status", enumField({"NOT_STARTED", "IN_PROGRESS", "COMPLETED"})}});
     },
     [](const Json::Value& args, ChatSnapshot& snap) -> Outcome<ChatAction> {
         const std::string handle = text(args, "task");
         if (!snap.task(handle)) return unusable("There's no deadline " + handle + " on the student's list.");
         const auto status = parseTaskStatus(text(args, "status"));
         if (!status) return unusable("\"" + text(args, "status") + "\" isn't a deadline status.");
         return ChatAction{SetTaskStatus{handle, *status}};
     },
     [](const ChatSnapshot& snap) { return !snap.tasks.empty(); }},

    {"move_block",
     "Move one study task to a new day and 24-hour start time this week; it keeps its length. The app "
     "refuses a time outside study hours or on a class.",
     "Move a study task",
     [](const ChatSnapshot& snap) {
         return objectField({{"block", enumField(ChatSnapshot::handles('B', snap.blocks))},
                             {"day", dayField()},
                             {"start", clockField()}});
     },
     [](const Json::Value& args, ChatSnapshot& snap) -> Outcome<ChatAction> {
         const std::string handle = text(args, "block");
         const StudyBlock* block = snap.block(handle);
         if (!block) return unusable("There's no study task " + handle + " on the student's schedule.");
         const auto day = json::parseDay(text(args, "day"));
         const auto start = json::parseClock(text(args, "start"));
         if (!day || !start) return unusable("The new time isn't a real day and 24-hour time.");
         const TimeRange to{*day, *start, *start + block->time.length()};
         if (!to.isValid()) return unusable("Moving " + block->title + " there would run past midnight.");
         return ChatAction{MoveBlock{handle, *block, to}};
     },
     [](const ChatSnapshot& snap) { return !snap.blocks.empty(); }},

    {"remove_block", "Delete one study task.", "Remove a study task",
     [](const ChatSnapshot& snap) {
         return objectField({{"block", enumField(ChatSnapshot::handles('B', snap.blocks))}});
     },
     [](const Json::Value& args, ChatSnapshot& snap) -> Outcome<ChatAction> {
         const std::string handle = text(args, "block");
         const StudyBlock* block = snap.block(handle);
         if (!block) return unusable("There's no study task " + handle + " on the student's schedule.");
         return ChatAction{RemoveBlock{handle, *block}};
     },
     [](const ChatSnapshot& snap) { return !snap.blocks.empty(); }},

    {"replan_week",
     "Rebuild this week's study tasks from the current deadlines and study preferences. Call it once, after "
     "any deadline changes, when the student asks to replan, rebuild or regenerate their week or to schedule "
     "study time. It replaces every study task, so don't also move study tasks in the same request.",
     "Rebuild this week's plan", [](const ChatSnapshot&) { return objectField({}); },
     [](const Json::Value&, ChatSnapshot&) -> Outcome<ChatAction> { return ChatAction{ReplanWeek{}}; },
     [](const ChatSnapshot&) { return true; }},
};

std::vector<ToolDeclaration> declarations(const ChatSnapshot& snap) {
    std::vector<ToolDeclaration> out;
    for (const auto& spec : kTools) {
        if (spec.available(snap)) out.push_back({spec.name, spec.description, spec.parameters(snap)});
    }
    return out;
}

// The step's title, in the student's local time.
std::string title(const ChatAction& action, ChatSnapshot& snap) {
    return std::visit(
        Overloaded{
            [&](const CreateTask& a) { return "Add " + a.draft.title + ", due " + snap.clock.format(a.draft.dueAt); },
            [&](const SetTaskStatus& a) { return "Mark " + snap.task(a.handle)->title + " " + statusWords(a.to); },
            [&](const MoveBlock& a) {
                return "Move " + a.block.title + " study task to " + dayName(a.to.day) + " " + clock12(a.to.start);
            },
            [&](const RemoveBlock& a) {
                return "Remove " + a.block.title + " study task on " + dayName(a.block.time.day) + " " +
                       clock12(a.block.time.start);
            },
            [&](const ReplanWeek&) { return std::string("Rebuild this week's plan"); },
        },
        action);
}

struct Applied {
    std::string detail;    // for the step, e.g. "9 study tasks"
    std::string summary;   // past tense, for the fallback reply
    Json::Value forModel;  // the tool result: new handles and local times
};

// One run's mutable state. Owned by the one worker carrying the run out.
class Runner {
public:
    Runner(const IUserRepository& users, const ITaskRepository& taskRepo, TaskController& tasks,
           ScheduleController& schedule, AgentController& planner, IChatModel& model,
           const TasksChanged& onTasksChanged, const ChatLimits& limits,
           const ChatAssistant::Publish& publish)
        : users_(users),
          taskRepo_(taskRepo),
          tasks_(tasks),
          schedule_(schedule),
          planner_(planner),
          model_(model),
          onTasksChanged_(onTasksChanged),
          limits_(limits),
          publish_(publish) {}

    ChatRun go(const std::string& studentId, const std::string& message, Timestamp now,
               const std::vector<ChatHistoryEntry>& history) {
        studentId_ = studentId;
        now_ = now;
        const auto deadline = Clock::now() + limits_.budget;
        std::optional<std::string> reply;
        bool modelFailed = false;
        try {
            std::size_t think = begin(ChatStep::Kind::Think, "Reading your week");
            const auto student = users_.findById(studentId);
            if (!student) {
                finish(think, ChatStep::State::Failed, "Account not found");
                return end(ChatRun::Status::Failed, "I couldn't find your account. Please sign in again.");
            }
            snap_ = makeSnapshot(*student, taskRepo_, schedule_, now);
            const bool tools = model_.supportsTools();
            std::vector<ChatMessage> messages = {
                {ChatMessage::Role::System,
                 std::string(tools ? kInstruction : kReadOnlyInstruction) + "\n\n" + snap_.contextText(), {}, ""}};
            const std::size_t first = history.size() > kMaxHistory ? history.size() - kMaxHistory : 0;
            for (std::size_t i = first; i < history.size(); ++i) {
                const bool student = history[i].role == ChatHistoryEntry::Role::Student;
                messages.push_back({student ? ChatMessage::Role::User : ChatMessage::Role::Assistant,
                                    cut(history[i].text, kMaxMessage), {}, ""});
            }
            messages.push_back({ChatMessage::Role::User, message, {}, ""});

            for (int round = 1; round <= limits_.maxRounds && !stopped_; ++round) {
                if (round > 1) {
                    if (Clock::now() >= deadline) break;
                    think = begin(ChatStep::Kind::Think, "Thinking");
                }
                ModelTurn turn;
                try {
                    turn = model_.complete(messages, tools ? declarations(snap_) : std::vector<ToolDeclaration>{});
                } catch (const std::exception& e) {
                    LOG_WARN << "AI chat failed: " << e.what();
                    finish(think, ChatStep::State::Failed, "The AI didn't answer");
                    modelFailed = true;
                    break;
                }
                if (!tools || turn.toolCalls.empty()) {
                    finish(think, ChatStep::State::Done);
                    reply = snap_.withoutHandles(trim(turn.text));
                    break;
                }
                run_.steps[think].thought = snap_.withoutHandles(trim(turn.text));
                finish(think, ChatStep::State::Done);
                messages.push_back({ChatMessage::Role::Assistant, turn.text, turn.toolCalls, ""});
                failedThisTurn_ = false;
                for (const auto& call : turn.toolCalls) {
                    messages.push_back({ChatMessage::Role::Tool, json::write(runTool(call)), {}, call.id});
                }
            }
        } catch (const std::exception& e) {
            LOG_ERROR << "AI chat run failed: " << e.what();
            for (auto& step : run_.steps) {
                if (step.state == ChatStep::State::Running) step.state = ChatStep::State::Failed;
            }
            modelFailed = true;
        }

        // The Tasks page re-plans in the background after a task change; chat does the same,
        // unless this run already rebuilt the week or edited a block a background plan would undo.
        if (planInputsChanged_ && !replanned_ && !blockChanged_ && onTasksChanged_) {
            if (const auto ticket = onTasksChanged_(studentId)) run_.replanTicket = ticket;
        }
        if (reply && !reply->empty()) return end(ChatRun::Status::Done, *reply);
        if (modelFailed && !wrote()) return end(ChatRun::Status::Failed, kUnavailable);
        return end(ChatRun::Status::Done, fallbackReply());
    }

private:
    bool wrote() const { return run_.tasksTouched || run_.scheduleTouched; }

    void publish() {
        if (publish_) publish_(run_);
    }

    std::size_t begin(ChatStep::Kind kind, std::string title) {
        ChatStep step;
        step.id = static_cast<int>(run_.steps.size()) + 1;
        step.kind = kind;
        step.title = std::move(title);
        run_.steps.push_back(std::move(step));
        started_.push_back(Clock::now());
        publish();
        return run_.steps.size() - 1;
    }

    void finish(std::size_t index, ChatStep::State state, std::string detail = {},
                std::vector<std::string> details = {}) {
        ChatStep& step = run_.steps[index];
        step.state = state;
        step.detail = std::move(detail);
        step.details = std::move(details);
        step.ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started_[index]).count());
        publish();
    }

    Json::Value skip(std::string title, std::string why) {
        const std::size_t step = begin(ChatStep::Kind::Tool, std::move(title));
        run_.steps[step].state = ChatStep::State::Skipped;
        run_.steps[step].detail = why;
        publish();
        Json::Value result;
        result["ok"] = false;
        result["skipped"] = true;
        result["error"] = "Not run: " + lowerFirst(why);
        return result;
    }

    Json::Value fail(std::size_t step, const Error& error, const std::string& title) {
        finish(step, ChatStep::State::Failed, error.message, error.details);
        failedThisTurn_ = true;
        std::string why = error.message;
        if (!why.empty() && why.back() == '.') why.pop_back();
        lines_.push_back("Couldn't " + lowerFirst(title) + ": " + why +
                         (error.details.empty() ? "." : " (" + error.details.front() + ")."));
        Json::Value result;
        result["ok"] = false;
        result["error"] = error.message;
        result["details"] = Json::arrayValue;
        for (const auto& d : error.details) result["details"].append(d);
        return result;
    }

    // Runs one tool call and returns its result for the model. Every call gets exactly one.
    Json::Value runTool(const ToolCall& call) {
        const ToolSpec* spec = nullptr;
        for (const auto& s : kTools) {
            if (call.name == s.name) spec = &s;
        }
        const std::string fallbackTitle = spec ? spec->title : "Use an unknown action (" + call.name + ")";
        if (toolCalls_ >= limits_.maxToolCalls) {
            stopped_ = true;
            return skip(fallbackTitle, "This request already used its " + std::to_string(limits_.maxToolCalls) +
                                           " actions.");
        }
        if (failedThisTurn_) return skip(fallbackTitle, "An earlier action in this turn failed.");
        ++toolCalls_;

        if (!spec || call.arguments.isNull()) {
            const std::size_t step = begin(ChatStep::Kind::Tool, fallbackTitle);
            const std::string why = spec ? "The action's arguments weren't valid JSON."
                                         : "There's no action called " + call.name + ".";
            return fail(step, unusable(why), fallbackTitle);
        }
        auto action = spec->parse(call.arguments, snap_);
        if (!action) return fail(begin(ChatStep::Kind::Tool, fallbackTitle), action.error(), fallbackTitle);
        if (std::holds_alternative<ReplanWeek>(action.value()) && replanned_) {
            return skip(spec->title, "This week's plan was already rebuilt in this request.");
        }

        const std::string stepTitle = title(action.value(), snap_);
        const std::size_t step = begin(ChatStep::Kind::Tool, stepTitle);
        auto applied = apply(action.value());
        if (!applied) {
            Json::Value result = fail(step, applied.error(), stepTitle);
            if (const auto* move = std::get_if<MoveBlock>(&action.value())) {
                for (const auto& to : schedule_.openTimes(studentId_, {move->block.assignmentId, move->block.time},
                                                          move->to, now_, kOpenTimes)) {
                    result["openTimes"].append(snap_.blockTime(to));
                }
            }
            return result;
        }
        finish(step, ChatStep::State::Done, applied.value().detail);
        lines_.push_back(applied.value().summary);
        Json::Value result = applied.value().forModel;
        result["ok"] = true;
        return result;
    }

    Outcome<Applied> apply(const ChatAction& action) {
        return std::visit(
            Overloaded{
                [&](const CreateTask& a) -> Outcome<Applied> {
                    auto created = tasks_.createTask(studentId_, a.draft, now_);
                    if (!created) return created.error();
                    run_.tasksTouched = planInputsChanged_ = true;
                    const std::string handle = snap_.addTask(created.value());
                    const Task& t = created.value();
                    const std::string course = snap_.courseOf(t);
                    Applied out;
                    out.detail = (course.empty() ? "" : course + " ") + toString(t.type) + ", " +
                                 std::to_string(t.estimatedMinutes) + " min of study";
                    out.summary = "Added **" + t.title + "**, due " + snap_.clock.format(t.dueAt);
                    out.forModel["task"] = handle;
                    out.forModel["result"] = "Added " + snap_.taskLine(snap_.tasks.size() - 1);
                    return out;
                },
                [&](const SetTaskStatus& a) -> Outcome<Applied> {
                    Task& task = *snap_.task(a.handle);
                    auto updated = tasks_.setStatus(studentId_, task.id, a.to, now_);
                    if (!updated) return updated.error();
                    run_.tasksTouched = true;
                    const bool changesPlan = updated.value().changesPlanFrom(task);
                    planInputsChanged_ |= changesPlan;
                    task = updated.value();
                    Applied out;
                    out.detail = "Now " + statusWords(a.to);
                    out.summary = "Marked **" + task.title + "** " + statusWords(a.to);
                    out.forModel["result"] = a.handle + " " + task.title + " is now " + toString(a.to);
                    if (changesPlan && onTasksChanged_ && !replanned_ && !blockChanged_) {
                        out.forModel["result"] =
                            out.forModel["result"].asString() +
                            ". Unless you rebuild it or move a study task in this request, the app rebuilds this week's "
                            "plan in the background afterwards, so don't tell the student to rebuild it.";
                    }
                    return out;
                },
                [&](const MoveBlock& a) -> Outcome<Applied> {
                    auto moved = schedule_.moveBlock(studentId_, {a.block.assignmentId, a.block.time, a.to, ""}, now_);
                    if (!moved) return moved.error();
                    run_.scheduleTouched = blockChanged_ = true;
                    const std::string handle = snap_.addBlock({a.block.title, a.block.assignmentId, a.to});
                    Applied out;
                    out.detail = "Was " + toString(a.block.time);
                    out.summary = "Moved the **" + a.block.title + "** study task to " + snap_.blockTime(a.to);
                    out.forModel["block"] = handle;
                    out.forModel["result"] = "Moved " + a.handle + " to " + snap_.blockTime(a.to) + ". It is now " +
                                             handle + "; " + a.handle + " no longer exists.";
                    return out;
                },
                [&](const RemoveBlock& a) -> Outcome<Applied> {
                    auto removed = schedule_.removeBlock(studentId_, {a.block.assignmentId, a.block.time});
                    if (!removed) return removed.error();
                    run_.scheduleTouched = blockChanged_ = true;
                    Applied out;
                    out.detail = "Removed";
                    out.summary =
                        "Removed the **" + a.block.title + "** study task on " + snap_.blockTime(a.block.time);
                    out.forModel["result"] = "Removed " + a.handle + ".";
                    return out;
                },
                [&](const ReplanWeek&) -> Outcome<Applied> {
                    auto plan = planner_.generate(studentId_, std::nullopt, now_);
                    if (!plan) return plan.error();
                    run_.scheduleTouched = replanned_ = true;
                    const auto n = plan.value().blocks.size();
                    const std::string count = std::to_string(n) + " study task" + (n == 1 ? "" : "s");
                    Applied out;
                    out.detail = count;
                    out.summary = "Rebuilt this week's plan: " + count;
                    out.forModel["result"] = "Rebuilt this week's plan: " + count +
                                             ". Every earlier study task handle is gone; these are the new study tasks.";
                    out.forModel["blocks"] = Json::arrayValue;
                    for (const auto& b : plan.value().blocks) {
                        snap_.addBlock(b);
                        out.forModel["blocks"].append(snap_.blockLine(snap_.blocks.size() - 1));
                    }
                    return out;
                },
            },
            action);
    }

    // The reply when the model didn't write one: what happened, from the steps themselves.
    std::string fallbackReply() const {
        if (lines_.empty()) return "I couldn't finish that, and nothing was changed. Try asking again.";
        std::string reply = "Here's what happened:";
        for (const auto& line : lines_) reply += "\n- " + line;
        return reply;
    }

    ChatRun end(ChatRun::Status status, std::string reply) {
        run_.status = status;
        run_.reply = std::move(reply);
        publish();
        return run_;
    }

    const IUserRepository& users_;
    const ITaskRepository& taskRepo_;
    TaskController& tasks_;
    ScheduleController& schedule_;
    AgentController& planner_;
    IChatModel& model_;
    const TasksChanged& onTasksChanged_;
    const ChatLimits& limits_;
    const ChatAssistant::Publish& publish_;

    std::string studentId_;
    Timestamp now_ = 0;
    ChatSnapshot snap_;
    ChatRun run_;
    std::vector<Clock::time_point> started_;  // index i <-> run_.steps[i]
    std::vector<std::string> lines_;          // what each tool did, for the fallback reply
    int toolCalls_ = 0;
    bool failedThisTurn_ = false;
    bool stopped_ = false;            // the tool cap refused a call: no more model calls
    bool replanned_ = false;          // replan_week runs at most once
    bool planInputsChanged_ = false;  // what the planner reads: titles, due times, estimates, completion
    bool blockChanged_ = false;
};

}  // namespace

ChatAssistant::ChatAssistant(const IUserRepository& users, const ITaskRepository& taskRepo,
                             TaskController& tasks, ScheduleController& schedule, AgentController& planner,
                             IChatModel& model, TasksChanged onTasksChanged, ChatLimits limits)
    : users_(users),
      taskRepo_(taskRepo),
      tasks_(tasks),
      schedule_(schedule),
      planner_(planner),
      model_(model),
      onTasksChanged_(std::move(onTasksChanged)),
      limits_(limits) {}

Outcome<std::string> ChatAssistant::checkMessage(const std::string& message) {
    std::string question = trim(message);
    if (question.empty()) return invalid("Type a message first");
    if (question.size() > kMaxMessage) return invalid("Messages must be 2000 characters or fewer");
    return question;
}

ChatRun ChatAssistant::run(const std::string& studentId, const std::string& message, Timestamp now,
                           const std::vector<ChatHistoryEntry>& history, const Publish& publish) {
    return Runner(users_, taskRepo_, tasks_, schedule_, planner_, model_, onTasksChanged_, limits_, publish)
        .go(studentId, message, now, history);
}

}  // namespace cramberry
