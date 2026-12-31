#include "Aemeath/Dx/DrawCanvas.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Aemeath::Dx {

namespace {

void WriteGradientStops(std::vector<std::uint8_t>& out, Color from, Color to) {
    const auto appendU32 = [&out](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
    };
    float p0 = 0.0f;
    float p1 = 1.0f;
    std::uint32_t bits0 = 0;
    std::uint32_t bits1 = 0;
    std::memcpy(&bits0, &p0, 4);
    std::memcpy(&bits1, &p1, 4);
    appendU32(bits0);
    appendU32(from.Packed());
    appendU32(bits1);
    appendU32(to.Packed());
}

} // namespace

DrawCanvas::DrawCanvas(int width, int height) : width_(std::max(1, width)), height_(std::max(1, height)) {
    commands_.reserve(256);
    payload_.reserve(4096);
}

void DrawCanvas::Clear() noexcept {
    commands_.clear();
    payload_.clear();
    nextOrder_ = 0;
}

fsdx_draw_command DrawCanvas::MakeCommand(std::uint32_t type, int layer) {
    fsdx_draw_command cmd {};
    cmd.abi_version = FSDX_ABI_VERSION;
    cmd.struct_size = sizeof(fsdx_draw_command);
    cmd.type = type;
    cmd.layer = layer;
    cmd.order = nextOrder_++;
    cmd.alpha = 1.0f;
    return cmd;
}

std::uint32_t DrawCanvas::AppendBytes(const void* bytes, std::size_t size) {
    const auto offset = static_cast<std::uint32_t>(payload_.size());
    const auto* src = static_cast<const std::uint8_t*>(bytes);
    payload_.insert(payload_.end(), src, src + size);
    return offset;
}

std::uint32_t DrawCanvas::AppendText(const std::string& text, const std::string& family) {
    const std::size_t total = text.size() + family.size() + 1;
    std::vector<std::uint8_t> buf(total);
    std::memcpy(buf.data(), text.data(), text.size());
    buf[text.size()] = '\0';
    if (!family.empty()) {
        std::memcpy(buf.data() + text.size() + 1, family.data(), family.size());
    } else {
        buf[text.size() + 1] = '\0';
    }
    return AppendBytes(buf.data(), buf.size());
}

void DrawCanvas::AddPayloadCommand(fsdx_draw_command cmd, const void* bytes, std::size_t size) {
    cmd.payload_offset = AppendBytes(bytes, size);
    cmd.payload_size = static_cast<std::uint32_t>(size);
    commands_.push_back(cmd);
}

void DrawCanvas::Sprite(
    fsdx_handle resource, float x, float y, float w, float h, float alpha, bool flipped, int layer, int z) {
    if (resource == 0 || w <= 0.0f || h <= 0.0f || alpha <= 0.0f) return;
    auto cmd = MakeCommand(FSDX_COMMAND_SPRITE, layer);
    cmd.resource = resource;
    cmd.x0 = x;
    cmd.y0 = y;
    cmd.x1 = w;
    cmd.y1 = h;
    cmd.alpha = std::clamp(alpha, 0.0f, 1.0f);
    cmd.z = z;
    if (flipped) cmd.flags |= FSDX_DRAW_FLAG_FLIPPED;
    commands_.push_back(cmd);
}

void DrawCanvas::SpriteRotated(
    fsdx_handle resource, float cx, float cy, float w, float h, float degrees, float alpha, int layer) {
    const float rad = degrees * 3.14159265f / 180.0f;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    auto rot = MakeCommand(FSDX_COMMAND_TRANSFORM_PUSH, layer);
    rot.m11 = c; rot.m12 = s; rot.m21 = -s; rot.m22 = c;
    rot.dx = cx - c * cx + s * cy;
    rot.dy = cy - s * cx - c * cy;
    commands_.push_back(rot);
    Sprite(resource, cx - w * 0.5f, cy - h * 0.5f, w, h, alpha, false, layer);
    auto pop = MakeCommand(FSDX_COMMAND_TRANSFORM_POP, layer);
    commands_.push_back(pop);
}

void DrawCanvas::Rect(
    float x, float y, float w, float h, Color fill, Color stroke, float strokeWidth, float radius, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_RECT, layer);
    cmd.x0 = x; cmd.y0 = y; cmd.x1 = w; cmd.y1 = h;
    cmd.radius = radius;
    if (fill.a > 0) { cmd.flags |= FSDX_DRAW_FLAG_HAS_FILL; cmd.fill_rgba = fill.Packed(); }
    if (stroke.a > 0 && strokeWidth > 0.0f) {
        cmd.flags |= FSDX_DRAW_FLAG_HAS_STROKE;
        cmd.stroke_rgba = stroke.Packed();
        cmd.stroke_width = strokeWidth;
    }
    commands_.push_back(cmd);
}

void DrawCanvas::GradientRect(
    float x, float y, float w, float h, Color from, Color to, float endX, float endY, float radius, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_RECT, layer);
    cmd.flags |= FSDX_DRAW_FLAG_HAS_FILL | FSDX_DRAW_FLAG_FILL_GRADIENT | FSDX_DRAW_FLAG_ANTIALIAS;
    cmd.x0 = x; cmd.y0 = y; cmd.x1 = w; cmd.y1 = h;
    cmd.m11 = endX; cmd.m12 = endY;
    cmd.radius = radius;
    std::vector<std::uint8_t> stops;
    WriteGradientStops(stops, from, to);
    cmd.aux_offset = AppendBytes(stops.data(), stops.size());
    cmd.aux_size = static_cast<std::uint32_t>(stops.size());
    commands_.push_back(cmd);
}

void DrawCanvas::Ellipse(
    float x, float y, float w, float h, Color fill, Color stroke, float strokeWidth, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_ELLIPSE, layer);
    cmd.x0 = x; cmd.y0 = y; cmd.x1 = w; cmd.y1 = h;
    if (fill.a > 0) { cmd.flags |= FSDX_DRAW_FLAG_HAS_FILL; cmd.fill_rgba = fill.Packed(); }
    if (stroke.a > 0 && strokeWidth > 0.0f) {
        cmd.flags |= FSDX_DRAW_FLAG_HAS_STROKE;
        cmd.stroke_rgba = stroke.Packed();
        cmd.stroke_width = strokeWidth;
    }
    cmd.flags |= FSDX_DRAW_FLAG_ANTIALIAS;
    commands_.push_back(cmd);
}

void DrawCanvas::Line(float x0, float y0, float x1, float y1, Color stroke, float width, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_LINE, layer);
    cmd.x0 = x0; cmd.y0 = y0; cmd.x1 = x1; cmd.y1 = y1;
    cmd.flags |= FSDX_DRAW_FLAG_HAS_STROKE | FSDX_DRAW_FLAG_ANTIALIAS;
    cmd.stroke_rgba = stroke.Packed();
    cmd.stroke_width = width;
    commands_.push_back(cmd);
}

void DrawCanvas::Text(
    const std::string& utf8, float x, float y, float w, float h, float fontSize,
    Color color, std::uint32_t alignFlags, bool bold, const std::string& family, int layer) {
    if (utf8.empty() || color.a == 0) return;
    auto cmd = MakeCommand(FSDX_COMMAND_TEXT, layer);
    cmd.x0 = x; cmd.y0 = y; cmd.x1 = w; cmd.y1 = h;
    cmd.stroke_width = fontSize;
    cmd.fill_rgba = color.Packed();
    cmd.stroke_rgba = alignFlags & 0x000010efu;
    if (bold) cmd.flags |= FSDX_DRAW_FLAG_TEXT_BOLD;
    const std::string fam = family.empty() ? std::string("HarmonyOS Sans SC") : family;
    std::vector<std::uint8_t> buf(utf8.size() + 1 + fam.size() + 1, 0);
    std::memcpy(buf.data(), utf8.data(), utf8.size());
    std::memcpy(buf.data() + utf8.size() + 1, fam.data(), fam.size());
    cmd.text_length = static_cast<std::uint32_t>(utf8.size());
    cmd.payload_offset = AppendBytes(buf.data(), buf.size());
    cmd.payload_size = static_cast<std::uint32_t>(buf.size());
    commands_.push_back(cmd);
}

void DrawCanvas::ClipPush(float x, float y, float w, float h, float radius, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_CLIP_PUSH, layer);
    cmd.x0 = x; cmd.y0 = y; cmd.x1 = w; cmd.y1 = h;
    cmd.radius = radius;
    commands_.push_back(cmd);
}

void DrawCanvas::ClipPop(int layer) {
    commands_.push_back(MakeCommand(FSDX_COMMAND_CLIP_POP, layer));
}

void DrawCanvas::PushTransform(float m11, float m12, float m21, float m22, float dx, float dy, int layer) {
    auto cmd = MakeCommand(FSDX_COMMAND_TRANSFORM_PUSH, layer);
    cmd.m11 = m11; cmd.m12 = m12; cmd.m21 = m21; cmd.m22 = m22; cmd.dx = dx; cmd.dy = dy;
    commands_.push_back(cmd);
}

void DrawCanvas::PopTransform(int layer) {
    commands_.push_back(MakeCommand(FSDX_COMMAND_TRANSFORM_POP, layer));
}

bool DrawCanvas::Submit(fsdx_handle runtime, fsdx_handle window) const {
    const auto* cmds = commands_.empty() ? nullptr : commands_.data();
    const auto* payload = payload_.empty() ? nullptr : payload_.data();
    return fsdx_submit_window_frame(
               runtime, window, cmds, static_cast<std::uint32_t>(commands_.size()),
               payload, static_cast<std::uint64_t>(payload_.size()))
        == FSDX_STATUS_OK;
}

} // namespace Aemeath::Dx
