#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agent/AgentController.h"
#include "agent/GeminiClient.h"
#include "common/Outcome.h"
#include "schedule/ScheduleController.h"
#include "tasks/TaskController.h"
#include "tasks/TaskRoutes.h"
#include "user/User.h"

namespace cramberry {

// One step the assistant tried, in the order it was planned.
struct ChangeResult {
    enum class Kind { CreateTask, SetTaskStatus, MoveBlock, RemoveBlock, Replan };
    enum class State { Applied, Failed, Skipped };

    Kind kind = Kind::CreateTask;
    State state = State::Applied;
    std::string summary;         // local time, e.g. "Moved Physics study from Wed 4:00 PM-5:00 PM to Thu 7:00 PM-8:00 PM"
    std::optional<Error> error;  // Failed only: the controller's own message and details
};

// "createTask", "setTaskStatus", "moveBlock", "removeBlock", "replan"
std::string toString(ChangeResult::Kind kind);

struct ChatTurn {
    std::string reply;                  // written by the backend from `changes`, plus the model's note
    std::vector<ChangeResult> changes;  // empty for a plain question
    bool tasksTouched = false;
    bool scheduleTouched = false;
    std::optional<std::uint64_t> replanTicket;  // a background re-plan a task change queued
};

// An earlier message of the same chat, so a follow-up like "make it Thursday instead" resolves.
struct ChatHistoryEntry {
    enum class Role { Student, Assistant };
    Role role = Role::Student;
    std::string text;
};

// UC-7 Interact with AI Chatbot, able to act. One model call per message; every write goes
// through TaskController, ScheduleController or AgentController::generate, which keep all
// validation. Blocks the calling thread (model call + optional generate): call from a worker.
class ChatAssistant {
public:
    ChatAssistant(const IUserRepository& users, const ITaskRepository& taskRepo, TaskController& tasks,
                  ScheduleController& schedule, AgentController& planner, IChatModel& model,
                  TasksChanged onTasksChanged);

    // InvalidInput for an empty or over-2000-character message, NotFound for an unknown
    // student, Unavailable if the model call fails (nothing was written). Otherwise always a
    // ChatTurn, even when a step failed: failures are content, not transport errors.
    // Only the last 6 history entries are used, each cut to 2000 characters.
    Outcome<ChatTurn> respond(const std::string& studentId, const std::string& message, Timestamp now,
                              const std::vector<ChatHistoryEntry>& history = {});

private:
    const IUserRepository& users_;
    const ITaskRepository& taskRepo_;
    TaskController& tasks_;
    ScheduleController& schedule_;
    AgentController& planner_;
    IChatModel& model_;
    TasksChanged onTasksChanged_;
};

}  // namespace cramberry
