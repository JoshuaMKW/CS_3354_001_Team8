#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace cramberry {

// One row of the assistant's visible timeline. The backend writes it, not the model, so it
// records what actually ran. A step's state changes at most once, from Running.
struct ChatStep {
    enum class Kind { Think, Tool };  // Think: one model call. Tool: one action.
    enum class State { Running, Done, Failed, Skipped };

    int id = 0;  // 1, 2, 3... in order
    Kind kind = Kind::Think;
    std::string title;  // local time, e.g. "Add CS 3354 Quiz, due Fri Dec 4, 10:00 AM"
    State state = State::Running;
    std::string thought;               // Think only: the model's own words next to its tool calls
    std::string detail;                // Done: short outcome. Failed: the controller's message.
    std::vector<std::string> details;  // Failed: the controller's details
    std::optional<int> ms;             // wall time once finished
};

// One chat request, from the student's message to the reply.
struct ChatRun {
    enum class Status { Running, Done, Failed };

    Status status = Status::Running;
    std::vector<ChatStep> steps;       // append-only
    std::optional<std::string> reply;  // set once status isn't Running
    bool tasksTouched = false;
    bool scheduleTouched = false;
    std::optional<std::uint64_t> replanTicket;  // background re-plan this run queued
};

std::string toString(ChatStep::Kind kind);    // "think", "tool"
std::string toString(ChatStep::State state);  // "running", "done", "failed", "skipped"
std::string toString(ChatRun::Status status); // "running", "done", "failed"

// The runs in flight and recently finished, in memory. Each run has one writer, the worker
// carrying it out, which publishes a full copy after every change; readers get copies.
// A run is kept for 15 minutes after it finishes, then forgotten.
class ChatRuns {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::minutes kKeep{15};

    // Registers a new running run for the student and returns its unguessable id.
    std::string start(const std::string& studentId, Clock::time_point now);
    void publish(const std::string& runId, const ChatRun& run, Clock::time_point now);
    // Nothing for an unknown or expired run, or one that belongs to another student.
    std::optional<ChatRun> find(const std::string& studentId, const std::string& runId,
                                Clock::time_point now) const;

private:
    struct Entry {
        std::string studentId;
        ChatRun run;
        std::optional<Clock::time_point> finishedAt;
    };

    static bool expired(const Entry& entry, Clock::time_point now);
    void purge(Clock::time_point now);

    mutable std::mutex mutex_;
    std::map<std::string, Entry> runs_;
};

}  // namespace cramberry
