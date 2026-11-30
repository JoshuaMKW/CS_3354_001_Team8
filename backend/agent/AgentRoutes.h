#pragma once

#include <drogon/HttpAppFramework.h>

#include "agent/AgentController.h"
#include "user/AuthGuard.h"

namespace cramberry {

// POST /api/agent/generate  {day?: "Mon"}  -> {engine, schedule, warnings}   (UC-5)
// POST /api/agent/chat      {message}      -> {reply}                         (UC-7)
// GET  /api/agent/runs                     -> recent generation attempts
// GET  /api/agent/replans/{ticket}         -> {state, engine?, message?, details} for the
//                                             background re-plan a task change queued
void registerAgentRoutes(drogon::HttpAppFramework& app, AgentController& agent,
                         const BackgroundRegenerator& regenerator, const AuthGuard& guard);

}  // namespace cramberry
