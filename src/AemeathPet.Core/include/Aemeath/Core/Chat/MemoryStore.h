#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Aemeath::Core::Chat {

struct MemoryEntry {
    std::string timestamp;
    std::string topic;
    std::string role; // "user" or "you"
    std::string content;
};

// Persistent per-day memory files matching original format:
// user/state/chat/memory/memory_YYYY-MM-DD.txt
// [YYYY-MM-DD HH:MM:SS][topic][user:]content
class MemoryStore final {
public:
    explicit MemoryStore(std::filesystem::path rootDir);

    void Append(const std::string& userMessage, const std::string& reply);
    void AppendEntry(const std::string& role, const std::string& content, const std::string& topic = "日常");
    std::vector<MemoryEntry> Recent(std::size_t limit = 12, const std::string& topicFilter = {}) const;
    std::string BuildContextBlock(std::size_t limit = 12) const;
    static std::pair<std::string, std::string> SplitTopicMarker(const std::string& text);

private:
    std::filesystem::path fileForToday() const;
    std::filesystem::path root_;
};

} // namespace Aemeath::Core::Chat
