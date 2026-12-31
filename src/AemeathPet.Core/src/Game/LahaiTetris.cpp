#include "Aemeath/Core/Game/LahaiTetris.h"
#include <chrono>
#include <map>

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace Aemeath::Core::Game {
namespace {

const char kKindKeys[] = "ABCDEFG";

bool IsSpecial(const std::string& k) {
    return k == "SCISSOR" || k == "SUN";
}

} // namespace

std::vector<std::pair<int, int>> LahaiTetris::BaseShape(const std::string& kind) {
    if (kind == "A") return { {-1, 0}, {0, 0}, {1, 0}, {2, 0} };
    if (kind == "B") return { {0, 0}, {1, 0}, {0, 1}, {1, 1} };
    if (kind == "C") return { {-1, 0}, {0, 0}, {1, 0}, {0, 1} };
    if (kind == "D") return { {0, 0}, {1, 0}, {-1, 1}, {0, 1} };
    if (kind == "E") return { {-1, 0}, {0, 0}, {0, 1}, {1, 1} };
    if (kind == "F") return { {-1, 0}, {-1, 1}, {0, 0}, {1, 0} };
    return { {-1, 0}, {0, 0}, {1, 0}, {1, 1} }; // G
}

std::vector<std::pair<int, int>> Piece::Cells() const {
    auto pts = LahaiTetris::BaseShape(kind);
    for (int r = 0; r < (rotation % 4 + 4) % 4; ++r) {
        std::vector<std::pair<int, int>> next;
        for (const auto& p : pts) next.push_back({ -p.second, p.first });
        pts = std::move(next);
    }
    std::vector<std::pair<int, int>> out;
    for (const auto& p : pts) out.push_back({ x + p.first, y + p.second });
    return out;
}

void SkillState::Reset() {
    currentCooldown = baseCooldown;
    remaining = 0.0;
    pausedRemaining = 0.0;
}

void SkillState::Tick(double dtSec) {
    if (remaining > 0.0) remaining = std::max(0.0, remaining - dtSec);
}

LahaiTetris::LahaiTetris() {
    const char* names[6] = { "星辉", "重力", "授权", "剪定", "绚烂", "伙伴" };
    const char* avatars[6] = { "爱弥斯.png", "达妮娅.png", "莫宁.png", "千咲.png", "琳奈.png", "西格莉卡.png" };
    const double cds[6] = { 22.5, 60.0, 60.0, 30.0, 40.0, 20.0 };
    for (int i = 0; i < 6; ++i) {
        skills_[i].slot = i + 1;
        skills_[i].name = names[i];
        skills_[i].avatarFile = avatars[i];
        skills_[i].baseCooldown = cds[i];
        skills_[i].Reset();
    }
    rng_ = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    ResetWeights();
}

void LahaiTetris::ResetWeights(const std::map<std::string, double>& overrides, double defaultWeight) {
    weights_.clear();
    for (char c : std::string_view(kKindKeys)) weights_[std::string(1, c)] = defaultWeight;
    weights_["A"] = 5.0; // RED_BAR_WEIGHT = 5: 红条基础权重更高
    for (const auto& kv : overrides) weights_[kv.first] = std::max(0.0, kv.second);
    generatedCount_ = 0;
}

double LahaiTetris::NextUnit() {
    rng_ ^= rng_ >> 12;
    rng_ ^= rng_ << 25;
    rng_ ^= rng_ >> 27;
    return static_cast<double>((rng_ * 0x2545F4914F6CDD1DULL) >> 11) * (1.0 / 9007199254740992.0);
}

std::string LahaiTetris::WeightedChoice() {
    double total = 0.0;
    for (const auto& kv : weights_) total += std::max(0.0, kv.second);
    if (total <= 0.0) return "A";
    double needle = NextUnit() * total;
    std::string last = "A";
    for (const auto& kv : weights_) {
        last = kv.first;
        needle -= std::max(0.0, kv.second);
        if (needle <= 0.0) return last;
    }
    return last;
}

void LahaiTetris::ApplyRandomizerSelection(const std::string& kind) {
    if (generatedCount_ > 0 && generatedCount_ % 14 == 0) ResetWeights({ { "A", 5.0 } });
    for (auto& kv : weights_) {
        const double delta = kv.first == kind ? -0.2 : 0.05;
        kv.second = std::max(0.0, kv.second + delta);
    }
    ++generatedCount_;
}

Piece LahaiTetris::SpawnPiece() {
    // Red bar (kind "A") has higher base weight per original RED_BAR_WEIGHT = 5.
    if (weights_.find("A") == weights_.end()) ResetWeights();
    std::string kind = WeightedChoice();
    ApplyRandomizerSelection(kind);
    Piece p;
    p.kind = kind;
    p.rotation = 0;
    p.x = kBoardW / 2;
    p.y = 1;
    return p;
}

void LahaiTetris::Reset(bool saveBest) {
    if (!saveBest) bestScore_ = 0;
    for (auto& row : board_) row.fill("");
    score_ = 0; lines_ = 0; level_ = 1; combo_ = 0;
    gameOver_ = false; paused_ = false; awaitingStart_ = true;
    skillPauseActive_ = false; skillPauseSec_ = 0.0;
    fallAccumSec_ = 0.0; lockDelaySec_ = 0.5;
    milestone1000_ = milestone5000_ = milestone10000_ = milestoneRecord_ = milestoneCombo_ = false;
    for (auto& s : skills_) s.Reset();
    ResetWeights();
    current_ = SpawnPiece();
    next_ = SpawnPiece();
}

void LahaiTetris::Start() {
    if (gameOver_) Reset(true);
    awaitingStart_ = false;
    paused_ = false;
}

void LahaiTetris::Pause() { if (!awaitingStart_) paused_ = true; }
void LahaiTetris::Resume() { paused_ = false; }

int LahaiTetris::FallIntervalMs() const noexcept {
    return std::max(90, 640 - (level_ - 1) * 48);
}

bool LahaiTetris::CanPlace(const Board& b, const Piece& p) {
    for (const auto& [x, y] : p.Cells()) {
        if (x < 0 || x >= kBoardW || y >= kBoardH) return false;
        if (y >= 0 && !b[y][x].empty()) return false;
    }
    return true;
}

Piece LahaiTetris::GhostPiece() const {
    Piece probe = current_;
    while (CanPlace(board_, Piece{ probe.kind, probe.rotation, probe.x, probe.y + 1 })) ++probe.y;
    return probe;
}

bool LahaiTetris::MoveLeft() {
    if (gameOver_ || paused_ || awaitingStart_ || skillPauseActive_) return false;
    Piece p{ current_.kind, current_.rotation, current_.x - 1, current_.y };
    if (!CanPlace(board_, p)) return false;
    current_ = p;
    lockDelaySec_ = 0.45;
    return true;
}

bool LahaiTetris::MoveRight() {
    if (gameOver_ || paused_ || awaitingStart_ || skillPauseActive_) return false;
    Piece p{ current_.kind, current_.rotation, current_.x + 1, current_.y };
    if (!CanPlace(board_, p)) return false;
    current_ = p;
    lockDelaySec_ = 0.45;
    return true;
}

bool LahaiTetris::Rotate(int delta) {
    if (gameOver_ || paused_ || awaitingStart_ || skillPauseActive_) return false;
    const int nr = (current_.rotation + delta) % 4;
    // SRS-like kick attempts: (0,0), (-1,0), (1,0), (0,-1), (-2,0), (2,0)
    const int kicks[6][2] = { {0,0}, {-1,0}, {1,0}, {0,-1}, {-2,0}, {2,0} };
    for (const auto& k : kicks) {
        Piece p{ current_.kind, nr, current_.x + k[0], current_.y + k[1] };
        if (CanPlace(board_, p)) { current_ = p; lockDelaySec_ = 0.45; return true; }
    }
    return false;
}

int LahaiTetris::SoftDrop() {
    if (gameOver_ || paused_ || awaitingStart_ || skillPauseActive_) return 0;
    Piece p{ current_.kind, current_.rotation, current_.x, current_.y + 1 };
    if (CanPlace(board_, p)) {
        current_ = p;
        AddScore(1);
        return 1;
    }
    lockDelaySec_ -= 0.12;
    if (lockDelaySec_ <= 0.0) LockPiece();
    return 0;
}

int LahaiTetris::HardDrop() {
    if (gameOver_ || paused_ || awaitingStart_ || skillPauseActive_) return 0;
    int distance = 0;
    while (CanPlace(board_, Piece{ current_.kind, current_.rotation, current_.x, current_.y + 1 })) {
        ++current_.y;
        ++distance;
    }
    AddScore(distance * 2);
    // tips.txt: 空格直降可以减少技能CD
    for (auto& s : skills_) s.remaining = std::max(0.0, s.remaining - std::max(1, distance) * 0.15);
    LockPiece();
    return distance;
}

void LahaiTetris::LockPiece() {
    for (const auto& [x, y] : current_.Cells()) {
        if (y >= 0 && y < kBoardH && x >= 0 && x < kBoardW) board_[y][x] = current_.kind;
    }
    const auto full = [&]() {
        std::vector<int> rows;
        for (int y = 0; y < kBoardH; ++y) {
            bool fullRow = true;
            for (int x = 0; x < kBoardW; ++x) if (board_[y][x].empty()) { fullRow = false; break; }
            if (fullRow) rows.push_back(y);
        }
        return rows;
    }();
    ClearRows(full, true);
    SpawnNext();
    lockDelaySec_ = 0.5;
    if (!CanPlace(board_, current_)) {
        gameOver_ = true;
        paused_ = true;
        if (onVoiceTrigger) onVoiceTrigger("game_over");
    }
}

void LahaiTetris::SpawnNext() {
    current_ = next_;
    current_.rotation = 0; current_.x = kBoardW / 2; current_.y = 1;
    next_ = SpawnPiece();
}

void LahaiTetris::AddScore(int baseScore) {
    const int prevScore = score_;
    const int prevCombo = combo_;
    const int prevLevel = level_;
    score_ += std::max(0, baseScore) * std::max(1, level_);
    if (score_ > bestScore_) bestScore_ = score_;
    if (!milestone1000_ && prevScore < 1000 && score_ >= 1000) { milestone1000_ = true; if (onVoiceTrigger) onVoiceTrigger("score_1000"); }
    if (!milestone5000_ && prevScore < 5000 && score_ >= 5000) { milestone5000_ = true; if (onVoiceTrigger) onVoiceTrigger("score_5000"); }
    if (!milestone10000_ && prevScore < 10000 && score_ >= 10000) { milestone10000_ = true; if (onVoiceTrigger) onVoiceTrigger("score_10000"); }
    if (!milestoneRecord_ && prevScore < kAmsRecord && score_ >= kAmsRecord) { milestoneRecord_ = true; if (onVoiceTrigger) onVoiceTrigger("break_record"); }
    (void)prevCombo;
}

int LahaiTetris::ClearRows(const std::vector<int>& rows, bool resetComboOnEmpty) {
    std::set<int> unique;
    for (int r : rows) if (r >= 0 && r < kBoardH) unique.insert(r);
    if (unique.empty()) {
        if (resetComboOnEmpty && combo_ > 0) combo_ = 0;
        return 0;
    }
    int sunCells = 0;
    for (int r : unique) {
        for (int x = 0; x < kBoardW; ++x) {
            if (board_[r][x] == "SUN") ++sunCells;
        }
    }
    Board next {};
    int writeY = kBoardH - 1;
    for (int y = kBoardH - 1; y >= 0; --y) {
        if (unique.count(y)) continue;
        next[writeY--] = board_[y];
    }
    board_ = next;

        const int prevScore = score_, prevLines = lines_, prevCombo = combo_, prevLevel = level_;
    const int cleared = static_cast<int>(unique.size());
    lines_ += cleared;
    combo_ += cleared;
    static const int table[5] = { 0, 100, 260, 420, 700 };
    AddScore(cleared <= 4 ? table[cleared] : cleared * 200);
    if (sunCells > 0) AddScore(sunCells * 100); // tips.txt: 日灵方块可以获得额外积分
    // tips.txt: 消行可以额外减少爱弥斯的CD
    ReduceSkillCooldown(1, cleared * 2.0 + sunCells * 1.5);
    if (combo_ > 1) AddScore(combo_ * 30);
    if (combo_ > 5 && !milestoneCombo_) { milestoneCombo_ = true; if (onVoiceTrigger) onVoiceTrigger("combo_over_five"); }
    level_ = 1 + lines_ / 14;
    if (level_ > prevLevel || (prevLines / 14 != lines_ / 14)) {
        if (onVoiceTrigger) onVoiceTrigger("level_up");
    }
    (void)prevScore; (void)prevCombo;
    return cleared;
}

int LahaiTetris::SettledStackHeight(const Board& b) {
    for (int y = 0; y < kBoardH; ++y) {
        for (int x = 0; x < kBoardW; ++x) if (!b[y][x].empty()) return kBoardH - y;
    }
    return 0;
}

std::vector<int> LahaiTetris::LowestFillColumns(const Board& b, int count) {
    struct Metric { double ratio; int top; int col; };
    std::vector<Metric> cols;
    for (int x = 0; x < kBoardW; ++x) {
        int occupied = 0, top = kBoardH;
        for (int y = 0; y < kBoardH; ++y) {
            if (!b[y][x].empty()) { ++occupied; if (y < top) top = y; }
        }
        const double ratio = occupied == 0 ? 0.0 : static_cast<double>(occupied) / std::max(1, kBoardH - top);
        cols.push_back({ ratio, top, x });
    }
    std::sort(cols.begin(), cols.end(), [](const Metric& a, const Metric& c) {
        if (std::abs(a.ratio - c.ratio) > 1e-9) return a.ratio < c.ratio;
        if (a.top != c.top) return a.top > c.top;
        return a.col < c.col;
    });
    std::vector<int> out;
    for (int i = 0; i < std::min(static_cast<int>(cols.size()), count); ++i) out.push_back(cols[i].col);
    return out;
}

Board LahaiTetris::ApplyBoardGravity(const Board& b) {
    Board out {};
    for (int x = 0; x < kBoardW; ++x) {
        int writeY = kBoardH - 1;
        for (int y = kBoardH - 1; y >= 0; --y) {
            if (b[y][x].empty()) continue;
            out[writeY--][x] = b[y][x];
        }
    }
    return out;
}

bool LahaiTetris::SkillReady(int slot1to6) const {
    if (slot1to6 < 1 || slot1to6 > 6) return false;
    if (gameOver_ || paused_ || awaitingStart_) return false;
    return skills_[slot1to6 - 1].remaining <= 0.0;
}

void LahaiTetris::ReduceSkillCooldown(int slot1to6, double seconds) {
    if (slot1to6 < 1 || slot1to6 > 6 || seconds <= 0.0) return;
    auto& s = skills_[slot1to6 - 1];
    s.remaining = std::max(0.0, s.remaining - seconds);
}

bool LahaiTetris::TriggerSkill(int slot) {
    if (!SkillReady(slot)) return false;
    auto& s = skills_[slot - 1];
    auto triggerEffect = [&](bool ok, double cooldownAdjust = 0.0) -> bool {
        if (!ok) {
            // Original failed release penalty: +15s cooldown.
            s.remaining += 15.0;
            if (onSkillSound) onSkillSound(slot, false);
            if (onVoiceTrigger) onVoiceTrigger("skill_fail");
            return false;
        }
        const double applied = std::max(5.0, s.currentCooldown + cooldownAdjust);
        s.remaining = applied;
        // Advance curve: next cooldown = ceil(applied * 1.1).
        s.currentCooldown = std::ceil(applied * 1.1);
        skillPauseActive_ = true;
        skillPauseSec_ = 0.6;
        if (onSkillSound) onSkillSound(slot, true);
        if (onVoiceTrigger) onVoiceTrigger("skill_cast");
        return true;
    };

    if (slot == 1) { // 星辉: randomly clear up to 3 non-empty rows
        std::vector<int> candidates;
        for (int y = 0; y < kBoardH; ++y) {
            bool nonEmpty = false;
            for (int x = 0; x < kBoardW; ++x) if (!board_[y][x].empty()) { nonEmpty = true; break; }
            if (nonEmpty) candidates.push_back(y);
        }
        if (candidates.empty()) return triggerEffect(false);
        std::vector<int> chosen;
        for (int k = 0; k < 3 && !candidates.empty(); ++k) {
            const auto idx = static_cast<std::size_t>(NextUnit() * candidates.size()) % candidates.size();
            chosen.push_back(candidates[idx]);
            candidates.erase(candidates.begin() + static_cast<std::ptrdiff_t>(idx));
        }
        ClearRows(chosen);
        return triggerEffect(true);
    }
    if (slot == 2) { // 重力: settle columns down, then clear full rows
        board_ = ApplyBoardGravity(board_);
        std::vector<int> full;
        for (int y = 0; y < kBoardH; ++y) {
            bool f = true;
            for (int x = 0; x < kBoardW; ++x) if (board_[y][x].empty()) { f = false; break; }
            if (f) full.push_back(y);
        }
        ClearRows(full);
        return triggerEffect(true);
    }
    if (slot == 3) { // 授权: weight kind A x5, replace next piece with A
        ResetWeights({ { "A", 5.0 } }, 0.5);
        next_.kind = "A";
        return triggerEffect(true);
    }
    if (slot == 4) { // 剪定: fill lowest ratio columns with SCISSOR, then clear full rows
        const auto cols = LowestFillColumns(board_, 3);
        int effective = 0;
        for (int x : cols) {
            int top = 0;
            bool hasBlock = false;
            for (int y = 0; y < kBoardH; ++y) {
                if (!board_[y][x].empty()) { top = y; hasBlock = true; break; }
            }
            bool added = false;
            if (hasBlock) {
                for (int y = top; y < kBoardH; ++y) {
                    if (board_[y][x].empty()) { board_[y][x] = "SCISSOR"; added = true; }
                }
            } else {
                // 空列也是填充率最低的列：填充底部 4 格避免整列直接灌满
                for (int y = kBoardH - 4; y < kBoardH; ++y) {
                    board_[y][x] = "SCISSOR";
                    added = true;
                }
            }
            if (added) ++effective;
        }
        if (effective == 0) return triggerEffect(false);
        std::vector<int> full;
        for (int y = 0; y < kBoardH; ++y) {
            bool f = true;
            for (int x = 0; x < kBoardW; ++x) if (board_[y][x].empty()) { f = false; break; }
            if (f) full.push_back(y);
        }
        ClearRows(full);
        const double adjust = effective == 1 ? -20.0 : (effective == 2 ? -10.0 : 0.0);
        return triggerEffect(true, adjust);
    }
    if (slot == 5) { // 绚烂: clear rows with >4 distinct colors
        std::vector<int> target;
        for (int y = 0; y < kBoardH; ++y) {
            std::set<std::string> colors;
            for (int x = 0; x < kBoardW; ++x) if (!board_[y][x].empty()) colors.insert(board_[y][x]);
            if (colors.size() > 4) target.push_back(y);
        }
        if (target.empty()) return triggerEffect(false);
        ClearRows(target);
        return triggerEffect(true);
    }
    // slot 6 伙伴: burst SUN cells cross-wise, or generate new SUN cells
    std::vector<std::pair<int, int>> suns;
    for (int y = 0; y < kBoardH; ++y)
        for (int x = 0; x < kBoardW; ++x)
            if (board_[y][x] == "SUN") suns.push_back({ x, y });
    if (!suns.empty()) {
        for (const auto& [sx, sy] : suns) {
            for (int d = -1; d <= 1; ++d) {
                if (sy + d >= 0 && sy + d < kBoardH) board_[sy + d][sx].clear();
                if (sx + d >= 0 && sx + d < kBoardW) board_[sy][sx + d].clear();
            }
        }
        // Gravity collapse after burst
        board_ = ApplyBoardGravity(board_);
        return triggerEffect(true);
    }
    int generated = 0;
    for (int attempt = 0; attempt < 30 && generated < 6; ++attempt) {
        const int x = static_cast<int>(NextUnit() * kBoardW) % kBoardW;
        const int y = kBoardH - 1 - static_cast<int>(NextUnit() * 6) % 6;
        if (board_[y][x].empty()) { board_[y][x] = "SUN"; ++generated; }
    }
    return triggerEffect(generated > 0);
}

void LahaiTetris::Tick(double dtSec) {
    if (gameOver_ || paused_ || awaitingStart_) return;
    if (skillPauseActive_) {
        skillPauseSec_ -= dtSec;
        if (skillPauseSec_ <= 0.0) skillPauseActive_ = false;
        for (auto& s : skills_) s.Tick(dtSec);
        return;
    }
    for (auto& s : skills_) s.Tick(dtSec);
    fallAccumSec_ += dtSec;
    const double interval = static_cast<double>(FallIntervalMs()) / 1000.0;
    while (fallAccumSec_ >= interval) {
        fallAccumSec_ -= interval;
        Piece probe{ current_.kind, current_.rotation, current_.x, current_.y + 1 };
        if (CanPlace(board_, probe)) {
            current_.y += 1;
            lockDelaySec_ = 0.5;
        } else {
            lockDelaySec_ -= interval;
            if (lockDelaySec_ <= 0.0) { LockPiece(); break; }
        }
    }
}

} // namespace Aemeath::Core::Game
