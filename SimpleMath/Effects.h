#pragma once

#include <imgui.h>

#include <random>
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

// How a piece of a burst is drawn.
enum class FxShape { Stick, Dot, Plus, Ring, Star, Ribbon };

// One piece of confetti, as it was thrown.
struct FxPiece {
    ImVec2 position;
    ImVec2 velocity;
    float length = 8.0f;
    float thickness = 3.0f;
    float angle = 0.0f;
    float spin = 0.0f;      // radians per second
    float flip = 0.0f;      // radians per second, turns the piece edge-on
    float delay = 0.0f;     // seconds after the burst starts before it is thrown
    FxShape shape = FxShape::Stick;
    ImVec4 color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
};

// A burst of confetti. Like FxLine its motion is a pure function of the time
// since it started: every piece is drawn from where and how fast it was
// thrown, slowed by air, then falling (or, with a negative gravity, rising)
// at a steady speed.
struct FxBurst {
    std::vector<FxPiece> pieces;
    double start = -1000.0;
    float seconds = 1.8f;
    float gravity = 560.0f;

    void Clear();
    // Adds `count` pieces thrown from `origin` inside a cone of `spread`
    // radians around `direction` (0 = right, -PI/2 = up), at speeds in pixels
    // per second. Pieces wait `delay` seconds before they fly, so several
    // calls with different delays build one effect of several waves.
    void Launch(ImVec2 origin, int count, float direction, float spread, float minSpeed, float maxSpeed,
        const std::vector<ImVec4>& colors, std::mt19937& random, double startTime, float duration,
        FxShape shape = FxShape::Stick, float gravity = 560.0f, float delay = 0.0f);
    bool Visible(double now) const;
    void Draw(ImDrawList* draw, double now) const;
};

// A ring that widens and fades.
struct FxRing {
    ImVec2 origin{0.0f, 0.0f};
    double start = -1000.0;
    float seconds = 0.6f;
    float fromRadius = 8.0f;
    float toRadius = 60.0f;
    float thickness = 2.0f;
    ImVec4 color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);

    void Launch(ImVec2 center, double startTime, float duration, float from, float to, float width,
        const ImVec4& tint);
    void Clear() { start = -1000.0; }
    bool Visible(double now) const;
    void Draw(ImDrawList* draw, double now) const;
};

// A short streak of light that runs along a segment and leaves it.
struct FxSweep {
    ImVec2 from{0.0f, 0.0f};
    ImVec2 to{0.0f, 0.0f};
    double start = -1000.0;
    float seconds = 0.5f;
    float length = 60.0f; // pixels
    float thickness = 2.0f;
    ImVec4 color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);

    void Launch(ImVec2 begin, ImVec2 end, double startTime, float duration, float lengthPixels,
        float width, const ImVec4& tint);
    void Clear() { start = -1000.0; }
    bool Visible(double now) const;
    void Draw(ImDrawList* draw, double now) const;
};

} // namespace smm
