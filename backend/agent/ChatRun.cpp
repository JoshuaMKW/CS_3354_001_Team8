#include "agent/ChatRun.h"

#include "user/Crypto.h"

namespace cramberry {

std::string toString(ChatStep::Kind kind) { return kind == ChatStep::Kind::Think ? "think" : "tool"; }

std::string toString(ChatStep::State state) {
    switch (state) {
        case ChatStep::State::Running: return "running";
        case ChatStep::State::Done: return "done";
        case ChatStep::State::Failed: return "failed";
        case ChatStep::State::Skipped: return "skipped";
    }
    return "running";
}

std::string toString(ChatRun::Status status) {
    switch (status) {
        case ChatRun::Status::Running: return "running";
        case ChatRun::Status::Done: return "done";
        case ChatRun::Status::Failed: return "failed";
    }
    return "running";
}

std::string ChatRuns::start(const std::string& studentId, Clock::time_point now) {
    std::string id = crypto::randomToken();
    std::lock_guard lock(mutex_);
    purge(now);
    runs_[id] = Entry{studentId, ChatRun{}, std::nullopt};
    return id;
}

void ChatRuns::publish(const std::string& runId, const ChatRun& run, Clock::time_point now) {
    std::lock_guard lock(mutex_);
    const auto it = runs_.find(runId);
    if (it == runs_.end()) return;
    it->second.run = run;
    if (run.status != ChatRun::Status::Running && !it->second.finishedAt) it->second.finishedAt = now;
}

std::optional<ChatRun> ChatRuns::find(const std::string& studentId, const std::string& runId,
                                      Clock::time_point now) const {
    std::lock_guard lock(mutex_);
    const auto it = runs_.find(runId);
    if (it == runs_.end() || it->second.studentId != studentId || expired(it->second, now)) return std::nullopt;
    return it->second.run;
}

bool ChatRuns::expired(const Entry& entry, Clock::time_point now) {
    return entry.finishedAt && now - *entry.finishedAt >= kKeep;
}

void ChatRuns::purge(Clock::time_point now) {
    std::erase_if(runs_, [now](const auto& item) { return expired(item.second, now); });
}

}  // namespace cramberry
