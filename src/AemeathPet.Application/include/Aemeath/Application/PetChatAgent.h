#pragma once

#include "Aemeath/Core/Chat/MemoryStore.h"
#include "Aemeath/Core/Chat/ToolProtocol.h"
#include "Aemeath/Core/Config/AppSettings.h"
#include "Aemeath/Infrastructure/Chat/WelfareLane.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"
#include "Aemeath/Services/IChatService.h"
#include "Aemeath/Services/IHttpClient.h"
#include "Aemeath/Services/IStreamingChatService.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Aemeath::Application {
// Callback used to execute a native tool on the host (world objects, music, browser, screen).
// Returns the tool result text fed back to the model, or empty string to mean "done" (no follow-up turn).
using NativeToolExecutor = std::function<std::string(const Aemeath::Core::Chat::ToolCall& call)>;

struct AgentCallbacks {
    // Receives incremental reply text chunks for live UI streaming.
    std::function<void(const std::string& delta)> onChunk;
    // Requests capturing the current screen for inspect_screen / vision. Returns PNG base64.
    std::function<std::string()> captureScreenBase64;
    // Plays user voice or bubble state notifications.
    std::function<void(const std::string& event, const std::string& detail)> onStatus;
};

class PetChatAgent final {
public:
    explicit PetChatAgent(std::shared_ptr<Aemeath::Services::IHttpClient> http, std::filesystem::path userStateDir);
    ~PetChatAgent();

    void Configure(const Aemeath::Core::Config::ChatSettings& settings, const std::string& apiKey, const std::string& persona);
    void SetCallbacks(AgentCallbacks cb);
    void SetToolExecutor(NativeToolExecutor exec);
    void ClearHistory();

    // Synchronous completion (call on a worker thread). Returns final assistant text.
    std::string Send(const std::string& prompt, const std::vector<std::string>& imageBase64Pngs = {});
    std::future<std::string> SendAsync(const std::string& prompt, const std::vector<std::string>& imageBase64Pngs = {});

private:
    struct CompletionResult {
        std::string text;
        std::vector<Aemeath::Core::Chat::ToolCall> toolCalls;
        bool emittedAny { false };
        std::string error;
        int statusCode { 200 };
    };

    CompletionResult CallOpenAiCompatible(
        const std::string& endpoint, const std::string& apiKey, const std::string& model,
        double temperature, int maxTokens, int timeoutSeconds,
        const Aemeath::Infrastructure::Json::Value& messages, bool stream, bool useTools, bool isOllama);

    Aemeath::Infrastructure::Json::Value BuildMessages(
        const std::string& prompt, const std::vector<std::string>& images) const;
    std::string ExecuteTool(const Aemeath::Core::Chat::ToolCall& call);

    std::shared_ptr<Aemeath::Services::IHttpClient> http_;
    std::shared_ptr<Aemeath::Infrastructure::Chat::QuickWelfareRouter> quickRouter_;
    std::shared_ptr<Aemeath::Infrastructure::Chat::BackupWelfareProvider> backupProvider_;
    std::shared_ptr<Aemeath::Core::Chat::MemoryStore> memory_;

    mutable std::mutex mutex_;
    Aemeath::Core::Config::ChatSettings settings_;
    std::string apiKey_;
    std::string persona_;
    std::vector<Aemeath::Core::Chat::ChatMessage> history_;
    std::uint64_t ruleRng_ { 0xA17E4B99ULL };

    AgentCallbacks cb_;
    NativeToolExecutor toolExec_;
    bool toolsSupportedByProvider_ { true };
};

} // namespace Aemeath::Application
