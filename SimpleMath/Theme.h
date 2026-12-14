#pragma once

#include <imgui.h>

namespace smm {

// Design tokens. Every colour used by the interface comes from here, so the
// light and dark themes stay in sync and new views cannot drift.
struct Palette {
    ImVec4 backgroundTop;
    ImVec4 backgroundBottom;
    ImVec4 surface;      // cards, popups
    ImVec4 surfaceHover; // hover pills, inactive chips
    ImVec4 ink;          // primary text and numerals
    ImVec4 inkSoft;      // secondary text
    ImVec4 muted;        // tertiary text, labels
    ImVec4 faint;        // placeholder marks, empty tracks
    ImVec4 hairline;     // separators and table lines
    ImVec4 accent;       // brand, level, streak, focus
    ImVec4 accentSoft;   // tinted backgrounds derived from accent
    ImVec4 correct;
    ImVec4 wrong;
    ImVec4 gold;         // level up, records
    ImVec4 onAccent;     // text placed on an accent fill
};

Palette MakeLightPalette();
Palette MakeDarkPalette();

// Accent colours. The first is the default; the others are keepsakes that
// open up with levels. They change how the window looks, never what is asked.
constexpr int kAccentCount = 8;
int AccentUnlockLevel(int index);
// The colour of an accent in the light or the dark theme.
ImVec4 AccentColor(int index, bool dark);
// The accent a level unlocks, or -1 when it unlocks none.
int AccentUnlockedAt(int level);
void ApplyAccent(Palette& palette, int index, bool dark);
void ApplyTheme(const Palette& palette, float scale);

// Type scale. Sizes are logical pixels and are multiplied by the display scale.
struct Fonts {
    ImFont* caption = nullptr; // 13
    ImFont* body = nullptr;    // 16
    ImFont* heading = nullptr; // 24, bold when available
    ImFont* display = nullptr; // 30, bold, numerals only (effects, level)
    ImFont* hero = nullptr;    // 72, bold, numerals and math symbols
    ImFont* name = nullptr;    // 16, every common Chinese character: account names
    float scale = 1.0f;

    void Load(float displayScale);
};

// Motion and drawing helpers shared by all views.
float Clamp01(float value);
float EaseOutCubic(float t);
float EaseInCubic(float t);
float EaseInOutCubic(float t);
float EaseOutBack(float t);

ImU32 Rgba(const ImVec4& color, float alpha = 1.0f);
ImVec4 WithAlpha(const ImVec4& color, float alpha);
ImVec4 Mix(const ImVec4& from, const ImVec4& to, float t);

float TextWidth(ImFont* font, float size, const char* text, const char* textEnd = nullptr);
float TextWidth(ImFont* font, float size, const char* text, int length);
void DrawText(ImDrawList* draw, ImFont* font, float size, ImVec2 position, ImU32 color,
    const char* text, const char* textEnd = nullptr);
void DrawCentered(ImDrawList* draw, ImFont* font, float size, float centerX, float topY,
    ImU32 color, const char* text);
void DrawRight(ImDrawList* draw, ImFont* font, float size, float rightX, float topY,
    ImU32 color, const char* text);

} // namespace smm
