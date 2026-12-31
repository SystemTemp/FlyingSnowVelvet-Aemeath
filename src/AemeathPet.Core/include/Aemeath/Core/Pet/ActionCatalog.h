#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Aemeath::Core::Pet {

enum class ActionLayer { Base, Action, Transient };
enum class InterruptMode { None, Event, Any };

struct ParticleHint {
    std::string particleId;
    std::string trigger { "start" };
};

struct ActionSpec {
    std::string id;
    std::string gifFile;
    ActionLayer layer { ActionLayer::Action };
    int loops { 1 };
    InterruptMode interrupt { InterruptMode::None };
    std::vector<std::string> groups;
    std::vector<std::string> enterFrom;
    int weight { 10 };
    std::vector<ParticleHint> particles;

    [[nodiscard]] bool InGroup(const std::string& group) const;
    [[nodiscard]] bool IsSpecialIdle() const { return InGroup("special_idle"); }
};

class ActionCatalog final {
public:
    static const std::vector<ActionSpec>& All();
    static const ActionSpec* Find(const std::string& id);
    static std::vector<std::string> GroupIds(const std::string& group);
    static std::vector<std::string> GifFiles();
    std::string PickIdle(bool musicPlaying, bool lastWasSpecial, std::uint64_t& rngState) const;

private:
    static double NextUnit(std::uint64_t& state);
};

} // namespace Aemeath::Core::Pet
