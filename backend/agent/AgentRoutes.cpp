#include "agent/AgentRoutes.h"

#include "common/Json.h"

namespace cramberry {

namespace {

std::optional<std::vector<ChatHistoryEntry>> historyFromJson(const Json::Value& value) {
    std::vector<ChatHistoryEntry> history;
    if (value.isNull()) return history;
    if (!value.isArray()) return std::nullopt;
    for (const auto& item : value) {
        const auto& role = item["role"];
        if (!item["text"].isString() || !role.isString() || (role.asString() != "user" && role.asString() != "assistant")) {
            return std::nullopt;
        }
        history.push_back({role.asString() == "user" ? ChatHistoryEntry::Role::Student : ChatHistoryEntry::Role::Assistant,
                           item["text"].asString()});
    }
    return history;
}

}  // namespace

void registerAgentRoutes(drogon::HttpAppFramework& app, AgentController& agent, ChatAssistant* assistant,
                         ChatRuns& chatRuns, trantor::ConcurrentTaskQueue& slowWork,
                         const BackgroundRegenerator& regenerator, const AuthGuard& guard) {
    app.registerHandler(
        "/api/agent/generate",
        guard(
            [&agent](const http::HttpRequestPtr& req, const std::string& studentId) {
                std::optional<Day> onlyDay;
                if (const auto body = http::body(req); body && body->isMember("day")) {
                    const auto& day = (*body)["day"];
                    onlyDay = day.isString() ? json::parseDay(day.asString()) : std::nullopt;
                    if (!onlyDay) return http::error(drogon::k400BadRequest, "day must be Mon, Tue, ... or Sun");
                }
                return http::respond(agent.generate(studentId, onlyDay, json::nowMinutes()),
                                     [](const GeneratedPlan& plan) {
                                         Json::Value v;
                                         v["engine"] = plan.engine;
                                         v["schedule"] = Json::arrayValue;
                                         for (const auto& b : plan.blocks) v["schedule"].append(json::toJson(b));
                                         v["warnings"] = Json::arrayValue;
                                         for (const auto& w : plan.warnings) v["warnings"].append(w);
                                         return v;
                                     });
            },
            AuthGuard::Speed::Slow),
        {drogon::Post});

    app.registerHandler(
        "/api/agent/chat",
        guard([assistant, &chatRuns, &slowWork](const http::HttpRequestPtr& req, const std::string& studentId) {
            if (!assistant) {
                return http::error(drogon::k503ServiceUnavailable, "The AI assistant isn't set up on this server");
            }
            const auto body = http::body(req);
            if (!body) return http::badBody();
            const auto message =
                ChatAssistant::checkMessage((*body)["message"].isString() ? (*body)["message"].asString() : "");
            if (!message) return http::error(message.error());
            auto history = historyFromJson((*body)["history"]);
            if (!history) {
                return http::error(drogon::k400BadRequest,
                                   "history must be a list of {role: \"user\" or \"assistant\", text}");
            }
            const std::string runId = chatRuns.start(studentId, ChatRuns::Clock::now());
            slowWork.runTaskInQueue([assistant, &chatRuns, runId, studentId, question = message.value(),
                                     history = std::move(*history)] {
                assistant->run(studentId, question, json::nowMinutes(), history,
                               [&](const ChatRun& run) { chatRuns.publish(runId, run, ChatRuns::Clock::now()); });
            });
            Json::Value v;
            v["runId"] = runId;
            return http::json(v, drogon::k202Accepted);
        }),
        {drogon::Post});

    app.registerHandler(
        "/api/agent/chat/runs/{runId}",
        guard.withId([&chatRuns](const http::HttpRequestPtr&, const std::string& studentId, const std::string& runId) {
            const auto run = chatRuns.find(studentId, runId, ChatRuns::Clock::now());
            if (!run) return http::error(drogon::k404NotFound, "Not found");
            return http::json(json::toJson(*run));
        }),
        {drogon::Get});

    app.registerHandler("/api/agent/runs",
                        guard([&agent](const http::HttpRequestPtr&, const std::string& studentId) {
                            Json::Value list(Json::arrayValue);
                            for (const auto& run : agent.history(studentId)) {
                                Json::Value v;
                                v["id"] = run.id;
                                v["createdAt"] = json::formatIsoTimestamp(run.createdAt);
                                v["engine"] = run.engine;
                                v["ok"] = run.ok;
                                v["blockCount"] = run.blockCount;
                                v["details"] = Json::arrayValue;
                                for (const auto& d : run.details) v["details"].append(d);
                                list.append(v);
                            }
                            return http::json(list);
                        }),
                        {drogon::Get});

    app.registerHandler(
        "/api/agent/replans/{ticket}",
        guard.withId([&regenerator](const http::HttpRequestPtr&, const std::string& studentId,
                                    const std::string& ticketText) {
            std::uint64_t ticket = 0;
            try {
                std::size_t used = 0;
                ticket = std::stoull(ticketText, &used);
                if (used != ticketText.size()) ticket = 0;
            } catch (const std::exception&) {
                ticket = 0;
            }
            if (ticket == 0) return http::error(drogon::k400BadRequest, "ticket must be a positive whole number");
            const auto status = regenerator.status(studentId, ticket);
            Json::Value v;
            v["ticket"] = Json::UInt64(ticket);
            v["state"] = toString(status.state);
            if (!status.engine.empty()) v["engine"] = status.engine;
            if (!status.message.empty()) v["message"] = status.message;
            v["details"] = Json::arrayValue;
            for (const auto& d : status.details) v["details"].append(d);
            return http::json(v);
        }),
        {drogon::Get});
}

}  // namespace cramberry
