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
    const std::vector<ImVec4>& colors, std::mt19937& random, double startTime, float duration) {
    if (colors.empty()) return;
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (int index = 0; index < count; ++index) {
        FxPiece piece;
        const float angle = direction + (unit(random) * 2.0f - 1.0f) * spread * 0.5f;
        const float speed = minSpeed + (maxSpeed - minSpeed) * unit(random);
        piece.position = origin;
        piece.velocity = ImVec2(std::cos(angle) * speed, std::sin(angle) * speed);
        // Every fourth piece is a dot, so the burst reads as sparkle, not sticks.
        piece.length = index % 4 == 3 ? 0.0f : 6.0f + 6.0f * unit(random);
        piece.thickness = 2.4f + 1.8f * unit(random);
        piece.angle = unit(random) * 6.2832f;
        piece.spin = (unit(random) * 2.0f - 1.0f) * 9.0f;
        piece.flip = 3.0f + 6.0f * unit(random);
        piece.color = colors[static_cast<std::size_t>(index) % colors.size()];
        pieces.push_back(piece);
    }
    start = startTime;
    seconds = duration;
}

bool FxBurst::Visible(double now) const {
    if (pieces.empty()) return false;
    const double elapsed = now - start;
    return elapsed >= 0.0 && elapsed <= seconds;
}

void FxBurst::Draw(ImDrawList* draw, double now) const {
    if (!Visible(now)) return;
    const float elapsed = static_cast<float>(now - start);
    const float life = elapsed / seconds;
    // Air drag: a piece quickly loses the speed it was thrown with and then
    // falls at a steady speed, which is what makes confetti hang.
    constexpr float drag = 2.4f;
    constexpr float gravity = 560.0f;
    const float travel = (1.0f - std::exp(-drag * elapsed)) / drag;
    const float fall = gravity * (elapsed - travel) / drag;
    const float fade = Clamp01(elapsed / 0.05f) * (1.0f - EaseInOutCubic(Clamp01((life - 0.5f) / 0.5f)));
    for (const FxPiece& piece : pieces) {
        const ImVec2 position(piece.position.x + piece.velocity.x * travel,
            piece.position.y + piece.velocity.y * travel + fall);
        const ImU32 color = Rgba(piece.color, fade);
        if (piece.length <= 0.0f) {
            draw->AddCircleFilled(position, piece.thickness * 0.75f, color, 10);
            continue;
        }
        const float angle = piece.angle + piece.spin * elapsed;
        const float half = 0.5f * piece.length * (0.3f + 0.7f * std::fabs(std::cos(piece.flip * elapsed)));
        const float alongX = std::cos(angle) * half;
        const float alongY = std::sin(angle) * half;
        draw->AddLine(ImVec2(position.x - alongX, position.y - alongY),
            ImVec2(position.x + alongX, position.y + alongY), color, piece.thickness);
    }
}

} // namespace smm
