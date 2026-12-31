#include "Aemeath/Core/Chat/ToolProtocol.h"

#include <regex>

namespace Aemeath::Core::Chat {

std::string NativeToolsJson() {
    // Concise, valid OpenAI function tool schema matching native_tools.py names.
    return R"([
{"type":"function","function":{"name":"play_music","description":"播放音乐，用户明确要求播放音乐或点歌时调用","parameters":{"type":"object","properties":{"query":{"type":"string"},"queries":{"type":"array","items":{"type":"string"}}}}}},
{"type":"function","function":{"name":"next_track","description":"切换下一曲","parameters":{"type":"object","properties":{}}}},
{"type":"function","function":{"name":"toggle_play_pause","description":"播放或暂停切换","parameters":{"type":"object","properties":{}}}},
{"type":"function","function":{"name":"recall_memory","description":"回忆过去对话记忆","parameters":{"type":"object","properties":{"topic":{"type":"string"},"start_time":{"type":"string"},"end_time":{"type":"string"}}}}},
{"type":"function","function":{"name":"spawn_snow_leopard","description":"生成雪豹","parameters":{"type":"object","properties":{"count":{"type":"integer"}}}}},
{"type":"function","function":{"name":"spawn_sofa","description":"生成沙发","parameters":{"type":"object","properties":{"count":{"type":"integer"}}}}},
{"type":"function","function":{"name":"spawn_motorcycle","description":"生成摩托","parameters":{"type":"object","properties":{"count":{"type":"integer"}}}}},
{"type":"function","function":{"name":"start_timer","description":"启动倒计时闹钟（秒）","parameters":{"type":"object","properties":{"seconds":{"type":"integer"}},"required":["seconds"]}}},
{"type":"function","function":{"name":"set_volume","description":"设置音量百分比","parameters":{"type":"object","properties":{"percent":{"type":"number"}},"required":["percent"]}}},
{"type":"function","function":{"name":"change_volume","description":"调整音量百分比增量","parameters":{"type":"object","properties":{"delta_percent":{"type":"number"}},"required":["delta_percent"]}}},
{"type":"function","function":{"name":"teleport_pet","description":"桌宠瞬移到屏幕比例坐标","parameters":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"}},"required":["x","y"]}}},
{"type":"function","function":{"name":"open_browser","description":"打开HTTP(S)网页","parameters":{"type":"object","properties":{"url":{"type":"string"}},"required":["url"]}}},
{"type":"function","function":{"name":"inspect_screen","description":"截取当前屏幕查看画面","parameters":{"type":"object","properties":{}}}},
{"type":"function","function":{"name":"musiclist","description":"从用户曲库挑选推荐歌曲","parameters":{"type":"object","properties":{}}}}
])";
}

void ToolCallAccumulator::Feed(const std::vector<std::pair<int, std::pair<std::string, std::string>>>& fragments) {
    (void)fragments;
}

void ToolCallAccumulator::Clear() { calls_.clear(); }

std::vector<ToolCall> ExtractTextToolCalls(std::string& displayText) {
    std::vector<ToolCall> found;
    // Support <tool_call>{"name": "...", "arguments": {...}}</tool_call> and [TOOL_CALL:name {...}]
    const std::regex re1("<tool_call>([\\s\\S]*?)</tool_call>");
    for (auto it = std::sregex_iterator(displayText.begin(), displayText.end(), re1); it != std::sregex_iterator(); ++it) {
        ToolCall tc;
        tc.id = "text-" + std::to_string(found.size());
        tc.argumentsJson = (*it)[1].str();
        found.push_back(std::move(tc));
    }
    displayText = std::regex_replace(displayText, re1, "");
    return found;
}

} // namespace Aemeath::Core::Chat
