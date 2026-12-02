#pragma once

#include <drogon/HttpAppFramework.h>

#include <string>
#include <vector>

#include "canvas/CanvasFeed.h"
#include "tasks/TaskController.h"
#include "user/AuthGuard.h"
#include "user/UserController.h"

namespace cramberry {

// POST /api/import/canvas/preview   {feedUrl}
//   -> 200 {deadlines: [{uid, title, courseLabel, dueAt, kind, url}], alreadyAdded}
// Reads the feed and returns drafts; saves nothing. The student adds the ones they pick with
// POST /api/tasks. extraHosts are schools' own Canvas domains (CRAMBERRY_CANVAS_HOSTS).
void registerCanvasRoutes(drogon::HttpAppFramework& app, const AuthGuard& guard, const UserController& users,
                          const TaskController& tasks, canvas::FeedFetcher fetch,
                          std::vector<std::string> extraHosts);

}  // namespace cramberry
