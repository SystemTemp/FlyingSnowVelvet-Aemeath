#pragma once

#include <map>
#include <string>
#include <vector>

namespace Aemeath::Core::Chat {

struct ToolCall {
    std::string id;
    std::string name;
    std::string argumentsJson;
};

// Returns OpenAI-format "tools" array JSON value string.
std::string NativeToolsJson();

// Accumulates OpenAI SSE tool_calls deltas across chunks.
class ToolCallAccumulator final {
public:
    void Feed(const std::vector<std::pair<int, std::pair<std::string, std::string>>>& fragments);
    [[nodiscard]] const std::vector<ToolCall>& Calls() const noexcept { return calls_; }
    [[nodiscard]] bool Empty() const noexcept { return calls_.empty(); }
    void Clear();

private:
    std::vector<ToolCall> calls_;
    std::map<int, std::string> indices_; // index -> id
};

// Finds legacy text-based tool commands such as [工具: name {...}] or <tool_call>{...}</tool_call>.
std::vector<ToolCall> ExtractTextToolCalls(std::string& displayText);

} // namespace Aemeath::Core::Chat
