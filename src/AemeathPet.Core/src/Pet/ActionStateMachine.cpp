#include "Aemeath/Core/Pet/ActionStateMachine.h"

namespace Aemeath::Core::Pet {
namespace {

bool InterruptAllows(const ActionSpec& spec, bool byEvent) {
    switch (spec.interrupt) {
    case InterruptMode::Any: return true;
    case InterruptMode::Event: return byEvent;
    case InterruptMode::None: return false;
    }
    return false;
}

} // namespace

void ActionStateMachine::SetCallbacks(StateChangedCallback onChanged, ParticleCallback onParticle) {
    onChanged_ = std::move(onChanged);
    onParticle_ = std::move(onParticle);
}

const ActionSpec& ActionStateMachine::CurrentSpec() const {
    const auto* spec = ActionCatalog::Find(currentId_);
    return spec ? *spec : ActionCatalog::All().front();
}

bool ActionStateMachine::InWaitingState(const std::vector<std::string>& allowed) const {
    bool allowedHasIdle = false;
    for (const auto& a : allowed) {
        if (a == currentId_) return true;
        if (a == "idle") allowedHasIdle = true;
    }
    if (!allowedHasIdle) return false;
    const auto& spec = CurrentSpec();
    return spec.layer == ActionLayer::Base || spec.InGroup("idle");
}

bool ActionStateMachine::CanTransition(
    const ActionSpec* current, const ActionSpec& target, bool byEvent, bool fromIdlePool) const {
    if (current == nullptr) return true;
    if (!target.enterFrom.empty() && !InWaitingState(target.enterFrom)) return false;
    if (fromIdlePool && current->layer == ActionLayer::Action) return true;
    if (current->layer == ActionLayer::Base && currentId_ == "idle") return true;
    if (target.id == currentId_) return InterruptAllows(*current, byEvent);
    if (target.layer == ActionLayer::Base) return true;
    if (current->layer == ActionLayer::Base) return InterruptAllows(*current, byEvent);
    if (current->layer == ActionLayer::Action && target.layer == ActionLayer::Action) {
        if (fromIdlePool) return true;
        return InterruptAllows(*current, byEvent);
    }
    if (current->layer == ActionLayer::Action && target.layer == ActionLayer::Transient) {
        return InterruptAllows(*current, byEvent);
    }
    return false;
}

std::string ActionStateMachine::PickIdleTarget(bool byEvent) {
    std::vector<std::string> attempted;
    for (int i = 0; i < 8; ++i) {
        const std::string candidate = ActionCatalog{}.PickIdle(musicPlaying_, lastIdleWasSpecial_, rngState_);
        bool seen = false;
        for (const auto& a : attempted) if (a == candidate) { seen = true; break; }
        if (seen) break;
        attempted.push_back(candidate);
        const auto* spec = ActionCatalog::Find(candidate);
        if (spec && CanTransition(&CurrentSpec(), *spec, byEvent, true)) {
            lastIdleWasSpecial_ = spec->IsSpecialIdle();
            return candidate;
        }
    }
    lastIdleWasSpecial_ = false;
    return "idle";
}

bool ActionStateMachine::Request(const std::string& actionId, bool byEvent) {
    if (actionId.empty()) return false;
    const bool fromIdlePool = actionId == "idle";
    std::string resolved = fromIdlePool ? PickIdleTarget(byEvent) : actionId;
    const ActionSpec* newSpec = ActionCatalog::Find(resolved);
    if (!newSpec) return false;
    const ActionSpec* currentSpec = ActionCatalog::Find(currentId_);
    if (!CanTransition(currentSpec, *newSpec, byEvent, fromIdlePool)) return false;

    const std::string previousId = currentId_;
    currentId_ = resolved;
    completedLoops_ = 0;

    if (newSpec->layer != ActionLayer::Base && onParticle_) {
        for (const auto& p : newSpec->particles) {
            if (p.trigger == "start") onParticle_(p.particleId);
        }
    }
    if (onChanged_) onChanged_(*newSpec, currentSpec);
    return true;
}

void ActionStateMachine::NotifyLoopCompleted() {
    ++completedLoops_;
    const auto& spec = CurrentSpec();
    if (spec.loops > 0 && completedLoops_ >= spec.loops) {
        Request("idle", false);
    }
}

} // namespace Aemeath::Core::Pet
