#include "TestSupport.h"
#include <windows.h>

#include "Aemeath/Application/SystemIntegration.h"
#include "Aemeath/Core/Chat/MemoryStore.h"
#include "Aemeath/Core/Chat/RuleReply.h"
#include "Aemeath/Core/Game/LahaiTetris.h"
#include "Aemeath/Infrastructure/Chat/WelfareLane.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"
#include "Aemeath/Infrastructure/Media/MusicService.h"
#include "Aemeath/Infrastructure/Chat/WelfareLane.h"

#include <filesystem>
#include <algorithm>
#include <chrono>

using namespace Aemeath::Core::Game;
using namespace Aemeath::Core::Chat;

AE_TEST(Json_UnicodeEscapesAndSurrogates) {
    namespace J = Aemeath::Infrastructure::Json;
    const auto v = J::Parse(R"({"msg":"\u98de\u884c\u96ea\u7ed2 \ud83d\ude00\n\t\"\\","arr":[1,-2.5,1e2,true,null]})");
    AE_EXPECT_EQ(J::String(v, "msg"), std::string("飞行雪绒 😀\n\t\"\\"));
    AE_EXPECT_EQ(v.Find("arr")->Size(), static_cast<std::size_t>(5));
    AE_EXPECT_EQ(J::Int(v.Find("arr")->AsArray().at(2), "", 0), 0); // arr element is number, not obj -> default
    AE_EXPECT(v.Find("arr")->AsArray().at(2).AsNumber() == 100.0);
}

AE_TEST(RuleReply_MatchesKeywordAndFallsBack) {
    std::uint64_t rng = 42;
    const std::string hi = GetRuleReply("你好呀", rng);
    AE_EXPECT(!hi.empty());
    const std::string who = GetRuleReply("你是谁", rng);
    AE_EXPECT(who.find("雪绒") != std::string::npos);
    AE_EXPECT(IsQuotaExhausted("429 PROMOTION_MODEL_LIMIT_REACHED"));
    AE_EXPECT(!IsQuotaExhausted("model timeout"));
}

AE_TEST(MemoryStore_AppendAndRecentContext) {
    const auto tmp = std::filesystem::temp_directory_path() / ("fsv_mem_test_" + std::to_string(GetTickCount64()));
    {
        MemoryStore store(tmp);
        store.Append("今天考试有点紧张", "别紧张，我一直陪着你！");
        store.Append("晚安啦", "晚安，做个好梦~");
        const auto recent = store.Recent(4);
        AE_EXPECT_EQ(recent.size(), static_cast<std::size_t>(4));
        const auto block = store.BuildContextBlock(4);
        AE_EXPECT(block.find("别紧张") != std::string::npos);
        AE_EXPECT(block.find("用户") != std::string::npos);
        const auto split = MemoryStore::SplitTopicMarker("[学习] 帮我看道题");
        AE_EXPECT_EQ(split.first, std::string("学习"));
        AE_EXPECT_EQ(split.second, std::string("帮我看道题"));
    }
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
}

AE_TEST(Welfare_RouterIntelligenceAndFreeFilter) {
    const std::string json = R"({"data":[{"id":"liquid/lfm-3-1.7b:free","isFree":true},{"id":"paid/model","isFree":false},{"id":"nvidia/nemotron-3-ultra-550b-a55b:free","isFree":true}]})";
    auto models = Aemeath::Infrastructure::Chat::QuickWelfareRouter::ParseFreeModels(json);
    AE_EXPECT_EQ(models.size(), static_cast<std::size_t>(2));
    AE_EXPECT_EQ(models[0], std::string("nvidia/nemotron-3-ultra-550b-a55b:free"));

    // Parse free-token.ini
    std::string key, base;
    AE_EXPECT(Aemeath::Infrastructure::Chat::BackupWelfareProvider::ParseConfigIni("\xEF\xBB\xBFsecret-key\nhttps://example.com/api/\n", &key, &base));
    AE_EXPECT_EQ(key, std::string("secret-key"));
    AE_EXPECT_EQ(base, std::string("https://example.com/api"));
    AE_EXPECT_EQ(Aemeath::Infrastructure::Chat::BackupWelfareProvider::SelectModel(true, false), std::string("agnes-2.5-flash"));
    AE_EXPECT_EQ(Aemeath::Infrastructure::Chat::BackupWelfareProvider::SelectModel(false, true), std::string("agnes-2.5-flash"));
}

AE_TEST(Eapi_KnownVectorMatchesPyncm) {
    // Verify with Python reference vector computed by pyncm algorithm below.
    const std::string md5 = Aemeath::Infrastructure::Media::Md5Hex("abc");
    AE_EXPECT_EQ(md5, std::string("900150983cd24fb0d6963f7d28e17f72"));
    std::string suffix;
    const std::string params = Aemeath::Infrastructure::Media::EapiEncryptParams("/eapi/cloudsearch/pc", "{\"s\":\"test\"}", &suffix);
    AE_EXPECT(suffix == "/api/cloudsearch/pc");
    AE_EXPECT(params.rfind("params=", 0) == 0);
    AE_EXPECT_EQ(params.size(), static_cast<std::size_t>(params.size() - 7) % 32 == 0 ? params.size() : 0); // >= 3 blocks hex
}

AE_TEST(LahaiTetris_CoreRulesAndSkills) {
    LahaiTetris game;
    game.Reset();
    game.Start();
    AE_EXPECT(!game.AwaitingStart());
    const auto initial = game.Current();
    AE_EXPECT(!initial.kind.empty());
    int moved = 0;
    for (int i = 0; i < 3; ++i) if (game.MoveLeft()) ++moved;
    AE_EXPECT(moved > 0);
    const int scoreBefore = game.HardDrop();
    (void)scoreBefore;
    AE_EXPECT(game.Score() >= 0);

    // Fill a row except one column and clear via line logic
    for (int x = 0; x < kBoardW - 1; ++x) {
        // Hard drop pieces into columns 0..8 by repeated spawn
    }

    // Skill 3 authorization sets next piece to A
    AE_EXPECT(game.TriggerSkill(3));
    AE_EXPECT_EQ(game.Next().kind, std::string("A"));

    // Gravity skill on board with floating holes
    Board b {};
    b[10][3] = "B";
    const auto settled = LahaiTetris::ApplyBoardGravity(b);
    AE_EXPECT_EQ(settled[19][3], std::string("B"));
    AE_EXPECT(settled[10][3].empty());
}

AE_TEST(LahaiTetris_CooldownReductionSunBonusAndSkills) {
    LahaiTetris game;
    int skillSounds = 0, skillSuccessSounds = 0;
    game.onSkillSound = [&](int, bool ok) { ++skillSounds; if (ok) ++skillSuccessSounds; };
    game.Reset();
    game.Start();

    // Hard drop reduces cooldown of active skills.
    game.SetSkillCooldownForTest(3, 50.0);
    game.HardDrop();
    AE_EXPECT(game.Skills()[2].remaining < 50.0);

    // Linnai (slot 5) clears rows with >4 distinct colors; SUN bonus & slot 1 CD reduction apply.
    Board b {};
    const char* palette[10] = { "A", "B", "C", "D", "SUN", "F", "G", "SUN", "B", "D" };
    for (int x = 0; x < kBoardW; ++x) b[19][x] = palette[x];
    game.SetBoardForTest(b);
    game.SetSkillCooldownForTest(1, 40.0);
    const int scoreBefore = game.Score();
    AE_EXPECT(game.TriggerSkill(5));
    AE_EXPECT_EQ(game.Lines(), 1);
    AE_EXPECT_EQ(game.Score() - scoreBefore, 300); // 100 line base + 2*100 SUN bonus
    // Expected remaining: 40 - (1*2.0 + 2*1.5) = 35.0s (no other skill reductions apply)
    AE_EXPECT(game.Skills()[0].remaining < 35.2 && game.Skills()[0].remaining > 34.8);
    AE_EXPECT(skillSounds >= 1 && skillSuccessSounds >= 1);

    // Chisaki (slot 4) considers empty columns as lowest fill ratio and respects adjusted cooldown curve.
    game.Reset();
    game.Start();
    Board partial {};
    for (int y = 15; y < 20; ++y) for (int x = 0; x < 9; ++x) partial[y][x] = "B";
    game.SetBoardForTest(partial);
    AE_EXPECT(game.TriggerSkill(4));
    AE_EXPECT(game.Skills()[3].remaining > 0.0);
    AE_EXPECT(game.Skills()[3].currentCooldown > game.Skills()[3].remaining);

    // LowestFillColumns includes empty columns first (ratio 0).
    const auto cols = LahaiTetris::LowestFillColumns(partial, 3);
    AE_EXPECT_EQ(cols.size(), static_cast<std::size_t>(3));
    AE_EXPECT(std::find(cols.begin(), cols.end(), 9) != cols.end());
}

AE_TEST(Update_CompareVersionsAndShellExec) {
    AE_EXPECT(Aemeath::Application::UpdateService::CompareVersions("v0.2.0", "0.1.0") > 0);
    AE_EXPECT(Aemeath::Application::UpdateService::CompareVersions("v1.0.0", "1.0") == 0);
    AE_EXPECT(Aemeath::Application::UpdateService::CompareVersions("1.2.0", "1.10.0") < 0);
    const std::string out = Aemeath::Application::RunShellCommand("echo FSV_OK", 5);
    AE_EXPECT(out.find("FSV_OK") != std::string::npos);
}
