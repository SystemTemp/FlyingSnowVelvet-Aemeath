#pragma once

#include "Aemeath/Dx/DrawCanvas.h"
#include "Aemeath/Dx/DxEngine.h"

#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
struct ParticleOptions {
    int r { -1 };
    int g { -1 };
    int b { -1 };
    std::string text;
    float size { 18.0f };
};

class ParticleSystem final {
public:
    void Initialize(std::shared_ptr<DxEngine> engine);
    void Shutdown();

    // Spawn particles of one of the original practical/*.py IDs (or aliases).
    void Spawn(const std::string& particleId, float screenX, float screenY, const ParticleOptions& opt = {});
    void SpawnBurst(const std::string& particleId, float screenX, float screenY, int count = 12, const ParticleOptions& opt = {});
    void Clear();

    void Tick(double dtSec);
    bool Empty() const noexcept { return particles_.empty() && effects_.empty(); }

private:
    struct P {
        float x { 0 }, y { 0 }, vx { 0 }, vy { 0 };
        float size { 4 };
        float age { 0 }, life { 1.5f };
        int r { 255 }, g { 255 }, b { 255 };
        float gravity { 0 }, drag { 0.98f }, wobble { 0 }, phase { 0 };
        int shape { 0 }; // 0 circle, 1 streak, 2 text glyph, 3 ring
        float rot { 0 };
        std::string text;
        float bloom { 0 };
    };
    struct FlashText {
        std::string text;
        float x { 0 }, y { 0 };
        float age { 0 }, duration { 1.6f };
        float size { 28 };
        int r { 255 }, g { 210 }, b { 230 };
    };

    void EnsureOverlay();
    void RenderOverlay();

    std::shared_ptr<DxEngine> engine_;
    std::shared_ptr<DxWindow> overlay_;
    std::vector<P> particles_;
    std::vector<FlashText> effects_;
    int originX_ { 0 }, originY_ { 0 };
    int overlayW_ { 1920 }, overlayH_ { 1080 };
};

} // namespace Aemeath::Application
