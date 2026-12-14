#include "Effects.h"

#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace smm {
namespace {

// End of the UTF-8 sequence that starts at text (never past end).
const char* NextSequence(const char* text, const char* end) {
    const unsigned char lead = static_cast<unsigned char>(*text);
    int length = 1;
    if ((lead & 0xF8) == 0xF0) length = 4;
    else if ((lead & 0xF0) == 0xE0) length = 3;
    else if ((lead & 0xE0) == 0xC0) length = 2;
    return text + length <= end ? text + length : end;
}

} // namespace

void FxLine::Clear() {
    segments.clear();
}

void FxLine::Show(std::vector<FxSegment> value, double startTime, float in, float hold, float out,
    float risePixels, float staggerSeconds, bool popIn) {
    segments = std::move(value);
    start = startTime;
    inSeconds = in;
    holdSeconds = hold;
    outSeconds = out;
    rise = risePixels;
    stagger = staggerSeconds;
    pop = popIn;
}

bool FxLine::Visible(double now) const {
    if (segments.empty()) return false;
    const double elapsed = now - start;
    return elapsed >= 0.0 && elapsed <= inSeconds + holdSeconds + outSeconds;
}

void FxLine::Draw(ImDrawList* draw, double now, float centerX, float centerY) const {
    if (!Visible(now)) return;
    const float elapsed = static_cast<float>(now - start);
    const float inT = Clamp01(elapsed / inSeconds);
    const float outT = Clamp01((elapsed - inSeconds - holdSeconds) / outSeconds);
    const float scale = pop ? 0.72f + 0.28f * EaseOutBack(inT) : 1.0f;
    const float outAlpha = 1.0f - outT;
    const float outDrift = -0.6f * rise * EaseInCubic(outT);
    float totalWidth = 0.0f;
    for (const FxSegment& segment : segments) {
        totalWidth += TextWidth(segment.font, segment.size * scale, segment.text.c_str());
    }
    float x = centerX - totalWidth * 0.5f;

    int index = 0;
    for (const FxSegment& segment : segments) {
        const float size = segment.size * scale;
        // Segments of different sizes share one centre line.
        const float top = centerY - size * 0.625f;
        const char* cursor = segment.text.c_str();
        const char* end = cursor + segment.text.size();
        while (cursor < end) {
            const char* next = NextSequence(cursor, end);
            const float local = stagger > 0.0f
                ? Clamp01((elapsed - index * stagger) / inSeconds) : inT;
            const float eased = EaseOutCubic(local);
            draw->AddText(segment.font, size, ImVec2(x, top + (1.0f - eased) * rise + outDrift),
                Rgba(segment.color, eased * outAlpha), cursor, next);
            x += TextWidth(segment.font, size, cursor, next);
            cursor = next;
            ++index;
        }
    }
}

void FxBurst::Clear() {
    pieces.clear();
}

void FxBurst::Launch(ImVec2 origin, int count, float direction, float spread, float minSpeed, float maxSpeed,
    const std::vector<ImVec4>& colors, std::mt19937& random, double startTime, float duration,
    FxShape shape, float weight, float delay) {
    if (colors.empty()) return;
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (int index = 0; index < count; ++index) {
        FxPiece piece;
        const float angle = direction + (unit(random) * 2.0f - 1.0f) * spread * 0.5f;
        const float speed = minSpeed + (maxSpeed - minSpeed) * unit(random);
        piece.position = origin;
        piece.velocity = ImVec2(std::cos(angle) * speed, std::sin(angle) * speed);
        piece.length = shape == FxShape::Ribbon ? 14.0f + 10.0f * unit(random) : 6.0f + 6.0f * unit(random);
        piece.thickness = 2.4f + 1.8f * unit(random);
        piece.angle = unit(random) * 6.2832f;
        piece.spin = (unit(random) * 2.0f - 1.0f) * 9.0f;
        piece.flip = 3.0f + 6.0f * unit(random);
        piece.delay = delay;
        // Every fourth stick is a dot, so a plain burst reads as sparkle.
        piece.shape = shape == FxShape::Stick && index % 4 == 3 ? FxShape::Dot : shape;
        piece.color = colors[static_cast<std::size_t>(index) % colors.size()];
        pieces.push_back(piece);
    }
    start = startTime;
    seconds = duration;
    gravity = weight;
}

bool FxBurst::Visible(double now) const {
    if (pieces.empty()) return false;
    const double elapsed = now - start;
    return elapsed >= 0.0 && elapsed <= seconds;
}

void FxBurst::Draw(ImDrawList* draw, double now) const {
    if (!Visible(now)) return;
    const float elapsed = static_cast<float>(now - start);
    // Air drag: a piece quickly loses the speed it was thrown with and then
    // moves at a steady speed, which is what makes confetti hang.
    constexpr float drag = 2.4f;
    for (const FxPiece& piece : pieces) {
        const float time = elapsed - piece.delay;
        if (time < 0.0f) continue;
        const float life = time / std::max(0.01f, seconds - piece.delay);
        if (life >= 1.0f) continue;
        const float travel = (1.0f - std::exp(-drag * time)) / drag;
        const float drift = gravity * (time - travel) / drag;
        const ImVec2 position(piece.position.x + piece.velocity.x * travel,
            piece.position.y + piece.velocity.y * travel + drift);
        const float fade = Clamp01(time / 0.05f) * (1.0f - EaseInOutCubic(Clamp01((life - 0.5f) / 0.5f)));
        const ImU32 color = Rgba(piece.color, fade);
        const float angle = piece.angle + piece.spin * time;
        // Turning edge-on makes a piece twinkle instead of spinning flat.
        const float turn = 0.3f + 0.7f * std::fabs(std::cos(piece.flip * time));
        switch (piece.shape) {
        case FxShape::Dot:
            draw->AddCircleFilled(position, piece.thickness * 0.75f, color, 10);
            break;
        case FxShape::Ring:
            draw->AddCircle(position, piece.length * 0.5f * turn, color, 14, 1.5f);
            break;
        case FxShape::Plus: {
            const float half = piece.length * 0.6f * turn;
            const float alongX = std::cos(angle) * half;
            const float alongY = std::sin(angle) * half;
            draw->AddLine(ImVec2(position.x - alongX, position.y - alongY),
                ImVec2(position.x + alongX, position.y + alongY), color, piece.thickness * 0.7f);
            draw->AddLine(ImVec2(position.x + alongY, position.y - alongX),
                ImVec2(position.x - alongY, position.y + alongX), color, piece.thickness * 0.7f);
            break;
        }
        case FxShape::Star:
            // Two thin diamonds crossing: a four-pointed sparkle.
            for (int arm = 0; arm < 2; ++arm) {
                const float armAngle = angle + arm * 1.5708f;
                const float alongX = std::cos(armAngle);
                const float alongY = std::sin(armAngle);
                const float half = piece.length * turn;
                const float waist = half * 0.24f;
                const ImVec2 points[4] = {
                    ImVec2(position.x + alongX * half, position.y + alongY * half),
                    ImVec2(position.x - alongY * waist, position.y + alongX * waist),
                    ImVec2(position.x - alongX * half, position.y - alongY * half),
                    ImVec2(position.x + alongY * waist, position.y - alongX * waist),
                };
                draw->AddConvexPolyFilled(points, 4, color);
            }
            break;
        case FxShape::Ribbon: {
            // A strip that waves as it goes.
            const float step = piece.length * 0.42f * turn;
            const float alongX = std::cos(angle);
            const float alongY = std::sin(angle);
            ImVec2 previous = position;
            for (int link = 0; link < 5; ++link) {
                const float along = (link - 2) * step;
                const float side = std::sin(link * 1.3f + time * 9.0f + piece.angle) * piece.thickness * 0.9f;
                const ImVec2 point(position.x + alongX * along - alongY * side,
                    position.y + alongY * along + alongX * side);
                if (link > 0) draw->AddLine(previous, point, color, piece.thickness * 0.8f);
                previous = point;
            }
            break;
        }
        default: {
            const float half = 0.5f * piece.length * turn;
            const float alongX = std::cos(angle) * half;
            const float alongY = std::sin(angle) * half;
            draw->AddLine(ImVec2(position.x - alongX, position.y - alongY),
                ImVec2(position.x + alongX, position.y + alongY), color, piece.thickness);
            break;
        }
        }
    }
}

void FxRing::Launch(ImVec2 center, double startTime, float duration, float from, float to, float width,
    const ImVec4& tint) {
    origin = center;
    start = startTime;
    seconds = duration;
    fromRadius = from;
    toRadius = to;
    thickness = width;
    color = tint;
}

bool FxRing::Visible(double now) const {
    const double elapsed = now - start;
    return elapsed >= 0.0 && elapsed <= seconds;
}

void FxRing::Draw(ImDrawList* draw, double now) const {
    if (!Visible(now)) return;
    const float t = Clamp01(static_cast<float>(now - start) / seconds);
    const float radius = fromRadius + (toRadius - fromRadius) * EaseOutCubic(t);
    const float alpha = 1.0f - EaseInOutCubic(t);
    draw->AddCircle(origin, radius, Rgba(color, alpha), 48, std::max(1.0f, thickness * (1.0f - 0.5f * t)));
}

void FxSweep::Launch(ImVec2 begin, ImVec2 end, double startTime, float duration, float lengthPixels,
    float width, const ImVec4& tint) {
    from = begin;
    to = end;
    start = startTime;
    seconds = duration;
    length = lengthPixels;
    thickness = width;
    color = tint;
}

bool FxSweep::Visible(double now) const {
    const double elapsed = now - start;
    return elapsed >= 0.0 && elapsed <= seconds;
}

void FxSweep::Draw(ImDrawList* draw, double now) const {
    if (!Visible(now)) return;
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float span = std::sqrt(dx * dx + dy * dy);
    if (span <= 0.0f) return;
    const ImVec2 unit(dx / span, dy / span);
    const float t = Clamp01(static_cast<float>(now - start) / seconds);
    // The head runs a little past the end, so the streak leaves the line.
    const float run = (span + length) * EaseInOutCubic(t);
    const float head = std::min(span, run);
    const float tail = std::max(0.0f, run - length);
    if (head <= tail) return;
    const float fade = 1.0f - EaseInCubic(t);
    constexpr int steps = 6;
    for (int index = 0; index < steps; ++index) {
        const float a = tail + (head - tail) * (static_cast<float>(index) / steps);
        const float b = tail + (head - tail) * (static_cast<float>(index + 1) / steps);
        const float alpha = (index + 1) / static_cast<float>(steps) * fade;
        draw->AddLine(ImVec2(from.x + unit.x * a, from.y + unit.y * a),
            ImVec2(from.x + unit.x * b, from.y + unit.y * b), Rgba(color, alpha), thickness);
    }
}

} // namespace smm
