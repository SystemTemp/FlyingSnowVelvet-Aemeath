#include "Aemeath/Core/Pet/ActionCatalog.h"

namespace Aemeath::Core::Pet {

bool ActionSpec::InGroup(const std::string& group) const {
    for (const auto& g : groups) if (g == group) return true;
    return false;
}

const std::vector<ActionSpec>& ActionCatalog::All() {
    static const std::vector<ActionSpec> specs = {
        {"idle", "idle.gif", ActionLayer::Base, 4, InterruptMode::Event,
            {"idle", "ordinary_idle"}, {}, 60, {}},
        {"moving", "moving.gif", ActionLayer::Base, -1, InterruptMode::Event,
            {}, {"idle"}, 10, {}},
        {"wave", "wave.gif", ActionLayer::Action, 2, InterruptMode::None,
            {"click", "idle", "special_idle"}, {}, 5, {}},
        {"happy", "happy.gif", ActionLayer::Action, 2, InterruptMode::None,
            {"click", "wake", "idle", "special_idle"}, {}, 5,
            {{"pink_scatter_fall", "start"}}},
        {"jumping", "jumping.gif", ActionLayer::Action, 2, InterruptMode::None,
            {"click", "idle", "special_idle"}, {}, 5,
            {{"scatter_fall", "start"}}},
        {"boring", "boring.gif", ActionLayer::Action, 2, InterruptMode::None,
            {"idle", "ordinary_idle"}, {}, 5, {}},
        {"play", "play.gif", ActionLayer::Action, 1, InterruptMode::Any,
            {"idle", "click", "ordinary_idle"}, {}, 5, {}},
        {"tape", "tape.gif", ActionLayer::Action, 1, InterruptMode::None,
            {"idle", "special_idle"}, {}, 5, {}},
        {"spinning", "spinning.gif", ActionLayer::Action, 1, InterruptMode::None,
            {"idle", "special_idle"}, {}, 5, {}},
        {"singing1", "singing1.gif", ActionLayer::Action, 1, InterruptMode::None,
            {"idle", "singing"}, {}, 5, {}},
        {"singing2", "singing2.gif", ActionLayer::Action, 1, InterruptMode::None,
            {"idle", "singing"}, {}, 5, {}},
    };
    return specs;
}

const ActionSpec* ActionCatalog::Find(const std::string& id) {
    for (const auto& spec : All()) if (spec.id == id) return &spec;
    return nullptr;
}

std::vector<std::string> ActionCatalog::GroupIds(const std::string& group) {
    std::vector<std::string> out;
    for (const auto& spec : All()) if (spec.InGroup(group)) out.push_back(spec.id);
    return out;
}

std::vector<std::string> ActionCatalog::GifFiles() {
    std::vector<std::string> out;
    for (const auto& spec : All()) out.push_back(spec.gifFile);
    return out;
}

double ActionCatalog::NextUnit(std::uint64_t& state) {
    if (state == 0) state = 0x9E3779B97F4A7C15ULL;
    state ^= state >> 12;
    state ^= state << 25;
    state ^= state >> 27;
    return static_cast<double>((state * 0x2545F4914F6CDD1DULL) >> 11) * (1.0 / 9007199254740992.0);
}

std::string ActionCatalog::PickIdle(bool musicPlaying, bool lastWasSpecial, std::uint64_t& rngState) const {
    std::vector<const ActionSpec*> pool;
    for (const auto& spec : All()) {
        if (!spec.InGroup("idle")) continue;
        if (!musicPlaying && spec.InGroup("singing")) continue;
        pool.push_back(&spec);
    }
    if (lastWasSpecial) {
        std::vector<const ActionSpec*> ordinary;
        for (const auto* s : pool) if (s->InGroup("ordinary_idle")) ordinary.push_back(s);
        if (!ordinary.empty()) pool = std::move(ordinary);
    }
    if (pool.empty()) return "idle";
    int total = 0;
    for (const auto* s : pool) total += s->weight > 0 ? s->weight : 0;
    if (total <= 0) {
        return pool[static_cast<std::size_t>(NextUnit(rngState) * pool.size()) % pool.size()]->id;
    }
    double needle = NextUnit(rngState) * total;
    for (const auto* s : pool) {
        needle -= (s->weight > 0 ? s->weight : 0);
        if (needle <= 0.0) return s->id;
    }
    return pool.back()->id;
}

} // namespace Aemeath::Core::Pet
