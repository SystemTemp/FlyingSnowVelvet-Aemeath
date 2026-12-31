#pragma once

#include <cstdint>
#include <string>

namespace Aemeath::Core::Chat {

// Port of lib/script/chat/bot_reply.py: keyword rule matching with fallback companion pool.
std::string GetRuleReply(const std::string& message, std::uint64_t& rngState);
bool IsQuotaExhausted(const std::string& errorText);
bool IsDegenerateReply(const std::string& text);

} // namespace Aemeath::Core::Chat
