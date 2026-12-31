#include "Aemeath/Application/WorldObjectManager.h"

#include "Aemeath/Application/SystemIntegration.h"
#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Dx/ImageCodec.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>
#include <cstring>
#include <optional>

namespace Aemeath::Application {
namespace {

float UniformF(float lo, float hi) {
    static thread_local std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
    std::uniform_real_distribution<float> d(lo, hi);
    return d(rng);
}

int UniformI(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(UniformF(0.0f, 1.0f) * (hi - lo + 1)) % (hi - lo + 1);
}

bool IsType(const WorldObjectManager&, const WorldObjectType) = delete;

} // namespace

void WorldObjectManager::Initialize(std::shared_ptr<DxEngine> enginePtr, const std::filesystem::path& resc) {
    engine = std::move(enginePtr);
    root_ = resc / "GIF";
}

void WorldObjectManager::Shutdown() {
    ClearAll();
}

WorldObjectType WorldObjectManager::KindFromName(const std::string& kindName) const {
    if (kindName == "雪豹") return WorldObjectType::SnowLeopard;
    if (kindName == "雪堆") return WorldObjectType::SnowPile;
    if (kindName == "沙发") return WorldObjectType::Sofa;
    if (kindName == "摩托") return WorldObjectType::Mortor;
    if (kindName == "闹钟") return WorldObjectType::Clock;
    if (kindName == "音响") return WorldObjectType::Speaker;
    return WorldObjectType::Snowball;
}

std::string WorldObjectManager::TypeToKind(WorldObjectType t) {
    switch (t) {
    case WorldObjectType::SnowLeopard: return "雪豹";
    case WorldObjectType::SnowPile: return "雪堆";
    case WorldObjectType::Sofa: return "沙发";
    case WorldObjectType::Mortor: return "摩托";
    case WorldObjectType::Clock: return "闹钟";
    case WorldObjectType::Speaker: return "音响";
    default: return "雪球";
    }
}

int WorldObjectManager::Spawn(const std::string& kindName, int count, const std::vector<int>& args, int targetType) {
    const WorldObjectType type = targetType >= 0 ? static_cast<WorldObjectType>(targetType) : KindFromName(kindName);
    const int before = static_cast<int>(objects_.size());
    if (count <= 0) count = 1;
    count = std::min(count, 50);

    if (type == WorldObjectType::Clock && !args.empty()) {
        int sec = 30;
        if (args.size() == 1) sec = args[0];
        else if (args.size() == 2) sec = args[0] * 60 + args[1];
        else sec = args[0] * 3600 + args[1] * 60 + args[2];
        sec = std::max(1, std::min(sec, 359999));
        SpawnOne(type, -1, -1, static_cast<double>(sec));
        return 1;
    }

    for (int i = 0; i < count; ++i) SpawnOne(type);
    if (type == WorldObjectType::Speaker && onEvent) {
        onEvent("speaker_create", std::to_string(Count()));
    }
    return static_cast<int>(objects_.size()) - before;
}

void WorldObjectManager::SpawnOne(WorldObjectType type, int spawnX, int spawnY, double countdown) {
    const auto virtualScr = VirtualScreenRect();
    auto o = std::make_shared<Obj>();
    o->id = nextObjId_++;
    o->type = type;

    Aemeath::Core::Physics::PhysicsBody body;
    body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.90)) - 80;
    body.maxBounces = 5;

    switch (type) {
    case WorldObjectType::SnowLeopard:
        o->w = 90; o->h = 80;
        body.vx = UniformF(0, 1) < 0.5f ? -4.0f : 4.0f;
        body.vy = -UniformF(10.0f, 13.0f);
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.88));
        o->lastFlipMs = GetTickCount64();
        if (onEvent) onEvent("sound", "snow_leop");
        break;
    case WorldObjectType::SnowPile:
        o->w = 96; o->h = 90;
        body.vx = 0; body.vy = -2;
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.92)) - o->h;
        body.gravityEnabled = true;
        o->batchTimer = UniformF(10, 20);
        break;
    case WorldObjectType::Sofa:
        o->w = 120; o->h = 105;
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.9)) - o->h;
        body.bounceVxRetain = 0.86;
        if (!gravityOverrides_[static_cast<int>(type)]) body.gravityEnabled = true;
        if (onEvent) onEvent("sound", "sofa");
        break;
    case WorldObjectType::Mortor:
        o->w = 240; o->h = 150;
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.88)) - o->h;
        if (onEvent) onEvent("motor_spawn", "");
        break;
    case WorldObjectType::Clock:
        o->w = 150; o->h = 150;
        o->countdownSec = countdown;
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.86)) - o->h;
        break;
    case WorldObjectType::Speaker:
        o->w = 150; o->h = 150;
        body.groundY = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.88)) - o->h;
        break;
    case WorldObjectType::Snowball:
        o->w = o->h = UniformI(28, 48);
        body.vx = UniformF(-9, 9); body.vy = -UniformF(2, 8);
        body.lifeRemainingSec = -1.0; // managed manually so removal also fires cleanup
        body.bounceVxRetain = 0.96;
        body.gravityEnabled = true;
        o->lifeSec = UniformF(10, 15);
        // Cap snowball count at 16 FIFO.
        std::vector<int> existingBalls;
        for (const auto& other : objects_) if (other->type == type) existingBalls.push_back(other->id);
        if (existingBalls.size() >= 16) DestroyObject(existingBalls.front(), true);
        if (onEvent) onEvent("sound", "snow");
        break;
    }
    // Apply gravity toggle override
    const bool gravOverride = gravityOverrides_[static_cast<int>(type)];
    if (gravOverride) {
        if (type == WorldObjectType::Sofa || type == WorldObjectType::Clock || type == WorldObjectType::Speaker) {
            body.gravityEnabled = false;
        }
    }

    o->w = std::max(24, o->w); o->h = std::max(24, o->h);
    body.width = o->w;
    body.height = o->h;
    if (spawnX < 0) {
        body.x = static_cast<double>(virtualScr.x + UniformI(static_cast<int>(virtualScr.w * 0.15), static_cast<int>(virtualScr.w * 0.80)));
    } else {
        body.x = static_cast<double>(spawnX);
    }
    if (spawnY < 0) {
        const float minRatio = (type == WorldObjectType::Snowball) ? 0.4f : 0.75f;
        body.y = static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * UniformF(minRatio, 0.90f)));
    } else {
        body.y = static_cast<double>(spawnY);
    }
    body.groundY = std::min(body.groundY, static_cast<double>(virtualScr.y + static_cast<int>(virtualScr.h * 0.95)) - o->h);

    DxWindowDesc desc;
    desc.name = "WorldObj-" + TypeToKind(type) + "-" + std::to_string(o->id);
    desc.x = static_cast<int>(body.x);
    desc.y = static_cast<int>(body.y);
    desc.width = o->w;
    desc.height = o->h;
    desc.topMost = true; desc.toolWindow = true; desc.noActivate = true; desc.clickThrough = false;
    desc.layer = LayerWorldObject;
    desc.z = o->id;
    o->window = engine->CreateDxWindow(desc);
    if (!o->window) return;

    const int id = o->id;
    body.onStep = [this, id](const Aemeath::Core::Physics::PhysicsBody& b, bool stopped) {
        (void)stopped;
        const auto it = byPhysId_.find(b.id);
        if (it == byPhysId_.end()) return;
        auto& obj = *it->second;
        if (obj.dragging) return;
        if (obj.type == WorldObjectType::Sofa || obj.type == WorldObjectType::Clock || obj.type == WorldObjectType::Speaker) {
            if (!obj.window) return;
            obj.window->SetGeometry(static_cast<int>(b.x), static_cast<int>(b.y), obj.w, obj.h);
            if (obj.type == WorldObjectType::Speaker && std::abs(b.vx) + std::abs(b.vy) > 6.0) {
                obj.window->RequestRepaint();
            }
        }
    };
    body.onWallHit = [this, id](const std::string& side) {
        const auto it = byPhysId_.find(id);
        if (it == byPhysId_.end()) return;
        auto& obj = *it->second;
        if (obj.type == WorldObjectType::SnowLeopard || obj.type == WorldObjectType::Snowball) {
            obj.flipped = (side == "right");
            RenderObject(obj);
        }
    };
    o->physId = physics_.Add(body);
    byPhysId_[o->physId] = o;
    objects_.push_back(o);
    RenderObject(*o);
}
void WorldObjectManager::RenderObject(Obj& o) {
    if (!o.window) return;
    DrawCanvas canvas(o.w, o.h);
    const std::string kind = TypeToKind(o.type);
    if (kind == "雪豹") {
        // Animated strip: 4 frames of 300x250 scaled to o.w x o.h
        const auto stripPath = (root_.parent_path() / "GIF" / "snow_leopard_strip.png");
        // Crop frame from strip by drawing sub-region? DxEngine registers full image; use sprite frame index on separate image is easier:
        // Decode individual frames on demand via ImageCodec once and register as separate sprites.
        const std::size_t frameIdx = static_cast<std::size_t>((GetTickCount64() / 240) % 4);
        static std::map<std::size_t, std::optional<fsdx_handle>> frameSprites;
        const auto cached = frameSprites.find(frameIdx);
        fsdx_handle handle = 0;
        if (cached != frameSprites.end() && cached->second.has_value()) {
            handle = *cached->second;
        } else {
            Aemeath::Dx::DecodedImage strip;
            if (Aemeath::Dx::DecodeImageFile(stripPath, &strip)) {
                const int fw = strip.width / 4;
                std::vector<std::uint8_t> rgba(static_cast<std::size_t>(fw) * strip.height * 4);
                for (int y = 0; y < strip.height; ++y) {
                    std::memcpy(&rgba[static_cast<std::size_t>(y) * fw * 4],
                        &strip.frames[0].rgba[(static_cast<std::size_t>(y) * strip.width + frameIdx * fw) * 4],
                        static_cast<std::size_t>(fw) * 4);
                }
                auto reg = engine->ResourceFromRgba(fw, strip.height, rgba.data());
                frameSprites[frameIdx] = reg;
                if (reg) handle = *reg;
            } else {
                frameSprites[frameIdx] = std::nullopt;
            }
        }
        if (handle != 0) canvas.Sprite(handle, 0, 0, static_cast<float>(o.w), static_cast<float>(o.h), static_cast<float>(o.opacity), o.flipped, LayerWorldObject);
    } else {
        const char* file = "snowball.png";
        switch (o.type) {
        case WorldObjectType::SnowPile: file = "snow.png"; break;
        case WorldObjectType::Sofa: file = "sofa.png"; break;
        case WorldObjectType::Mortor: file = "mortor.png"; break;
        case WorldObjectType::Clock: file = "clock.png"; break;
        case WorldObjectType::Speaker: file = "music.png"; break;
        case WorldObjectType::Snowball: file = "snowball.png"; break;
        default: break;
        }
        auto sprite = engine->ResourceFromFile(root_ / file, 0);
        if (sprite.has_value()) {
            canvas.Sprite(*sprite, 0, 0, static_cast<float>(o.w), static_cast<float>(o.h), static_cast<float>(o.opacity), o.flipped, LayerWorldObject);
        }
    }

    if (o.type == WorldObjectType::Clock) {
        // Draw countdown text over clock face.
        int secs = static_cast<int>(std::max(0.0, std::ceil(o.countdownSec)));
        const int hh = secs / 3600, mm = (secs % 3600) / 60, ss = secs % 60;
        char buf[32];
        if (hh > 0) std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", hh, mm, ss);
        else std::snprintf(buf, sizeof(buf), "%02d:%02d", mm, ss);
        canvas.Rect(o.w * 0.18f, o.h * 0.70f, o.w * 0.64f, o.h * 0.24f, Color::Rgba(255, 255, 255, 215), Color::Rgba(210, 80, 120, 200), 1.0f, 6.0f, LayerWorldObject);
        canvas.Text(buf, o.w * 0.14f, o.h * 0.69f, o.w * 0.72f, o.h * 0.26f, 14.0f,
            o.clockAlarm ? Color::Rgba(220, 30, 70) : Color::Rgba(120, 35, 65),
            0x0004 | 0x0080, true, {}, LayerWorldObject);
    }
    o.window->Render(canvas);
}

void WorldObjectManager::StartDrag(Obj& o, int localX, int localY) {
    o.dragging = true;
    o.dragOffsetX = localX; o.dragOffsetY = localY;
    auto* b = physics_.Find(o.physId);
    if (b) { b->active = false; b->vx = b->vy = 0; b->bounceCount = 0; }
    o.trail.clear();
    o.window->Capture(true);
}

void WorldObjectManager::UpdateDrag(Obj& o, int screenX, int screenY) {
    if (!o.dragging || !o.window) return;
    const int nx = screenX - o.dragOffsetX;
    const int ny = screenY - o.dragOffsetY;
    o.window->SetGeometry(nx, ny, o.w, o.h);
    if (auto* b = physics_.Find(o.physId)) {
        b->x = nx; b->y = ny;
        b->groundY = std::max(b->groundY, static_cast<double>(ny));
    }
    const auto now = GetTickCount64();
    o.trail.push_back({ now, static_cast<double>(nx), static_cast<double>(ny) });
    while (!o.trail.empty() && now - o.trail.front().t > 140) o.trail.erase(o.trail.begin());
}

void WorldObjectManager::EndDrag(Obj& o) {
    if (!o.dragging) return;
    o.dragging = false;
    o.window->Capture(false);
    auto* b = physics_.Find(o.physId);
    if (b) {
        b->active = true;
        b->bounceCount = 0;
        double vx = 0, vy = 0;
        if (o.trail.size() >= 2) {
            const auto& first = o.trail.front();
            const auto& last = o.trail.back();
            const double dt = std::max(1.0, static_cast<double>(last.t - first.t)) / 16.0;
            vx = (last.x - first.x) / dt;
            vy = (last.y - first.y) / dt;
        }
        vx = std::clamp(vx, -25.0, 25.0);
        vy = std::clamp(vy, -25.0, 25.0);
        b->vx = vx; b->vy = vy;
    }
}

bool WorldObjectManager::HandleDxEvent(const fsdx_event& ev) {
    for (auto it = objects_.begin(); it != objects_.end(); ++it) {
        auto& o = *(*it);
        if (!o.window || o.window->Handle() != ev.window) continue;

        switch (ev.type) {
        case FSDX_EVENT_POINTER_PRESS: {
            const bool right = (ev.button == 2 || ev.button == 3);
            if (right) {
                // Right-click: flip movable types, clear snowball/pile/clock immediately.
                if (o.type == WorldObjectType::Snowball || o.type == WorldObjectType::Clock) {
                    const int oid = o.id;
                    DestroyObject(oid, true);
                    return true;
                } else {
                    o.flipped = !o.flipped;
                    RenderObject(o);
                }
                return true;
            }
            StartDrag(o, ev.x, ev.y);
            return true;
        }
        case FSDX_EVENT_POINTER_MOVE:
            if (o.dragging) UpdateDrag(o, ev.screen_x, ev.screen_y);
            return true;
        case FSDX_EVENT_POINTER_RELEASE:
            if (o.dragging) EndDrag(o);
            return true;
        default:
            return false;
        }
    }
    return false;
}

void WorldObjectManager::Tick(double dtSec) {
    const auto virtualScr = VirtualScreenRect();
    physics_.Step(dtSec * 60.0, virtualScr.x, virtualScr.y, virtualScr.x + virtualScr.w, virtualScr.y + virtualScr.h);

    const bool left = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
    const bool right = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
    const bool up = (GetAsyncKeyState(VK_UP) & 0x8000) != 0;

    std::vector<int> toDestroy;
    std::vector<int> spawnQueue;

    for (auto& o : objects_) {
        auto* b = physics_.Find(o->physId);
        if (o->dragging || b == nullptr) continue;

        if (o->fading) {
            o->fadeTimer += dtSec;
            o->opacity = std::max(0.0, 1.0 - o->fadeTimer / 0.6);
            if (o->fadeTimer >= 0.6) { toDestroy.push_back(o->id); continue; }
            RenderObject(*o);
            continue;
        }

        if (o->type == WorldObjectType::SnowLeopard) {
            // Periodic hop and random turn
            if (b->active == false) {
                b->active = true; b->bounceCount = 0;
                b->vx = (o->flipped ? -1.0 : 1.0) * UniformF(2.0, 5.0);
                b->vy = -UniformF(8, 13);
            }
            if (GetTickCount64() - o->lastFlipMs > static_cast<ULONGLONG>(UniformI(4, 7) * 1000)) {
                o->flipped = !o->flipped;
                o->lastFlipMs = GetTickCount64();
                b->vx = (o->flipped ? -1.0 : 1.0) * std::abs(b->vx == 0 ? 3.0 : b->vx);
            }
            if (b->active) o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
            // Periodically re-render for frame animation
            RenderObject(*o);
        } else if (o->type == WorldObjectType::SnowPile) {
            o->batchTimer -= dtSec;
            if (o->batchTimer <= 0.0) {
                o->batchTimer = UniformF(10, 20);
                if (objects_.size() < 40) {
                    spawnQueue.push_back(o->id);
                }
            }
            if (b->active) o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
        } else if (o->type == WorldObjectType::Snowball) {
            o->lifeSec -= dtSec;
            if (o->lifeSec < 2.0) o->opacity = std::max(0.1, o->lifeSec / 2.0);
            if (o->lifeSec <= 0.0) { toDestroy.push_back(o->id); continue; }
            // Ball-ball collision impulse
            for (const auto& other : objects_) {
                if (other->id == o->id || other->type != WorldObjectType::Snowball) continue;
                auto* ob = physics_.Find(other->physId);
                if (!ob) continue;
                const double cx1 = b->x + o->w * 0.5, cy1 = b->y + o->h * 0.5;
                const double cx2 = ob->x + other->w * 0.5, cy2 = ob->y + other->h * 0.5;
                const double dx = cx2 - cx1, dy = cy2 - cy1;
                const double dist = std::sqrt(dx * dx + dy * dy);
                const double minDist = (o->w + other->w) * 0.5;
                if (dist > 0.01 && dist < minDist) {
                    const double nx = dx / dist, ny = dy / dist;
                    const double overlap = minDist - dist;
                    b->x -= nx * overlap * 0.5; b->y -= ny * overlap * 0.5;
                    ob->x += nx * overlap * 0.5; ob->y += ny * overlap * 0.5;
                    const double rvx = ob->vx - b->vx, rvy = ob->vy - b->vy;
                    const double vn = rvx * nx + rvy * ny;
                    if (vn < 0) {
                        const double impulse = -(1.0 + 0.6) * vn * 0.5;
                        b->vx -= impulse * nx; b->vy -= impulse * ny;
                        ob->vx += impulse * nx; ob->vy += impulse * ny;
                        b->active = true; ob->active = true;
                    }
                }
            }
            if (!b->active && std::abs(b->vx) > 0.5) { b->active = true; b->bounceCount = 0; }
            o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
            RenderObject(*o);
        } else if (o->type == WorldObjectType::Mortor) {
            if (right) o->motorSpeed = std::min(10.0, o->motorSpeed + 0.3);
            else if (left) o->motorSpeed = std::max(-10.0, o->motorSpeed - 0.3);
            else {
                if (o->motorSpeed > 0) o->motorSpeed = std::max(0.0, o->motorSpeed - 0.4);
                else o->motorSpeed = std::min(0.0, o->motorSpeed + 0.4);
            }
            if (up && o->jumpCharges >= 1.0 && b->y >= b->groundY - 2.0) {
                b->active = true; b->bounceCount = 0; b->vy = -15.0; o->jumpCharges -= 1.0;
            }
            if (b->y >= b->groundY - 1.0) {
                o->jumpRecharge += dtSec;
                if (o->jumpRecharge > 3.0) { o->jumpCharges = std::min(2.0, o->jumpCharges + 1.0); o->jumpRecharge = 0.0; }
            }
            b->x = std::clamp(b->x + o->motorSpeed, static_cast<double>(virtualScr.x), static_cast<double>(virtualScr.x + virtualScr.w - o->w));
            o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
            if (std::abs(o->motorSpeed) > 0.3) o->flipped = o->motorSpeed < 0;
        } else if (o->type == WorldObjectType::Clock) {
            if (o->countdownSec > 0.0) {
                o->countdownSec -= dtSec;
                if (o->countdownSec <= 0.0) {
                    o->countdownSec = 0.0;
                    o->clockAlarm = true;
                    if (onEvent) onEvent("alarm", "闹钟时间到啦！");
                }
            } else if (o->clockAlarm && GetTickCount64() % 1000 < 50) {
                if (onEvent) onEvent("sound", "ring");
            }
            if (b->active) o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
            RenderObject(*o);
        } else {
            if (b->active) o->window->SetGeometry(static_cast<int>(b->x), static_cast<int>(b->y), o->w, o->h);
        }
    }

    // Natural snow pile spawning
    for (int pid : spawnQueue) {
        auto it = std::find_if(objects_.begin(), objects_.end(), [pid](const auto& o) { return o->id == pid; });
        if (it != objects_.end()) {
            SpawnOne(WorldObjectType::SnowLeopard);
        }
    }
    for (int id : toDestroy) DestroyObject(id, false);
}

void WorldObjectManager::HandleKeyState(bool leftDown, bool rightDown, bool upDown) {
    (void)leftDown; (void)rightDown; (void)upDown;
}

void WorldObjectManager::DestroyObject(int id, bool fadeout) {
    for (auto it = objects_.begin(); it != objects_.end(); ++it) {
        if ((*it)->id == id) {
            if (fadeout && !(*it)->fading) {
                (*it)->fading = true;
                (*it)->fadeTimer = 0.0;
                if (auto* b = physics_.Find((*it)->physId)) b->active = false;
                return;
            }
            byPhysId_.erase((*it)->physId);
            physics_.Remove((*it)->physId);
            if ((*it)->window) engine->DestroyWindow((*it)->window);
            objects_.erase(it);
            return;
        }
    }
}

void WorldObjectManager::ClearAll() {
    for (auto& o : objects_) {
        if (o->window) engine->DestroyWindow(o->window);
        physics_.Remove(o->physId);
    }
    byPhysId_.clear();
    physics_.Clear();
    objects_.clear();
}

int WorldObjectManager::CleanupByKind(const std::string& kindName) {
    const auto type = KindFromName(kindName);
    int count = 0;
    for (const auto& o : objects_) if (o->type == type && !o->fading) ++count;
    std::vector<int> ids;
    for (const auto& o : objects_) if (o->type == type) ids.push_back(o->id);
    for (int id : ids) DestroyObject(id, true);
    return count;
}

void WorldObjectManager::ToggleGravity(const std::string& kindName) {
    const auto type = KindFromName(kindName);
    const int idx = static_cast<int>(type);
    gravityOverrides_[idx] = !gravityOverrides_[idx];
    const bool grav = !gravityOverrides_[idx];
    for (auto& ptrObj : objects_) {
        auto& o = *ptrObj;
        if (o.type != type) continue;
        if (auto* b = physics_.Find(o.physId)) {
            b->gravityEnabled = grav;
            if (grav) { b->active = true; b->bounceCount = 0; b->vy = -4.0; }
        }
    }
}

std::vector<std::pair<int, int>> WorldObjectManager::PositionsOf(const std::string& kindName) const {
    const auto type = KindFromName(kindName);
    std::vector<std::pair<int, int>> out;
    for (const auto& o : objects_) {
        if (o->type == type && o->window && !o->fading) {
            out.push_back(o->window->Position());
        }
    }
    return out;
}

} // namespace Aemeath::Application
