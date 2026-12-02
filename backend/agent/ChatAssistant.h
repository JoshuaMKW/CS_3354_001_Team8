#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "agent/AgentController.h"
#include "agent/ChatRun.h"
#include "agent/GeminiClient.h"
#include "common/Outcome.h"
#include "schedule/ScheduleController.h"
#include "tasks/TaskController.h"
#include "tasks/TaskRoutes.h"
#include "user/User.h"

namespace cramberry {

// An earlier message of the same chat, so a follow-up like "make it Thursday instead" resolves.
struct ChatHistoryEntry {
    enum class Role { Student, Assistant };
    Role role = Role::Student;
    std::string text;
};

struct ChatLimits {
    int maxRounds = 5;                         // model calls per run
    int maxToolCalls = 8;                      // tool calls per run
    std::chrono::milliseconds budget{30'000};  // no new model call after this
};

// UC-7 Interact with AI Chatbot, able to act. Each request is a loop: the model reads the
// student's week, calls tools, sees each result, and calls more or answers. Every write goes
// through TaskController, ScheduleController or AgentController::generate, which keep all
// validation. The run's timeline is written here, from what actually ran.
class ChatAssistant {
public:
    using Publish = std::function<void(const ChatRun&)>;

    ChatAssistant(const IUserRepository& users, const ITaskRepository& taskRepo, TaskController& tasks,
                  ScheduleController& schedule, AgentController& planner, IChatModel& model,
                  TasksChanged onTasksChanged, ChatLimits limits = {});

    // The trimmed message, or InvalidInput when it is empty or over 2000 characters.
    static Outcome<std::string> checkMessage(const std::string& message);

    // Carries out one request (a message checkMessage accepted) and returns the finished run.
    // Calls publish with a full copy after every change, so a reader can follow along.
    // Blocks for up to about 50 s: call it from a worker thread, never a Drogon I/O thread.
    // Only the last 6 history entries are used, each cut to 2000 characters.
    ChatRun run(const std::string& studentId, const std::string& message, Timestamp now,
                const std::vector<ChatHistoryEntry>& history = {}, const Publish& publish = {});

private:
    const IUserRepository& users_;
    const ITaskRepository& taskRepo_;
    TaskController& tasks_;
    ScheduleController& schedule_;
    AgentController& planner_;
    IChatModel& model_;
    TasksChanged onTasksChanged_;
    ChatLimits limits_;
};

}  // namespace cramberry
