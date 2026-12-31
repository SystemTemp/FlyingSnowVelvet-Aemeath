#pragma once

#include "Aemeath/Core/Pet/ActionCatalog.h"

#include <functional>
#include <string>

namespace Aemeath::Core::Pet {

class ActionStateMachine final {
public:
    using StateChangedCallback = std::function<void(const ActionSpec&, const ActionSpec*)>;
    using ParticleCallback = std::function<void(const std::string& particleId)>;

    void SetCallbacks(StateChangedCallback onChanged, ParticleCallback onParticle);
    void SetMusicPlaying(bool playing) noexcept { musicPlaying_ = playing; }
    [[nodiscard]] bool MusicPlaying() const noexcept { return musicPlaying_; }

    [[nodiscard]] const std::string& CurrentId() const noexcept { return currentId_; }
    [[nodiscard]] const ActionSpec& CurrentSpec() const;
    [[nodiscard]] int CompletedLoops() const noexcept { return completedLoops_; }

    bool Request(const std::string& actionId, bool byEvent = true);
    void NotifyLoopCompleted();

private:
    bool CanTransition(const ActionSpec* current, const ActionSpec& target, bool byEvent, bool fromIdlePool) const;
    bool InWaitingState(const std::vector<std::string>& allowed) const;
    std::string PickIdleTarget(bool byEvent);

    std::string currentId_ { "idle" };
    int completedLoops_ { 0 };
    bool musicPlaying_ { false };
    bool lastIdleWasSpecial_ { false };
    std::uint64_t rngState_ { 0xC0FFEE123456789ULL };

    StateChangedCallback onChanged_;
    ParticleCallback onParticle_;
};

} // namespace Aemeath::Core::Pet
