#pragma once

#include <imgui.h>

#include <string>
#include <vector>

namespace smm {

struct FxSegment {
    std::string text;
    ImFont* font = nullptr;
    float size = 16.0f;
    ImVec4 color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
};

// One line of animated text. Its motion is a pure function of the time since
// it started, so effects never keep state that can drift or block input.
struct FxLine {
    std::vector<FxSegment> segments;
    double start = -1000.0;
    float inSeconds = 0.2f;
    float holdSeconds = 1.0f;
    float outSeconds = 0.3f;
    float rise = 10.0f;
    float stagger = 0.0f; // seconds between characters while entering
    bool pop = false;     // overshoot while entering

    void Clear();
    void Show(std::vector<FxSegment> value, double startTime, float in, float hold, float out,
        float risePixels, float staggerSeconds, bool popIn);
    bool Visible(double now) const;
    void Draw(ImDrawList* draw, double now, float centerX, float centerY) const;
};

} // namespace smm
