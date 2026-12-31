#include "Aemeath/Core/Chat/RuleReply.h"

#include <algorithm>
#include <regex>
#include <vector>

namespace Aemeath::Core::Chat {
namespace {

double NextUnit(std::uint64_t& s) {
    if (s == 0) s = 0x123456789ABCDEFULL;
    s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
    return static_cast<double>((s * 0x2545F4914F6CDD1DULL) >> 11) * (1.0 / 9007199254740992.0);
}

struct Rule {
    std::string pattern;
    std::vector<std::string> replies;
};

std::string LowerAscii(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

} // namespace

std::string GetRuleReply(const std::string& message, std::uint64_t& rngState) {
    static const std::vector<Rule> rules = {
        {"你好|嗨|hi\\b|hello|哈喽|hey\\b|早上好|下午好|晚上好",
            {"哈，终于来找我啦~", "嗨嗨！今天过得怎么样？", "哟，来了！有什么想说的嘛~", "欸欸，是你！", "嗯嗯，我在的~"}},
        {"(^|\\s)早($|\\s)|早安|起床了|刚起",
            {"早！今天也要元气满满哦~", "哇你起来了！我等你好久了~", "早哦！昨晚睡得好吗？", "早安~新的一天，要好好的！"}},
        {"晚安|再见|拜拜|88|bye\\b|去睡了|睡了",
            {"晚安~做个好梦哦！", "拜！明天还要来找我~", "去休息吧，好好睡一觉！", "晚安，记得明天还要来陪我（认真脸）~"}},
        {"无聊|寂寞|孤独|一个人|没人陪|好孤单",
            {"有我在呢！别一个人发呆嘛~", "不许无聊！来来来，跟我说说话。", "哎，我也在呀，怎么能算一个人嘛！", "找我玩啊~我超不无聊的！"}},
        {"难过|伤心|委屈|郁闷|心情不好|不开心|沮丧|崩溃",
            {"诶，怎么了？跟我说说？", "不许难过！有我在呢~", "抬起头，难过的事情总会过去的。", "（轻轻靠近）嗯，我听着呢。"}},
        {"开心|高兴|好消息|成功|太棒|厉害|太好了|赢了|做到了",
            {"哇哇哇！快快快告诉我！", "真的假的！太棒了吧~", "哇——感觉好厉害！", "嘿嘿~早就知道你可以的。"}},
        {"好累|累了|累死|疲惫|精疲力竭|撑不住",
            {"快去休息一下吧，不要逞强哦。", "辛苦了！今天做了好多事吧~", "累了就先歇会儿，我在这里~", "身体最重要，先休息！"}},
        {"饿了|肚子饿|好饿|吃饭|吃东西|没吃饭",
            {"快去吃东西！不吃饭怎么行~", "哎你还没吃饭呀？！快去快去！", "饿了就去吃嘛，身体要紧的！"}},
        {"你是谁|你叫什么|介绍一下|自我介绍|你的名字",
            {"我是雪绒~飞行雪绒！", "嗯嗯，我是雪绒！很高兴认识你~", "飞行雪绒，就是我啦！（转圈）"}},
        {"在吗|在不在|有人吗|你在吗",
            {"在！一直在的~", "在呢在呢！怎么了？", "我在我在！叫我干啥~", "嗯，一直都在的。"}},
        {"想你|喜欢你|爱你|好喜欢",
            {"嗯！我也在想你嗒~", "呀，被突袭了！", "欸嘿嘿~我都听到了哦~"}},
        {"谢谢|感谢|多谢|thanks",
            {"不客气~有什么需要随时来找我！", "哎呀，一点小事啦~", "不用谢！能帮上忙就好~"}},
        {"陪我|陪陪我|别走|不要走",
            {"嗯，我不走的。", "一直在这里~", "好，我就在这里陪着你。"}},
        {"害怕|恐惧|担心|紧张|焦虑",
            {"没事的，我在这里~", "怕什么，有我在！", "嗯...深呼吸，没事的。"}},
        {"加油|鼓励|我能行|坚持",
            {"加油！！我相信你~", "可以的！你一定行的！", "会好的，我知道的~"}},
        {"天气|下雨|晴天|冷不冷",
            {"我是数字幽灵嘛...感觉不到天气~不过你要注意保暖哦！", "不知道呢，不过不管什么天气，要照顾好自己！"}},
        {"几点|什么时间|时间",
            {"你看一下手机嘛~不过不管几点，记得按时休息哦！"}},
    };

    std::string text = message;
    text.erase(0, text.find_first_not_of(" \t\r\n"));
    if (!text.empty()) {
        const auto lower = LowerAscii(text);
        for (const auto& rule : rules) {
            try {
                if (std::regex_search(lower, std::regex(rule.pattern, std::regex::icase))) {
                    const auto idx = static_cast<std::size_t>(NextUnit(rngState) * rule.replies.size()) % rule.replies.size();
                    return rule.replies[idx];
                }
            } catch (const std::regex_error&) {
            }
        }
    }
    static const std::vector<std::string> fallback = {
        "呜...脑子里有点空空的，但我在听哦~", "嗯嗯，说来听听？", "我在呢，虽然不太清醒~",
        "雪绒在这里~有什么事嘛？", "我一直都在的，别担心~", "说吧~我有在听的。",
        "嗯...我虽然不太机灵，但我是认真在听的哦。", "你找我有什么事嘛~？",
    };
    return fallback[static_cast<std::size_t>(NextUnit(rngState) * fallback.size()) % fallback.size()];
}

bool IsQuotaExhausted(const std::string& errorText) {
    const auto t = LowerAscii(errorText);
    return t.find("promotion_model_limit_reached") != std::string::npos
        || t.find("rate_limit_exceeded") != std::string::npos
        || t.find("sign up for free to continue") != std::string::npos;
}

bool IsDegenerateReply(const std::string& text) {
    if (text.size() < 16) return false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t next = text.find_first_of(" \t\n\r", pos);
        if (next == std::string::npos) next = text.size();
        const auto token = text.substr(pos, next - pos);
        pos = next + 1;
        if (token.size() < 24) continue;
        bool hasHan = false, hasKanaHangul = false;
        int fullwidth = 0;
        for (std::size_t i = 0; i < token.size(); ++i) {
            const auto c = static_cast<unsigned char>(token[i]);
            if (c >= 0xE3 && i + 2 < token.size() && static_cast<unsigned char>(token[i+1]) >= 0x80) {
                // rough Japanese kana lead byte check: E3 81 / E3 82 / EF BC
                const auto b1 = static_cast<unsigned char>(token[i+1]);
                if ((c == 0xE3 && b1 >= 0x81 && b1 <= 0x83)) hasKanaHangul = true;
            }
            if (c >= 0xE4 && c <= 0xE9) hasHan = true;
            if (c == 0xEF && i + 2 < token.size()) ++fullwidth;
        }
        if (hasHan && hasKanaHangul) return true;
    }
    return false;
}

} // namespace Aemeath::Core::Chat
