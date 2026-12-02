#include "agent/ChatAssistant.h"

#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <variant>

#include "agent/Planning.h"
#include "common/Json.h"

namespace cramberry {

namespace {

constexpr std::size_t kMaxMessage = 2000;
constexpr std::size_t kMaxHistory = 6;
constexpr std::size_t kMaxActions = 5;
constexpr int kDateTableDays = 14;
constexpr const char* kNoCourse = "none";

constexpr const char* kInstruction =
    "You are Cramberry's study assistant. You answer the student's questions about their tasks and "
    "schedule below, and you can change them with actions. Reply with JSON: note, actions, replan.\n"
    "- note: your answer or advice, short and practical (markdown lists and **bold** are fine). "
    "Don't describe the actions you return: the app reports what each one actually did. Leave it "
    "empty when an action says it all.\n"
    "- actions: the changes the student asks for, in order, at most 5. Act on a clear request "
    "without asking for confirmation. Only act on what the student asks in this message. Refer to "
    "tasks and blocks only by their handles (T1, B1) from the lists below. If the student names a "
    "task or block that isn't listed, take no action for it and say in the note that you can't find "
    "it, using the name they gave. If a request is ambiguous, take no action and ask in the note.\n"
    "  - createTask: due.date comes from the Dates list and due.time is 24-hour \"HH:MM\", both the "
    "student's local time; with no time given use \"23:59\". course is one of the course codes, or "
    "\"none\". type is exam for quizzes, tests and exams. estimatedMinutes defaults to 60; priority "
    "is 1 high, 2 medium (default) or 3 low.\n"
    "  - setTaskStatus: COMPLETED for done or finished, IN_PROGRESS for started.\n"
    "  - moveBlock: the new day and 24-hour start time; the block keeps its length.\n"
    "  - removeBlock: deletes one study block.\n"
    "- replan: true when the student asks to replan, rebuild or regenerate their week or schedule, "
    "or to schedule study time for a task. It rebuilds this week's study blocks after the actions.\n"
    "Every time you read or write is the student's local time.";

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
        case TaskStatus::Completed: return "completed";
    }
    return "not started";
}

// Everything one request knows about the student. The model sees only the handles (T1, B1),
// and the same handles become the schema's enums and the parser's lookup, so they can't drift.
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
    static const T* find(char prefix, const std::vector<T>& items, const std::string& wanted) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (handle(prefix, i) == wanted) return &items[i];
        }
        return nullptr;
    }

    const Task* task(const std::string& wanted) const { return find('T', tasks, wanted); }
    const StudyBlock* block(const std::string& wanted) const { return find('B', blocks, wanted); }

    // "Wed Dec 2, 4:00 PM-5:00 PM"
    std::string blockTime(const StudyBlock& b) const {
        return clock.formatDate(week.toUtc(b.time.day, b.time.start)) + ", " + clock12(b.time.start) + "-" +
               clock12(b.time.end);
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

        text += "Tasks (handle: [status] title (course), type, due, estimate, priority 1=high):\n";
        for (std::size_t i = 0; i < tasks.size(); ++i) {
            const Task& t = tasks[i];
            text += "- " + handle('T', i) + ": [" + toString(t.status) + "] " + t.title;
            if (auto it = courseCodeById.find(t.courseId); it != courseCodeById.end()) text += " (" + it->second + ")";
            text += ", " + toString(t.type) + ", due " + clock.format(t.dueAt) + ", " +
                    std::to_string(t.estimatedMinutes) + " min, priority " + std::to_string(t.priority) +
                    (t.isOverdue(now) ? ", OVERDUE" : "") + "\n";
        }
        if (tasks.empty()) text += "- none\n";

        text += "This week's study blocks (handle: when, task):\n";
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const StudyBlock& b = blocks[i];
            const bool past = week.toUtc(b.time.day, b.time.end) <= now;
            text += "- " + handle('B', i) + ": " + blockTime(b) + ": " + b.title + (past ? " (already past)" : "") + "\n";
        }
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

// ---------------------------------------------------------------- actions

struct CreateTask {
    Task draft;  // dueAt already UTC, courseId resolved
};
struct SetTaskStatus {
    std::string taskId;
    std::string title;
    TaskStatus from;
    TaskStatus to;
};
struct MoveBlock {
    BlockMove move;  // to.end = to.start + from.length()
    std::string title;
};
struct RemoveBlock {
    BlockRef ref;
    std::string title;
};
using ChatAction = std::variant<CreateTask, SetTaskStatus, MoveBlock, RemoveBlock>;

struct PlannedStep {
    ChangeResult::Kind kind;
    ChatAction action;
};

struct ChatPlan {
    std::string note;
    std::vector<PlannedStep> steps;
    bool replan = false;
};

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

// Strict structured output wants every property required and nothing else allowed.
Json::Value strictObject(const std::vector<std::pair<std::string, Json::Value>>& properties) {
    Json::Value v;
    v["type"] = "object";
    v["additionalProperties"] = false;
    v["required"] = Json::arrayValue;
    for (const auto& [name, schema] : properties) {
        v["properties"][name] = schema;
        v["required"].append(name);
    }
    return v;
}

Json::Value dayField() { return enumField({"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"}); }

std::string text(const Json::Value& args, const char* name) {
    return args[name].isString() ? trim(args[name].asString()) : "";
}

// One row per action kind. The response schema and the parser are both derived from this table.
struct ActionSpec {
    ChangeResult::Kind kind;
    Json::Value (*argsSchema)(const ChatSnapshot&);
    Outcome<ChatAction> (*parse)(const Json::Value&, const ChatSnapshot&);
    bool (*available)(const ChatSnapshot&);  // no tasks -> no setTaskStatus, so no empty enums
};

const ActionSpec kActionSpecs[] = {
    {ChangeResult::Kind::CreateTask,
     [](const ChatSnapshot& snap) {
         std::vector<std::string> courses;
         for (const auto& [code, id] : snap.courseIdByCode) courses.push_back(code);
         courses.push_back(kNoCourse);
         return strictObject({{"kind", enumField({toString(ChangeResult::Kind::CreateTask)})},
                              {"title", stringField()},
                              {"course", enumField(courses)},
                              {"type", enumField({"assignment", "exam", "study", "other"})},
                              {"due", strictObject({{"date", patternField("^[0-9]{4}-[0-9]{2}-[0-9]{2}$")},
                                                    {"time", clockField()}})},
                              {"estimatedMinutes", integerField()},
                              {"priority", integerField()}});
     },
     [](const Json::Value& args, const ChatSnapshot& snap) -> Outcome<ChatAction> {
         Task draft;
         draft.title = text(args, "title");
         if (draft.title.empty()) return unusable("A new task had no title.");
         const std::string course = text(args, "course");
         if (!course.empty() && course != kNoCourse) {
             const auto it = snap.courseIdByCode.find(course);
             if (it == snap.courseIdByCode.end()) return unusable("You have no course called " + course + ".");
             draft.courseId = it->second;
         }
         const auto type = parseTaskType(text(args, "type"));
         if (!type) return unusable("\"" + draft.title + "\" had an unknown task type.");
         draft.type = *type;
         const auto date = parseIsoDate(text(args["due"], "date"));
         const auto minute = json::parseClock(text(args["due"], "time"));
         if (!date || !minute) {
             return unusable("The due date for \"" + draft.title + "\" (" + text(args["due"], "date") + " " +
                             text(args["due"], "time") + ") isn't a real date and time.");
         }
         draft.dueAt = snap.clock.toUtc(*date, *minute);
         draft.estimatedMinutes = args["estimatedMinutes"].isInt() ? args["estimatedMinutes"].asInt() : 60;
         draft.priority = args["priority"].isInt() ? args["priority"].asInt() : 2;
         return ChatAction{CreateTask{std::move(draft)}};
     },
     [](const ChatSnapshot&) { return true; }},

    {ChangeResult::Kind::SetTaskStatus,
     [](const ChatSnapshot& snap) {
         return strictObject({{"kind", enumField({toString(ChangeResult::Kind::SetTaskStatus)})},
                              {"task", enumField(ChatSnapshot::handles('T', snap.tasks))},
                              {"status", enumField({"NOT_STARTED", "IN_PROGRESS", "COMPLETED"})}});
     },
     [](const Json::Value& args, const ChatSnapshot& snap) -> Outcome<ChatAction> {
         const Task* task = snap.task(text(args, "task"));
         if (!task) return unusable("I referred to a task that isn't on your list.");
         const auto status = parseTaskStatus(text(args, "status"));
         if (!status) return unusable("\"" + task->title + "\" got an unknown status.");
         return ChatAction{SetTaskStatus{task->id, task->title, task->status, *status}};
     },
     [](const ChatSnapshot& snap) { return !snap.tasks.empty(); }},

    {ChangeResult::Kind::MoveBlock,
     [](const ChatSnapshot& snap) {
         return strictObject({{"kind", enumField({toString(ChangeResult::Kind::MoveBlock)})},
                              {"block", enumField(ChatSnapshot::handles('B', snap.blocks))},
                              {"to", strictObject({{"day", dayField()}, {"start", clockField()}})}});
     },
     [](const Json::Value& args, const ChatSnapshot& snap) -> Outcome<ChatAction> {
         const StudyBlock* block = snap.block(text(args, "block"));
         if (!block) return unusable("I referred to a study block that isn't on your schedule.");
         const auto day = json::parseDay(text(args["to"], "day"));
         const auto start = json::parseClock(text(args["to"], "start"));
         if (!day || !start) return unusable("The new time for \"" + block->title + "\" isn't a real day and time.");
         const TimeRange to{*day, *start, *start + block->time.length()};
         if (!to.isValid()) return unusable("Moving \"" + block->title + "\" there would run past midnight.");
         return ChatAction{MoveBlock{{block->assignmentId, block->time, to, ""}, block->title}};
     },
     [](const ChatSnapshot& snap) { return !snap.blocks.empty(); }},

    {ChangeResult::Kind::RemoveBlock,
     [](const ChatSnapshot& snap) {
         return strictObject({{"kind", enumField({toString(ChangeResult::Kind::RemoveBlock)})},
                              {"block", enumField(ChatSnapshot::handles('B', snap.blocks))}});
     },
     [](const Json::Value& args, const ChatSnapshot& snap) -> Outcome<ChatAction> {
         const StudyBlock* block = snap.block(text(args, "block"));
         if (!block) return unusable("I referred to a study block that isn't on your schedule.");
         return ChatAction{RemoveBlock{{block->assignmentId, block->time}, block->title}};
     },
     [](const ChatSnapshot& snap) { return !snap.blocks.empty(); }},
};

Json::Value responseSchema(const ChatSnapshot& snap) {
    Json::Value actions;
    actions["type"] = "array";
    for (const auto& spec : kActionSpecs) {
        if (spec.available(snap)) actions["items"]["anyOf"].append(spec.argsSchema(snap));
    }
    Json::Value replan;
    replan["type"] = "boolean";
    return strictObject({{"note", stringField()}, {"actions", actions}, {"replan", replan}});
}

// All or nothing: the first unusable action fails the whole plan, so nothing is written.
// Text that isn't a plan at all becomes the note, so the chat still answers.
Outcome<ChatPlan> parsePlan(const std::string& modelText, const ChatSnapshot& snap) {
    const auto parsed = json::parse(modelText);
    if (!parsed || !parsed->isObject()) return ChatPlan{trim(modelText), {}, false};
    ChatPlan plan;
    plan.note = text(*parsed, "note");
    plan.replan = (*parsed)["replan"].isBool() && (*parsed)["replan"].asBool();
    const Json::Value& actions = (*parsed)["actions"];
    if (!actions.isArray()) return plan;
    if (actions.size() > kMaxActions) {
        return unusable("That's more than " + std::to_string(kMaxActions) + " changes at once. Ask for fewer at a time.");
    }
    for (const auto& args : actions) {
        const std::string kind = text(args, "kind");
        const auto spec = std::find_if(std::begin(kActionSpecs), std::end(kActionSpecs), [&](const ActionSpec& s) {
            return toString(s.kind) == kind && s.available(snap);
        });
        if (spec == std::end(kActionSpecs)) return unusable("I tried a kind of change I can't make (" + kind + ").");
        auto action = spec->parse(args, snap);
        if (!action) return action.error();
        plan.steps.push_back({spec->kind, std::move(action.value())});
    }
    return plan;
}

// What a step does, in the student's local time: {past tense, imperative}.
std::pair<std::string, std::string> describe(const ChatAction& action, const ChatSnapshot& snap) {
    return std::visit(
        Overloaded{
            [&](const CreateTask& a) {
                std::string what = a.draft.title + " (";
                if (auto it = snap.courseCodeById.find(a.draft.courseId); it != snap.courseCodeById.end()) {
                    what += it->second + " ";
                }
                what += toString(a.draft.type) + ", due " + snap.clock.format(a.draft.dueAt) + ", " +
                        std::to_string(a.draft.estimatedMinutes) + " min)";
                return std::pair("Added " + what, "Add " + what);
            },
            [&](const SetTaskStatus& a) {
                const std::string what = a.title + " " + statusWords(a.to);
                return std::pair("Marked " + what, "Mark " + what);
            },
            [&](const MoveBlock& a) {
                const std::string what = a.title + " from " + toString(a.move.from) + " to " + toString(a.move.to);
                return std::pair("Moved " + what, "Move " + what);
            },
            [&](const RemoveBlock& a) {
                const std::string what = a.title + " on " + toString(a.ref.time);
                return std::pair("Removed " + what, "Remove " + what);
            },
        },
        action);
}

std::string changeLine(const ChangeResult& c) {
    switch (c.state) {
        case ChangeResult::State::Applied:
            return c.summary + ".";
        case ChangeResult::State::Failed: {
            std::string why = c.error->message;
            if (!why.empty() && why.back() == '.') why.pop_back();
            std::string line = "Couldn't " + lowerFirst(c.summary) + ": " + why;
            for (std::size_t i = 0; i < c.error->details.size(); ++i) {
                line += (i == 0 ? " (" : "; ") + c.error->details[i];
            }
            return line + (c.error->details.empty() ? "." : ").");
        }
        case ChangeResult::State::Skipped:
            return "Not tried, because the step above failed: " + lowerFirst(c.summary) + ".";
    }
    return c.summary;
}

// The model's note is shown only when every step worked, so a cheerful note can never
// contradict a failure line.
std::string composeReply(const std::string& note, const std::vector<ChangeResult>& changes) {
    const bool failed = std::any_of(changes.begin(), changes.end(),
                                    [](const ChangeResult& c) { return c.state == ChangeResult::State::Failed; });
    std::string reply = failed ? "" : note;
    for (std::size_t i = 0; i < changes.size(); ++i) {
        reply += (i == 0 ? (reply.empty() ? "" : "\n\n") : "\n") + std::string("- ") + changeLine(changes[i]);
    }
    if (reply.empty()) reply = "I don't have anything to add. Ask me about your tasks or schedule, or tell me what to change.";
    return reply;
}

std::string historyText(const std::vector<ChatHistoryEntry>& history) {
    if (history.empty()) return "";
    const std::size_t first = history.size() > kMaxHistory ? history.size() - kMaxHistory : 0;
    std::string text = "\nRecent conversation, oldest first (the lists above are current; use this only to "
                       "understand follow-ups):\n";
    for (std::size_t i = first; i < history.size(); ++i) {
        const auto& entry = history[i];
        text += (entry.role == ChatHistoryEntry::Role::Student ? "Student: " : "Cramberry: ") +
                cut(entry.text, kMaxMessage) + "\n";
    }
    return text;
}

}  // namespace

std::string toString(ChangeResult::Kind kind) {
    switch (kind) {
        case ChangeResult::Kind::CreateTask: return "createTask";
        case ChangeResult::Kind::SetTaskStatus: return "setTaskStatus";
        case ChangeResult::Kind::MoveBlock: return "moveBlock";
        case ChangeResult::Kind::RemoveBlock: return "removeBlock";
        case ChangeResult::Kind::Replan: return "replan";
    }
    return "replan";
}

ChatAssistant::ChatAssistant(const IUserRepository& users, const ITaskRepository& taskRepo,
                             TaskController& tasks, ScheduleController& schedule, AgentController& planner,
                             IChatModel& model, TasksChanged onTasksChanged)
    : users_(users),
      taskRepo_(taskRepo),
      tasks_(tasks),
      schedule_(schedule),
      planner_(planner),
      model_(model),
      onTasksChanged_(std::move(onTasksChanged)) {}

Outcome<ChatTurn> ChatAssistant::respond(const std::string& studentId, const std::string& message,
                                         Timestamp now, const std::vector<ChatHistoryEntry>& history) {
    const std::string question = trim(message);
    if (question.empty()) return invalid("Type a message first");
    if (question.size() > kMaxMessage) return invalid("Messages must be 2000 characters or fewer");
    const auto student = users_.findById(studentId);
    if (!student) return notFound("Account not found");

    const ChatSnapshot snap = makeSnapshot(*student, taskRepo_, schedule_, now);
    std::string answer;
    try {
        answer = model_.respond(std::string(kInstruction) + "\n\n" + snap.contextText() + historyText(history),
                                question, responseSchema(snap));
    } catch (const std::exception& e) {
        LOG_WARN << "AI chat failed: " << e.what();
        return Error{ErrorCode::Unavailable,
                     "The AI assistant is unavailable right now. Your tasks and schedule are unaffected.", {}};
    }

    ChatTurn turn;
    const auto plan = parsePlan(answer, snap);
    if (!plan) {
        turn.reply = "I didn't change anything. " + plan.error().message;
        return turn;
    }

    bool failed = false;
    bool planInputsChanged = false;  // what the planner reads: titles, due times, estimates, completion
    bool blockChanged = false;
    for (const auto& step : plan.value().steps) {
        const auto [done, todo] = describe(step.action, snap);
        ChangeResult result{step.kind, ChangeResult::State::Skipped, todo, std::nullopt};
        if (failed) {
            turn.changes.push_back(std::move(result));
            continue;
        }
        const std::optional<Error> error = std::visit(
            Overloaded{
                [&](const CreateTask& a) -> std::optional<Error> {
                    auto created = tasks_.createTask(studentId, a.draft, now);
                    if (!created) return created.error();
                    turn.tasksTouched = planInputsChanged = true;
                    return std::nullopt;
                },
                [&](const SetTaskStatus& a) -> std::optional<Error> {
                    auto updated = tasks_.setStatus(studentId, a.taskId, a.to, now);
                    if (!updated) return updated.error();
                    turn.tasksTouched = true;
                    planInputsChanged |= (a.from == TaskStatus::Completed) != (a.to == TaskStatus::Completed);
                    return std::nullopt;
                },
                [&](const MoveBlock& a) -> std::optional<Error> {
                    auto moved = schedule_.moveBlock(studentId, a.move, now);
                    if (!moved) return moved.error();
                    turn.scheduleTouched = blockChanged = true;
                    return std::nullopt;
                },
                [&](const RemoveBlock& a) -> std::optional<Error> {
                    auto removed = schedule_.removeBlock(studentId, a.ref);
                    if (!removed) return removed.error();
                    turn.scheduleTouched = blockChanged = true;
                    return std::nullopt;
                },
            },
            step.action);
        if (error) {
            failed = true;
            result.state = ChangeResult::State::Failed;
            result.error = error;
        } else {
            result.state = ChangeResult::State::Applied;
            result.summary = done;
        }
        turn.changes.push_back(std::move(result));
    }

    bool replanned = false;
    if (plan.value().replan) {
        ChangeResult result{ChangeResult::Kind::Replan, ChangeResult::State::Skipped, "Rebuild this week's schedule",
                            std::nullopt};
        if (!failed) {
            const auto generated = planner_.generate(studentId, std::nullopt, now);
            if (generated) {
                const auto n = generated.value().blocks.size();
                result.state = ChangeResult::State::Applied;
                result.summary = "Rebuilt this week's schedule: " + std::to_string(n) + " study block" + (n == 1 ? "" : "s");
                turn.scheduleTouched = replanned = true;
            } else {
                failed = true;
                result.state = ChangeResult::State::Failed;
                result.error = generated.error();
            }
        }
        turn.changes.push_back(std::move(result));
    }

    // The Tasks page re-plans in the background after a task change; chat does the same, unless
    // this turn already rebuilt the week or moved a block a background plan would overwrite.
    if (planInputsChanged && !replanned && !blockChanged && onTasksChanged_) {
        if (const auto ticket = onTasksChanged_(studentId)) turn.replanTicket = ticket;
    }

    turn.reply = composeReply(plan.value().note, turn.changes);
    return turn;
}

}  // namespace cramberry
