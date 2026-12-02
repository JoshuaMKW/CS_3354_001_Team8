#include "canvas/CanvasRoutes.h"

#include "common/Json.h"

namespace cramberry {

void registerCanvasRoutes(drogon::HttpAppFramework& app, const AuthGuard& guard, const UserController& users,
                          const TaskController& tasks, canvas::FeedFetcher fetch,
                          std::vector<std::string> extraHosts) {
    app.registerHandler(
        "/api/import/canvas/preview",
        guard(
            [&users, &tasks, fetch = std::move(fetch), extraHosts = std::move(extraHosts)](
                const http::HttpRequestPtr& req, const std::string& studentId) {
                const auto body = http::body(req);
                if (!body) return http::badBody();
                if (!(*body)["feedUrl"].isString()) {
                    return http::error(drogon::k400BadRequest, "feedUrl must be text");
                }
                const auto student = users.profile(studentId);
                if (!student) return http::error(student.error());
                const Timestamp now = json::nowMinutes();
                const auto existing = tasks.listTasks(studentId, {}, false, now);
                const auto preview = canvas::previewImport((*body)["feedUrl"].asString(), extraHosts, fetch, existing,
                                                           now, student.value().utcOffsetMinutes);
                return http::respond(preview, [](const canvas::CanvasPreview& p) {
                    Json::Value v;
                    v["deadlines"] = Json::arrayValue;
                    for (const auto& d : p.deadlines) {
                        Json::Value item;
                        item["uid"] = d.uid;
                        item["title"] = d.title;
                        item["courseLabel"] = d.courseLabel;
                        item["dueAt"] = json::formatIsoTimestamp(d.dueAt);
                        item["kind"] = toString(d.kind);
                        item["url"] = d.url;
                        v["deadlines"].append(item);
                    }
                    v["alreadyAdded"] = p.alreadyAdded;
                    return v;
                });
            },
            AuthGuard::Speed::Slow),
        {drogon::Post});
}

}  // namespace cramberry
