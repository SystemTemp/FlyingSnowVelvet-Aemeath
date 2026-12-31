#include "Aemeath/Core/Chat/MemoryStore.h"

#include <chrono>
#include <ctime>
#include <fstream>
#include <sstream>

namespace Aemeath::Core::Chat {
namespace {

std::string NowTimestamp(bool dateOnly = false) {
    const auto now = std::time(nullptr);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &now);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), dateOnly ? "%Y-%m-%d" : "%Y-%m-%d %H:%M:%S", &tmBuf);
    return buf;
}

std::vector<std::filesystem::path> SortedMemoryFiles(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return files;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("memory_", 0) == 0 && entry.path().extension() == ".txt") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace

MemoryStore::MemoryStore(std::filesystem::path rootDir) : root_(std::move(rootDir)) {}

std::filesystem::path MemoryStore::fileForToday() const {
    return root_ / ("memory_" + NowTimestamp(true) + ".txt");
}

std::pair<std::string, std::string> MemoryStore::SplitTopicMarker(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n')) ++i;
    std::string rest = text.substr(i);
    std::string topic;
    std::size_t consumed = 0;
    if (!rest.empty() && rest.front() == '[') {
        const auto end = rest.find(']');
        if (end != std::string::npos && end >= 2 && end - 1 <= 16 && rest.find('[', 1) == std::string::npos) {
            topic = rest.substr(1, end - 1);
            consumed = end + 1;
        }
    } else if (rest.rfind("\xE3\x80\x90", 0) == 0) { // 【
        const auto end = rest.find("\xE3\x80\x91"); // 】
        if (end != std::string::npos && end >= 6 && (end - 3) / 3 <= 16) {
            topic = rest.substr(3, end - 3);
            consumed = end + 3;
        }
    } else if (rest.rfind("///", 0) == 0) {
        const auto end = rest.find("///", 3);
        if (end != std::string::npos && end > 3 && end - 3 <= 16) {
            topic = rest.substr(3, end - 3);
            consumed = end + 3;
        }
    }
    if (consumed == 0) return { "", rest };
    while (!topic.empty() && topic.back() == ' ') topic.pop_back();
    while (!topic.empty() && topic.front() == ' ') topic.erase(topic.begin());
    while (consumed < rest.size() && (rest[consumed] == ' ' || rest[consumed] == '\t' || rest[consumed] == '\r' || rest[consumed] == '\n')) ++consumed;
    return { topic, rest.substr(consumed) };
}

void MemoryStore::AppendEntry(const std::string& role, const std::string& content, const std::string& topic) {
    std::error_code ec;
    std::filesystem::create_directories(root_, ec);
    std::string clean = content;
    for (char& c : clean) {
        if (c == '\r' || c == '\n') c = ' ';
    }
    std::ofstream out(fileForToday(), std::ios::binary | std::ios::app);
    if (!out) return;
    out << "[" << NowTimestamp() << "][" << topic << "][" << role << ":]" << clean << "\n";
}

void MemoryStore::Append(const std::string& userMessage, const std::string& reply) {
    const auto [topicUser, cleanUser] = SplitTopicMarker(userMessage);
    const auto [topicReply, cleanReply] = SplitTopicMarker(reply);
    const std::string topic = topicReply != "日常" ? topicReply : topicUser;
    AppendEntry("user", cleanUser, topic);
    AppendEntry("you", cleanReply, topic);
}

std::vector<MemoryEntry> MemoryStore::Recent(std::size_t limit, const std::string& topicFilter) const {
    std::vector<MemoryEntry> all;
    const auto files = SortedMemoryFiles(root_);
    const auto start = files.size() > 7 ? files.begin() + (files.size() - 7) : files.begin();
    for (auto it = start; it != files.end(); ++it) {
        std::ifstream in(*it, std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.size() < 20 || line.front() != '[') continue;
            const auto p1 = line.find(']', 1);
            if (p1 == std::string::npos || p1 + 1 >= line.size() || line[p1 + 1] != '[') continue;
            const auto p2 = line.find(']', p1 + 2);
            if (p2 == std::string::npos || p2 + 2 >= line.size() || line[p2 + 1] != '[') continue;
            const auto colon = line.find(':', p2 + 2);
            if (colon == std::string::npos || colon + 2 > line.size()) continue;
            MemoryEntry e;
            e.timestamp = line.substr(1, p1 - 1);
            e.topic = line.substr(p1 + 2, p2 - p1 - 2);
            e.role = line.substr(p2 + 2, colon - p2 - 2);
            e.content = line.substr(colon + 2);
            if (topicFilter.empty() || e.topic == topicFilter) all.push_back(std::move(e));
        }
    }
    if (all.size() > limit) all.erase(all.begin(), all.end() - static_cast<std::ptrdiff_t>(limit));
    return all;
}

std::string MemoryStore::BuildContextBlock(std::size_t limit) const {
    const auto entries = Recent(limit);
    if (entries.empty()) return {};
    std::string out = "[默认记忆]\n以下是记忆系统最近记录的内容，仅作为背景上下文参考，不要机械逐条复述：\n";
    for (const auto& e : entries) {
        out += "- [" + e.topic + "][" + (e.role == "user" ? "用户" : "你") + "] " + e.content + "\n";
    }
    return out;
}

} // namespace Aemeath::Core::Chat
