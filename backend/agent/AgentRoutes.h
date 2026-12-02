#pragma once

#include <drogon/HttpAppFramework.h>

#include "agent/AgentController.h"
#include "agent/ChatAssistant.h"
#include "agent/ChatRun.h"
#include "user/AuthGuard.h"

namespace cramberry {

// POST /api/agent/generate  {day?: "Mon"}  -> {engine, schedule, warnings}   (UC-5)
// POST /api/agent/chat      {message, history?: [{role: "user"|"assistant", text}]}
//                                          -> 202 {runId}: the run continues on slowWork   (UC-7)
// GET  /api/agent/chat/runs/{runId}        -> {status, steps, reply, touched, replanTicket}
// GET  /api/agent/runs                     -> recent generation attempts
// GET  /api/agent/replans/{ticket}         -> {state, engine?, message?, details} for the
//                                             background re-plan a task change queued
// `assistant` is null when no AI key is set; chat then answers 503.
void registerAgentRoutes(drogon::HttpAppFramework& app, AgentController& agent, ChatAssistant* assistant,
                         ChatRuns& chatRuns, trantor::ConcurrentTaskQueue& slowWork,
                         const BackgroundRegenerator& regenerator, const AuthGuard& guard);

}  // namespace cramberry
