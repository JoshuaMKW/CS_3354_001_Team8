#pragma once

#include <drogon/HttpClient.h>
#include <json/json.h>
#include <trantor/net/EventLoopThread.h>

#include <string>
#include <utility>
#include <vector>

#include "agent/Agent.h"

namespace cramberry {

struct GeminiConfig {
    // Which API carries the request. OpenRouter serves many providers (Claude, GPT, Gemini) and uses the
    // OpenAI-style chat-completions format and model IDs such as "anthropic/claude-haiku-5.5".
    enum class Api { Gemini, OpenRouter };

    Api api = Api::Gemini;
    std::string apiKey;
    std::string model = "gemini-2.5-flash";
    std::string host = "https://generativelanguage.googleapis.com";
    double timeoutSeconds = 10.0;  // schedules and chat replies must arrive within 10 seconds
    // OpenRouter only. Off by default: Claude Haiku 5.5 reasons unless told not to, which
    // measured 6.7-10.6 s per schedule (past the timeout) against 4.2-4.6 s without.
    bool reasoning = false;

    static GeminiConfig openRouter(std::string apiKey, std::string model = "anthropic/claude-haiku-5.5") {
        GeminiConfig config;
        config.api = Api::OpenRouter;
        config.apiKey = std::move(apiKey);
        config.model = std::move(model);
        config.host = "https://openrouter.ai";
        return config;
    }
};

// The chat transcript in domain terms. Only GeminiClient knows the providers' wire formats.
struct ToolCall {
    std::string id;  // echoed back in the matching tool result
    std::string name;
    Json::Value arguments;  // an object, or null when the model sent arguments that don't parse
};

struct ChatMessage {
    enum class Role { System, User, Assistant, Tool };
    Role role = Role::User;
    std::string text;
    std::vector<ToolCall> toolCalls;  // Assistant only
    std::string toolCallId;           // Tool only: the call this message answers
};

struct ToolDeclaration {
    std::string name;
    std::string description;
    Json::Value parameters;  // a JSON Schema object
};

// The model's answer to one call: tool calls to run (often with a short note), or the reply.
struct ModelTurn {
    std::string text;
    std::vector<ToolCall> toolCalls;
};

// The chat model behind the AI assistant: one call per student message.
class IChatModel {
public:
    virtual ~IChatModel() = default;
    // The provider must answer with JSON matching responseSchema (a JSON Schema object).
    // Returns the raw text. Throws std::runtime_error on network, HTTP or empty answers.
    virtual std::string respond(const std::string& instruction, const std::string& message,
                                const Json::Value& responseSchema) = 0;
};

// The Gemini API (generativelanguage.googleapis.com). Calls block the calling thread,
// so only call it from a worker thread, never from a Drogon I/O thread. Every method
// throws std::runtime_error on network errors, timeouts or unusable answers.
class GeminiClient : public IAiClient, public IChatModel {
public:
    explicit GeminiClient(GeminiConfig config);

    std::vector<StudyBlock> proposeSchedule(const StudyPreferences& prefs,
                                            const std::vector<Assignment>& assignments) override;
    std::string respond(const std::string& instruction, const std::string& message,
                        const Json::Value& responseSchema) override;
    // One model call. Throws std::runtime_error on network or HTTP errors, or an answer with
    // neither text nor a tool call.
    ModelTurn complete(const std::vector<ChatMessage>& messages, const std::vector<ToolDeclaration>& tools);
    // Only OpenRouter's chat-completions API is spoken with tools; the Gemini API gets text only.
    bool supportsTools() const { return config_.api == GeminiConfig::Api::OpenRouter; }

    // Exposed for unit tests.
    // Every session-sized time the student can study: inside study hours, spaced by the
    // break, clear of personal time and never more per day than the daily maximum. The AI picks from these instead of doing clock
    // arithmetic, which it often got wrong when the hours were tight.
    static std::vector<TimeRange> studySlots(const StudyPreferences& prefs);
    static std::string schedulePrompt(const StudyPreferences& prefs,
                                      const std::vector<Assignment>& assignments);
    static std::vector<StudyBlock> parseSchedule(const std::string& modelText);
    static Json::Value scheduleSchema();
    // The JSON body sent to the configured API, and the model's text pulled out of its reply.
    // With a schema (a JSON Schema object) the provider must answer with JSON matching it.
    static Json::Value requestBody(const GeminiConfig& config, const std::string& systemInstruction,
                                   const std::string& userText, const Json::Value* schema);
    static std::string replyText(const GeminiConfig& config, const Json::Value& reply);
    // The chat transcript and tools as the configured API's request body, and its answer back.
    static Json::Value chatRequestBody(const GeminiConfig& config, const std::vector<ChatMessage>& messages,
                                       const std::vector<ToolDeclaration>& tools);
    static ModelTurn parseTurn(const GeminiConfig& config, const Json::Value& reply);

private:
    // Sends one generateContent request and returns the model's text.
    std::string generate(const std::string& systemInstruction, const std::string& userText,
                         const Json::Value* schema);
    // Sends one request body to the configured API and returns its parsed JSON answer.
    Json::Value post(const Json::Value& body);

    GeminiConfig config_;
    trantor::EventLoopThread loopThread_;  // the HTTP clients' own loop, so sync calls can't deadlock
    // No shared HttpClient: one Drogon client sends one request at a time, so a
    // background re-plan and a student's request would queue behind each other and the
    // second would hit the timeout. generate() opens a client per call instead.
};

}  // namespace cramberry
