#pragma once
#include <drogon/drogon.h>
#include "data-api/Database.h"
#include "user/AuthGuard.h"
#include "tasks/TaskController.h"
#include "agent/GeminiClient.h"
#include "tasks/TaskRoutes.h"
namespace cramberry { void registerLearningRoutes(drogon::HttpAppFramework&, const data::Database&, const AuthGuard&, TaskController&, GeminiClient*, TasksChanged); }
