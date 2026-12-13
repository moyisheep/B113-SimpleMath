#include "Effects.h"

#include "Theme.h"

#include <algorithm>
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

} // namespace smm
