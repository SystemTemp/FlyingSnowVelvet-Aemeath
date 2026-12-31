#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Aemeath::Core::Game {

constexpr int kBoardW = 10;
constexpr int kBoardH = 20;
constexpr int kAmsRecord = 915800;

using Cell = std::string; // "" empty, otherwise kind key: A..G, SCISCOR, SUN
using Board = std::array<std::array<Cell, kBoardW>, kBoardH>;

struct Piece {
    std::string kind { "A" };
    int rotation { 0 };
    int x { 5 };
    int y { 1 };
    std::vector<std::pair<int, int>> Cells() const;
};

struct SkillState {
    int slot { 1 };
    std::string name;
    std::string avatarFile;
    double baseCooldown { 20.0 };
    double currentCooldown { 20.0 };
    double remaining { 0.0 };
    double pausedRemaining { 0.0 };

    void Reset();
    void Tick(double dtSec);
};

// Pure game-state engine for Lahai Tetris (port of model.py, randomizer.py, skills.py, widget.py scoring).
class LahaiTetris final {
public:
    std::function<void(const std::string& triggerEvent)> onVoiceTrigger; // e.g. score_1000, game_over, skill_cast
    std::function<void(int slot, bool success)> onSkillSound; // slot 1..6, character voice cue

    LahaiTetris();

    void Reset(bool saveBest = true);
    void Start();
    void Pause();
    void Resume();
    void Tick(double dtSec);

    bool MoveLeft();
    bool MoveRight();
    bool Rotate(int delta = 1);
    int SoftDrop();
    int HardDrop();
    bool TriggerSkill(int slot);

    [[nodiscard]] const Board& BoardRef() const noexcept { return board_; }
    [[nodiscard]] Piece Current() const noexcept { return current_; }
    [[nodiscard]] Piece Next() const noexcept { return next_; }
    [[nodiscard]] Piece GhostPiece() const;
    [[nodiscard]] const std::array<SkillState, 6>& Skills() const noexcept { return skills_; }
    [[nodiscard]] int Score() const noexcept { return score_; }
    [[nodiscard]] int BestScore() const noexcept { return bestScore_; }
    [[nodiscard]] int Lines() const noexcept { return lines_; }
    [[nodiscard]] int Level() const noexcept { return level_; }
    [[nodiscard]] int Combo() const noexcept { return combo_; }
    [[nodiscard]] bool GameOver() const noexcept { return gameOver_; }
    [[nodiscard]] bool Paused() const noexcept { return paused_; }
    [[nodiscard]] bool AwaitingStart() const noexcept { return awaitingStart_; }
    [[nodiscard]] int FallIntervalMs() const noexcept;
    [[nodiscard]] bool SkillReady(int slot1to6) const;
    void ReduceSkillCooldown(int slot1to6, double seconds);

    // Test hooks for deterministic skill / line-clear verification.
    void SetBoardForTest(const Board& b) { board_ = b; }
    void SetCurrentForTest(const Piece& p) { current_ = p; }
    void SetSkillCooldownForTest(int slot1to6, double remaining) {
        if (slot1to6 >= 1 && slot1to6 <= 6) skills_[slot1to6 - 1].remaining = remaining;
    }

    // Pure model helpers (exposed for unit tests).
    static std::vector<std::pair<int, int>> BaseShape(const std::string& kind);
    static bool CanPlace(const Board& b, const Piece& p);
    static int SettledStackHeight(const Board& b);
    static std::vector<int> LowestFillColumns(const Board& b, int count = 3);
    static Board ApplyBoardGravity(const Board& b);

private:
    Piece SpawnPiece();
    void SpawnNext();
    void LockPiece();
    int ClearRows(const std::vector<int>& rows, bool resetComboOnEmpty = true);
    void AddScore(int baseScore);
    void TriggerVoiceMilestones(int prevScore, int prevCombo, bool prevLevelUp);
    void ApplyRandomizerSelection(const std::string& kind);
    std::string WeightedChoice();
    void ResetWeights(const std::map<std::string, double>& overrides = {}, double defaultWeight = 1.0);
    double NextUnit();

    Board board_ {};
    Piece current_ {};
    Piece next_ {};
    std::map<std::string, double> weights_;
    int generatedCount_ { 0 };
    double fallAccumSec_ { 0.0 };
    double lockDelaySec_ { 0.5 };
    int score_ { 0 };
    int bestScore_ { 0 };
    int lines_ { 0 };
    int level_ { 1 };
    int combo_ { 0 };
    bool gameOver_ { false };
    bool paused_ { false };
    bool awaitingStart_ { true };
    bool skillPauseActive_ { false };
    double skillPauseSec_ { 0.0 };

    std::uint64_t rng_ { 0x123456789ULL };
    std::array<SkillState, 6> skills_ {};

    bool milestone1000_ { false }, milestone5000_ { false }, milestone10000_ { false };
    bool milestoneRecord_ { false }, milestoneCombo_ { false };
};

} // namespace Aemeath::Core::Game
