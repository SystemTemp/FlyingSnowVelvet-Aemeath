#include "Aemeath/Application/ParticleSystem.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace Aemeath::Application {
namespace {

float UnitRand() {
    static thread_local std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(rng);
}

float Range(float lo, float hi) { return lo + (hi - lo) * UnitRand(); }

} // namespace

void ParticleSystem::Initialize(std::shared_ptr<DxEngine> engine) {
    engine_ = std::move(engine);
}

void ParticleSystem::Shutdown() {
    particles_.clear();
    effects_.clear();
    overlay_.reset();
}

void ParticleSystem::EnsureOverlay() {
    if (overlay_) return;
    DxWindowDesc desc;
    desc.name = "ParticleOverlay";
    desc.x = 0; desc.y = 0;
    desc.width = 64; desc.height = 64;
    desc.topMost = true; desc.toolWindow = true; desc.noActivate = true; desc.clickThrough = true;
    desc.layer = LayerParticle;
    overlay_ = engine_->CreateDxWindow(desc);
}

void ParticleSystem::Spawn(const std::string& id, float sx, float sy, const ParticleOptions& opt) {
    particles_.emplace_back(); // reserve placeholder; below emplace_back real
    particles_.pop_back();

    P base;
    base.x = sx; base.y = sy;
    const bool customColor = opt.r >= 0 && opt.g >= 0 && opt.b >= 0;

    if (id == "snow" || id == "frost_snowflake" || id == "snow_drift") {
        base.r = 255; base.g = 255; base.b = 255;
        base.size = Range(2.0f, 5.0f);
        base.vx = Range(-60, 60); base.vy = Range(30, 120);
        base.gravity = 12.0f; base.life = Range(2.5f, 5.0f);
        base.wobble = Range(1.0f, 3.0f);
    } else if (id == "pink_scatter_fall" || id == "cyan_pink_scatter_fall") {
        if (customColor) { base.r = opt.r; base.g = opt.g; base.b = opt.b; }
        else if (id == "cyan_pink_scatter_fall" && UnitRand() < 0.5f) { base.r = 120; base.g = 230; base.b = 235; }
        else { base.r = 255; base.g = 182; base.b = 193; }
        base.size = Range(4, 8);
        base.vx = (UnitRand() < 0.5f ? -1.0f : 1.0f) * Range(120, 480);
        base.vy = Range(-330, -150);
        base.gravity = 140.0f; base.drag = 0.985f; base.life = Range(1.6f, 2.8f);
    } else if (id == "scatter_fall") {
        base.r = 255; base.g = 220; base.b = 235;
        base.size = Range(3, 7);
        base.vx = Range(-240, 240); base.vy = Range(-260, -90);
        base.gravity = 180.0f; base.life = Range(1.2f, 2.0f);
    } else if (id == "music_note" || id == "music_notes") {
        const int colors[5][3] = { {255,170,200}, {150,200,255}, {255,225,140}, {190,150,255}, {150,240,210} };
        const int idx = static_cast<int>(UnitRand() * 5) % 5;
        base.r = colors[idx][0]; base.g = colors[idx][1]; base.b = colors[idx][2];
        base.shape = 2; base.text = UnitRand() < 0.5f ? "♪" : "♫";
        base.size = Range(16, 26);
        base.vx = Range(-30, 30); base.vy = -Range(42, 90);
        base.drag = 1.0f; base.life = Range(2.0f, 3.2f); base.wobble = 2.5f;
    } else if (id == "star_streak") {
        base.r = customColor ? opt.r : 255; base.g = customColor ? opt.g : 240; base.b = customColor ? opt.b : 255;
        base.size = Range(2.0f, 4.5f);
        const float ang = Range(0, 6.2832f), sp = Range(80, 320);
        base.vx = std::cos(ang) * sp; base.vy = std::sin(ang) * sp;
        base.shape = 1; base.gravity = 0; base.life = Range(0.7f, 1.4f); base.bloom = 8.0f;
    } else if (id == "burst_line") {
        const int colors[4][3] = { {255,130,170}, {255,210,120}, {140,220,255}, {255,255,255} };
        const int idx = static_cast<int>(UnitRand() * 4) % 4;
        base.r = customColor ? opt.r : colors[idx][0];
        base.g = customColor ? opt.g : colors[idx][1];
        base.b = customColor ? opt.b : colors[idx][2];
        base.size = Range(2, 4);
        const float ang = Range(0, 6.2832f), sp = Range(180, 420);
        base.vx = std::cos(ang) * sp; base.vy = std::sin(ang) * sp;
        base.shape = 1; base.life = Range(0.45f, 0.85f);
    } else if (id == "floating_text") {
        base.r = customColor ? opt.r : 255; base.g = customColor ? opt.g : 215; base.b = customColor ? opt.b : 235;
        base.shape = 2; base.text = opt.text.empty() ? "♥" : opt.text;
        base.size = opt.size > 0 ? opt.size : 18.0f;
        base.vx = Range(-25, 25); base.vy = -Range(35, 70);
        base.drag = 1.0f; base.life = Range(1.6f, 2.4f);
    } else if (id == "snowball_burst" || id == "collision_particle" || id == "white_pink_collision") {
        base.r = customColor ? opt.r : (UnitRand() < 0.5f ? 255 : 255);
        base.g = customColor ? opt.g : (UnitRand() < 0.5f ? 255 : 180);
        base.b = customColor ? opt.b : (UnitRand() < 0.5f ? 255 : 210);
        base.size = Range(3, 7);
        const float ang = Range(0, 6.2832f), sp = Range(90, 340);
        base.vx = std::cos(ang) * sp; base.vy = std::sin(ang) * sp;
        base.gravity = 260.0f; base.life = Range(0.8f, 1.5f);
    } else if (id == "click_particle" || id == "pink_click") {
        base.r = 255; base.g = 150; base.b = 200;
        base.shape = 3; base.size = Range(8, 20);
        base.vx = Range(-90, 90); base.vy = Range(-90, 40);
        base.life = Range(0.4f, 0.7f);
    } else {
        // flicker_data, right_fade, up_fade and generic IDs -> glowing motes.
        base.r = customColor ? opt.r : 255; base.g = customColor ? opt.g : 190; base.b = customColor ? opt.b : 220;
        base.size = Range(2.5f, 6.0f); base.bloom = 6.0f;
        const float ang = Range(0, 6.2832f), sp = Range(30, 150);
        base.vx = std::cos(ang) * sp; base.vy = std::sin(ang) * sp;
        base.life = Range(0.8f, 1.6f);
    }
    particles_.push_back(std::move(base));
}

void ParticleSystem::SpawnBurst(const std::string& id, float sx, float sy, int count, const ParticleOptions& opt) {
    for (int i = 0; i < count; ++i) Spawn(id, sx + Range(-18, 18), sy + Range(-18, 18), opt);
    // Flash text effect for special feedback
    if (!opt.text.empty() && opt.text != "♥") {
        FlashText ft;
        ft.text = opt.text; ft.x = sx; ft.y = sy - 30;
        ft.duration = 1.8f; ft.size = opt.size > 0 ? opt.size : 24;
        if (opt.r >= 0) { ft.r = opt.r; ft.g = opt.g; ft.b = opt.b; }
        effects_.push_back(std::move(ft));
    }
}

void ParticleSystem::Clear() {
    particles_.clear();
    effects_.clear();
    if (overlay_) overlay_->Show(false);
}

void ParticleSystem::Tick(double dtSec) {
    const float dt = static_cast<float>(std::clamp(dtSec, 0.001, 0.1));
    for (auto& p : particles_) {
        p.age += dt;
        p.vy += p.gravity * dt;
        p.vx *= std::pow(p.drag, dt * 60.0f);
        p.vy *= std::pow(p.drag, dt * 30.0f);
        p.phase += dt * p.wobble * 4.0f;
        p.x += p.vx * dt + std::sin(p.phase) * 0.8f;
        p.y += p.vy * dt;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), [](const P& p) { return p.age >= p.life; }), particles_.end());
    for (auto& ft : effects_) {
        ft.age += dt;
        ft.y -= 25.0f * dt;
    }
    effects_.erase(std::remove_if(effects_.begin(), effects_.end(), [](const FlashText& f) { return f.age >= f.duration; }), effects_.end());
    if (!particles_.empty() || !effects_.empty()) RenderOverlay();
    else if (overlay_ && overlay_->Visible()) overlay_->Show(false);
}

void ParticleSystem::RenderOverlay() {
    EnsureOverlay();
    if (!overlay_) return;

    // Track only a bounding region around active particles to avoid full-screen surface work,
    // expanding when particles leave the current region.
    if (particles_.empty() && effects_.empty()) return;
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const auto& p : particles_) {
        minX = std::min(minX, p.x - 30); minY = std::min(minY, p.y - 30);
        maxX = std::max(maxX, p.x + 30); maxY = std::max(maxY, p.y + 30);
    }
    for (const auto& ft : effects_) {
        minX = std::min(minX, ft.x - 150); minY = std::min(minY, ft.y - 50);
        maxX = std::max(maxX, ft.x + 150); maxY = std::max(maxY, ft.y + 50);
    }
    const int pad = 160;
    int rx = static_cast<int>(minX) - pad, ry = static_cast<int>(minY) - pad;
    int rw = std::max(128, static_cast<int>(maxX - minX) + pad * 2);
    int rh = std::max(128, static_cast<int>(maxY - minY) + pad * 2);

    // Avoid resizing overlay every frame unless particles leave the current bounds or it has shrunk.
    bool outside = false;
    for (const auto& p : particles_) {
        if (p.x < originX_ + 10 || p.x > originX_ + overlayW_ - 10 || p.y < originY_ + 10 || p.y > originY_ + overlayH_ - 10) {
            outside = true; break;
        }
    }
    const bool sizeMismatch = (std::abs(overlayW_ - rw) > rw / 2 || std::abs(overlayH_ - rh) > rh / 2);
    if (outside || sizeMismatch || !overlay_->Visible()) {
        originX_ = std::max(0, rx);
        originY_ = std::max(0, ry);
        rw = std::min(rw, 2400);
        rh = std::min(rh, 1400);
        overlayW_ = rw; overlayH_ = rh;
        overlay_->SetGeometry(originX_, originY_, overlayW_, overlayH_);
        if (!overlay_->Visible()) overlay_->Show(true);
    }

    DrawCanvas canvas(overlayW_, overlayH_);
    for (const auto& p : particles_) {
        const float t = std::clamp((p.life - p.age) / (p.life * 0.5f), 0.0f, 1.0f);
        const int alpha = static_cast<int>(220 * t);
        const float x = p.x - originX_, y = p.y - originY_;
        const auto col = Aemeath::Dx::Color::Rgba(p.r, p.g, p.b, alpha);
        if (p.shape == 2) {
            canvas.Text(p.text, x - 60, y - p.size, 120, p.size * 2.0f, p.size, col, 0x0004, true, {}, LayerParticle);
        } else if (p.shape == 3) {
            canvas.Ellipse(x - p.size, y - p.size, p.size * 2, p.size * 2, Aemeath::Dx::Color::Rgba(0,0,0,0), col, 2.0f, LayerParticle);
        } else if (p.shape == 1) {
            canvas.Line(x - p.vx * 0.06f, y - p.vy * 0.06f, x, y, col, p.size, LayerParticle);
            if (p.bloom > 0) canvas.Ellipse(x - p.bloom * 0.5f, y - p.bloom * 0.5f, p.bloom, p.bloom, Aemeath::Dx::Color::Rgba(p.r, p.g, p.b, alpha / 4), {}, 0, LayerParticle);
        } else {
            if (p.bloom > 0) {
                canvas.Ellipse(x - p.size - p.bloom * 0.5f, y - p.size - p.bloom * 0.5f, (p.size + p.bloom * 0.5f) * 2, (p.size + p.bloom * 0.5f) * 2,
                    Aemeath::Dx::Color::Rgba(p.r, p.g, p.b, alpha / 4), {}, 0, LayerParticle);
            }
            canvas.Ellipse(x - p.size, y - p.size, p.size * 2, p.size * 2, col, {}, 0, LayerParticle);
        }
    }
    for (const auto& ft : effects_) {
        const float t = std::clamp((ft.duration - ft.age) / (ft.duration * 0.6f), 0.0f, 1.0f);
        const auto col = Aemeath::Dx::Color::Rgba(ft.r, ft.g, ft.b, static_cast<int>(255 * t));
        canvas.Text(ft.text, ft.x - originX_ - 200, ft.y - originY_, 400, ft.size * 2.0f, ft.size, col, 0x0004 | 0x1000, true, {}, LayerParticle);
    }
    overlay_->Render(canvas);
}

} // namespace Aemeath::Application
