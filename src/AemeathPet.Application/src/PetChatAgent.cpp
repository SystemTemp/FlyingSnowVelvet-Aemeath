#include "Aemeath/Application/PetChatAgent.h"

#include "Aemeath/Core/Chat/RuleReply.h"
#include "Aemeath/Services/IChatProvider.h"
#include "Aemeath/Core/Logging/Logger.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"

#include <algorithm>
#include <chrono>

namespace Aemeath::Application {
namespace J = Aemeath::Infrastructure::Json;
using Aemeath::Core::Chat::ChatMessage;
using Aemeath::Core::Chat::ChatRole;
using Aemeath::Core::Chat::GetRuleReply;
using Aemeath::Core::Chat::IsDegenerateReply;
using Aemeath::Core::Chat::IsQuotaExhausted;
using Aemeath::Core::Chat::ToolCall;
using Aemeath::Core::Network::HttpMethod;
using Aemeath::Core::Network::HttpRequest;

namespace {

std::string TrimSlashes(std::string s) {
    while (!s.empty() && (s.back() == '/' || s.back() == ' ')) s.pop_back();
    return s;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string CompletionsUrl(const std::string& endpoint) {
    auto base = TrimSlashes(endpoint);
    if (EndsWith(base, "/chat/completions")) return base;
    if (EndsWith(base, "/v1")) return base + "/chat/completions";
    return base + "/v1/chat/completions";
}

std::string OllamaChatUrl(const std::string& endpoint) {
    auto base = TrimSlashes(endpoint.empty() ? "http://localhost:11434" : endpoint);
    if (EndsWith(base, "/api/chat")) return base;
    return base + "/api/chat";
}

const char* RoleStr(ChatRole role) {
    switch (role) {
    case ChatRole::System: return "system";
    case ChatRole::Assistant: return "assistant";
    case ChatRole::User: default: return "user";
    }
}

std::vector<ToolCall> ParseToolCallsFromMessage(const J::Value& msg) {
    std::vector<ToolCall> out;
    const auto* arr = msg.Find("tool_calls");
    if (arr == nullptr || !arr->IsArray()) return out;
    for (const auto& item : arr->AsArray()) {
        ToolCall tc;
        tc.id = J::String(item, "id");
        if (const auto* fn = item.Find("function"); fn != nullptr && fn->IsObject()) {
            tc.name = J::String(*fn, "name");
            const auto* args = fn->Find("arguments");
            if (args != nullptr) {
                tc.argumentsJson = args->IsString() ? args->AsString() : J::Stringify(*args);
            }
        }
        if (!tc.name.empty()) out.push_back(std::move(tc));
    }
    return out;
}

} // namespace

PetChatAgent::PetChatAgent(std::shared_ptr<Aemeath::Services::IHttpClient> http, std::filesystem::path userStateDir)
    : http_(std::move(http)),
      quickRouter_(std::make_shared<Aemeath::Infrastructure::Chat::QuickWelfareRouter>(http_)),
      backupProvider_(std::make_shared<Aemeath::Infrastructure::Chat::BackupWelfareProvider>(http_)),
      memory_(std::make_shared<Aemeath::Core::Chat::MemoryStore>(userStateDir / "chat" / "memory")) {}

PetChatAgent::~PetChatAgent() = default;

void PetChatAgent::Configure(const Aemeath::Core::Config::ChatSettings& settings, const std::string& apiKey, const std::string& persona) {
    std::lock_guard<std::mutex> lock(mutex_);
    settings_ = settings;
    apiKey_ = apiKey;
    persona_ = persona;
}

void PetChatAgent::SetCallbacks(AgentCallbacks cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    cb_ = std::move(cb);
}

void PetChatAgent::SetToolExecutor(NativeToolExecutor exec) {
    std::lock_guard<std::mutex> lock(mutex_);
    toolExec_ = std::move(exec);
}

void PetChatAgent::ClearHistory() {
    std::lock_guard<std::mutex> lock(mutex_);
    history_.clear();
}

std::future<std::string> PetChatAgent::SendAsync(const std::string& prompt, const std::vector<std::string>& images) {
    return std::async(std::launch::async, [this, prompt, images]() { return Send(prompt, images); });
}

Aemeath::Infrastructure::Json::Value PetChatAgent::BuildMessages(const std::string& prompt, const std::vector<std::string>& images) const {
    J::Value::Array messages;
    std::string system = persona_;
    const std::string memoryBlock = memory_->BuildContextBlock(12);
    if (!memoryBlock.empty()) system += "\n\n" + memoryBlock;
    if (!system.empty()) {
        messages.push_back(J::Value::Object { { "role", "system" }, { "content", system } });
    }
    for (const auto& m : history_) {
        messages.push_back(J::Value::Object { { "role", RoleStr(m.role) }, { "content", m.content } });
    }
    if (images.empty()) {
        messages.push_back(J::Value::Object { { "role", "user" }, { "content", prompt } });
    } else {
        J::Value::Array content;
        content.push_back(J::Value::Object { { "type", "text" }, { "text", prompt } });
        for (const auto& b64 : images) {
            content.push_back(J::Value::Object {
                { "type", "image_url" },
                { "image_url", J::Value::Object { { "url", "data:image/png;base64," + b64 } } },
            });
        }
        messages.push_back(J::Value::Object { { "role", "user" }, { "content", content } });
    }
    return J::Value(std::move(messages));
}

PetChatAgent::CompletionResult PetChatAgent::CallOpenAiCompatible(
    const std::string& endpoint, const std::string& apiKey, const std::string& model,
    double temperature, int maxTokens, int timeoutSeconds,
    const J::Value& messages, bool stream, bool useTools, bool isOllama) {
    CompletionResult result;
    if (http_ == nullptr || endpoint.empty()) {
        result.statusCode = 0;
        result.error = "API endpoint 未配置";
        return result;
    }

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.timeoutSeconds = std::max(5, timeoutSeconds);
    req.headers["Content-Type"] = "application/json";
    req.headers["Accept"] = isOllama ? "application/x-ndjson" : "text/event-stream";
    if (!apiKey.empty()) req.headers["Authorization"] = "Bearer " + apiKey;
    if (endpoint.find("ai-gateway.kilo.ai") != std::string::npos) {
        // Kilo attribution headers (mirrors _ATTRIBUTION_HEADERS).
        req.headers["http-referer"] = "https://kilo.ai/";
        req.headers["x-title"] = "FlyingSnowVelvet";
        req.headers.erase("Authorization");
    }

    J::Value body = J::Value::Object {
        { "model", model },
        { "messages", messages },
        { "stream", stream },
    };
    if (!isOllama) {
        body.Set("temperature", temperature);
        if (maxTokens > 0) body.Set("max_tokens", maxTokens);
        if (useTools) {
            const auto toolsJson = J::Parse(Aemeath::Core::Chat::NativeToolsJson());
            body.Set("tools", toolsJson);
            body.Set("tool_choice", "auto");
        }
    } else {
        body.Set("options", J::Value::Object { { "temperature", temperature } });
    }
    const std::string payload = J::Stringify(body);
    req.body.assign(payload.begin(), payload.end());
    req.url = isOllama ? OllamaChatUrl(endpoint) : CompletionsUrl(endpoint);

    std::vector<std::pair<int, ToolCall>> streamedToolFrags;
    std::map<int, ToolCall> toolByIndex;
    std::string rawNonStreamBody;
    std::string buffer;

    auto processLine = [&](std::string line) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty() || line.front() == ':') return;
        std::string jsonPart = line;
        if (!isOllama) {
            if (line.rfind("data:", 0) != 0) return;
            jsonPart = line.substr(5);
            while (!jsonPart.empty() && jsonPart.front() == ' ') jsonPart.erase(jsonPart.begin());
            if (jsonPart == "[DONE]") return;
        }
        try {
            const auto v = J::Parse(jsonPart);
            if (isOllama) {
                if (const auto* msg = v.Find("message"); msg && msg->IsObject()) {
                    const auto piece = J::String(*msg, "content");
                    result.text += piece;
                    if (!piece.empty()) {
                        result.emittedAny = true;
                        if (cb_.onChunk) cb_.onChunk(piece);
                    }
                }
                return;
            }
            const auto* choices = v.Find("choices");
            if (choices == nullptr || !choices->IsArray() || choices->AsArray().empty()) return;
            const auto& first = choices->AsArray().front();
            const J::Value* delta = first.Find("delta");
            if (delta == nullptr) delta = first.Find("message");
            if (delta == nullptr || !delta->IsObject()) return;
            if (const auto* c = delta->Find("content"); c && c->IsString()) {
                result.text += c->AsString();
                result.emittedAny = true;
                if (cb_.onChunk) cb_.onChunk(c->AsString());
            }
            if (const auto* tcs = delta->Find("tool_calls"); tcs && tcs->IsArray()) {
                int idx = 0;
                for (const auto& tc : tcs->AsArray()) {
                    const int ti = static_cast<int>(J::Int(tc, "index", idx++));
                    auto& entry = toolByIndex[ti];
                    if (entry.id.empty()) entry.id = J::String(tc, "id");
                    if (entry.id.empty()) entry.id = "tc-" + std::to_string(ti);
                    if (const auto* fn = tc.Find("function"); fn && fn->IsObject()) {
                        entry.name += J::String(*fn, "name");
                        entry.argumentsJson += J::String(*fn, "arguments");
                    }
                }
            }
        } catch (const std::exception&) {
            // Partial JSON or keep-alive line.
        }
    };

    auto* streaming = dynamic_cast<Aemeath::Services::IStreamingHttpClient*>(http_.get());
    std::string httpErrorBody;
    if (stream && streaming != nullptr) {
        int status = 0;
        auto code = streaming->SendStreamingAsync(
            req,
            [&](int sc, const std::map<std::string, std::string>&) {
                status = sc;
                result.statusCode = sc;
            },
            [&](std::string_view bytes) {
                if (status >= 200 && status < 300) {
                    buffer.append(bytes);
                    std::size_t pos = 0;
                    while ((pos = buffer.find('\n')) != std::string::npos) {
                        processLine(buffer.substr(0, pos));
                        buffer.erase(0, pos + 1);
                    }
                } else {
                    httpErrorBody.append(bytes);
                }
            }).get();
        if (!buffer.empty() && status >= 200 && status < 300) processLine(buffer);
        if (status >= 200 && status < 300 && code != 0 && result.text.empty() && toolByIndex.empty()) {
            result.error = "HTTP 流式连接中断（错误码 " + std::to_string(code) + "）";
        }
        if (status < 200 || status >= 300) {
            result.statusCode = status;
            result.error = "HTTP " + std::to_string(status) + ": " + httpErrorBody.substr(0, 400);
        }
    } else {
        const auto resp = http_->SendAsync(req).get();
        result.statusCode = resp.statusCode;
        if (!resp.IsSuccess()) {
            result.error = resp.error.empty()
                ? ("HTTP " + std::to_string(resp.statusCode) + ": " + resp.BodyText().substr(0, 300))
                : (resp.error + " " + resp.BodyText().substr(0, 300));
            return result;
        }
        try {
            const auto root = J::Parse(resp.BodyText());
            if (isOllama) {
                if (const auto* msg = root.Find("message")) {
                    result.text = J::String(*msg, "content");
                    result.emittedAny = !result.text.empty();
                }
            } else if (const auto* choices = root.Find("choices"); choices && choices->IsArray() && !choices->AsArray().empty()) {
                if (const auto* msg = choices->AsArray()[0].Find("message")) {
                    result.text = J::String(*msg, "content");
                    result.emittedAny = !result.text.empty();
                    result.toolCalls = ParseToolCallsFromMessage(*msg);
                }
            } else if (const auto* err = root.Find("error")) {
                result.error = err->IsString() ? err->AsString() : J::String(*err, "message", "unknown error");
                result.statusCode = 400;
            }
        } catch (const std::exception& ex) {
            result.error = std::string("响应解析失败: ") + ex.what();
        }
        return result;
    }

    for (auto& [idx, tc] : toolByIndex) {
        if (!tc.name.empty()) result.toolCalls.push_back(std::move(tc));
    }
    return result;
}

std::string PetChatAgent::ExecuteTool(const ToolCall& call) {
    if (call.name == "recall_memory") {
        std::string topic;
        try {
            const auto args = J::Parse(call.argumentsJson.empty() ? "{}" : call.argumentsJson);
            topic = J::String(args, "topic");
        } catch (...) {}
        const auto entries = memory_->Recent(20, topic);
        std::string out = entries.empty() ? "没有找到相关记忆。" : "";
        for (const auto& e : entries) {
            out += "[" + e.timestamp + "](" + (e.role == "user" ? "用户" : "我") + ") " + e.content + "\n";
        }
        return out;
    }
    if (toolExec_) {
        const auto res = toolExec_(call);
        return res.empty() ? "已执行。" : res;
    }
    return "工具执行器不可用。";
}

std::string PetChatAgent::Send(const std::string& prompt, const std::vector<std::string>& initialImages) {
    std::vector<ChatMessage> historyCopy;
    Aemeath::Core::Config::ChatSettings settingsCopy;
    std::string apiKeyCopy, personaCopy;
    AgentCallbacks cbCopy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        historyCopy = history_;
        settingsCopy = settings_;
        apiKeyCopy = apiKey_;
        personaCopy = persona_;
        cbCopy = cb_;
    }

    auto recordSuccess = [&](const std::string& reply) {
        std::lock_guard<std::mutex> lock(mutex_);
        ChatMessage u; u.role = ChatRole::User; u.content = prompt;
        ChatMessage a; a.role = ChatRole::Assistant; a.content = reply;
        history_.push_back(u);
        history_.push_back(a);
        const std::size_t maxMsgs = static_cast<std::size_t>(std::max(4, settings_.maxHistoryMessages));
        while (history_.size() > maxMsgs) history_.erase(history_.begin());
        memory_->Append(prompt, reply);
    };

    const auto kind = Aemeath::Services::ParseChatProviderKind(settingsCopy.provider);
    if (kind == Aemeath::Services::ChatProviderKind::Mock || settingsCopy.provider == "rule" || settingsCopy.provider == "rules") {
        std::string reply = settingsCopy.provider == "mock" || kind == Aemeath::Services::ChatProviderKind::Mock
            ? GetRuleReply(prompt, ruleRng_)
            : GetRuleReply(prompt, ruleRng_);
        if (!reply.empty() && cbCopy.onChunk) cbCopy.onChunk(reply);
        recordSuccess(reply);
        return reply;
    }

    auto runConversationWithTools = [&](const std::string& endpoint, const std::string& key, const std::string& model,
                                        int timeoutSec, bool useTools, bool isOllama, bool* outQuota,
                                        std::string* outErr) -> std::string {
        auto messages = BuildMessages(prompt, initialImages);
        std::string lastReply;
        bool toolsAllowed = useTools && settingsCopy.enableToolCalls;
        for (int turn = 0; turn < 4; ++turn) {
            const bool stream = settingsCopy.stream;
            auto res = CallOpenAiCompatible(
                endpoint, key, model, settingsCopy.temperature, 0, timeoutSec,
                messages, stream, toolsAllowed, isOllama);
            *outErr = res.error;
            *outQuota = IsQuotaExhausted(res.error);
            if (res.statusCode < 200 || res.statusCode >= 300 || !res.error.empty()) {
                // If tool schema rejected by model endpoint, retry once without tools.
                if (toolsAllowed && res.statusCode == 400 && res.text.empty() && !res.emittedAny) {
                    toolsAllowed = false;
                    continue;
                }
                return {};
            }
            lastReply = res.text;

            std::string displayText = res.text;
            auto textTools = Aemeath::Core::Chat::ExtractTextToolCalls(displayText);
            for (auto& tc : textTools) {
                if (tc.name.empty()) {
                    try {
                        const auto obj = J::Parse(tc.argumentsJson);
                        tc.name = J::String(obj, "name");
                        if (const auto* a = obj.Find("arguments")) tc.argumentsJson = J::Stringify(*a);
                    } catch (...) {}
                }
            }
            std::vector<ToolCall> calls = res.toolCalls;
            for (auto& tc : textTools) {
                if (!tc.name.empty()) calls.push_back(tc);
            }

            if (calls.empty() || !toolsAllowed || turn == 3) {
                if (lastReply.empty() && !calls.empty()) {
                    for (const auto& tc : calls) ExecuteTool(tc);
                    return "好，已经帮你处理啦~";
                }
                return lastReply;
            }

            // Execute tools and append tool results into messages.
            J::Value::Array nextMessages = messages.AsArray();
            // Append assistant tool_calls message.
            J::Value::Array tcJson;
            for (const auto& tc : calls) {
                J::Value fn = J::Value::Object {
                    { "name", tc.name },
                    { "arguments", tc.argumentsJson.empty() ? std::string("{}") : tc.argumentsJson },
                };
                tcJson.push_back(J::Value::Object {
                    { "id", tc.id.empty() ? "call_0" : tc.id },
                    { "type", "function" },
                    { "function", fn },
                });
            }
            nextMessages.push_back(J::Value::Object {
                { "role", "assistant" },
                { "content", res.text.empty() ? J::Value(nullptr) : J::Value(res.text) },
                { "tool_calls", tcJson },
            });
            for (const auto& tc : calls) {
                const std::string result = ExecuteTool(tc);
                nextMessages.push_back(J::Value::Object {
                    { "role", "tool" },
                    { "tool_call_id", tc.id.empty() ? "call_0" : tc.id },
                    { "content", result },
                });
            }
            messages = J::Value(std::move(nextMessages));
        }
        return lastReply;
    };

    std::string reply, err;
    bool quota = false;

    if (kind == Aemeath::Services::ChatProviderKind::QuickWelfare) {
        const auto plans = quickRouter_->TurnModels(3, !initialImages.empty());
        if (plans.empty()) {
            reply = GetRuleReply(prompt, ruleRng_);
        } else {
            for (std::size_t i = 0; i < plans.size(); ++i) {
                const auto& plan = plans[i];
                std::vector<std::string> imgs = initialImages;
                if (!initialImages.empty() && !quickRouter_->SupportsVision(plan.model)) {
                    imgs.clear(); // pure text fallback if no vision model remains
                }
                auto messages = BuildMessages(prompt, imgs);
                auto res = CallOpenAiCompatible(
                    plan.endpoint, "", plan.model, 0.7, 0, 20,
                    messages, settingsCopy.stream, false, false);
                if ((res.statusCode >= 200 && res.statusCode < 300) && res.error.empty() && !res.text.empty()) {
                    if (IsDegenerateReply(res.text)) {
                        quickRouter_->ReportFailure(plan.model);
                        continue;
                    }
                    reply = res.text;
                    quickRouter_->ReportSuccess(plan.model);
                    break;
                }
                if (IsQuotaExhausted(res.error)) {
                    reply = "快捷福利 API 的免费额度暂时用完啦，稍后再来找我吧~";
                    break;
                }
                quickRouter_->ReportFailure(plan.model);
                if (res.emittedAny && !res.text.empty()) {
                    reply = res.text; // Never stitch two models mid-stream.
                    break;
                }
            }
            if (reply.empty()) reply = "快捷福利池里几个模型都没响应，稍后再试一次吧~";
        }
    } else if (kind == Aemeath::Services::ChatProviderKind::BackupWelfare) {
        const auto creds = backupProvider_->Resolve(false, !initialImages.empty());
        if (!creds.ok) {
            reply = creds.error;
        } else {
            reply = runConversationWithTools(creds.baseUrl, creds.apiKey, creds.model, 30, true, false, &quota, &err);
            if (reply.empty()) reply = err.empty() ? "备用福利接口暂时没有响应。" : ("备用福利接口出错：" + err.substr(0, 160));
        }
    } else if (kind == Aemeath::Services::ChatProviderKind::Ollama) {
        std::string endpoint = settingsCopy.endpoint.empty() ? "http://localhost:11434" : settingsCopy.endpoint;
        std::string model = settingsCopy.model.empty() ? "qwen2.5:3b" : settingsCopy.model;
        reply = runConversationWithTools(endpoint, "", model, settingsCopy.timeoutSeconds, true, true, &quota, &err);
        if (reply.empty()) {
            // Original behavior: when Ollama is unavailable, use rule engine fallback for companion replies.
            reply = GetRuleReply(prompt, ruleRng_);
        }
    } else {
        // OpenAICompatible
        std::string endpoint = settingsCopy.endpoint;
        if (endpoint.empty()) {
            reply = "还没在设置里填写手动 API 的接口地址哦~";
        } else {
            std::string model = settingsCopy.model.empty() ? "gpt-4o-mini" : settingsCopy.model;
            reply = runConversationWithTools(endpoint, apiKeyCopy, model, settingsCopy.timeoutSeconds, true, false, &quota, &err);
            if (reply.empty()) {
                reply = err.empty() ? "没有收到模型回复。" : ("API 请求失败：" + err.substr(0, 200));
            }
        }
    }

    recordSuccess(reply);
    return reply;
}

} // namespace Aemeath::Application

