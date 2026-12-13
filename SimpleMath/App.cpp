#include "App.h"

#include "Strings.h"

#include <SDL3/SDL.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

namespace smm {
namespace {

constexpr const char* kRootWindow = "SimpleMathRoot";
constexpr const char* kSettingsPopup = "PracticeSettings";
constexpr float kHeaderHeight = 64.0f;
constexpr float kFooterHeight = 76.0f;
constexpr float kHeroSize = 72.0f;
constexpr float kHeroMinSize = 34.0f;
constexpr float kAnswerSize = 54.0f;
constexpr float kHeroGap = 30.0f;
constexpr float kWrongHoldSeconds = 0.38f;
constexpr double kGuardSeconds = 0.15;
constexpr double kMaxFrameDelta = 0.1;

double SteadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int DigitCount(long long value) {
    int digits = 1;
    value = std::llabs(value);
    while (value >= 10) {
        value /= 10;
        ++digits;
    }
    return digits;
}

// Digits with at most one decimal point.
bool ParseAnswer(const char* text, double& value) {
    if (text[0] == '\0') return false;
    char* end = nullptr;
    value = std::strtod(text, &end);
    return end != text && *end == '\0';
}

// Whole numbers without a fraction, otherwise up to four decimals.
std::string NumberText(double value) {
    if (std::floor(value) == value && std::fabs(value) < 1e15) {
        return std::to_string(static_cast<long long>(value));
    }
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f", value);
    std::string result = text;
    while (result.size() > 1 && result.back() == '0') result.pop_back();
    if (!result.empty() && result.back() == '.') result.pop_back();
    return result;
}

const char* StreakWord(int streak) {
    if (streak >= 100) return Text(T_StreakLegend);
    if (streak >= 75) return Text(T_StreakEffortless);
    if (streak >= 50) return Text(T_StreakUnstoppable);
    if (streak >= 30) return Text(T_StreakZone);
    if (streak >= 20) return Text(T_StreakFlowing);
    if (streak >= 15) return Text(T_StreakSteady);
    if (streak >= 10) return Text(T_StreakSmooth);
    return Text(T_StreakWarm);
}

bool IsStreakMilestone(int streak) {
    static const int marks[] = { 5, 10, 15, 20, 30, 50, 75, 100 };
    for (int mark : marks) {
        if (streak == mark) return true;
    }
    return streak > 100 && streak % 50 == 0;
}

// "YYYY-MM-DD HH:MM:SS" -> "MM-DD HH:MM"
std::string ShortTime(const std::string& value) {
    return value.size() >= 16 ? value.substr(5, 11) : value;
}

} // namespace

float WindowDisplayScale(SDL_Window* window) {
    const float scale = window ? SDL_GetWindowDisplayScale(window) : 1.0f;
    return scale > 0.0f ? std::clamp(scale, 1.0f, 3.0f) : 1.0f;
}

void FitWindowToDisplay(SDL_Window* window, int desiredWidth, int desiredHeight,
    int minimumWidth, int minimumHeight) {
    if (!window) return;
    const float scale = WindowDisplayScale(window);
    int usableWidth = 0;
    int usableHeight = 0;
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
    SDL_Rect usable{};
    if (display != 0 && SDL_GetDisplayUsableBounds(display, &usable)) {
        usableWidth = usable.w;
        usableHeight = usable.h;
    }
    int width = static_cast<int>(desiredWidth * scale);
    int height = static_cast<int>(desiredHeight * scale);
    int floorWidth = static_cast<int>(minimumWidth * scale);
    int floorHeight = static_cast<int>(minimumHeight * scale);
    if (usableWidth > 0) {
        width = std::min(width, static_cast<int>(usableWidth * 0.92f));
        floorWidth = std::min(floorWidth, usableWidth);
    }
    if (usableHeight > 0) {
        height = std::min(height, static_cast<int>(usableHeight * 0.92f));
        floorHeight = std::min(floorHeight, usableHeight);
    }
    SDL_SetWindowMinimumSize(window, floorWidth, floorHeight);
    SDL_SetWindowSize(window, std::max(width, 320), std::max(height, 240));
}

App::~App() {
    Shutdown();
}

Language DetectSystemLanguage() {
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    Language language = Language::English;
    if (locales) {
        for (int index = 0; index < count; ++index) {
            if (locales[index] && locales[index]->language
                && std::strncmp(locales[index]->language, "zh", 2) == 0) {
                language = Language::Chinese;
                break;
            }
        }
        SDL_free(locales);
    }
    return language;
}

bool App::Initialize(SDL_Window* window, const std::string& databasePath, float displayScale) {
    window_ = window;
    // Until the stored choice is known, names are made in the system language.
    smm::SetLanguage(DetectSystemLanguage());
    if (!database_.Open(databasePath, RandomName())) return false;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    uiScale_ = std::max(1.0f, displayScale);
    // No stored choice means "follow the system".
    const int storedLanguage = database_.GetSetting("language", -1);
    SetLanguage(storedLanguage < 0 ? DetectSystemLanguage()
        : static_cast<Language>(std::clamp(storedLanguage, 0, 1)));
    dark_ = database_.GetSetting("dark", 0) != 0;
    accent_ = std::clamp(database_.GetSetting("accent", 0), 0, kAccentCount - 1);
    ApplyPalette();
    fonts_.Load(uiScale_);

    if (!LoadAccount()) {
        database_.Close();
        return false;
    }

    now_ = SteadySeconds();
    lastFrame_ = now_;
    sessionStartedAt_ = now_;
    questionShownAt_ = now_;
    lastInputAt_ = now_;
    xpFractionShown_ = GetLevelInfo(profile_.totalXp).Fraction();
    initialized_ = true;
    return true;
}

// A name for an account nobody has named yet.
std::string App::RandomName() const {
    static const char* const chinese[] = {
        u8"闪电", u8"微风", u8"青松", u8"海浪", u8"星辰", u8"晨光", u8"流云", u8"飞鸟"
    };
    static const char* const english[] = {
        "Swift", "Breeze", "Pine", "Wave", "Star", "Dawn", "Cloud", "Finch"
    };
    std::random_device device;
    std::mt19937 random(device());
    const int word = static_cast<int>(random() % 8);
    const int number = 1000 + static_cast<int>(random() % 9000);
    const std::string text = GetLanguage() == Language::Chinese ? chinese[word] : english[word];
    return text + " " + std::to_string(number);
}

// Everything that belongs to the account in use: experience, history, what
// it was practising and what it is good at.
bool App::LoadAccount() {
    profile_ = database_.LoadProfile();
    statistics_ = database_.LoadStatistics();
    advice_ = BuildAdvice();
    todayBase_ = statistics_.todayAnswered;
    totalDaysBase_ = statistics_.totalDays;
    configuration_.mode = database_.GetProfileSetting("adaptive", 1) == 0
        ? TrainingMode::Fixed : TrainingMode::Continuous;
    // An "operation" saved by an earlier version is the arithmetic topic.
    const bool hasSubject = database_.GetProfileSetting("subject", -1) >= 0;
    configuration_.subject = static_cast<Subject>(std::clamp(
        database_.GetProfileSetting("subject", 0), 0, kSubjectCount));
    configuration_.topic = hasSubject ? database_.GetProfileSetting("topic", 0)
        : std::clamp(database_.GetProfileSetting("operation", 0), 0, kOperationCount);
    if (configuration_.topic >= 1 && configuration_.topic <= kOperationCount) {
        configuration_.subject = Subject::Arithmetic;
    } else if (FindTopic(configuration_.topic) == nullptr) {
        configuration_.topic = 0;
    }
    configuration_.difficulty = std::clamp(database_.GetProfileSetting("difficulty", 1), 1, kMaxDifficulty);
    configuration_.digits = std::clamp(database_.GetProfileSetting("digits", 0), 0, kMaxDigits);
    autoJudge_ = database_.GetProfileSetting("auto_judge", 1) != 0;

    session_.Start(configuration_);
    // What the player is good at in each subject is remembered between runs.
    for (int index = 1; index <= kSubjectCount; ++index) {
        const int stored = database_.GetProfileSetting("skill." + std::to_string(index), -1);
        if (stored >= 0) session_.SetSkill(static_cast<Subject>(index), stored / 100.0);
    }
    // Questions missed last time come back quietly, a few questions apart.
    replayEnabled_ = database_.GetProfileSetting("replay", 1) != 0;
    session_.EnableReplay(replayEnabled_);
    if (replayEnabled_) session_.SeedReplay(database_.LoadReviewQuestions(10));

    attemptEventId_ = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return database_.BeginSession(configuration_);
}

// A name is all it takes to change accounts; a new name starts a new one.
void App::SwitchAccount(const std::string& name) {
    if (name.empty()) return;
    RetryPendingAttempts();
    SaveActiveSession();
    if (database_.SwitchProfile(name) <= 0) return;
    savedAttempts_ = 0;
    pendingAttempts_.clear();
    questionCacheValid_ = false;
    wrongHeld_ = false;
    swapExpression_.clear();
    feedback_.Clear();
    praise_.Clear();
    banner_.Clear();
    bannerSub_.Clear();
    ClearAnswer();
    focusAnswer_ = true;
    LoadAccount();
    sessionStartedAt_ = SteadySeconds();
    questionElapsed_ = 0.0;
    questionShownAt_ = SteadySeconds();
    xpFractionShown_ = GetLevelInfo(profile_.totalXp).Fraction();
}

void App::Shutdown() {
    if (!initialized_) return;
    RetryPendingAttempts();
    SaveActiveSession();
    database_.SetProfileSetting("subject", static_cast<int>(configuration_.subject));
    database_.SetProfileSetting("topic", configuration_.topic);
    database_.SetProfileSetting("difficulty", configuration_.difficulty);
    database_.SetProfileSetting("adaptive", configuration_.mode == TrainingMode::Continuous ? 1 : 0);
    database_.SetProfileSetting("digits", configuration_.digits);
    database_.SetProfileSetting("auto_judge", autoJudge_ ? 1 : 0);
    database_.SetSetting("dark", dark_ ? 1 : 0);
    database_.SetProfileSetting("replay", replayEnabled_ ? 1 : 0);
    SaveSkills();
    database_.Close();
    initialized_ = false;
}

bool App::LoadWindowSize(int& width, int& height) {
    if (!database_.IsOpen()) return false;
    width = database_.GetSetting("window_width", 0);
    height = database_.GetSetting("window_height", 0);
    return width > 0 && height > 0;
}

void App::SaveWindowSize(int width, int height) {
    if (!database_.IsOpen() || width <= 0 || height <= 0) return;
    database_.SetSetting("window_width", width);
    database_.SetSetting("window_height", height);
}

bool App::HandleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        paused_ = true;
        return false;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        paused_ = false;
        return false;
    }
    // Popup state comes from the last rendered frame: ImGui is not queried
    // here, its popup queries read per-frame state and fault between frames.
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && page_ == Page::Practice) {
        if (popupOpen_) {
            if (event.key.key == SDLK_ESCAPE) {
                closePopupRequested_ = true;
                return true;
            }
            return false;
        }
        if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER) {
            enterRequested_ = true;
            return true;
        }
        if (event.key.key == SDLK_ESCAPE) {
            clearRequested_ = true;
            return true;
        }
    }
    return false;
}

int App::InputCallback(ImGuiInputTextCallbackData* data) {
    return static_cast<App*>(data->UserData)->FilterInput(data);
}

int App::FilterInput(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag != ImGuiInputTextFlags_CallbackCharFilter) return 0;
    ImWchar character = data->EventChar;
    // Accept full-width digits so an active Chinese input method still works.
    if (character >= 0xFF10 && character <= 0xFF19) {
        character = static_cast<ImWchar>('0' + (character - 0xFF10));
    }
    if (character == '.') {
        if (std::strchr(answerBuffer_, '.') != nullptr) return 1; // one decimal point at most
    } else if (character < '0' || character > '9') {
        return 1;
    }
    // Digits that were already on their way when an answer was accepted belong
    // to the previous question, not to the next one. The frame count covers a
    // slow frame, where the time window alone would have expired.
    if (now_ < ignoreDigitsUntil_ || ignoreDigitFrames_ > 0) return 1;
    data->EventChar = character;
    lastInputAt_ = now_;
    return 0;
}

void App::Render() {
    if (!initialized_) return;
    now_ = SteadySeconds();
    frameDelta_ = static_cast<float>(std::clamp(now_ - lastFrame_, 0.0, kMaxFrameDelta));
    lastFrame_ = now_;
    if (ignoreDigitFrames_ > 0) --ignoreDigitFrames_;

    // Popup state comes from the last frame: IsPopupOpen() is not a safe way
    // to learn it here, it reads per-frame state and faults between frames.
    const bool popupOpen = popupOpen_;
    if (page_ == Page::Practice && !popupOpen && !paused_) questionElapsed_ += frameDelta_;
    // Text that depends on the language is rebuilt when it changes.
    if (cachedLanguage_ != GetLanguage()) {
        cachedLanguage_ = GetLanguage();
        questionCacheValid_ = false;
    }

    level_ = GetLevelInfo(profile_.totalXp);
    const float target = level_.Fraction();
    xpFractionShown_ += (target - xpFractionShown_) * (1.0f - std::exp(-frameDelta_ * 9.0f));
    if (std::fabs(target - xpFractionShown_) < 0.002f) xpFractionShown_ = target;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 viewMax(viewport->WorkPos.x + viewport->WorkSize.x,
        viewport->WorkPos.y + viewport->WorkSize.y);
    ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(viewport->WorkPos, viewMax,
        Rgba(palette_.backgroundTop), Rgba(palette_.backgroundTop),
        Rgba(palette_.backgroundBottom), Rgba(palette_.backgroundBottom));

    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav;
    const bool open = ImGui::Begin(kRootWindow, nullptr, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (!open) {
        ImGui::End();
        return;
    }

    const float s = uiScale_;
    const float width = ImGui::GetWindowWidth();
    const float height = ImGui::GetWindowHeight();
    const float margin = std::max(28.0f * s, width * 0.055f);
    Layout layout;
    layout.width = std::min(920.0f * s, width - margin * 2.0f);
    layout.left = (width - layout.width) * 0.5f;
    layout.top = (kHeaderHeight + (page_ == Page::Practice ? 44.0f : 12.0f)) * s;
    layout.bottom = page_ == Page::Practice ? height - kFooterHeight * s : height - 22.0f * s;

    RenderHeader(layout);
    if (page_ == Page::Practice) {
        RenderPractice(layout);
        RenderFooter(layout);
    } else if (page_ == Page::Statistics) {
        RenderStatistics(layout);
    } else {
        RenderHistory(layout);
    }
    RenderToast(layout);
    ImGui::End();
}

void App::RenderHeader(const Layout& layout) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float x = origin.x + layout.left;
    const float top = origin.y;
    const LevelInfo& level = level_;

    // Experience hairline: the whole window is the progress bar.
    const float barHeight = 3.0f * s;
    draw->AddRectFilled(ImVec2(origin.x, top), ImVec2(origin.x + ImGui::GetWindowWidth(), top + barHeight),
        Rgba(palette_.hairline, 0.8f));
    const float flash = static_cast<float>(now_ - levelFlashAt_);
    const ImVec4 fill = flash >= 0.0f && flash < 0.9f
        ? Mix(palette_.gold, palette_.accent, flash / 0.9f) : palette_.accent;
    draw->AddRectFilled(ImVec2(origin.x, top),
        ImVec2(origin.x + ImGui::GetWindowWidth() * xpFractionShown_, top + barHeight), Rgba(fill));

    // Brand and level.
    const float headingSize = fonts_.heading->FontSize;
    const float bodySize = fonts_.body->FontSize;
    const float brandTop = top + 21.0f * s;
    draw->AddRectFilled(ImVec2(x, brandTop + 9.0f * s), ImVec2(x + 10.0f * s, brandTop + 19.0f * s),
        Rgba(palette_.accent), 3.0f * s);
    DrawText(draw, fonts_.heading, headingSize, ImVec2(x + 20.0f * s, brandTop), Rgba(palette_.ink), "SimpleMath");
    const float brandRight = x + 20.0f * s + TextWidth(fonts_.heading, headingSize, "SimpleMath");

    char levelText[32];
    std::snprintf(levelText, sizeof(levelText), "Lv.%d", level.level);
    const float levelX = brandRight + 26.0f * s;
    const float levelTop = brandTop + fonts_.heading->Ascent - fonts_.body->Ascent;
    DrawText(draw, fonts_.body, bodySize, ImVec2(levelX, levelTop), Rgba(palette_.accent), levelText);
    const float titleX = levelX + TextWidth(fonts_.body, bodySize, levelText) + 10.0f * s;
    DrawText(draw, fonts_.body, bodySize, ImVec2(titleX, levelTop),
        Rgba(palette_.inkSoft), EvolutionName(level.level));
    // The account in use, small and quiet. Drawn with the name font, which
    // carries every common Chinese character.
    const std::string& account = database_.ActiveProfileName();
    if (!account.empty()) {
        const float nameX = titleX + TextWidth(fonts_.body, bodySize, EvolutionName(level.level)) + 14.0f * s;
        draw->AddText(fonts_.name, bodySize, ImVec2(nameX, levelTop), Rgba(palette_.muted), account.c_str());
    }

    // Navigation.
    // Read every frame: the language can change while the window is open.
    const char* const labels[4] = {
        Text(T_NavPractice), Text(T_NavStatistics), Text(T_NavHistory), Text(T_NavSettings)
    };
    const Page pages[3] = { Page::Practice, Page::Statistics, Page::History };
    const float padding = 14.0f * s;
    const float tabHeight = 34.0f * s;
    const float spacing = 4.0f * s;
    float widths[4];
    float total = 0.0f;
    for (int index = 0; index < 4; ++index) {
        widths[index] = TextWidth(fonts_.body, bodySize, labels[index]) + padding * 2.0f;
        total += widths[index] + (index > 0 ? spacing : 0.0f);
    }
    float tabX = x + layout.width - total;
    const float tabTop = top + 15.0f * s;
    bool justOpened = false;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding, (tabHeight - bodySize) * 0.5f));
    for (int index = 0; index < 4; ++index) {
        const bool active = index < 3 && page_ == pages[index];
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? palette_.accent : palette_.inkSoft);
        ImGui::SetCursorScreenPos(ImVec2(tabX, tabTop));
        const bool clicked = ImGui::Button(labels[index], ImVec2(widths[index], tabHeight));
        navCenter_[index] = ImVec2(tabX + widths[index] * 0.5f, tabTop + tabHeight * 0.5f);
        ImGui::PopStyleColor(4);
        if (clicked) {
            if (index < 3) {
                Navigate(pages[index]);
            } else if (!popupOpen_) {
                ImGui::OpenPopup(kSettingsPopup);
                justOpened = true;
            }
        }
        if (active) {
            draw->AddRectFilled(ImVec2(tabX + padding, top + 56.0f * s),
                ImVec2(tabX + widths[index] - padding, top + 58.0f * s), Rgba(palette_.accent), s);
        }
        tabX += widths[index] + spacing;
    }
    ImGui::PopStyleVar();

    // Closing is decided here: Escape, or a click outside the popup (which
    // includes its own button, so that button toggles). BeginPopup() is the
    // only source of truth for whether the popup is open.
    bool closePopup = closePopupRequested_;
    closePopupRequested_ = false;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool insidePopup = mouse.x >= popupMin_.x && mouse.x <= popupMax_.x
        && mouse.y >= popupMin_.y && mouse.y <= popupMax_.y;
    if (popupOpen_ && !justOpened && !insidePopup && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        closePopup = true;
    }
    if (popupOpen_ && closePopup) ImGui::ClosePopupToLevel(0, true);

    // The popup hangs from the right end of the content column.
    if (popupOpen_) {
        ImGui::SetNextWindowPos(ImVec2(x + layout.width, tabTop + tabHeight + 8.0f * s),
            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        // Never taller than the window: a long list of topics scrolls instead.
        const float maxPopupHeight = ImGui::GetWindowHeight() - (tabTop + tabHeight) - 16.0f * s;
        ImGui::SetNextWindowSizeConstraints(ImVec2(540.0f * s, 0.0f),
            ImVec2(540.0f * s, std::max(220.0f * s, maxPopupHeight)));
    }
    const bool popupNow = ImGui::BeginPopup(kSettingsPopup);
    if (popupNow) {
        RenderSettings();
        const ImVec2 position = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        popupMin_ = position;
        popupMax_ = ImVec2(position.x + size.x, position.y + size.y);
        ImGui::EndPopup();
    }
    popupOpen_ = popupNow;
}

void App::RenderSettings() {
    const float s = uiScale_;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float labelWidth = 86.0f * s;
    const float chipHeight = 34.0f * s;
    const float chipPadding = 13.0f * s;
    const float chipsX = ImGui::GetStyle().WindowPadding.x + labelWidth + gap;
    const float chipsRight = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;

    // Tabs: what to practise, and how the window looks.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* const tabLabels[3] = { Text(T_SettingsPractice), Text(T_SettingsAccount), Text(T_SettingsDisplay) };
    for (int index = 0; index < 3; ++index) {
        if (index > 0) ImGui::SameLine(0.0f, 4.0f * s);
        const bool active = settingsTab_ == index;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? palette_.accent : palette_.muted);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f * s, 7.0f * s));
        if (ImGui::Button(tabLabels[index])) settingsTab_ = index;
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        if (active) {
            draw->AddRectFilled(ImVec2(boxMin.x + 12.0f * s, boxMax.y - 2.0f * s),
                ImVec2(boxMax.x - 12.0f * s, boxMax.y), Rgba(palette_.accent), s);
        }
    }
    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));

    // Chips flow from left to right and wrap, so every row fits whatever
    // language it is written in.
    struct Flow {
        float start = 0.0f; // top of the first row
        float top = 0.0f;   // top of the current row
        float x = 0.0f;
        int rows = 1;
    } group;
    const auto groupBegin = [&](const char* label) {
        group.start = ImGui::GetCursorPosY();
        group.top = group.start;
        group.x = chipsX;
        group.rows = 1;
        ImGui::SetCursorPosY(group.start + (chipHeight - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::TextDisabled("%s", label);
    };
    const auto chip = [&](const char* id, const char* label, bool selected, bool locked = false) {
        const float width = std::max(
            TextWidth(ImGui::GetFont(), ImGui::GetFontSize(), label) + chipPadding * 2.0f, 42.0f * s);
        if (group.x + width > chipsRight && group.x > chipsX) {
            group.x = chipsX;
            group.top += chipHeight + gap;
            ++group.rows;
        }
        ImGui::SetCursorPos(ImVec2(group.x, group.top));
        // Buttons in different groups may share a label ("1" as a level and as
        // a digit count), so every group has its own identifier scope.
        ImGui::PushID(id);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
            ImVec2(0.0f, (chipHeight - ImGui::GetFontSize()) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Button,
            locked ? WithAlpha(palette_.surfaceHover, 0.5f) : (selected ? palette_.accent : palette_.surfaceHover));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, locked ? WithAlpha(palette_.surfaceHover, 0.5f)
            : (selected ? palette_.accent : Mix(palette_.surfaceHover, palette_.accentSoft, 0.5f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
            locked ? WithAlpha(palette_.surfaceHover, 0.5f) : (selected ? palette_.accent : palette_.accentSoft));
        ImGui::PushStyleColor(ImGuiCol_Text,
            locked ? palette_.faint : (selected ? palette_.onAccent : palette_.inkSoft));
        const bool clicked = ImGui::Button(label, ImVec2(width, chipHeight));
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();
        ImGui::PopID();
        group.x += width + gap;
        return clicked;
    };
    const auto groupEnd = [&]() {
        // A hairline gives every group the same breathing room.
        const ImVec2 origin = ImGui::GetWindowPos();
        const float bottom = group.start + group.rows * chipHeight + (group.rows - 1) * gap + 9.0f * s;
        draw->AddLine(ImVec2(origin.x + ImGui::GetStyle().WindowPadding.x, origin.y + bottom),
            ImVec2(origin.x + chipsRight, origin.y + bottom), Rgba(palette_.hairline), 1.0f);
        ImGui::SetCursorPosY(bottom + 9.0f * s);
    };

    if (settingsTab_ == 0) {
        const bool adaptive = configuration_.mode == TrainingMode::Continuous;
        const bool onLadder = configuration_.digits == 0;
        groupBegin(Text(T_Level));
        if (chip("level", Text(T_Smart), adaptive)) SetAdaptive(true);
        for (int level = 1; level <= kMaxDifficulty; ++level) {
            char label[8];
            std::snprintf(label, sizeof(label), "%d", level);
            if (chip("level", label, onLadder && !adaptive && configuration_.difficulty == level)) {
                SetDifficulty(level);
            }
        }
        groupEnd();

        groupBegin(Text(T_Subject));
        for (int index = 0; index <= kSubjectCount; ++index) {
            const auto subject = static_cast<Subject>(index);
            if (chip("subject", SubjectName(subject), configuration_.subject == subject)) {
                SetSubject(subject, 0);
            }
        }
        groupEnd();

        // The topics on offer follow the subject: arithmetic operations for
        // "mixed" and "arithmetic", the subject's own topics otherwise.
        const bool arithmetic = configuration_.subject == Subject::Mixed
            || configuration_.subject == Subject::Arithmetic;
        groupBegin(Text(T_Topic));
        if (chip("topic", Text(T_AllTopics), configuration_.topic == 0)) {
            SetSubject(configuration_.subject, 0);
        }
        if (arithmetic) {
            for (int index = 1; index <= kOperationCount; ++index) {
                if (chip("topic", OperationName(static_cast<Operation>(index)), configuration_.topic == index)) {
                    SetSubject(configuration_.subject, index);
                }
            }
        } else {
            const int first = FirstTopicOf(configuration_.subject);
            for (int index = 0; index < TopicsInSubject(configuration_.subject); ++index) {
                const TopicInfo& info = Topic(first + index);
                if (chip("topic", Text(info.title), configuration_.topic == info.id)) {
                    SetSubject(configuration_.subject, info.id);
                }
            }
        }
        groupEnd();

        groupBegin(Text(T_Digits));
        if (chip("digits", Text(T_Auto), onLadder)) SetDigits(0);
        for (int digits = 1; digits <= kMaxDigits; ++digits) {
            char label[8];
            std::snprintf(label, sizeof(label), "%d", digits);
            if (chip("digits", label, configuration_.digits == digits)) SetDigits(digits);
        }
        groupEnd();
        if (!arithmetic) ImGui::TextDisabled("%s", Text(T_DigitsNote));

        groupBegin(Text(T_Judge));
        if (chip("judge", Text(T_AutoJudge), autoJudge_)) SetAutoJudge(true);
        if (chip("judge", Text(T_EnterSubmit), !autoJudge_)) SetAutoJudge(false);
        groupEnd();

        groupBegin(Text(T_Replay));
        if (chip("replay", Text(T_On), replayEnabled_)) SetReplay(true);
        if (chip("replay", Text(T_Off), !replayEnabled_)) SetReplay(false);
        groupEnd();
    } else if (settingsTab_ == 1) {
        // Accounts: a name is all there is to it.
        ImGui::PushFont(fonts_.name);
        groupBegin(Text(T_Name));
        ImGui::SetCursorPos(ImVec2(group.x, group.top));
        ImGui::SetNextItemWidth(210.0f * s);
        const bool entered = ImGui::InputText("##accountName", nameBuffer_, sizeof(nameBuffer_),
            ImGuiInputTextFlags_EnterReturnsTrue);
        group.x += 210.0f * s + gap;
        if (chip("account", Text(T_Switch), false) || entered) SwitchAccount(nameBuffer_);
        groupEnd();

        groupBegin(Text(T_RecentAccounts));
        for (const ProfileInfo& info : database_.ListProfiles(6)) {
            const std::string label = info.name + "  Lv." + std::to_string(GetLevelInfo(info.totalXp).level);
            if (chip("recent", label.c_str(), info.id == database_.ActiveProfile())) {
                SwitchAccount(info.name);
            }
        }
        groupEnd();
        ImGui::PopFont();
        char summary[160];
        std::snprintf(summary, sizeof(summary), Text(T_AccountSummary), database_.ActiveProfileName().c_str(),
            GetLevelInfo(profile_.totalXp).level, statistics_.totalAnswered);
        ImGui::TextDisabled("%s", summary);
        ImGui::TextDisabled("%s", Text(T_NameHint));
    } else {
        groupBegin(Text(T_Language));
        if (chip("language", Text(T_LanguageChinese), GetLanguage() == Language::Chinese)) {
            SetLanguage(Language::Chinese);
        }
        if (chip("language", Text(T_LanguageEnglish), GetLanguage() == Language::English)) {
            SetLanguage(Language::English);
        }
        groupEnd();

        groupBegin(Text(T_Appearance));
        if (chip("theme", Text(T_Light), !dark_)) SetDark(false);
        if (chip("theme", Text(T_Dark), dark_)) SetDark(true);
        groupEnd();

        // Colours that levels have unlocked: a keepsake, never a lock.
        groupBegin(Text(T_Accent));
        for (int index = 0; index < kAccentCount; ++index) {
            const bool locked = level_.level < AccentUnlockLevel(index);
            if (chip("accent", Text(static_cast<TextId>(T_ColorIndigo + index)), accent_ == index, locked)) {
                SetAccent(index);
            }
        }
        groupEnd();
    }

    ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
    ImGui::TextDisabled("%s", Text(T_AppliesNext));
}

void App::RenderPractice(const Layout& layout) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;

    if (wrongHeld_) {
        if (std::string(answerBuffer_) != wrongSnapshot_) {
            wrongHeld_ = false;
        } else if (now_ >= wrongClearAt_) {
            ClearAnswer();
            wrongHeld_ = false;
        }
    }

    const Question& question = session_.currentQuestion();
    const float centerX = origin.x + layout.left + layout.width * 0.5f;
    const float centerY = origin.y + layout.top + (layout.bottom - layout.top) * 0.47f;

    // Subject bar: one click changes the subject, no settings needed.
    {
        const float captionSize = fonts_.caption->FontSize;
        const float barHeight = 28.0f * s;
        const float barTop = origin.y + (kHeaderHeight + 8.0f) * s;
        const float barGap = 4.0f * s;
        float widths[kSubjectCount + 1];
        float total = 0.0f;
        for (int index = 0; index <= kSubjectCount; ++index) {
            widths[index] = TextWidth(fonts_.caption, captionSize, SubjectName(static_cast<Subject>(index)))
                + 22.0f * s;
            total += widths[index] + (index > 0 ? barGap : 0.0f);
        }
        float x = centerX - total * 0.5f;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
            ImVec2(0.0f, (barHeight - captionSize * 1.36f) * 0.5f));
        for (int index = 0; index <= kSubjectCount; ++index) {
            const auto subject = static_cast<Subject>(index);
            const bool selected = configuration_.subject == subject;
            ImGui::PushID("subjectBar");
            ImGui::PushStyleColor(ImGuiCol_Button, selected ? palette_.accentSoft : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                selected ? palette_.accentSoft : palette_.surfaceHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
            ImGui::PushStyleColor(ImGuiCol_Text, selected ? palette_.accent : palette_.muted);
            ImGui::SetCursorScreenPos(ImVec2(x, barTop));
            if (ImGui::Button(SubjectName(subject), ImVec2(widths[index], barHeight))) {
                SetSubject(subject, 0);
            }
            ImGui::PopStyleColor(4);
            ImGui::PopID();
            x += widths[index] + barGap;
        }
        ImGui::PopStyleVar();
    }

    // The question is one line and the answer box sits centred underneath it,
    // so a long expression never squeezes the place to type. Strings and
    // measurements are rebuilt only when the question changes.
    const float baseSize = kHeroSize * s;
    const float answerSize = kAnswerSize * s;
    const std::string questionText = question.Expression();
    if (!questionCacheValid_ || questionText != cachedExpression_) {
        cachedExpression_ = questionText;
        cachedAnswer_ = question.HintText();
        cachedContext_ = ContextLine(question);
        cachedMetrics_ = MeasureHero(cachedExpression_, cachedAnswer_);
        questionCacheValid_ = true;
    }
    const std::string& expression = cachedExpression_;
    const HeroMetrics& metrics = cachedMetrics_;
    const float maxRowWidth = layout.width - 40.0f * s;
    const float size = std::max(baseSize * std::min(1.0f, maxRowWidth / std::max(1.0f, metrics.expressionWidth)),
        kHeroMinSize * s);
    const float ratio = size / baseSize;
    const float answerRatio = answerSize / (kHeroSize * s);
    const float expressionWidth = metrics.expressionWidth * ratio;
    const float slotWidth = metrics.slotWidth;
    const float padX = metrics.padX;
    const float padY = metrics.padY;
    const float ascent = fonts_.hero->Ascent * ratio;
    const float descent = fonts_.hero->Descent * ratio;
    const float answerAscent = fonts_.hero->Ascent * answerRatio;
    const float answerDescent = fonts_.hero->Descent * answerRatio;
    const float slotHeight = answerAscent + answerDescent + padY * 2.0f;
    const float blockHeight = ascent + descent + kHeroGap * s + slotHeight;
    const float blockTop = centerY - blockHeight * 0.5f;
    const float heroLeft = centerX - expressionWidth * 0.5f;
    const float heroTop = blockTop;
    const float baseline = heroTop + ascent;
    const float slotTop = blockTop + ascent + descent + kHeroGap * s;
    const float slotLeft = centerX - slotWidth * 0.5f;
    const float textTop = slotTop + padY;
    const float answerBaseline = textTop + answerAscent;
    const ImVec2 slotMin(slotLeft, slotTop);
    const ImVec2 slotMax(slotLeft + slotWidth, slotTop + slotHeight);
    heroCenter_ = ImVec2(centerX, heroTop + (ascent + descent) * 0.5f);
    heroMin_ = ImVec2(heroLeft, heroTop);
    heroMax_ = ImVec2(heroLeft + expressionWidth, heroTop + ascent + descent);
    slotMin_ = slotMin;
    slotMax_ = slotMax;
    heroSize_ = size;

    // The next question appears a moment after the old one starts to leave,
    // so the two never sit on top of each other.
    const float enter = EaseOutCubic(static_cast<float>(now_ - questionShownAt_ - 0.06) / 0.22f);
    const float shakeT = static_cast<float>(now_ - shakeAt_);
    float shake = 0.0f;
    if (shakeT >= 0.0f && shakeT < kWrongHoldSeconds) {
        const float rest = 1.0f - shakeT / kWrongHoldSeconds;
        shake = std::sin(shakeT * 36.0f) * 12.0f * s * rest * rest;
    }
    const float lift = (1.0f - enter) * 14.0f * s;

    // The answered question, with its answer, leaves upwards while the next fades in.
    const float swapT = static_cast<float>(now_ - swapAt_);
    if (swapT >= 0.0f && swapT < 0.11f && !swapExpression_.empty()) {
        const std::string line = swapExpression_ + " = " + swapAnswer_;
        const float lineWidth = TextWidth(fonts_.hero, size, line.c_str());
        const float rise = EaseOutCubic(swapT / 0.11f) * 30.0f * s;
        draw->AddText(fonts_.hero, size, ImVec2(centerX - lineWidth * 0.5f, heroTop - rise),
            Rgba(palette_.correct, 1.0f - swapT / 0.11f), line.c_str());
    }

    draw->AddText(fonts_.hero, size, ImVec2(heroLeft, heroTop + lift), Rgba(palette_.ink, enter),
        expression.c_str());

    ImVec4 tint = wrongHeld_ ? WithAlpha(palette_.wrong, 0.16f) : palette_.accentSoft;
    const float flashT = static_cast<float>(now_ - correctFlashAt_);
    if (flashT >= 0.0f && flashT < 0.32f) {
        tint = Mix(WithAlpha(palette_.correct, 0.22f), tint, flashT / 0.32f);
    }
    draw->AddRectFilled(ImVec2(slotMin.x + shake, slotMin.y + lift), ImVec2(slotMax.x + shake, slotMax.y + lift),
        Rgba(tint, enter), answerSize * 0.2f);

    // Answer field: ImGui owns the input logic, this view draws the text and
    // caret so the native one-pixel caret never shows.
    ImGui::SetCursorScreenPos(ImVec2(slotLeft + shake + padX, textTop + lift));
    ImGui::PushFont(fonts_.hero);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
    const ImVec4 clear(0.0f, 0.0f, 0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, clear);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, clear);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, clear);
    ImGui::PushStyleColor(ImGuiCol_Text, clear);
    ImGui::SetNextItemWidth(slotWidth - padX * 2.0f);
    if (focusAnswer_) {
        ImGui::SetKeyboardFocusHere();
        focusAnswer_ = false;
    }
    ImGui::InputText("##answer", answerBuffer_, sizeof(answerBuffer_),
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_CallbackCharFilter
            | ImGuiInputTextFlags_NoHorizontalScroll, InputCallback, this);
    answerId_ = ImGui::GetItemID();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    // Focus is taken back only when nothing else is being pressed: activating
    // the field while a button is held down would cancel that button's click.
    if (!active && !popupOpen_ && ImGui::GetActiveID() == 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        focusAnswer_ = true;
    }

    const int length = static_cast<int>(std::strlen(answerBuffer_));
    if (length != lastLength_) {
        lastLength_ = length;
        lastInputAt_ = now_;
    }
    const ImVec2 textOrigin(slotLeft + shake + padX, textTop + lift);
    draw->PushClipRect(ImVec2(slotMin.x + shake, slotMin.y + lift),
        ImVec2(slotMax.x + shake, slotMax.y + lift), true);
    draw->AddText(fonts_.hero, answerSize, textOrigin,
        Rgba(wrongHeld_ ? palette_.wrong : palette_.ink, wrongHeld_ ? 1.0f : enter), answerBuffer_);
    if (!wrongHeld_) {
        int cursor = length;
        if (const ImGuiInputTextState* state = ImGui::GetInputTextState(answerId_)) {
            cursor = std::clamp(state->GetCursorPos(), 0, length);
        }
        const float caretX = textOrigin.x + TextWidth(fonts_.hero, answerSize, answerBuffer_, cursor);
        caretX_ = caretX;
        // Soft blink; stays solid for half a second after the last change.
        const double sinceInput = now_ - lastInputAt_;
        float caretAlpha = 1.0f;
        if (sinceInput > 0.5) {
            const float phase = static_cast<float>(std::fmod(sinceInput, 1.06));
            caretAlpha = phase < 0.55f ? std::min(1.0f, phase / 0.12f)
                : std::max(0.0f, 1.0f - (phase - 0.55f) / 0.12f);
        }
        draw->AddRectFilled(ImVec2(caretX, answerBaseline - answerAscent * 0.92f + lift),
            ImVec2(caretX + 3.0f * s, answerBaseline + answerDescent * 0.25f + lift),
            Rgba(palette_.accent, enter * caretAlpha), 1.5f * s);
    }
    draw->PopClipRect();

    // Context line: what is being practised.
    const float bodySize = fonts_.body->FontSize;
    const float bodyLine = bodySize * 1.36f;
    const float contextTop = heroTop - 14.0f * s - bodyLine + lift;
    DrawCentered(draw, fonts_.body, bodySize, centerX, contextTop, Rgba(palette_.inkSoft, enter),
        cachedContext_.c_str());

    // Text effects: praise above, feedback below, level up at the top. They
    // step aside while the settings popup is open.
    if (!popupOpen_) {
        praise_.Draw(draw, now_, centerX, contextTop - 30.0f * s - fonts_.heading->FontSize * 0.62f);
        banner_.Draw(draw, now_, centerX, origin.y + layout.top + 30.0f * s);
        bannerSub_.Draw(draw, now_, centerX, origin.y + layout.top + 60.0f * s);
    }

    const float feedbackY = slotMax.y + 34.0f * s;
    if (feedback_.Visible(now_)) {
        feedback_.Draw(draw, now_, centerX, feedbackY);
    } else {
        const bool showHint = session_.answered() < 3 || now_ - lastInputAt_ > 8.0;
        hintAlpha_ += ((showHint ? 1.0f : 0.0f) - hintAlpha_) * std::min(1.0f, frameDelta_ * 6.0f);
        if (hintAlpha_ > 0.01f) {
            DrawCentered(draw, fonts_.body, bodySize, centerX, feedbackY - bodyLine * 0.5f,
                Rgba(palette_.muted, hintAlpha_),
                autoJudge_ ? Text(T_HintAuto) : Text(T_HintEnter));
        }
    }

    const bool enterPressed = enterRequested_;
    enterRequested_ = false;
    if (clearRequested_) {
        ClearAnswer();
        clearRequested_ = false;
    } else if (length > 0) {
        if (wrongHeld_) {
            if (enterPressed && std::string(answerBuffer_) != wrongSnapshot_) SubmitCurrentAnswer(false);
        } else {
            double value = 0.0;
            if (ParseAnswer(answerBuffer_, value)) {
                if (autoJudge_ && session_.IsCorrect(value)) {
                    SubmitCurrentAnswer(true);
                } else if (enterPressed) {
                    SubmitCurrentAnswer(false);
                } else if (autoJudge_ && FullLengthReached(question, answerBuffer_, value)) {
                    SubmitCurrentAnswer(true);
                }
            }
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left, origin.y + layout.bottom));
    ImGui::Dummy(ImVec2(layout.width, 1.0f));
}

// The small line above the question: subject, topic and difficulty.
std::string App::ContextLine(const Question& question) const {
    std::string text;
    if (question.subject == Subject::Arithmetic) {
        text += OperationName(question.operation);
    } else {
        text += SubjectName(question.subject);
        text += " ";
        text += Text(T_Dot);
        text += " ";
        text += TopicTitle(question.topic);
    }
    char tail[64];
    if (question.subject == Subject::Arithmetic && configuration_.digits > 0) {
        std::snprintf(tail, sizeof(tail), Text(T_ContextDigits), question.digits);
    } else {
        std::snprintf(tail, sizeof(tail), Text(T_ContextDifficulty), question.difficulty);
    }
    text += tail;
    return text;
}

void App::RenderFooter(const Layout& layout) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float captionSize = fonts_.caption->FontSize;
    const float y = origin.y + layout.bottom + 30.0f * s;
    float x = origin.x + layout.left;
    float right = origin.x + layout.left + layout.width;
    char buffer[64];

    const auto piece = [&](const char* text, const ImVec4& color, float size) {
        DrawText(draw, fonts_.caption, size, ImVec2(x, y - (size - captionSize) * 0.5f), Rgba(color), text);
        x += TextWidth(fonts_.caption, size, text) + 8.0f * s;
    };
    const auto rightPiece = [&](const char* text, const ImVec4& color) {
        const float width = TextWidth(fonts_.caption, captionSize, text);
        right -= width;
        DrawText(draw, fonts_.caption, captionSize, ImVec2(right, y), Rgba(color), text);
        right -= 8.0f * s;
    };

    std::snprintf(buffer, sizeof(buffer), Text(T_FooterToday), todayBase_ + session_.answered());
    piece(buffer, palette_.inkSoft, captionSize);
    piece(Text(T_Dot), palette_.faint, captionSize);
    const float pulseT = static_cast<float>(now_ - streakPulseAt_);
    const float pulse = pulseT >= 0.0f && pulseT < 0.26f
        ? 1.0f + 0.22f * std::sin(3.14159f * pulseT / 0.26f) : 1.0f;
    std::snprintf(buffer, sizeof(buffer), Text(T_FooterStreak), session_.streak());
    piece(buffer, session_.streak() >= 2 ? palette_.accent : palette_.muted, captionSize * pulse);

    const LevelInfo& level = level_;
    if (level.level >= 1000) {
        std::snprintf(buffer, sizeof(buffer), Text(T_FooterMaxLevel));
    } else {
        std::snprintf(buffer, sizeof(buffer), Text(T_FooterToNext), level.nextLevelXp - profile_.totalXp);
    }
    rightPiece(buffer, palette_.muted);
    const int days = ActiveDays();
    if (days >= 2) {
        rightPiece(Text(T_Dot), palette_.faint);
        std::snprintf(buffer, sizeof(buffer), Text(T_DayStreak), days);
        rightPiece(buffer, palette_.inkSoft);
    }
}

App::HeroMetrics App::MeasureHero(const std::string& expression, const std::string& answer) const {
    HeroMetrics metrics;
    const float answerSize = kAnswerSize * uiScale_;
    metrics.expressionWidth = TextWidth(fonts_.hero, kHeroSize * uiScale_, expression.c_str());
    metrics.padX = answerSize * 0.34f;
    metrics.padY = answerSize * 0.16f;
    // Room for at least two digits, however short the answer is.
    const float answerWidth = std::max(TextWidth(fonts_.hero, answerSize, answer.c_str()),
        TextWidth(fonts_.hero, answerSize, "00"));
    metrics.slotWidth = answerWidth + metrics.padX * 2.0f;
    return metrics;
}

// Days with practice so far. It never resets: a missed day costs nothing.
int App::ActiveDays() const {
    return totalDaysBase_ + (totalDaysBase_ == 0 && session_.answered() > 0 ? 1 : 0);
}

void App::ClearAnswer() {
    answerBuffer_[0] = '\0';
    if (answerId_ != 0) {
        if (ImGuiInputTextState* state = ImGui::GetInputTextState(answerId_)) {
            state->ReloadUserBufAndMoveToEnd();
        }
    }
}

bool App::FullLengthReached(const Question& question, const char* text, double value) const {
    if (question.exact) {
        return std::strlen(text) >= static_cast<std::size_t>(DigitCount(std::llround(question.answer)));
    }
    const char* point = std::strchr(text, '.');
    if (point == nullptr) return false;
    const int decimals = static_cast<int>(std::strlen(point + 1));
    if (decimals < 1) return false;
    // Typing more digits moves the value by less than one unit of the last place.
    return std::fabs(value - question.answer) - std::pow(10.0, -decimals) > AnswerTolerance(question.answer);
}

void App::SubmitCurrentAnswer(bool autoJudged) {
    const Question& question = session_.currentQuestion();
    double given = 0.0;
    if (!ParseAnswer(answerBuffer_, given)) return;
    const double elapsed = questionElapsed_;
    const int levelBefore = GetLevelInfo(profile_.totalXp).level;
    const int difficultyBefore = question.difficulty;
    const int recordBefore = profile_.bestStreak;
    const std::string expression = question.Expression();

    lastResult_ = session_.SubmitAnswer(given, elapsed);
    const bool correct = lastResult_.correct;
    Attempt attempt = session_.lastAttempt();
    attempt.eventId = ++attemptEventId_;

    RetryPendingAttempts();
    if (database_.SaveAttempt(attempt, lastResult_.xpDelta, session_.streak())) {
        ++savedAttempts_;
        profile_ = database_.LoadProfile();
    } else {
        pendingAttempts_.push_back(attempt);
        profile_.totalXp = std::max(0, profile_.totalXp + lastResult_.xpDelta);
        profile_.bestStreak = std::max(profile_.bestStreak, session_.streak());
        ShowToast(Text(T_SaveFailed), 6.0);
    }
    const int levelAfter = GetLevelInfo(profile_.totalXp).level;

    questionElapsed_ = 0.0;
    lastInputAt_ = now_;
    const float s = uiScale_;
    const float bodySize = fonts_.body->FontSize;
    const float headingSize = fonts_.heading->FontSize;
    const float displaySize = fonts_.display->FontSize;

    if (correct) {
        swapExpression_ = expression;
        swapAnswer_ = answerBuffer_;
        swapAt_ = now_;
        correctFlashAt_ = now_;
        session_.Advance();
        questionShownAt_ = now_;
        streakPulseAt_ = now_;
        questionCacheValid_ = false;
        if (session_.answered() % 10 == 0) SaveSkills();
        if (autoJudged) {
            ignoreDigitsUntil_ = now_ + kGuardSeconds;
            ignoreDigitFrames_ = 2;
        }
        ClearAnswer();

        char number[32];
        std::snprintf(number, sizeof(number), "+%d", lastResult_.xpGained);
        std::vector<FxSegment> line;
        line.push_back({ number, fonts_.display, displaySize, palette_.correct });
        if (attempt.firstTry) {
            char seconds[48];
            std::snprintf(seconds, sizeof(seconds), Text(T_FeedbackSeconds), elapsed);
            line.push_back({ seconds, fonts_.body, bodySize, palette_.muted });
        }
        feedback_.Show(std::move(line), now_, 0.16f, 0.5f, 0.25f, 10.0f * s, 0.03f, false);

        const int streak = session_.streak();
        const int nextDifficulty = session_.currentQuestion().difficulty;
        std::vector<FxSegment> praise;
        char count[32];
        if (recordBefore > 0 && streak > recordBefore && streak >= 5) {
            std::snprintf(count, sizeof(count), Text(T_NewRecord), streak);
            praise.push_back({ count, fonts_.heading, headingSize, palette_.gold });
        } else if (IsStreakMilestone(streak)) {
            std::snprintf(count, sizeof(count), "%d", streak);
            praise.push_back({ Text(T_StreakPrefix), fonts_.heading, headingSize, palette_.ink });
            praise.push_back({ count, fonts_.display, displaySize, palette_.accent });
            praise.push_back({ u8"  ", fonts_.heading, headingSize, palette_.accent });
            praise.push_back({ StreakWord(streak), fonts_.heading, headingSize, palette_.accent });
        } else if (session_.IsReplay()) {
            // A returning question needs no comment.
        } else if (nextDifficulty > difficultyBefore) {
            std::snprintf(count, sizeof(count), "%d", nextDifficulty);
            praise.push_back({ Text(T_LevelPrefix), fonts_.body, bodySize, palette_.muted });
            praise.push_back({ count, fonts_.display, displaySize, palette_.accent });
            praise.push_back({ Text(T_ArrowUp), fonts_.body, bodySize, palette_.accent });
        } else if (nextDifficulty < difficultyBefore) {
            std::snprintf(count, sizeof(count), "%d", nextDifficulty);
            praise.push_back({ Text(T_LevelPrefix), fonts_.body, bodySize, palette_.muted });
            praise.push_back({ count, fonts_.display, displaySize, palette_.muted });
            praise.push_back({ Text(T_ArrowDown), fonts_.body, bodySize, palette_.muted });
        }
        if (!praise.empty()) praise_.Show(std::move(praise), now_, 0.2f, 1.0f, 0.3f, 8.0f * s, 0.0f, true);

        if (levelAfter > levelBefore) {
            char levelText[32];
            std::snprintf(levelText, sizeof(levelText), "Lv.%d", levelAfter);
            const bool milestone = levelAfter % 5 == 0;
            banner_.Show({ { Text(T_LevelUp), fonts_.body, bodySize, palette_.gold },
                { u8"  ", fonts_.body, bodySize, palette_.gold },
                { levelText, fonts_.display, displaySize, palette_.gold },
                { u8"  ", fonts_.heading, headingSize, palette_.ink },
                { EvolutionName(levelAfter), fonts_.heading, headingSize, palette_.ink } },
                now_, 0.2f, milestone ? 2.8f : 1.8f, 0.4f, 10.0f * s, 0.045f, milestone);
            levelFlashAt_ = now_;
            xpFractionShown_ = GetLevelInfo(profile_.totalXp).Fraction();
        }
    } else {
        // Keep the wrong answer on screen while it shakes, then clear it if
        // the user has not started correcting it.
        wrongHeld_ = true;
        wrongSnapshot_ = answerBuffer_;
        wrongClearAt_ = now_ + kWrongHoldSeconds;
        shakeAt_ = now_;
        feedback_.Show({ { Text(T_TryAgain), fonts_.body, bodySize, palette_.wrong } },
            now_, 0.08f, 0.5f, 0.2f, 6.0f * s, 0.0f, false);
    }
}

void App::SaveActiveSession() {
    if (savedAttempts_ <= 0) return;
    SessionSummary summary = session_.Summary(SteadySeconds() - sessionStartedAt_);
    summary.answered = savedAttempts_;
    summary.attempts.clear();
    database_.FinishSession(summary);
}

void App::RetryPendingAttempts() {
    while (!pendingAttempts_.empty()) {
        const Attempt& attempt = pendingAttempts_.front();
        if (!database_.SaveAttempt(attempt, attempt.xpDelta, session_.streak())) return;
        pendingAttempts_.erase(pendingAttempts_.begin());
        ++savedAttempts_;
        profile_ = database_.LoadProfile();
    }
}

void App::RefreshStatistics() {
    statistics_ = database_.LoadStatistics();
    advice_ = BuildAdvice();
}

void App::RefreshHistory() {
    history_ = database_.LoadRecentAttempts(1000, historyRange_ == 1 ? 7 : historyRange_ == 2 ? 30 : 0);
    for (AttemptRecord& record : history_) {
        record.displayTime = ShortTime(record.createdAt);
        const std::string expression = record.storedExpression.empty()
            ? record.question.Expression() : record.storedExpression;
        record.displayExpression = expression + " = " + record.question.AnswerText();
    }
    statistics_ = database_.LoadStatistics();
    advice_ = BuildAdvice();
}

void App::Navigate(Page page) {
    if (page == page_) return;
    page_ = page;
    if (page == Page::Practice) {
        focusAnswer_ = true;
    } else if (page == Page::Statistics) {
        RefreshStatistics();
    } else {
        RefreshHistory();
    }
}

void App::SetSubject(Subject subject, int topic) {
    configuration_.subject = subject;
    configuration_.topic = topic;
    session_.SetSubject(subject, topic);
    database_.SetProfileSetting("subject", static_cast<int>(subject));
    database_.SetProfileSetting("topic", topic);
}

void App::SetOperation(Operation operation) {
    SetSubject(Subject::Arithmetic, static_cast<int>(operation));
}

void App::SaveSkills() {
    for (int index = 1; index <= kSubjectCount; ++index) {
        const auto subject = static_cast<Subject>(index);
        database_.SetProfileSetting("skill." + std::to_string(index),
            static_cast<int>(std::lround(session_.Skill(subject) * 100.0)));
    }
}

// Starts a fresh session with what the player had chosen; used when the
// account changes.
void App::RestartSession() {
    std::array<double, kSubjectCount + 1> skills{};
    for (int index = 1; index <= kSubjectCount; ++index) {
        skills[index] = session_.Skill(static_cast<Subject>(index));
    }
    SaveActiveSession();
    session_.Start(configuration_);
    for (int index = 1; index <= kSubjectCount; ++index) {
        session_.SetSkill(static_cast<Subject>(index), skills[index]);
    }
    session_.EnableReplay(replayEnabled_);
    if (replayEnabled_) session_.SeedReplay(database_.LoadReviewQuestions(10));
    wrongHeld_ = false;
    ClearAnswer();
    savedAttempts_ = 0;
    sessionStartedAt_ = now_;
    questionElapsed_ = 0.0;
    questionShownAt_ = now_;
    questionCacheValid_ = false;
}

void App::SetReplay(bool enabled) {
    replayEnabled_ = enabled;
    session_.EnableReplay(enabled);
    database_.SetProfileSetting("replay", enabled ? 1 : 0);
}

void App::SetDifficulty(int difficulty) {
    configuration_.difficulty = std::clamp(difficulty, 1, kMaxDifficulty);
    configuration_.digits = 0;
    configuration_.mode = TrainingMode::Fixed;
    session_.SetDifficulty(configuration_.difficulty);
    database_.SetProfileSetting("difficulty", configuration_.difficulty);
    database_.SetProfileSetting("digits", 0);
    database_.SetProfileSetting("adaptive", 0);
}

void App::SetDigits(int digits) {
    configuration_.digits = std::clamp(digits, 0, kMaxDigits);
    if (configuration_.digits > 0) configuration_.mode = TrainingMode::Fixed;
    session_.SetDigits(configuration_.digits);
    configuration_.difficulty = session_.settings().difficulty;
    database_.SetProfileSetting("digits", configuration_.digits);
    database_.SetProfileSetting("difficulty", configuration_.difficulty);
    if (configuration_.digits > 0) database_.SetProfileSetting("adaptive", 0);
}

void App::SetAdaptive(bool enabled) {
    configuration_.mode = enabled ? TrainingMode::Continuous : TrainingMode::Fixed;
    if (enabled) {
        configuration_.digits = 0;
        session_.EnableAdaptive();
    } else {
        session_.SetDifficulty(configuration_.difficulty);
    }
    database_.SetProfileSetting("digits", configuration_.digits);
    database_.SetProfileSetting("adaptive", enabled ? 1 : 0);
}

void App::SetAutoJudge(bool enabled) {
    autoJudge_ = enabled;
    database_.SetProfileSetting("auto_judge", enabled ? 1 : 0);
}

void App::SetDark(bool enabled) {
    dark_ = enabled;
    ApplyPalette();
    database_.SetSetting("dark", dark_ ? 1 : 0);
}

void App::ApplyPalette() {
    palette_ = dark_ ? MakeDarkPalette() : MakeLightPalette();
    ApplyAccent(palette_, accent_, dark_);
    ApplyTheme(palette_, uiScale_);
}

// The colour is a keepsake of the level it unlocks at; it never gates content.
void App::SetAccent(int index) {
    index = std::clamp(index, 0, kAccentCount - 1);
    if (level_.level < AccentUnlockLevel(index)) {
        char message[64];
        std::snprintf(message, sizeof(message), Text(T_UnlocksAtLevel), AccentUnlockLevel(index));
        ShowToast(message, 2.5);
        return;
    }
    accent_ = index;
    ApplyPalette();
    database_.SetSetting("accent", accent_);
}

void App::SetLanguage(Language language) {
    smm::SetLanguage(language);
    database_.SetSetting("language", static_cast<int>(language));
    // Words already on screen keep the old language; they would read as a
    // leftover, so they are dropped.
    feedback_.Clear();
    praise_.Clear();
    banner_.Clear();
    bannerSub_.Clear();
    toast_.clear();
}

void App::ShowToast(const std::string& message, double seconds) {
    toast_ = message;
    toastUntil_ = now_ + seconds;
}

void App::RenderToast(const Layout& layout) {
    if (toast_.empty() || now_ >= toastUntil_) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float size = fonts_.body->FontSize;
    const float boxWidth = TextWidth(fonts_.body, size, toast_.c_str()) + 36.0f * s;
    const float boxHeight = size * 1.36f + 18.0f * s;
    const float x = origin.x + layout.left + layout.width * 0.5f - boxWidth * 0.5f;
    const float y = origin.y + layout.bottom - boxHeight - 12.0f * s;
    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + boxWidth, y + boxHeight), Rgba(palette_.wrong), boxHeight * 0.5f);
    DrawText(draw, fonts_.body, size, ImVec2(x + 18.0f * s, y + 9.0f * s), Rgba(palette_.onAccent), toast_.c_str());
}

// "动能", "加法", or "物理 · 动能" for a topic of another subject.
std::string App::TopicLabel(Subject subject, int topic) {
    if (subject == Subject::Arithmetic || topic < 100) {
        return OperationName(static_cast<Operation>(topic));
    }
    return std::string(SubjectName(subject)) + " " + Text(T_Dot) + " " + TopicTitle(topic);
}

std::vector<std::string> App::BuildAdvice() const {
    std::vector<std::string> lines;
    const TopicStat* weakest = nullptr;
    const TopicStat* slowest = nullptr;
    const TopicStat* fastest = nullptr;
    double weakestAccuracy = 1.0;
    for (const TopicStat& stat : statistics_.topics) {
        if (stat.firstTry >= 10) {
            const double accuracy = static_cast<double>(stat.firstTryCorrect) / stat.firstTry;
            if (accuracy < 0.9 && accuracy < weakestAccuracy) {
                weakest = &stat;
                weakestAccuracy = accuracy;
            }
        }
        if (stat.samples >= 10 && stat.recentSamples >= 5) {
            if (stat.speedChange > 0.05 && (!slowest || stat.speedChange > slowest->speedChange)) slowest = &stat;
            if (stat.speedChange < -0.05 && (!fastest || stat.speedChange < fastest->speedChange)) fastest = &stat;
        }
    }
    char text[160];
    if (weakest) {
        std::snprintf(text, sizeof(text), Text(T_AdviceWeakest),
            TopicLabel(weakest->subject, weakest->topic).c_str(), weakest->difficulty, weakestAccuracy * 100.0);
        lines.push_back(text);
    }
    if (slowest) {
        std::snprintf(text, sizeof(text), Text(T_AdviceSlower),
            TopicLabel(slowest->subject, slowest->topic).c_str(), slowest->difficulty, slowest->speedChange * 100.0);
        lines.push_back(text);
    } else if (fastest) {
        std::snprintf(text, sizeof(text), Text(T_AdviceFaster),
            TopicLabel(fastest->subject, fastest->topic).c_str(), fastest->difficulty, -fastest->speedChange * 100.0);
        lines.push_back(text);
    }
    if (lines.empty()) {
        lines.push_back(Text(T_AdviceNone));
    }
    return lines;
}

void App::RenderStatistics(const Layout& layout) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const ImVec2 padding = ImGui::GetStyle().WindowPadding;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left - padding.x, origin.y + layout.top - padding.y));
    // Child windows ignore WindowPadding unless this flag is set; without it
    // the page text sits flush against the left edge.
    ImGui::BeginChild("MainContent",
        ImVec2(layout.width + padding.x * 2.0f, ImGui::GetWindowHeight() - layout.top + padding.y),
        ImGuiChildFlags_AlwaysUseWindowPadding);
    const float width = ImGui::GetContentRegionAvail().x;

    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(Text(T_StatsTitle));
    ImGui::PopFont();
    ImGui::TextDisabled("%s", Text(T_StatsNote));
    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

    struct Tile {
        const char* label;
        char value[48];
        char sub[64];
        char sub2[64];
    };
    Tile tiles[4]{};
    tiles[0].label = Text(T_TotalAnswered);
    std::snprintf(tiles[0].value, sizeof(tiles[0].value), "%d", statistics_.totalAnswered);
    std::snprintf(tiles[0].sub, sizeof(tiles[0].sub), Text(T_FooterToday), statistics_.todayAnswered);
    tiles[1].label = Text(T_FirstTryRate);
    if (statistics_.firstSubmissions > 0) {
        std::snprintf(tiles[1].value, sizeof(tiles[1].value), "%.0f%%",
            100.0 * statistics_.firstTryCorrect / statistics_.firstSubmissions);
    } else {
        std::snprintf(tiles[1].value, sizeof(tiles[1].value), Text(T_Dash));
    }
    std::snprintf(tiles[1].sub, sizeof(tiles[1].sub), Text(T_FirstTryCount),
        statistics_.firstTryCorrect, statistics_.firstSubmissions);
    tiles[2].label = Text(T_MedianTime);
    if (statistics_.medianSamples > 0) {
        std::snprintf(tiles[2].value, sizeof(tiles[2].value), Text(T_Seconds), statistics_.averageSeconds);
    } else {
        std::snprintf(tiles[2].value, sizeof(tiles[2].value), Text(T_Dash));
    }
    std::snprintf(tiles[2].sub, sizeof(tiles[2].sub), Text(T_RecentFirstTry), statistics_.medianSamples);
    tiles[3].label = Text(T_BestStreak);
    std::snprintf(tiles[3].value, sizeof(tiles[3].value), "%d", statistics_.bestStreak);
    if (statistics_.totalDays > 0) {
        std::snprintf(tiles[3].sub, sizeof(tiles[3].sub), Text(T_DayStreak), statistics_.totalDays);
        if (statistics_.longestStreak > 1) {
            std::snprintf(tiles[3].sub2, sizeof(tiles[3].sub2), Text(T_LongestStreak),
                statistics_.longestStreak);
        }
    } else {
        std::snprintf(tiles[3].sub, sizeof(tiles[3].sub), Text(T_FirstDay));
    }

    const float tileGap = 14.0f * s;
    const float tileWidth = (width - tileGap * 3.0f) / 4.0f;
    const float tileHeight = 146.0f * s;
    const ImVec2 cardPadding(26.0f * s, 21.0f * s);
    for (int index = 0; index < 4; ++index) {
        if (index > 0) ImGui::SameLine(0.0f, tileGap);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette_.surface);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, cardPadding);
        ImGui::BeginChild(tiles[index].label, ImVec2(tileWidth, tileHeight),
            ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImGui::TextDisabled("%s", tiles[index].label);
        ImGui::PushFont(fonts_.heading);
        ImGui::TextUnformatted(tiles[index].value);
        ImGui::PopFont();
        ImGui::TextDisabled("%s", tiles[index].sub);
        if (tiles[index].sub2[0] != '\0') ImGui::TextDisabled("%s", tiles[index].sub2);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    // Last seven days: one bar per day, the median first-try time underneath.
    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette_.surface);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, cardPadding);
    ImGui::BeginChild("WeekChart", ImVec2(width, 220.0f * s),
        ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::TextUnformatted(Text(T_Last7));
    ImGui::TextDisabled("%s", Text(T_ChartNote));
    const ImVec2 plot = ImGui::GetCursorScreenPos();
    const float plotWidth = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(plotWidth, 1.0f));
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float captionSize = fonts_.caption->FontSize;
        const float labelHeight = captionSize * 1.36f;
        const float barMax = 72.0f * s;
        const float topY = plot.y + labelHeight;
        const float floorY = topY + barMax + 6.0f * s;
        int peak = 1;
        for (const DailyStat& day : statistics_.week) peak = std::max(peak, day.answered);
        const float column = plotWidth / 7.0f;
        const float barWidth = std::min(38.0f * s, column * 0.5f);
        draw->AddLine(ImVec2(plot.x, topY), ImVec2(plot.x + plotWidth, topY), Rgba(palette_.hairline), 1.0f);
        draw->AddLine(ImVec2(plot.x, floorY), ImVec2(plot.x + plotWidth, floorY), Rgba(palette_.hairline), 1.0f);
        for (std::size_t index = 0; index < statistics_.week.size() && index < 7; ++index) {
            const DailyStat& day = statistics_.week[index];
            const float center = plot.x + column * (static_cast<float>(index) + 0.5f);
            const bool today = index + 1 == statistics_.week.size();
            if (day.answered > 0) {
                const float barHeight = std::max(3.0f * s, barMax * day.answered / peak);
                draw->AddRectFilled(ImVec2(center - barWidth * 0.5f, floorY - barHeight),
                    ImVec2(center + barWidth * 0.5f, floorY),
                    Rgba(today ? palette_.accent : WithAlpha(palette_.accent, 0.42f)),
                    5.0f * s, ImDrawFlags_RoundCornersTop);
                char count[16];
                std::snprintf(count, sizeof(count), "%d", day.answered);
                DrawCentered(draw, fonts_.caption, captionSize, center, floorY - barHeight - labelHeight,
                    Rgba(palette_.inkSoft), count);
            }
            DrawCentered(draw, fonts_.caption, captionSize, center, floorY + 6.0f * s,
                Rgba(today ? palette_.inkSoft : palette_.muted), day.day.c_str());
            if (day.firstTryCorrect > 0) {
                char seconds[24];
                std::snprintf(seconds, sizeof(seconds), "%.1fs", day.medianSeconds);
                DrawCentered(draw, fonts_.caption, captionSize, center, floorY + 6.0f * s + labelHeight,
                    Rgba(palette_.faint), seconds);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // Speed by subject, topic and difficulty.
    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
    ImGui::TextUnformatted(Text(T_SkillTitle));
    ImGui::TextDisabled("%s", Text(T_SkillNote));
    if (statistics_.topics.empty()) {
        ImGui::TextDisabled("%s", Text(T_SkillEmpty));
    } else {
        double slowest = 0.1;
        for (const TopicStat& stat : statistics_.topics) {
            if (stat.recentSamples > 0) slowest = std::max(slowest, stat.recentMedianSeconds);
        }
        if (ImGui::BeginTable("Skills", 7, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn(Text(T_Topic));
            ImGui::TableSetupColumn(Text(T_Level));
            ImGui::TableSetupColumn(Text(T_StatCount));
            ImGui::TableSetupColumn(Text(T_FirstTryRate));
            ImGui::TableSetupColumn(Text(T_HistoryMedian));
            ImGui::TableSetupColumn(Text(T_RecentMedian));
            ImGui::TableSetupColumn(Text(T_Trend));
            ImGui::TableHeadersRow();
            for (const TopicStat& stat : statistics_.topics) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(TopicLabel(stat.subject, stat.topic).c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d", stat.difficulty);
                ImGui::TableNextColumn(); ImGui::Text("%d", stat.answered);
                ImGui::TableNextColumn();
                if (stat.firstTry > 0) ImGui::Text("%.0f%%", 100.0 * stat.firstTryCorrect / stat.firstTry);
                else ImGui::TextDisabled("%s", Text(T_Dash));
                ImGui::TableNextColumn();
                if (stat.samples > 0) ImGui::Text(Text(T_Seconds), stat.medianSeconds);
                else ImGui::TextDisabled("%s", Text(T_Dash));
                ImGui::TableNextColumn();
                if (stat.recentSamples > 0) {
                    ImGui::Text(Text(T_Seconds), stat.recentMedianSeconds);
                    // A bar makes the slowest specialisations obvious at a glance.
                    const float barWidth = std::min(ImGui::GetContentRegionAvail().x, 96.0f * s);
                    const ImVec2 bar = ImGui::GetCursorScreenPos();
                    const float barHeight = 4.0f * s;
                    const float filled = barWidth * static_cast<float>(
                        std::min(1.0, stat.recentMedianSeconds / slowest));
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    draw->AddRectFilled(bar, ImVec2(bar.x + barWidth, bar.y + barHeight),
                        Rgba(palette_.hairline), barHeight * 0.5f);
                    draw->AddRectFilled(bar, ImVec2(bar.x + filled, bar.y + barHeight),
                        Rgba(palette_.accent, 0.75f), barHeight * 0.5f);
                    ImGui::Dummy(ImVec2(barWidth, barHeight));
                } else {
                    ImGui::TextDisabled("%s", Text(T_Dash));
                }
                ImGui::TableNextColumn();
                if (stat.samples >= 10 && stat.recentSamples >= 5) {
                    if (stat.speedChange <= -0.03) {
                        ImGui::TextColored(palette_.correct, Text(T_TrendFaster), -stat.speedChange * 100.0);
                    } else if (stat.speedChange >= 0.03) {
                        ImGui::TextColored(palette_.wrong, Text(T_TrendSlower), stat.speedChange * 100.0);
                    } else {
                        ImGui::TextDisabled("%s", Text(T_Steady));
                    }
                } else {
                    ImGui::TextDisabled("%s", Text(T_Collecting));
                }
            }
            ImGui::EndTable();
        }
    }

    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette_.surface);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, cardPadding);
    ImGui::BeginChild("Advice", ImVec2(width, (66.0f + 30.0f * advice_.size()) * s),
        ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::TextUnformatted(Text(T_AdviceTitle));
    for (const std::string& line : advice_) ImGui::TextColored(palette_.inkSoft, "%s", line.c_str());
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::EndChild();
}

void App::RenderHistory(const Layout& layout) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const ImVec2 padding = ImGui::GetStyle().WindowPadding;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left - padding.x, origin.y + layout.top - padding.y));
    // Child windows ignore WindowPadding unless this flag is set; without it
    // the page text sits flush against the left edge.
    ImGui::BeginChild("MainContent",
        ImVec2(layout.width + padding.x * 2.0f, ImGui::GetWindowHeight() - layout.top + padding.y),
        ImGuiChildFlags_AlwaysUseWindowPadding);
    const float width = ImGui::GetContentRegionAvail().x;

    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(Text(T_HistoryTitle));
    ImGui::PopFont();
    ImGui::TextDisabled("%s", Text(T_HistoryNote));

    // Filters: subject, a topic of that subject, result and time range.
    std::vector<const char*> subjects;
    subjects.push_back(Text(T_AllTopics));
    for (int index = 1; index <= kSubjectCount; ++index) {
        subjects.push_back(SubjectName(static_cast<Subject>(index)));
    }
    std::vector<const char*> topics;
    std::vector<int> topicIds;
    topics.push_back(Text(T_AllTopics));
    topicIds.push_back(0);
    if (historySubject_ <= 1) {
        for (int index = 1; index <= kOperationCount; ++index) {
            topics.push_back(OperationName(static_cast<Operation>(index)));
            topicIds.push_back(index);
        }
    } else {
        const auto subject = static_cast<Subject>(historySubject_);
        const int first = FirstTopicOf(subject);
        for (int index = 0; index < TopicsInSubject(subject); ++index) {
            topics.push_back(Text(Topic(first + index).title));
            topicIds.push_back(Topic(first + index).id);
        }
    }
    if (historyTopic_ >= static_cast<int>(topicIds.size())) historyTopic_ = 0;
    const char* const results[] = { Text(T_AllResults), Text(T_Correct), Text(T_Wrong) };
    const char* const ranges[] = { Text(T_AllTime), Text(T_Last7), Text(T_Last30) };

    ImGui::SetNextItemWidth(130.0f * s);
    if (ImGui::Combo("##historySubject", &historySubject_, subjects.data(),
        static_cast<int>(subjects.size()))) {
        historyTopic_ = 0;
        RefreshHistory();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f * s);
    if (ImGui::Combo("##historyTopic", &historyTopic_, topics.data(), static_cast<int>(topics.size()))) {
        RefreshHistory();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f * s);
    if (ImGui::Combo("##historyResult", &historyResult_, results, 3)) RefreshHistory();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.0f * s);
    if (ImGui::Combo("##historyRange", &historyRange_, ranges, 3)) RefreshHistory();
    const auto matches = [&](const AttemptRecord& record) {
        if (historySubject_ > 0 && static_cast<int>(record.question.subject) != historySubject_) return false;
        if (historyTopic_ > 0 && record.question.topic != topicIds[historyTopic_]) return false;
        if (historyResult_ == 1 && !record.correct) return false;
        if (historyResult_ == 2 && record.correct) return false;
        return true;
    };
    int visible = 0;
    for (const AttemptRecord& record : history_) {
        if (matches(record)) ++visible;
    }
    ImGui::TextDisabled(Text(T_HistoryCount), visible);

    const float tableHeight = std::max(220.0f * s, ImGui::GetContentRegionAvail().y * 0.55f);
    if (ImGui::BeginTable("Attempts", 8, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg
        | ImGuiTableFlags_ScrollY, ImVec2(width, tableHeight))) {
        ImGui::TableSetupColumn(Text(T_Time));
        ImGui::TableSetupColumn(Text(T_Question));
        ImGui::TableSetupColumn(Text(T_Topic));
        ImGui::TableSetupColumn(Text(T_YourAnswer));
        ImGui::TableSetupColumn(Text(T_Result));
        ImGui::TableSetupColumn(Text(T_FirstTry));
        ImGui::TableSetupColumn(Text(T_Elapsed));
        ImGui::TableSetupColumn(Text(T_Xp));
        ImGui::TableHeadersRow();
        int displayed = 0;
        for (const AttemptRecord& record : history_) {
            if (!matches(record)) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(record.displayTime.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(record.displayExpression.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(TopicLabel(record.question.subject, record.question.topic).c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(NumberText(record.givenAnswer).c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(record.correct ? palette_.correct : palette_.wrong, "%s",
                record.correct ? Text(T_Correct) : Text(T_Wrong));
            ImGui::TableNextColumn(); ImGui::Text("%s", record.firstTry ? Text(T_Yes) : Text(T_No));
            ImGui::TableNextColumn(); ImGui::Text(Text(T_Seconds), record.elapsedSeconds);
            ImGui::TableNextColumn(); ImGui::Text("%+d", record.xpEarned);
            if (++displayed >= 200) break;
        }
        ImGui::EndTable();
    }

    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
    ImGui::TextUnformatted(Text(T_SessionsTitle));
    if (statistics_.recentSessions.empty()) {
        ImGui::TextDisabled("%s", Text(T_SessionsEmpty));
    }
    if (ImGui::BeginTable("Sessions", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn(Text(T_StartTime));
        ImGui::TableSetupColumn(Text(T_SubmittedCorrect));
        ImGui::TableSetupColumn(Text(T_Duration));
        ImGui::TableSetupColumn(Text(T_Xp));
        ImGui::TableSetupColumn(Text(T_Mode));
        ImGui::TableHeadersRow();
        for (const SessionRecord& session : statistics_.recentSessions) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(ShortTime(session.startedAt).c_str());
            ImGui::TableNextColumn(); ImGui::Text("%d / %d", session.answered, session.correct);
            ImGui::TableNextColumn(); ImGui::Text(Text(T_SecondsWhole), session.durationSeconds);
            ImGui::TableNextColumn(); ImGui::Text("%+d", session.xpEarned);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(ModeName(session.mode));
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

} // namespace smm
