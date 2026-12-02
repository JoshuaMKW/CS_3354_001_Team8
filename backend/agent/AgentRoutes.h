#pragma once

#include <drogon/HttpAppFramework.h>

#include "agent/AgentController.h"
#include "agent/ChatAssistant.h"
#include "user/AuthGuard.h"

namespace cramberry {

// POST /api/agent/generate  {day?: "Mon"}  -> {engine, schedule, warnings}   (UC-5)
// POST /api/agent/chat      {message, history?: [{role: "user"|"assistant", text}]}
//                                          -> {reply, changes, touched, replanTicket}  (UC-7)
// GET  /api/agent/runs                     -> recent generation attempts
// GET  /api/agent/replans/{ticket}         -> {state, engine?, message?, details} for the
//                                             background re-plan a task change queued
// `assistant` is null when no AI key is set; chat then answers 503.
void registerAgentRoutes(drogon::HttpAppFramework& app, AgentController& agent, ChatAssistant* assistant,
                         const BackgroundRegenerator& regenerator, const AuthGuard& guard);

}  // namespace cramberry
