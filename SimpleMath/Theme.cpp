#include "Theme.h"

#include "NameGlyphs.h"
#include "UiGlyphs.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace smm {
namespace {

ImVec4 Rgb(int red, int green, int blue, int alpha = 255) {
    return ImVec4(red / 255.0f, green / 255.0f, blue / 255.0f, alpha / 255.0f);
}

constexpr float kCaptionSize = 13.0f;
constexpr float kBodySize = 16.0f;
constexpr float kHeadingSize = 24.0f;
constexpr float kDisplaySize = 30.0f;
constexpr float kHeroSize = 72.0f;

// System fonts are probed in order. Only existing files are handed to ImGui so
// a missing face falls through instead of tripping a debug assertion.
const char* const kRegularPaths[] = {
    "C:/Windows/Fonts/msyh.ttc",
    "C:/Windows/Fonts/simhei.ttf",
    "/System/Library/Fonts/PingFang.ttc",
    "/Library/Fonts/Arial Unicode.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
};

const char* const kBoldPaths[] = {
    "C:/Windows/Fonts/msyhbd.ttc",
    "C:/Windows/Fonts/simhei.ttf",
    "/System/Library/Fonts/PingFang.ttc",
    "/Library/Fonts/Arial Unicode.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Bold.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
};

// Faces with a wide range of symbols. The common CJK fonts miss a few
// superscripts and subscripts (ten to the zero, the base of a binary number),
// so every font gets one of these merged in as a fallback.
const char* const kSymbolPaths[] = {
    "C:/Windows/Fonts/seguisym.ttf",
    "C:/Windows/Fonts/arialuni.ttf",
    "/System/Library/Fonts/Apple Symbols.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansSymbols2-Regular.ttf"
};

struct Accent {
    int light[3];
    int dark[3];
    int unlockLevel;
};

const Accent kAccents[kAccentCount] = {
    { { 84, 87, 214 }, { 142, 144, 255 }, 1 },   // indigo
    { { 23, 147, 106 }, { 61, 214, 160 }, 3 },   // jade
    { { 176, 116, 24 }, { 240, 192, 96 }, 6 },   // amber
    { { 214, 69, 110 }, { 255, 138, 170 }, 10 }, // rose
    { { 14, 140, 170 }, { 92, 205, 230 }, 15 },  // teal
    { { 130, 80, 220 }, { 178, 150, 255 }, 25 }, // violet
    { { 217, 119, 36 }, { 255, 170, 96 }, 40 },  // orange
    { { 200, 160, 40 }, { 240, 210, 110 }, 60 }  // gold
};

bool FileExists(const char* path) {
    std::error_code error;
    return std::filesystem::exists(path, error) && !error;
}

// With `merge` the face only fills the characters the previous font lacks.
ImFont* AddFromPaths(ImGuiIO& io, const char* const* paths, std::size_t count, float size,
    const ImVector<ImWchar>* ranges, bool merge = false) {
    for (std::size_t index = 0; index < count; ++index) {
        if (!FileExists(paths[index])) continue;
        ImFontConfig config;
        config.MergeMode = merge;
        if (ImFont* font = io.Fonts->AddFontFromFileTTF(paths[index], size, &config,
            ranges ? ranges->Data : nullptr)) {
            return font;
        }
    }
    return nullptr;
}

ImFont* AddFallback(ImGuiIO& io, float size) {
    ImFontConfig config;
    config.SizePixels = size;
    return io.Fonts->AddFontDefault(&config);
}

} // namespace

Palette MakeLightPalette() {
    Palette p;
    p.backgroundTop = Rgb(248, 246, 241);
    p.backgroundBottom = Rgb(241, 238, 231);
    p.surface = Rgb(255, 255, 255);
    p.surfaceHover = Rgb(236, 233, 225);
    p.ink = Rgb(27, 29, 42);
    p.inkSoft = Rgb(74, 78, 99);
    p.muted = Rgb(108, 112, 134);
    p.faint = Rgb(169, 172, 184);
    p.hairline = Rgb(226, 223, 214);
    p.accent = Rgb(84, 87, 214);
    p.accentSoft = Rgb(84, 87, 214, 26);
    p.correct = Rgb(23, 147, 106);
    p.wrong = Rgb(214, 69, 61);
    p.gold = Rgb(176, 116, 24);
    p.onAccent = Rgb(255, 255, 255);
    return p;
}

Palette MakeDarkPalette() {
    Palette p;
    p.backgroundTop = Rgb(25, 26, 32);
    p.backgroundBottom = Rgb(19, 20, 25);
    p.surface = Rgb(32, 34, 41);
    p.surfaceHover = Rgb(43, 45, 54);
    p.ink = Rgb(236, 238, 244);
    p.inkSoft = Rgb(185, 189, 203);
    p.muted = Rgb(138, 143, 163);
    p.faint = Rgb(91, 95, 112);
    p.hairline = Rgb(44, 46, 56);
    p.accent = Rgb(142, 144, 255);
    p.accentSoft = Rgb(142, 144, 255, 36);
    p.correct = Rgb(61, 214, 160);
    p.wrong = Rgb(255, 122, 112);
    p.gold = Rgb(240, 192, 96);
    p.onAccent = Rgb(20, 21, 26);
    return p;
}

int AccentUnlockLevel(int index) {
    return kAccents[std::clamp(index, 0, kAccentCount - 1)].unlockLevel;
}

ImVec4 AccentColor(int index, bool dark) {
    const Accent& accent = kAccents[std::clamp(index, 0, kAccentCount - 1)];
    const int* colour = dark ? accent.dark : accent.light;
    return Rgb(colour[0], colour[1], colour[2]);
}

int AccentUnlockedAt(int level) {
    for (int index = 0; index < kAccentCount; ++index) {
        if (kAccents[index].unlockLevel == level) return index;
    }
    return -1;
}

void ApplyAccent(Palette& palette, int index, bool dark) {
    const Accent& accent = kAccents[std::clamp(index, 0, kAccentCount - 1)];
    const int* colour = dark ? accent.dark : accent.light;
    palette.accent = Rgb(colour[0], colour[1], colour[2]);
    palette.accentSoft = Rgb(colour[0], colour[1], colour[2], dark ? 36 : 26);
}

void ApplyTheme(const Palette& p, float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(18, 16);
    style.FramePadding = ImVec2(12, 7);
    style.ItemSpacing = ImVec2(10, 8);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.CellPadding = ImVec2(10, 7);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 14.0f;
    style.FrameRounding = 9.0f;
    style.PopupRounding = 14.0f;
    style.GrabRounding = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.ScrollbarSize = 9.0f;

    const ImVec4 clear(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_WindowBg] = p.backgroundTop;
    style.Colors[ImGuiCol_ChildBg] = clear;
    style.Colors[ImGuiCol_PopupBg] = p.surface;
    style.Colors[ImGuiCol_Border] = p.hairline;
    style.Colors[ImGuiCol_Text] = p.ink;
    style.Colors[ImGuiCol_TextDisabled] = p.muted;
    style.Colors[ImGuiCol_FrameBg] = p.surfaceHover;
    style.Colors[ImGuiCol_FrameBgHovered] = p.surfaceHover;
    style.Colors[ImGuiCol_FrameBgActive] = p.surfaceHover;
    style.Colors[ImGuiCol_Button] = clear;
    style.Colors[ImGuiCol_ButtonHovered] = p.surfaceHover;
    style.Colors[ImGuiCol_ButtonActive] = p.accentSoft;
    style.Colors[ImGuiCol_Header] = p.accentSoft;
    style.Colors[ImGuiCol_HeaderHovered] = p.accentSoft;
    style.Colors[ImGuiCol_HeaderActive] = p.accentSoft;
    style.Colors[ImGuiCol_Separator] = p.hairline;
    style.Colors[ImGuiCol_ScrollbarBg] = clear;
    style.Colors[ImGuiCol_ScrollbarGrab] = p.faint;
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = p.muted;
    style.Colors[ImGuiCol_ScrollbarGrabActive] = p.muted;
    style.Colors[ImGuiCol_CheckMark] = p.accent;
    style.Colors[ImGuiCol_SliderGrab] = p.accent;
    style.Colors[ImGuiCol_SliderGrabActive] = p.accent;
    style.Colors[ImGuiCol_TableHeaderBg] = clear;
    style.Colors[ImGuiCol_TableBorderStrong] = p.hairline;
    style.Colors[ImGuiCol_TableBorderLight] = WithAlpha(p.hairline, 0.6f);
    style.Colors[ImGuiCol_TableRowBg] = clear;
    style.Colors[ImGuiCol_TableRowBgAlt] = WithAlpha(p.surface, 0.55f);
    style.Colors[ImGuiCol_TextSelectedBg] = WithAlpha(p.accent, 0.28f);
    style.Colors[ImGuiCol_NavCursor] = p.accent;
    style.ScaleAllSizes(std::max(1.0f, scale));
}

void Fonts::Load(float displayScale) {
    scale = std::max(1.0f, displayScale);
    ImGuiIO& io = ImGui::GetIO();

    static ImVector<ImWchar> textRanges;
    static ImVector<ImWchar> mathRanges;
    static ImVector<ImWchar> nameRanges;
    if (textRanges.empty()) {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        // Only the characters the interface prints, so the atlas stays small
        // and nothing in use can be missing from the font.
        builder.AddText(kUiGlyphs);
        builder.AddText(u8"×÷√²←→↑↓·%…—−");
        builder.BuildRanges(&textRanges);
    }
    if (nameRanges.empty()) {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        builder.AddText(kUiGlyphs);
        builder.AddText(kNameGlyphs);
        builder.BuildRanges(&nameRanges);
    }
    if (mathRanges.empty()) {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        // Superscripts and subscripts: powers, binary and hexadecimal; the
        // constants a question can be built from.
        builder.AddText(u8"×÷√²³= ?%·−πφ⁰¹²³⁴⁵⁶⁷⁸⁹⁻₀₁₂₃₄₅₆₇₈₉");
        builder.BuildRanges(&mathRanges);
    }

    const std::size_t regularCount = sizeof(kRegularPaths) / sizeof(kRegularPaths[0]);
    const std::size_t boldCount = sizeof(kBoldPaths) / sizeof(kBoldPaths[0]);
    const std::size_t symbolCount = sizeof(kSymbolPaths) / sizeof(kSymbolPaths[0]);
    // Each face is followed by a symbol face that only fills what it lacks.
    const auto withSymbols = [&](ImFont* font, float size, const ImVector<ImWchar>* ranges) {
        if (font) AddFromPaths(io, kSymbolPaths, symbolCount, size, ranges, true);
        return font;
    };
    caption = withSymbols(AddFromPaths(io, kRegularPaths, regularCount, kCaptionSize * scale, &textRanges),
        kCaptionSize * scale, &textRanges);
    body = withSymbols(AddFromPaths(io, kRegularPaths, regularCount, kBodySize * scale, &textRanges),
        kBodySize * scale, &textRanges);
    heading = withSymbols(AddFromPaths(io, kBoldPaths, boldCount, kHeadingSize * scale, &textRanges),
        kHeadingSize * scale, &textRanges);
    display = withSymbols(AddFromPaths(io, kBoldPaths, boldCount, kDisplaySize * scale, &mathRanges),
        kDisplaySize * scale, &mathRanges);
    hero = withSymbols(AddFromPaths(io, kBoldPaths, boldCount, kHeroSize * scale, &mathRanges),
        kHeroSize * scale, &mathRanges);

    name = withSymbols(AddFromPaths(io, kRegularPaths, regularCount, kBodySize * scale, &nameRanges),
        kBodySize * scale, &nameRanges);
    if (!body) body = AddFallback(io, kBodySize * scale);
    if (!name) name = body;
    if (!caption) caption = body;
    if (!heading) heading = body;
    if (!display) display = heading;
    if (!hero) hero = display;
    io.FontDefault = body;
}

float Clamp01(float value) {
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

float EaseOutCubic(float t) {
    t = Clamp01(t);
    const float rest = 1.0f - t;
    return 1.0f - rest * rest * rest;
}

float EaseInCubic(float t) {
    t = Clamp01(t);
    return t * t * t;
}

float EaseInOutCubic(float t) {
    t = Clamp01(t);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - 4.0f * (1.0f - t) * (1.0f - t) * (1.0f - t);
}

float EaseOutBack(float t) {
    t = Clamp01(t);
    const float overshoot = 1.70158f;
    const float shifted = t - 1.0f;
    return 1.0f + (overshoot + 1.0f) * shifted * shifted * shifted + overshoot * shifted * shifted;
}

ImU32 Rgba(const ImVec4& color, float alpha) {
    ImVec4 value = color;
    value.w *= Clamp01(alpha);
    return ImGui::ColorConvertFloat4ToU32(value);
}

ImVec4 WithAlpha(const ImVec4& color, float alpha) {
    ImVec4 value = color;
    value.w = alpha;
    return value;
}

ImVec4 Mix(const ImVec4& from, const ImVec4& to, float t) {
    t = Clamp01(t);
    return ImVec4(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
        from.z + (to.z - from.z) * t, from.w + (to.w - from.w) * t);
}

float TextWidth(ImFont* font, float size, const char* text, const char* textEnd) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, textEnd).x;
}

float TextWidth(ImFont* font, float size, const char* text, int length) {
    return TextWidth(font, size, text, text + length);
}

void DrawText(ImDrawList* draw, ImFont* font, float size, ImVec2 position, ImU32 color,
    const char* text, const char* textEnd) {
    draw->AddText(font, size, position, color, text, textEnd);
}

void DrawCentered(ImDrawList* draw, ImFont* font, float size, float centerX, float topY,
    ImU32 color, const char* text) {
    const float width = TextWidth(font, size, text);
    draw->AddText(font, size, ImVec2(centerX - width * 0.5f, topY), color, text);
}

void DrawRight(ImDrawList* draw, ImFont* font, float size, float rightX, float topY,
    ImU32 color, const char* text) {
    const float width = TextWidth(font, size, text);
    draw->AddText(font, size, ImVec2(rightX - width, topY), color, text);
}

} // namespace smm
