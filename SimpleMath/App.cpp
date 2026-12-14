#include "App.h"

#include "Strings.h"

#include <SDL3/SDL.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <random>

namespace smm {
namespace {

constexpr const char* kRootWindow = "SimpleMathRoot";
constexpr float kHeaderHeight = 64.0f;
constexpr float kFooterHeight = 76.0f;
constexpr float kHeroSize = 72.0f;
constexpr float kHeroMinSize = 34.0f;
constexpr float kAnswerSize = 54.0f;
// Space between the bottom of the question's line and the answer box.
constexpr float kHeroGap = 18.0f;
constexpr float kWrongHoldSeconds = 0.38f;
// The answered question leaves upwards and is gone before the next one fades
// in, so two big numbers are never drawn on top of each other.
constexpr float kSwapOutSeconds = 0.10f;
constexpr float kEnterDelay = 0.09f;
constexpr float kEnterSeconds = 0.18f;
constexpr float kLevelFlashSeconds = 0.9f;
constexpr float kLevelHoldSeconds = 0.25f; // the bar stays full this long after a level up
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

bool Contains(const std::vector<int>& values, int value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

// Small print, wrapped at `rightX` (an x relative to the window).
void WrappedText(const char* text, float rightX) {
    ImGui::PushTextWrapPos(rightX);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
}

// The topics chosen for a subject are remembered as a bit mask: bit i is the
// i-th topic of the subject (for arithmetic, the i-th operation).
std::vector<int> TopicsOfMask(Subject subject, int mask) {
    std::vector<int> topics;
    if (subject == Subject::Arithmetic) {
        for (int operation = 1; operation <= kOperationCount; ++operation) {
            if (mask & (1 << (operation - 1))) topics.push_back(operation);
        }
        return topics;
    }
    const int first = FirstTopicOf(subject);
    for (int index = 0; first >= 0 && index < TopicsInSubject(subject); ++index) {
        if (mask & (1 << index)) topics.push_back(Topic(first + index).id);
    }
    return topics;
}

int MaskOfTopics(Subject subject, const std::vector<int>& topics) {
    int mask = 0;
    if (subject == Subject::Arithmetic) {
        for (int id : topics) {
            if (id >= 1 && id <= kOperationCount) mask |= 1 << (id - 1);
        }
        return mask;
    }
    const int first = FirstTopicOf(subject);
    for (int id : topics) {
        for (int index = 0; first >= 0 && index < TopicsInSubject(subject); ++index) {
            if (Topic(first + index).id == id) mask |= 1 << index;
        }
    }
    return mask;
}

// How many topics a subject offers to choose from.
int TopicChoiceCount(Subject subject) {
    if (subject == Subject::Arithmetic) return kOperationCount;
    return subject == Subject::Mixed ? 0 : TopicsInSubject(subject);
}

std::string TopicSettingKey(Subject subject) {
    return subject == Subject::Arithmetic ? "ops" : "topics." + std::to_string(static_cast<int>(subject));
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
    databasePath_ = databasePath;
    // Until the stored choice is known, names are made in the system language.
    smm::SetLanguage(DetectSystemLanguage());
    // An account only tells apart who uses this computer, so the first one is
    // simply "me" until somebody gives it a name.
    if (!database_.Open(databasePath, Text(T_DefaultAccountName))) return false;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    uiScale_ = std::max(1.0f, displayScale);
    // No stored choice means "follow the system".
    const int storedLanguage = database_.GetSetting("language", -1);
    SetLanguage(storedLanguage < 0 ? DetectSystemLanguage()
        : static_cast<Language>(std::clamp(storedLanguage, 0, 1)));
    dark_ = database_.GetSetting("dark", 0) != 0;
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

// The topics a subject had chosen. Every subject remembers its own.
std::vector<int> App::LoadTopics(Subject subject) {
    if (subject == Subject::Mixed) return {};
    const int stored = database_.GetProfileSetting(TopicSettingKey(subject), -1);
    if (stored >= 0) return TopicsOfMask(subject, stored);
    // An earlier version kept a single topic.
    const int single = database_.GetProfileSetting("topic", 0);
    const bool exists = (single >= 1 && single <= kOperationCount) || FindTopic(single) != nullptr;
    if (exists && TopicSubject(single) == subject) return { single };
    return {};
}

void App::SaveTopics() {
    if (configuration_.subject == Subject::Mixed) return;
    database_.SetProfileSetting(TopicSettingKey(configuration_.subject),
        MaskOfTopics(configuration_.subject, configuration_.topics));
}

void App::SaveDifficulty() {
    database_.SetProfileSetting("difficulty", configuration_.difficulty);
    database_.SetProfileSetting("digits", configuration_.digits);
    database_.SetProfileSetting("adaptive", configuration_.mode == TrainingMode::Continuous ? 1 : 0);
}

// Everything that belongs to the account in use: experience, history, what
// it was practising and what it is good at.
bool App::LoadAccount() {
    profile_ = database_.LoadProfile();
    statistics_ = database_.LoadStatistics();
    advice_ = BuildAdvice();
    todayBase_ = statistics_.todayAnswered;
    configuration_.mode = database_.GetProfileSetting("adaptive", 1) == 0
        ? TrainingMode::Fixed : TrainingMode::Continuous;
    // Which subjects to practise. Versions before the pool stored one subject,
    // or none at all for "mixed"; older ones still stored one operation.
    const int storedMask = database_.GetProfileSetting("subjects", -1);
    if (storedMask >= 0) {
        configuration_.subjectMask = storedMask;
        configuration_.subject = SubjectOfMask(storedMask);
        configuration_.topics = LoadTopics(configuration_.subject);
    } else if (database_.GetProfileSetting("subject", -1) >= 0) {
        const int single = std::clamp(database_.GetProfileSetting("subject", 0), 0, kSubjectCount);
        configuration_.subjectMask = single >= 1 ? 1 << single : 0;
        configuration_.subject = SubjectOfMask(configuration_.subjectMask);
        configuration_.topics = LoadTopics(configuration_.subject);
        if (configuration_.subject == Subject::Mixed) {
            // An earlier version kept one arithmetic operation next to "mixed".
            const int operation = database_.GetProfileSetting("topic", 0);
            if (operation >= 1 && operation <= kOperationCount) {
                configuration_.subjectMask = 1 << static_cast<int>(Subject::Arithmetic);
                configuration_.subject = Subject::Arithmetic;
                configuration_.topics = { operation };
            }
        }
    } else {
        const int operation = std::clamp(database_.GetProfileSetting("operation", 0), 0, kOperationCount);
        configuration_.subjectMask = operation >= 1 ? 1 << static_cast<int>(Subject::Arithmetic) : 0;
        configuration_.subject = SubjectOfMask(configuration_.subjectMask);
        configuration_.topics = operation >= 1 ? std::vector<int>{ operation } : std::vector<int>{};
    }
    configuration_.terms = std::clamp(database_.GetProfileSetting("terms", 0), 0, kMaxTerms);
    configuration_.difficulty = std::clamp(database_.GetProfileSetting("difficulty", 1), 1, kMaxDifficulty);
    configuration_.digits = std::clamp(database_.GetProfileSetting("digits", 0), 0, kMaxDigits);
    autoJudge_ = database_.GetProfileSetting("auto_judge", 1) != 0;
    // The accent is a keepsake of this account's level: one it has not
    // reached yet is not shown.
    accent_ = std::clamp(database_.GetProfileSetting("accent", 0), 0, kAccentCount - 1);
    if (GetLevelInfo(profile_.totalXp).level < AccentUnlockLevel(accent_)) accent_ = 0;
    ApplyPalette();
    renaming_ = false;
    focusName_ = false;
    focusNewAccount_ = false;
    deleteConfirmId_ = 0;
    renameMessage_.clear();
    newAccountMessage_.clear();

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

void App::RefreshAccounts() {
    accounts_ = database_.ListProfiles();
}

// Changing who is using the computer: everything on screen belongs to the
// account being left, and the new one starts with its own.
void App::SwitchAccount(long long id) {
    if (id <= 0 || id == database_.ActiveProfile()) return;
    RetryPendingAttempts();
    SaveActiveSession();
    if (!database_.SwitchProfile(id)) return;
    savedAttempts_ = 0;
    pendingAttempts_.clear();
    questionCacheValid_ = false;
    wrongHeld_ = false;
    swapExpression_.clear();
    feedback_.Clear();
    praise_.Clear();
    banner_.Clear();
    bannerSub_.Clear();
    burst_.Clear();
    ClearAnswer();
    focusAnswer_ = true;
    LoadAccount();
    RefreshAccounts();
    sessionStartedAt_ = SteadySeconds();
    questionElapsed_ = 0.0;
    questionShownAt_ = SteadySeconds();
    xpFractionShown_ = GetLevelInfo(profile_.totalXp).Fraction();
}

// A name is all it takes to change accounts; a new name starts a new one.
void App::SwitchAccount(const std::string& name) {
    if (name.empty()) return;
    long long id = database_.FindProfile(name);
    if (id <= 0) id = database_.CreateProfile(name);
    SwitchAccount(id);
}

void App::RenameActiveAccount(const std::string& name) {
    if (name.find_first_not_of(" \t") == std::string::npos) {
        renameMessage_ = Text(T_NameEmpty);
        focusName_ = true;
        return;
    }
    if (!database_.RenameProfile(database_.ActiveProfile(), name)) {
        renameMessage_ = Text(T_NameTaken);
        focusName_ = true;
        return;
    }
    renameMessage_.clear();
    renaming_ = false;
    RefreshAccounts();
    char message[128];
    std::snprintf(message, sizeof(message), Text(T_Renamed), database_.ActiveProfileName().c_str());
    ShowToast(message, 2.5);
}

void App::CreateAccount(const std::string& name) {
    if (name.find_first_not_of(" \t") == std::string::npos) {
        newAccountMessage_ = Text(T_NameEmpty);
        focusNewAccount_ = true;
        return;
    }
    const long long id = database_.CreateProfile(name);
    if (id <= 0) {
        newAccountMessage_ = Text(T_NameTaken);
        focusNewAccount_ = true;
        return;
    }
    newAccountMessage_.clear();
    newAccountBuffer_[0] = '\0';
    SwitchAccount(id);
    char message[128];
    std::snprintf(message, sizeof(message), Text(T_AccountCreated), database_.ActiveProfileName().c_str());
    ShowToast(message, 2.5);
}

void App::DeleteAccount(long long id) {
    if (id <= 0 || database_.ProfileCount() <= 1) return;
    std::string name;
    for (const ProfileInfo& info : accounts_) {
        if (info.id == id) name = info.name;
    }
    if (id == database_.ActiveProfile()) {
        // Leave the account first: what is on screen belongs to it.
        for (const ProfileInfo& info : accounts_) {
            if (info.id != id) {
                SwitchAccount(info.id);
                break;
            }
        }
    }
    if (!database_.DeleteProfile(id)) return;
    deleteConfirmId_ = 0;
    RefreshAccounts();
    char message[128];
    std::snprintf(message, sizeof(message), Text(T_AccountDeleted), name.c_str());
    ShowToast(message, 2.5);
}

void App::Shutdown() {
    if (!initialized_) return;
    RetryPendingAttempts();
    SaveActiveSession();
    database_.SetProfileSetting("subjects", configuration_.subjectMask);
    database_.SetProfileSetting("terms", configuration_.terms);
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
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) return false;
    // These keys never reach ImGui on the practice page: its text field would
    // drop focus for a frame and lose the first digit of the next answer.
    if (page_ != Page::Practice) {
        // Escape goes back to practising from every other page.
        if (event.key.key == SDLK_ESCAPE) {
            backRequested_ = true;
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
    // Tab passes over a question that is not known.
    if (event.key.key == SDLK_TAB) {
        skipRequested_ = true;
        return true;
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
    if (backRequested_) {
        backRequested_ = false;
        Navigate(Page::Practice);
    }

    // The clock of the question on screen stops while the training settings
    // are open: nobody is answering.
    if (page_ == Page::Practice && !trainingPanel_ && !paused_) questionElapsed_ += frameDelta_;
    // Text that depends on the language is rebuilt when it changes.
    if (cachedLanguage_ != GetLanguage()) {
        cachedLanguage_ = GetLanguage();
        questionCacheValid_ = false;
    }

    level_ = GetLevelInfo(profile_.totalXp);
    const float target = level_.Fraction();
    const float flash = static_cast<float>(now_ - levelFlashAt_);
    if (flash >= 0.0f && flash < kLevelFlashSeconds) {
        // After a level up the bar stays full and gold for a moment, then
        // drains to where the new level begins.
        const float drain = Clamp01((flash - kLevelHoldSeconds) / (kLevelFlashSeconds - kLevelHoldSeconds));
        xpFractionShown_ = target + (1.0f - target) * (1.0f - EaseInOutCubic(drain));
    } else {
        xpFractionShown_ += (target - xpFractionShown_) * (1.0f - std::exp(-frameDelta_ * 9.0f));
        if (std::fabs(target - xpFractionShown_) < 0.002f) xpFractionShown_ = target;
    }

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
    // The training settings sit beside the question, not on top of it: the
    // stage keeps the room that is left.
    const float panelWidth = page_ == Page::Practice && trainingPanel_ ? TrainingPanelWidth(width) : 0.0f;
    Layout layout;
    layout.width = std::min(920.0f * s, width - margin * 2.0f - panelWidth);
    layout.left = (width - panelWidth - layout.width) * 0.5f;
    layout.top = (kHeaderHeight + (page_ == Page::Practice ? 16.0f : 12.0f)) * s;
    layout.bottom = page_ == Page::Practice ? height - kFooterHeight * s : height - 22.0f * s;

    RenderHeader(layout);
    if (page_ == Page::Practice) {
        RenderPractice(layout);
        RenderFooter(layout);
        if (trainingPanel_) RenderTrainingPanel(layout);
    } else if (page_ == Page::Statistics) {
        RenderStatistics(layout);
    } else if (page_ == Page::History) {
        RenderHistory(layout);
    } else {
        RenderSettings(layout);
    }
    RenderToast(layout);
    ImGui::End();
}

// Confetti thrown up and outwards from both ends of a line of text. The seed
// makes each burst repeatable: the same level always looks the same.
void App::Celebrate(const ImVec2& anchor, int count, float speed, float seconds, unsigned int seed) {
    std::mt19937 random(seed);
    const std::vector<ImVec4> colors = { palette_.gold, palette_.accent,
        Mix(palette_.gold, palette_.accent, 0.5f), palette_.correct };
    const float side = 64.0f * uiScale_;
    const int half = std::max(1, count / 2);
    burst_.Clear();
    burst_.Launch(ImVec2(anchor.x - side, anchor.y), half, -2.36f, 1.2f, speed * 0.45f, speed,
        colors, random, now_, seconds);
    burst_.Launch(ImVec2(anchor.x + side, anchor.y), half, -0.79f, 1.2f, speed * 0.45f, speed,
        colors, random, now_, seconds);
}

// Shortens `text` to fit `maxWidth`, ending with "..." when it had to be cut.
std::string App::FitText(ImFont* font, float size, const std::string& text, float maxWidth) {
    if (maxWidth <= 0.0f || TextWidth(font, size, text.c_str()) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty()) {
        cut.pop_back();
        // Never split a UTF-8 sequence: its continuation bytes go as well.
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
        if (TextWidth(font, size, (cut + "...").c_str()) <= maxWidth) break;
    }
    return cut + "...";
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
    const float flash = static_cast<float>(now_ - levelFlashAt_);
    const bool flashing = flash >= 0.0f && flash < kLevelFlashSeconds;
    if (flashing) {
        // A level up lights the bar: a soft glow under it fades with the flash.
        const float glow = 1.0f - flash / kLevelFlashSeconds;
        const ImU32 glowTop = Rgba(palette_.gold, 0.30f * glow);
        const ImU32 glowBottom = Rgba(palette_.gold, 0.0f);
        draw->AddRectFilledMultiColor(ImVec2(origin.x, top),
            ImVec2(origin.x + ImGui::GetWindowWidth(), top + 24.0f * s),
            glowTop, glowTop, glowBottom, glowBottom);
    }
    draw->AddRectFilled(ImVec2(origin.x, top), ImVec2(origin.x + ImGui::GetWindowWidth(), top + barHeight),
        Rgba(palette_.hairline, 0.8f));
    const ImVec4 fill = flashing ? Mix(palette_.gold, palette_.accent, flash / kLevelFlashSeconds) : palette_.accent;
    draw->AddRectFilled(ImVec2(origin.x, top),
        ImVec2(origin.x + ImGui::GetWindowWidth() * xpFractionShown_, top + barHeight), Rgba(fill));

    // Navigation. Read every frame: the language can change while the window is open.
    const char* const labels[4] = {
        Text(T_NavPractice), Text(T_NavStatistics), Text(T_NavHistory), Text(T_NavSettings)
    };
    const Page pages[4] = { Page::Practice, Page::Statistics, Page::History, Page::Settings };
    const float headingSize = fonts_.heading->FontSize;
    const float bodySize = fonts_.body->FontSize;
    const float padding = 14.0f * s;
    const float tabHeight = 34.0f * s;
    const float spacing = 4.0f * s;
    float widths[4];
    float total = 0.0f;
    for (int index = 0; index < 4; ++index) {
        widths[index] = TextWidth(fonts_.body, bodySize, labels[index]) + padding * 2.0f;
        total += widths[index] + (index > 0 ? spacing : 0.0f);
    }
    const float tabLeft = x + layout.width - total;
    const float tabTop = top + 15.0f * s;

    // Brand and level.
    const float brandTop = top + 21.0f * s;
    draw->AddRectFilled(ImVec2(x, brandTop + 9.0f * s), ImVec2(x + 10.0f * s, brandTop + 19.0f * s),
        Rgba(palette_.accent), 3.0f * s);
    DrawText(draw, fonts_.heading, headingSize, ImVec2(x + 20.0f * s, brandTop), Rgba(palette_.ink), "SimpleMath");
    const float brandRight = x + 20.0f * s + TextWidth(fonts_.heading, headingSize, "SimpleMath");

    // The level swells in gold for a moment after a level up.
    char levelText[32];
    std::snprintf(levelText, sizeof(levelText), "Lv.%d", level.level);
    const float bump = flashing ? std::sin(3.14159f * std::min(1.0f, flash / 0.5f)) : 0.0f;
    const float levelSize = bodySize * (1.0f + 0.3f * bump);
    const float levelX = brandRight + 26.0f * s;
    const float levelTop = brandTop + fonts_.heading->Ascent - fonts_.body->Ascent;
    DrawText(draw, fonts_.body, levelSize, ImVec2(levelX, levelTop - (levelSize - bodySize)),
        Rgba(flashing ? Mix(palette_.gold, palette_.accent, flash / kLevelFlashSeconds) : palette_.accent),
        levelText);
    const float titleX = levelX + TextWidth(fonts_.body, levelSize, levelText) + 10.0f * s;
    DrawText(draw, fonts_.body, bodySize, ImVec2(titleX, levelTop),
        Rgba(palette_.inkSoft), EvolutionName(level.level));

    // The account in use, small and quiet, and the way to change it. Drawn
    // with the name font, which carries every common Chinese character.
    const std::string& account = database_.ActiveProfileName();
    if (!account.empty()) {
        const float nameX = titleX + TextWidth(fonts_.body, bodySize, EvolutionName(level.level)) + 14.0f * s;
        const std::string shown = FitText(fonts_.name, bodySize, account, tabLeft - nameX - 18.0f * s);
        const float nameWidth = TextWidth(fonts_.name, bodySize, shown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(nameX - 6.0f * s, levelTop - 3.0f * s));
        const bool clicked = ImGui::InvisibleButton("##account",
            ImVec2(nameWidth + 12.0f * s, bodySize * 1.36f + 6.0f * s));
        accountCenter_ = ImVec2(nameX + nameWidth * 0.5f, levelTop + bodySize * 0.68f);
        draw->AddText(fonts_.name, bodySize, ImVec2(nameX, levelTop),
            Rgba(ImGui::IsItemHovered() ? palette_.accent : palette_.muted), shown.c_str());
        if (clicked) {
            settingsTab_ = 0;
            Navigate(Page::Settings);
        }
    }

    float tabX = tabLeft;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding, (tabHeight - bodySize) * 0.5f));
    for (int index = 0; index < 4; ++index) {
        const bool active = page_ == pages[index];
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? palette_.accent : palette_.inkSoft);
        ImGui::SetCursorScreenPos(ImVec2(tabX, tabTop));
        const bool clicked = ImGui::Button(labels[index], ImVec2(widths[index], tabHeight));
        navCenter_[index] = ImVec2(tabX + widths[index] * 0.5f, tabTop + tabHeight * 0.5f);
        ImGui::PopStyleColor(4);
        if (clicked) Navigate(pages[index]);
        if (active) {
            draw->AddRectFilled(ImVec2(tabX + padding, top + 56.0f * s),
                ImVec2(tabX + widths[index] - padding, top + 58.0f * s), Rgba(palette_.accent), s);
        }
        tabX += widths[index] + spacing;
    }
    ImGui::PopStyleVar();
}

void App::ChipFlow::Begin(const Palette& colors, float leftX, float rightX, float topY, float height, float spacing) {
    palette = &colors;
    left = leftX;
    right = rightX;
    start = topY;
    top = topY;
    x = leftX;
    chipHeight = height;
    gap = spacing;
    rows = 1;
}

bool App::ChipFlow::Chip(const char* id, const char* label, bool selected, bool locked, const ImVec4* dot) {
    const Palette& colors = *palette;
    const float scale = chipHeight / 34.0f;
    const float size = ImGui::GetFontSize();
    const float dotSpace = dot != nullptr ? 16.0f * scale : 0.0f;
    const float width = std::max(TextWidth(ImGui::GetFont(), size, label) + 26.0f * scale, 42.0f * scale) + dotSpace;
    if (x + width > right && x > left) {
        x = left;
        top += chipHeight + gap;
        ++rows;
    }
    ImGui::SetCursorPos(ImVec2(x, top));
    // Buttons in different groups may share a label ("1" as a level and as a
    // digit count), so every group has its own identifier scope.
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, (chipHeight - size) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Button,
        locked ? WithAlpha(colors.surfaceHover, 0.5f) : (selected ? colors.accent : colors.surfaceHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, locked ? WithAlpha(colors.surfaceHover, 0.5f)
        : (selected ? colors.accent : Mix(colors.surfaceHover, colors.accentSoft, 0.5f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,
        locked ? WithAlpha(colors.surfaceHover, 0.5f) : (selected ? colors.accent : colors.accentSoft));
    ImGui::PushStyleColor(ImGuiCol_Text,
        locked ? colors.faint : (selected ? colors.onAccent : colors.inkSoft));
    const bool clicked = ImGui::Button(label, ImVec2(width, chipHeight));
    const ImVec2 boxMin = ImGui::GetItemRectMin();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    if (dot != nullptr) {
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(boxMin.x + 14.0f * scale, boxMin.y + chipHeight * 0.5f), 5.0f * scale, Rgba(*dot));
    }
    ImGui::PopID();
    x += width + gap;
    return clicked;
}

void App::ChipFlow::Text(const char* text) {
    ImGui::SetCursorPos(ImVec2(left, top));
    ImGui::PushTextWrapPos(right);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
    const float height = ImGui::GetCursorPosY() - top;
    rows = std::max(1, static_cast<int>((height + gap) / (chipHeight + gap)));
    x = left;
}

void App::Panel::Begin(const char* title, const char* hint) {
    const float s = app->uiScale_;
    left = ImGui::GetCursorPosX();
    top = ImGui::GetCursorPosY();
    groups = 0;
    ImGui::SetCursorPos(ImVec2(left + padX, top + padY));
    ImGui::TextUnformatted(title);
    if (hint != nullptr) {
        ImGui::SetCursorPosX(left + padX);
        WrappedText(hint, left + width - padX);
    }
    ImGui::SetCursorPos(ImVec2(left + padX, ImGui::GetCursorPosY() + 8.0f * s));
}

void App::Panel::Group(const char* label) {
    const float s = app->uiScale_;
    if (groups++ > 0) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 12.0f * s);
    const float gap = 10.0f * s;
    flow.Begin(app->palette_, left + padX + labelWidth + gap, left + width - padX, ImGui::GetCursorPosY(),
        34.0f * s, gap);
    ImGui::SetCursorPos(ImVec2(left + padX, flow.top + (flow.chipHeight - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::TextDisabled("%s", label);
}

void App::Panel::EndGroup() {
    ImGui::SetCursorPos(ImVec2(left + padX, flow.Bottom()));
}

void App::Panel::RowText(const char* text) {
    ImGui::SetCursorPos(ImVec2(flow.left, flow.top + (flow.chipHeight - ImGui::GetTextLineHeight()) * 0.5f));
    WrappedText(text, left + width - padX);
}

void App::Panel::Note(const char* text) {
    ImGui::SetCursorPos(ImVec2(flow.left, ImGui::GetCursorPosY() + 4.0f * app->uiScale_));
    WrappedText(text, left + width - padX);
}

void App::Panel::End() {
    const float s = app->uiScale_;
    const ImVec2 origin = ImGui::GetWindowPos();
    const float bottom = ImGui::GetCursorPosY() + padY;
    back->AddRectFilled(ImVec2(origin.x + left, origin.y + top),
        ImVec2(origin.x + left + width, origin.y + bottom), Rgba(app->palette_.surface), 14.0f * s);
    ImGui::SetCursorPos(ImVec2(left, bottom + 14.0f * s));
}

void App::RenderSettings(const Layout& layout) {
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
    ImGui::TextUnformatted(Text(T_SettingsTitle));
    ImGui::PopFont();

    // Tabs: who is using the computer, and how the window looks. What to
    // practise lives beside the question, on the practice page.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* const tabLabels[2] = { Text(T_SettingsAccount), Text(T_SettingsDisplay) };
    for (int index = 0; index < 2; ++index) {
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
    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

    Panel panel;
    panel.app = this;
    panel.back = ImGui::GetBackgroundDrawList();
    panel.width = width;
    panel.padX = 22.0f * s;
    panel.padY = 18.0f * s;
    panel.labelWidth = 86.0f * s;
    if (settingsTab_ == 0) {
        RenderSettingsAccount(panel);
    } else {
        RenderSettingsDisplay(panel);
    }
    ImGui::EndChild();
}

float App::TrainingPanelWidth(float windowWidth) const {
    return std::min(380.0f * uiScale_, std::max(260.0f * uiScale_, windowWidth * 0.42f));
}

// Everything about what is practised, beside the question. Changing anything
// here brings a new question at once, so the effect is seen without leaving
// the page or answering a question that is no longer wanted.
void App::RenderTrainingPanel(const Layout& layout) {
    (void)layout;
    const float s = uiScale_;
    const ImVec2 origin = ImGui::GetWindowPos();
    const float windowWidth = ImGui::GetWindowWidth();
    const float width = TrainingPanelWidth(windowWidth);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + windowWidth - width, origin.y + kHeaderHeight * s));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette_.surface);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * s, 18.0f * s));
    ImGui::BeginChild("TrainingPanel", ImVec2(width, ImGui::GetWindowHeight() - kHeaderHeight * s),
        ImGuiChildFlags_AlwaysUseWindowPadding);
    const float inner = ImGui::GetContentRegionAvail().x;

    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(Text(T_TrainingSettings));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, 4.0f * s));

    ChipFlow flow;
    const float chipHeight = 30.0f * s;
    const float gap = 6.0f * s;
    const auto begin = [&](const char* label) {
        ImGui::TextDisabled("%s", label);
        flow.Begin(palette_, ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + inner, ImGui::GetCursorPosY(),
            chipHeight, gap);
    };
    const auto end = [&]() {
        ImGui::SetCursorPosY(flow.Bottom() + 10.0f * s);
    };

    // Which subjects. Several can be on at once: that is mixed practice.
    begin(Text(T_Subject));
    if (flow.Chip("subject", Text(T_AllTopics), configuration_.subjectMask == 0)) SetSubjectMask(0);
    for (int index = 1; index <= kSubjectCount; ++index) {
        const bool on = configuration_.subjectMask == 0 || (configuration_.subjectMask & (1 << index)) != 0;
        if (flow.Chip("subject", SubjectName(static_cast<Subject>(index)), on)) ToggleSubject(index);
    }
    end();

    // Which topics of the subject.
    begin(Text(T_Topic));
    if (configuration_.subject == Subject::Mixed) {
        flow.Text(Text(T_MixedTopicsNote));
    } else {
        if (flow.Chip("topic", Text(T_AllTopics), configuration_.topics.empty())) SetTopics({});
        if (configuration_.subject == Subject::Arithmetic) {
            for (int index = 1; index <= kOperationCount; ++index) {
                if (flow.Chip("topic", OperationName(static_cast<Operation>(index)),
                    Contains(configuration_.topics, index))) {
                    ToggleTopic(index);
                }
            }
        } else {
            const int first = FirstTopicOf(configuration_.subject);
            for (int index = 0; index < TopicsInSubject(configuration_.subject); ++index) {
                const TopicInfo& info = Topic(first + index);
                if (flow.Chip("topic", Text(info.title), Contains(configuration_.topics, info.id))) {
                    ToggleTopic(info.id);
                }
            }
        }
    }
    end();

    // A label, a switch between "smart" and a fixed value, and a slider. The
    // question follows when the slider is let go, not while it is dragged.
    struct SliderRow {
        bool switchClicked = false;
        bool moved = false;
        bool released = false;
        int value = 0;
    };
    const auto sliderRow = [&](const char* label, const char* id, const char* switchLabel, bool switchOn,
        int value, int low, int high) {
        SliderRow row;
        row.value = value;
        const float rowTop = ImGui::GetCursorPosY();
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
        const float switchX = ImGui::GetCursorPosX();
        const float switchWidth = 64.0f * s;
        flow.Begin(palette_, switchX, switchX + switchWidth, rowTop - 4.0f * s, 28.0f * s, gap);
        row.switchClicked = flow.Chip(id, switchLabel, switchOn);
        ImGui::SetCursorPos(ImVec2(switchX + switchWidth + gap, rowTop - 5.0f * s));
        ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x));
        row.moved = ImGui::SliderInt((std::string("##") + id).c_str(), &row.value, low, high, "%d",
            ImGuiSliderFlags_AlwaysClamp);
        row.released = ImGui::IsItemDeactivated();
        ImGui::SetCursorPosY(rowTop + 42.0f * s);
        return row;
    };
    // What was let go is stored, and the question on screen is replaced.
    const auto settle = [&]() {
        if (!sliderMoved_) return;
        sliderMoved_ = false;
        SaveDifficulty();
        ApplyQuestionChange();
    };

    const bool adaptive = configuration_.mode == TrainingMode::Continuous;
    const SliderRow level = sliderRow(Text(T_Level), "smart", Text(T_Smart), adaptive,
        adaptive ? session_.currentQuestion().difficulty : configuration_.difficulty, 1, kMaxDifficulty);
    if (level.switchClicked) {
        SetAdaptive(true);
    } else if (level.moved) {
        SetDifficulty(level.value, false);
        sliderMoved_ = true;
    }
    if (level.released) settle();

    const SliderRow digits = sliderRow(Text(T_Digits), "auto", Text(T_Auto), configuration_.digits == 0,
        configuration_.digits, 0, kMaxDigits);
    if (digits.switchClicked) {
        SetDigits(0);
    } else if (digits.moved) {
        SetDigits(digits.value, false);
        sliderMoved_ = true;
    }
    if (digits.released) settle();

    // How many operands a question has. Only arithmetic has chains.
    if (configuration_.subject == Subject::Arithmetic || configuration_.subject == Subject::Mixed) {
        begin(Text(T_Terms));
        if (flow.Chip("terms", Text(T_Auto), configuration_.terms == 0)) SetTerms(0);
        for (int terms = 2; terms <= kMaxTerms; ++terms) {
            char label[8];
            std::snprintf(label, sizeof(label), "%d", terms);
            if (flow.Chip("terms", label, configuration_.terms == terms)) SetTerms(terms);
        }
        end();
    }

    // How an answer is judged, and what happens to a missed question.
    begin(Text(T_CardAnswering));
    if (flow.Chip("judge", Text(T_AutoJudge), autoJudge_)) SetAutoJudge(!autoJudge_);
    if (flow.Chip("replay", Text(T_Replay), replayEnabled_)) SetReplay(!replayEnabled_);
    end();

    ImGui::TextDisabled("%s", Text(T_TrainingHint));
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void App::RenderSettingsAccount(Panel& panel) {
    const float s = uiScale_;
    const float bodySize = fonts_.body->FontSize;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const auto center = [] {
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        return ImVec2((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f);
    };
    deleteCenters_.clear();

    panel.Begin(Text(T_CurrentAccount));
    if (renaming_) {
        if (focusName_) {
            ImGui::SetKeyboardFocusHere();
            focusName_ = false;
        }
        ImGui::PushFont(fonts_.name);
        ImGui::SetNextItemWidth(240.0f * s);
        const bool entered = ImGui::InputText("##rename", nameBuffer_, sizeof(nameBuffer_),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button(Text(T_Save)) || entered) RenameActiveAccount(nameBuffer_);
        ImGui::SameLine();
        if (ImGui::Button(Text(T_Cancel))) {
            renaming_ = false;
            renameMessage_.clear();
        }
        ImGui::PopFont();
    } else {
        const std::string& name = database_.ActiveProfileName();
        const ImVec2 position = ImGui::GetCursorScreenPos();
        draw->AddText(fonts_.name, bodySize, position, Rgba(palette_.ink), name.c_str());
        ImGui::Dummy(ImVec2(TextWidth(fonts_.name, bodySize, name.c_str()), bodySize * 1.36f));
        ImGui::SameLine();
        if (ImGui::Button(Text(T_Rename))) {
            std::snprintf(nameBuffer_, sizeof(nameBuffer_), "%s", name.c_str());
            renaming_ = true;
            focusName_ = true;
            renameMessage_.clear();
        }
        renameCenter_ = center();
    }
    // Every line starts at the card's inner edge, wherever the row above ended.
    const auto line = [&](const char* text) {
        ImGui::SetCursorPosX(panel.left + panel.padX);
        ImGui::TextDisabled("%s", text);
    };
    const auto message = [&]() {
        if (renameMessage_.empty()) return;
        ImGui::SetCursorPosX(panel.left + panel.padX);
        ImGui::TextColored(palette_.wrong, "%s", renameMessage_.c_str());
    };
    message();
    // The live count of the account in use, the same one its row shows.
    int answered = 0;
    for (const ProfileInfo& info : accounts_) {
        if (info.id == database_.ActiveProfile()) answered = info.answered;
    }
    char text[160];
    std::snprintf(text, sizeof(text), Text(T_AccountStats), level_.level, answered,
        profile_.totalXp, profile_.bestStreak);
    line(text);
    // The next keepsake, so there is always something to look forward to.
    const int nextTitle = NextTitleLevel(level_.level);
    int nextAccent = -1;
    for (int index = 0; index < kAccentCount; ++index) {
        if (AccentUnlockLevel(index) > level_.level) {
            nextAccent = index;
            break;
        }
    }
    if (nextTitle > 0) {
        std::snprintf(text, sizeof(text), Text(T_NextTitle), nextTitle, EvolutionName(nextTitle),
            nextTitle - level_.level);
        line(text);
    }
    if (nextAccent >= 0) {
        std::snprintf(text, sizeof(text), Text(T_NextAccent), AccentUnlockLevel(nextAccent),
            Text(static_cast<TextId>(T_ColorIndigo + nextAccent)));
        line(text);
    }
    if (nextTitle <= 0 && nextAccent < 0) line(Text(T_AllRewards));
    // The whole record of this account, as a table to keep.
    ImGui::SetCursorPos(ImVec2(panel.left + panel.padX, ImGui::GetCursorPosY() + 8.0f * s));
    if (ImGui::Button(Text(T_Export))) ExportActiveAccount();
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f * s);
    ImGui::TextDisabled("%s", Text(T_ExportHint));
    panel.End();

    // A copy: switching or removing an account replaces the list while it is
    // being drawn.
    const std::vector<ProfileInfo> list = accounts_;
    const float rowHeight = 42.0f * s;
    const float deleteWidth = 96.0f * s;
    const bool removable = list.size() > 1;
    panel.Begin(Text(T_SwitchAccounts), Text(T_AccountHint));
    for (const ProfileInfo& info : list) {
        const bool active = info.id == database_.ActiveProfile();
        ImGui::PushID(static_cast<int>(info.id));
        ImGui::PushStyleColor(ImGuiCol_Button, active ? palette_.accentSoft : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? palette_.accentSoft : palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
        const float rowWidth = panel.width - panel.padX * 2.0f - (removable ? deleteWidth + 8.0f * s : 0.0f);
        const bool clicked = ImGui::Button("##account", ImVec2(rowWidth, rowHeight));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        ImGui::PopStyleColor(3);
        const float textTop = boxMin.y + (rowHeight - bodySize * 1.36f) * 0.5f;
        char stats[96];
        std::snprintf(stats, sizeof(stats), Text(T_AccountRow), GetLevelInfo(info.totalXp).level, info.answered);
        const float statsWidth = TextWidth(fonts_.body, bodySize, stats);
        const std::string shown = FitText(fonts_.name, bodySize, info.name, rowWidth - statsWidth - 36.0f * s);
        draw->AddText(fonts_.name, bodySize, ImVec2(boxMin.x + 14.0f * s, textTop),
            Rgba(active ? palette_.accent : palette_.ink), shown.c_str());
        DrawRight(draw, fonts_.body, bodySize, boxMax.x - 14.0f * s, textTop, Rgba(palette_.muted), stats);
        if (clicked) SwitchAccount(info.id);
        if (removable) {
            ImGui::SameLine(0.0f, 8.0f * s);
            const bool confirming = deleteConfirmId_ == info.id && now_ < deleteConfirmUntil_;
            ImGui::PushStyleColor(ImGuiCol_Text, confirming ? palette_.wrong : palette_.muted);
            if (ImGui::Button(confirming ? Text(T_ConfirmDelete) : Text(T_Delete), ImVec2(deleteWidth, rowHeight))) {
                if (confirming) {
                    DeleteAccount(info.id);
                } else {
                    deleteConfirmId_ = info.id;
                    deleteConfirmUntil_ = now_ + 3.0;
                }
            }
            deleteCenters_.emplace_back(info.id, center());
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    // A new account is one more name on the list.
    ImGui::SetCursorPos(ImVec2(panel.left + panel.padX, ImGui::GetCursorPosY() + 8.0f * s));
    // Enter closes the field; a refused name goes straight back to it, so it
    // can be corrected without reaching for the mouse.
    if (focusNewAccount_) {
        ImGui::SetKeyboardFocusHere();
        focusNewAccount_ = false;
    }
    ImGui::PushFont(fonts_.name);
    ImGui::SetNextItemWidth(240.0f * s);
    const bool entered = ImGui::InputTextWithHint("##newAccount", Text(T_NewAccountHint), newAccountBuffer_,
        sizeof(newAccountBuffer_), ImGuiInputTextFlags_EnterReturnsTrue);
    newAccountCenter_ = center();
    ImGui::SameLine();
    if (ImGui::Button(Text(T_Create)) || entered) CreateAccount(newAccountBuffer_);
    ImGui::PopFont();
    if (!newAccountMessage_.empty()) {
        ImGui::SetCursorPosX(panel.left + panel.padX);
        ImGui::TextColored(palette_.wrong, "%s", newAccountMessage_.c_str());
    }
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
    panel.End();
}

void App::RenderSettingsDisplay(Panel& panel) {
    panel.Begin(Text(T_CardDisplay));
    panel.Group(Text(T_Language));
    if (panel.flow.Chip("language", Text(T_LanguageChinese), GetLanguage() == Language::Chinese)) {
        SetLanguage(Language::Chinese);
    }
    if (panel.flow.Chip("language", Text(T_LanguageEnglish), GetLanguage() == Language::English)) {
        SetLanguage(Language::English);
    }
    panel.EndGroup();
    panel.Group(Text(T_Appearance));
    if (panel.flow.Chip("theme", Text(T_Light), !dark_)) SetDark(false);
    if (panel.flow.Chip("theme", Text(T_Dark), dark_)) SetDark(true);
    panel.EndGroup();
    // Colours that levels have unlocked: a keepsake, never a lock.
    panel.Group(Text(T_Accent));
    for (int index = 0; index < kAccentCount; ++index) {
        const int unlock = AccentUnlockLevel(index);
        const bool locked = level_.level < unlock;
        const char* name = Text(static_cast<TextId>(T_ColorIndigo + index));
        char label[64];
        if (locked) {
            std::snprintf(label, sizeof(label), "%s  Lv.%d", name, unlock);
        } else {
            std::snprintf(label, sizeof(label), "%s", name);
        }
        const ImVec4 dot = AccentColor(index, dark_);
        if (panel.flow.Chip("accent", label, accent_ == index, locked, &dot)) SetAccent(index);
    }
    panel.EndGroup();
    panel.Note(Text(T_AccentHint));
    panel.End();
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

    // The way to the training settings, at the corner of the stage. They open
    // beside the question, so nothing has to be left to change something.
    {
        const float captionSize = fonts_.caption->FontSize;
        const char* label = Text(T_TrainingSettings);
        const float labelWidth = TextWidth(fonts_.caption, captionSize, label);
        const float boxHeight = 26.0f * s;
        const float boxWidth = labelWidth + 36.0f * s;
        const float x = origin.x + layout.left + layout.width - boxWidth;
        const float y = origin.y + layout.top - 6.0f * s;
        const ImVec4 color = trainingPanel_ ? palette_.accent : palette_.muted;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleColor(ImGuiCol_Button,
            trainingPanel_ ? palette_.accentSoft : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        const bool clicked = ImGui::Button("##training", ImVec2(boxWidth, boxHeight));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        const float textTop = boxMin.y + (boxHeight - captionSize * 1.36f) * 0.5f;
        draw->AddText(fonts_.caption, captionSize, ImVec2(boxMin.x + 10.0f * s, textTop), Rgba(color), label);
        // An arrow that points to where the panel opens.
        const float arrowX = boxMin.x + 10.0f * s + labelWidth + 8.0f * s;
        const float arrowY = boxMin.y + boxHeight * 0.5f;
        if (trainingPanel_) {
            draw->AddTriangleFilled(ImVec2(arrowX + 6.0f * s, arrowY - 4.0f * s),
                ImVec2(arrowX + 6.0f * s, arrowY + 4.0f * s), ImVec2(arrowX, arrowY), Rgba(color));
        } else {
            draw->AddTriangleFilled(ImVec2(arrowX, arrowY - 4.0f * s),
                ImVec2(arrowX, arrowY + 4.0f * s), ImVec2(arrowX + 6.0f * s, arrowY), Rgba(color));
        }
        if (clicked) trainingPanel_ = !trainingPanel_;
        trainingToggleCenter_ = ImVec2(boxMin.x + boxWidth * 0.5f, boxMin.y + boxHeight * 0.5f);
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
    // The box is sized for the answer, and grows when more is typed than
    // that: nothing typed is ever hidden outside it.
    const float slotWidth = std::max(metrics.slotWidth,
        TextWidth(fonts_.hero, answerSize, answerBuffer_) + metrics.padX * 2.0f);
    const float padX = metrics.padX;
    const float padY = metrics.padY;
    const float ascent = fonts_.hero->Ascent * ratio;
    // ImFont::Descent is negative: the distance below the baseline is its size.
    const float descent = std::fabs(fonts_.hero->Descent) * ratio;
    const float answerAscent = fonts_.hero->Ascent * answerRatio;
    const float answerDescent = std::fabs(fonts_.hero->Descent) * answerRatio;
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

    // The next question appears once the answered one has almost left, so the
    // two never sit on top of each other.
    const float enter = EaseOutCubic(static_cast<float>(now_ - questionShownAt_ - kEnterDelay) / kEnterSeconds);
    const float shakeT = static_cast<float>(now_ - shakeAt_);
    float shake = 0.0f;
    if (shakeT >= 0.0f && shakeT < kWrongHoldSeconds) {
        const float rest = 1.0f - shakeT / kWrongHoldSeconds;
        shake = std::sin(shakeT * 36.0f) * 12.0f * s * rest * rest;
    }
    const float lift = (1.0f - enter) * 14.0f * s;

    // The answered question, with its answer, leaves upwards.
    const float swapT = static_cast<float>(now_ - swapAt_);
    if (swapT >= 0.0f && swapT < kSwapOutSeconds && !swapExpression_.empty()) {
        const std::string line = swapExpression_ + " = " + swapAnswer_;
        const float lineWidth = TextWidth(fonts_.hero, size, line.c_str());
        const float rise = EaseOutCubic(swapT / kSwapOutSeconds) * 34.0f * s;
        draw->AddText(fonts_.hero, size, ImVec2(centerX - lineWidth * 0.5f, heroTop - rise),
            Rgba(palette_.correct, 1.0f - swapT / kSwapOutSeconds), line.c_str());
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
    if (!active && ImGui::GetActiveID() == 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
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

    // Context line: what is being practised. It also opens the training
    // settings, where all of it can be changed.
    const float bodySize = fonts_.body->FontSize;
    const float bodyLine = bodySize * 1.36f;
    const float contextTop = heroTop - 14.0f * s - bodyLine + lift;
    const float contextWidth = TextWidth(fonts_.body, bodySize, cachedContext_.c_str());
    ImGui::SetCursorScreenPos(ImVec2(centerX - contextWidth * 0.5f - 8.0f * s, contextTop - 2.0f * s));
    const bool contextClicked = ImGui::InvisibleButton("##context", ImVec2(contextWidth + 16.0f * s, bodyLine + 4.0f * s));
    const bool contextHovered = ImGui::IsItemHovered();
    DrawCentered(draw, fonts_.body, bodySize, centerX, contextTop,
        Rgba(contextHovered ? palette_.accent : palette_.inkSoft, enter), cachedContext_.c_str());
    if (contextClicked) trainingPanel_ = true;

    // Passing over a question that is not known: it comes back a few
    // questions later, and nothing is counted.
    {
        const float captionSize = fonts_.caption->FontSize;
        const char* label = Text(T_Skip);
        const float boxWidth = TextWidth(fonts_.caption, captionSize, label) + 20.0f * s;
        const float boxHeight = 28.0f * s;
        const float right = origin.x + layout.left + layout.width;
        const float x = std::min(slotMax.x + 12.0f * s, right - boxWidth);
        const float y = slotMin.y + (slotMax.y - slotMin.y - boxHeight) * 0.5f + lift;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, WithAlpha(palette_.surfaceHover, enter));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, WithAlpha(palette_.accentSoft, enter));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        const bool clicked = ImGui::Button("##skip", ImVec2(boxWidth, boxHeight));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        draw->AddText(fonts_.caption, captionSize,
            ImVec2(boxMin.x + 10.0f * s, boxMin.y + (boxHeight - captionSize * 1.36f) * 0.5f),
            Rgba(ImGui::IsItemHovered() ? palette_.ink : palette_.muted, enter), label);
        if (clicked) skipRequested_ = true;
        skipCenter_ = ImVec2(boxMin.x + boxWidth * 0.5f, boxMin.y + boxHeight * 0.5f);
    }

    // Text effects. Praise sits right above the context line, feedback below
    // the answer box. A level up is the bigger news: it takes the place of
    // the praise for a moment, with a second line saying what the level
    // brought. The stack never climbs into the header.
    const float headingSize = fonts_.heading->FontSize;
    const float stageTop = origin.y + layout.top;
    const float bannerY = std::max(contextTop - 58.0f * s - headingSize * 0.62f, stageTop + 20.0f * s);
    const float praiseY = contextTop - 26.0f * s - headingSize * 0.62f;
    bannerAnchor_ = ImVec2(centerX, bannerY);
    praiseAnchor_ = ImVec2(centerX, praiseY);
    if (banner_.Visible(now_)) {
        banner_.Draw(draw, now_, centerX, bannerY);
        bannerSub_.Draw(draw, now_, centerX, std::max(bannerY + 34.0f * s, bannerY + 30.0f * s));
    } else {
        praise_.Draw(draw, now_, centerX, praiseY);
    }
    burst_.Draw(draw, now_);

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

    const int answeredBefore = session_.answered();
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
    // Tab or the button passes over the question. One that was answered in
    // this very frame is not the one to pass over.
    if (skipRequested_) {
        skipRequested_ = false;
        if (session_.answered() == answeredBefore) SkipCurrentQuestion();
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
        ShowToast(Text(T_SaveFailed), 6.0, true);
    }
    const int levelAfter = GetLevelInfo(profile_.totalXp).level;
    // The rest of this frame (the header, the footer) must show the new level.
    level_ = GetLevelInfo(profile_.totalXp);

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
        // A retry earns half as much: it is shown quietly, not as a win.
        line.push_back({ number, fonts_.display, displaySize,
            attempt.firstTry ? palette_.correct : palette_.muted });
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
            Celebrate(praiseAnchor_, 16, 420.0f * s, 1.2f, static_cast<unsigned int>(streak) * 2654435761u);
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
            const float hold = milestone ? 2.8f : 1.8f;
            banner_.Show({ { Text(T_LevelUp), fonts_.body, bodySize, palette_.gold },
                { u8"  ", fonts_.body, bodySize, palette_.gold },
                { levelText, fonts_.display, displaySize, palette_.gold } },
                now_, 0.2f, hold, 0.4f, 10.0f * s, 0.045f, milestone);
            // The second line says what the level brought and what comes next,
            // so there is always something to look forward to.
            std::vector<FxSegment> sub;
            const bool newTitle = EvolutionName(levelAfter) != EvolutionName(levelBefore);
            const int accent = AccentUnlockedAt(levelAfter);
            const int nextTitle = NextTitleLevel(levelAfter);
            if (newTitle) {
                sub.push_back({ Text(T_NewTitle), fonts_.body, bodySize, palette_.gold });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.gold });
                sub.push_back({ EvolutionName(levelAfter), fonts_.heading, headingSize, palette_.ink });
            } else if (accent >= 0) {
                sub.push_back({ Text(T_AccentUnlocked), fonts_.body, bodySize, palette_.muted });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.muted });
                sub.push_back({ Text(static_cast<TextId>(T_ColorIndigo + accent)), fonts_.heading,
                    headingSize, palette_.ink });
            } else if (nextTitle > 0) {
                char next[48];
                std::snprintf(next, sizeof(next), Text(T_NextStop), nextTitle);
                sub.push_back({ next, fonts_.body, bodySize, palette_.muted });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.muted });
                sub.push_back({ EvolutionName(nextTitle), fonts_.heading, headingSize, palette_.inkSoft });
            }
            if (sub.empty()) {
                bannerSub_.Clear();
            } else {
                bannerSub_.Show(std::move(sub), now_ + 0.15, 0.2f, hold - 0.15f, 0.4f, 8.0f * s, 0.03f, false);
            }
            // The bigger news takes the place of the praise for a moment.
            praise_.Clear();
            levelFlashAt_ = now_;
            // A level that brings a title or a colour, or ends a five, is a
            // bigger occasion than an ordinary one.
            const bool special = milestone || newTitle || accent >= 0;
            Celebrate(bannerAnchor_, special ? 64 : 36, (special ? 760.0f : 620.0f) * s,
                special ? 2.2f : 1.7f, static_cast<unsigned int>(levelAfter) * 40503u + streak);
            // The bar starts full and gold, then drains to where the new level
            // begins.
            xpFractionShown_ = 1.0f;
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

// The question was not known. It is passed over without being counted: no
// experience is lost, the streak stays, and it comes back a few questions
// later. The record keeps the fact, so history and statistics can show it.
void App::SkipCurrentQuestion() {
    Attempt attempt;
    attempt.question = session_.currentQuestion();
    attempt.firstTry = attempt.question.retryCount == 0;
    attempt.retryCount = attempt.question.retryCount;
    attempt.skipped = true;
    attempt.elapsedSeconds = questionElapsed_;
    attempt.eventId = ++attemptEventId_;
    if (!session_.Skip()) return;

    RetryPendingAttempts();
    if (!database_.SaveAttempt(attempt, 0, session_.streak())) {
        pendingAttempts_.push_back(attempt);
        ShowToast(Text(T_SaveFailed), 6.0, true);
    }
    questionElapsed_ = 0.0;
    lastInputAt_ = now_;
    questionShownAt_ = now_;
    questionCacheValid_ = false;
    wrongHeld_ = false;
    swapExpression_.clear();
    ClearAnswer();
    focusAnswer_ = true;
    feedback_.Show({ { Text(T_Skipped), fonts_.body, fonts_.body->FontSize, palette_.muted } },
        now_, 0.08f, 0.4f, 0.2f, 6.0f * uiScale_, 0.0f, false);
}

// Writes everything the account in use has answered to a CSV file next to
// the database, so the record can be kept or opened in a spreadsheet.
void App::ExportActiveAccount() {
    std::tm local{};
    const std::time_t now = std::time(nullptr);
#if defined(_MSC_VER)
    localtime_s(&local, &now);
#else
    local = *std::localtime(&now);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
    const std::filesystem::path directory = std::filesystem::path(databasePath_).parent_path();
    const std::string name = "simplemath-account" + std::to_string(database_.ActiveProfile())
        + "-" + stamp + ".csv";
    lastExportPath_ = (directory / name).string();
    int count = 0;
    if (!database_.ExportAttempts(lastExportPath_, count)) {
        ShowToast(Text(T_ExportFailed), 3.0, true);
        return;
    }
    char message[192];
    std::snprintf(message, sizeof(message), Text(T_Exported), count, name.c_str());
    ShowToast(message, 4.0);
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
    } else if (page == Page::History) {
        RefreshHistory();
    } else {
        RefreshAccounts();
    }
    if (page != Page::Settings) {
        // Half-finished account edits do not wait on the page.
        renaming_ = false;
        deleteConfirmId_ = 0;
        renameMessage_.clear();
        newAccountMessage_.clear();
    }
}

// What is practised. The question on the practice page is replaced at once,
// so a change is seen without answering a question that is no longer wanted.
void App::SetSubjectMask(int mask) {
    const int all = (1 << (kSubjectCount + 1)) - 2;
    mask &= all;
    // Everything chosen is the same as "all".
    if (mask == all) mask = 0;
    if (mask == configuration_.subjectMask) return;
    configuration_.subjectMask = mask;
    configuration_.subject = SubjectOfMask(mask);
    configuration_.topics = configuration_.subject == Subject::Mixed
        ? std::vector<int>{} : LoadTopics(configuration_.subject);
    database_.SetProfileSetting("subjects", mask);
    ApplyQuestionChange();
}

void App::ToggleSubject(int subject) {
    const int all = (1 << (kSubjectCount + 1)) - 2;
    int mask = configuration_.subjectMask == 0 ? all : configuration_.subjectMask;
    mask ^= 1 << subject;
    // Nothing chosen is the same as everything.
    if ((mask & all) == 0) mask = 0;
    SetSubjectMask(mask);
}

void App::SetTopics(std::vector<int> topics) {
    if (configuration_.subject == Subject::Mixed) return;
    configuration_.topics = std::move(topics);
    SaveTopics();
    ApplyQuestionChange();
}

void App::ToggleTopic(int topic) {
    if (configuration_.subject == Subject::Mixed) return;
    std::vector<int>& topics = configuration_.topics;
    const auto found = std::find(topics.begin(), topics.end(), topic);
    if (found != topics.end()) {
        topics.erase(found);
    } else {
        topics.push_back(topic);
        // Everything chosen is the same as "all".
        if (static_cast<int>(topics.size()) >= TopicChoiceCount(configuration_.subject)) topics.clear();
    }
    SaveTopics();
    ApplyQuestionChange();
}

void App::SetTerms(int terms) {
    terms = std::clamp(terms, 0, kMaxTerms);
    if (terms == configuration_.terms) return;
    configuration_.terms = terms;
    session_.SetTerms(terms);
    database_.SetProfileSetting("terms", terms);
    ApplyQuestionChange();
}

// A new question in place of the one on screen, without counting anything:
// what is practised has changed, and the old question would never be asked.
void App::ApplyQuestionChange() {
    session_.SetSubjects(configuration_.subjectMask);
    session_.SetTopics(configuration_.topics);
    session_.Replace();
    questionElapsed_ = 0.0;
    questionShownAt_ = now_;
    questionCacheValid_ = false;
    wrongHeld_ = false;
    swapExpression_.clear();
    ClearAnswer();
    focusAnswer_ = true;
}

void App::SetOperation(Operation operation) {
    if (configuration_.subject != Subject::Arithmetic) {
        SetSubjectMask(1 << static_cast<int>(Subject::Arithmetic));
    }
    SetTopics(operation == Operation::Mixed
        ? std::vector<int>{} : std::vector<int>{ static_cast<int>(operation) });
}

void App::SaveSkills() {
    for (int index = 1; index <= kSubjectCount; ++index) {
        const auto subject = static_cast<Subject>(index);
        database_.SetProfileSetting("skill." + std::to_string(index),
            static_cast<int>(std::lround(session_.Skill(subject) * 100.0)));
    }
}

void App::SetReplay(bool enabled) {
    replayEnabled_ = enabled;
    session_.EnableReplay(enabled);
    database_.SetProfileSetting("replay", enabled ? 1 : 0);
}

// How hard. A slider being dragged changes the setting many times a second:
// it is stored, and the question follows, when the slider is let go.
void App::SetDifficulty(int difficulty, bool persist) {
    configuration_.difficulty = std::clamp(difficulty, 1, kMaxDifficulty);
    configuration_.digits = 0;
    configuration_.mode = TrainingMode::Fixed;
    session_.SetDifficulty(configuration_.difficulty);
    if (persist) SaveDifficulty();
}

void App::SetDigits(int digits, bool persist) {
    configuration_.digits = std::clamp(digits, 0, kMaxDigits);
    if (configuration_.digits > 0) configuration_.mode = TrainingMode::Fixed;
    session_.SetDigits(configuration_.digits);
    configuration_.difficulty = session_.settings().difficulty;
    if (persist) SaveDifficulty();
}

void App::SetAdaptive(bool enabled) {
    configuration_.mode = enabled ? TrainingMode::Continuous : TrainingMode::Fixed;
    if (enabled) {
        configuration_.digits = 0;
        session_.EnableAdaptive();
    } else {
        session_.SetDifficulty(configuration_.difficulty);
    }
    SaveDifficulty();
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

// The colour is a keepsake of the level it unlocks at, kept by the account
// that earned it; it never gates content.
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
    database_.SetProfileSetting("accent", accent_);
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
    burst_.Clear();
    toast_.clear();
}

void App::ShowToast(const std::string& message, double seconds, bool error) {
    toast_ = message;
    toastError_ = error;
    toastUntil_ = now_ + seconds;
}

void App::RenderToast(const Layout& layout) {
    if (toast_.empty() || now_ >= toastUntil_) return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float size = fonts_.body->FontSize;
    const float boxWidth = TextWidth(fonts_.name, size, toast_.c_str()) + 36.0f * s;
    const float boxHeight = size * 1.36f + 18.0f * s;
    const float x = origin.x + layout.left + layout.width * 0.5f - boxWidth * 0.5f;
    // Under the question while practising, just below the header elsewhere:
    // there it would cover what the page is showing.
    const float y = page_ == Page::Practice
        ? origin.y + layout.bottom - boxHeight - 12.0f * s
        : origin.y + kHeaderHeight * s + 6.0f * s;
    // Red is kept for what went wrong; everything else is a quiet note.
    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + boxWidth, y + boxHeight),
        Rgba(toastError_ ? palette_.wrong : palette_.ink), boxHeight * 0.5f);
    // The name font: a note often carries an account name.
    DrawText(draw, fonts_.name, size, ImVec2(x + 18.0f * s, y + 9.0f * s), Rgba(palette_.onAccent), toast_.c_str());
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
    const ImVec2 cardPadding(26.0f * s, 21.0f * s);

    // Growth: where the level stands, how far the next one is, and the titles
    // still ahead. The same numbers the practice page shows in one line.
    {
        const float headingSize = fonts_.heading->FontSize;
        const float bodySize = ImGui::GetFont()->FontSize;
        const float headingLine = headingSize * 1.36f;
        const float bodyLine = bodySize * 1.36f;
        const float barHeight = 8.0f * s;
        const float chipHeight = 28.0f * s;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette_.surface);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, cardPadding);
        ImGui::BeginChild("Growth", ImVec2(width, (headingLine + barHeight + bodyLine + bodySize + chipHeight
            + 44.0f * s + cardPadding.y * 2.0f)),
            ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float inner = ImGui::GetContentRegionAvail().x;
        char levelText[32];
        std::snprintf(levelText, sizeof(levelText), Text(T_LevelFormat), level_.level);
        draw->AddText(fonts_.heading, headingSize, top, Rgba(palette_.accent), levelText);
        draw->AddText(fonts_.heading, headingSize,
            ImVec2(top.x + TextWidth(fonts_.heading, headingSize, levelText) + 14.0f * s, top.y),
            Rgba(palette_.ink), EvolutionName(level_.level));
        const bool capped = level_.XpNeeded() <= 0;
        char numbers[64];
        if (capped) {
            std::snprintf(numbers, sizeof(numbers), "%s", Text(T_FooterMaxLevel));
        } else {
            std::snprintf(numbers, sizeof(numbers), Text(T_GrowthXp), level_.XpInLevel(), level_.XpNeeded());
        }
        DrawRight(draw, fonts_.body, bodySize, top.x + inner, top.y + (headingLine - bodyLine) * 0.5f,
            Rgba(palette_.inkSoft), numbers);

        const float barTop = top.y + headingLine + 12.0f * s;
        draw->AddRectFilled(ImVec2(top.x, barTop), ImVec2(top.x + inner, barTop + barHeight),
            Rgba(WithAlpha(palette_.accent, 0.14f)), barHeight * 0.5f);
        if (level_.Fraction() > 0.0f) {
            draw->AddRectFilled(ImVec2(top.x, barTop),
                ImVec2(top.x + std::max(inner * level_.Fraction(), barHeight), barTop + barHeight),
                Rgba(palette_.accent), barHeight * 0.5f);
        }

        const float lineTop = barTop + barHeight + 12.0f * s;
        char toNext[64];
        if (capped) {
            toNext[0] = '\0';
        } else {
            std::snprintf(toNext, sizeof(toNext), Text(T_FooterToNext), level_.XpNeeded());
        }
        int weekXp = 0;
        for (const DailyStat& day : statistics_.week) weekXp += day.xp;
        const int todayXp = statistics_.week.empty() ? 0 : statistics_.week.back().xp;
        char earned[96];
        std::snprintf(earned, sizeof(earned), Text(T_GrowthEarned), todayXp, weekXp, level_.totalXp);
        if (toNext[0] != '\0') {
            draw->AddText(fonts_.body, bodySize, ImVec2(top.x, lineTop), Rgba(palette_.muted), toNext);
        }
        DrawRight(draw, fonts_.body, bodySize, top.x + inner, lineTop, Rgba(palette_.muted), earned);

        const float ladderTop = lineTop + bodyLine + 12.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(top.x, ladderTop));
        ImGui::TextDisabled("%s", Text(T_GrowthLadder));
        int step = 0;
        while (step < TitleCount() && TitleLevel(step) <= level_.level) ++step;
        if (step >= TitleCount()) {
            ImGui::SameLine(0.0f, 10.0f * s);
            ImGui::TextDisabled("%s", Text(T_GrowthLadderEnd));
        } else {
            const float labelWidth = TextWidth(fonts_.body, bodySize, Text(T_GrowthLadder));
            const float flowLeft = ImGui::GetCursorPosX() + labelWidth + 12.0f * s;
            const float flowRight = ImGui::GetCursorPosX() + inner;
            ChipFlow flow;
            flow.Begin(palette_, flowLeft, flowRight, ImGui::GetCursorPosY() - 4.0f * s, chipHeight, 8.0f * s);
            // As many upcoming titles as fit on the one row the card has for them.
            float used = 0.0f;
            for (int ahead = 0; step + ahead < TitleCount() && ahead < 3; ++ahead) {
                const int titleLevel = TitleLevel(step + ahead);
                char label[64];
                std::snprintf(label, sizeof(label), Text(T_TitleStep), titleLevel, EvolutionName(titleLevel));
                const float chipWidth = std::max(TextWidth(fonts_.body, bodySize, label) + 26.0f * chipHeight / 34.0f,
                    42.0f * chipHeight / 34.0f);
                if (ahead > 0 && used + chipWidth > flowRight - flowLeft) break;
                flow.Chip("ladder", label, ahead == 0, ahead > 0);
                used += chipWidth + 8.0f * s;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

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
    if (statistics_.totalSkipped > 0) {
        // Questions passed over are shown beside the count, never in it.
        char skipped[48];
        std::snprintf(skipped, sizeof(skipped), Text(T_SkippedCount), statistics_.totalSkipped);
        const std::string line = std::string(tiles[0].sub) + " " + Text(T_Dot) + " " + skipped;
        std::snprintf(tiles[0].sub, sizeof(tiles[0].sub), "%s", line.c_str());
    }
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
    const float tileHeight = 132.0f * s;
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

    // Speed by subject, topic and difficulty. Years of practice fill this
    // table with hundreds of rows, so it can be narrowed to one subject and
    // is ordered by how much was practised.
    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
    ImGui::TextUnformatted(Text(T_SkillTitle));
    ImGui::TextDisabled("%s", Text(T_SkillNote));
    if (statistics_.topics.empty()) {
        ImGui::TextDisabled("%s", Text(T_SkillEmpty));
    } else {
        ChipFlow flow;
        flow.Begin(palette_, ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + width,
            ImGui::GetCursorPosY() + 4.0f * s, 30.0f * s, 8.0f * s);
        if (flow.Chip("subject", Text(T_AllTopics), statsSubject_ == 0)) statsSubject_ = 0;
        for (int index = 1; index <= kSubjectCount; ++index) {
            if (flow.Chip("subject", SubjectName(static_cast<Subject>(index)), statsSubject_ == index)) {
                statsSubject_ = index;
            }
        }
        ImGui::SetCursorPosY(flow.Bottom() + 8.0f * s);

        std::vector<const TopicStat*> rows;
        for (const TopicStat& stat : statistics_.topics) {
            if (statsSubject_ == 0 || static_cast<int>(stat.subject) == statsSubject_) rows.push_back(&stat);
        }
        std::stable_sort(rows.begin(), rows.end(), [](const TopicStat* first, const TopicStat* second) {
            return first->answered > second->answered;
        });
        if (rows.empty()) {
            ImGui::TextDisabled("%s", Text(T_SkillEmpty));
        }
        double slowest = 0.1;
        for (const TopicStat* stat : rows) {
            if (stat->recentSamples > 0) slowest = std::max(slowest, stat->recentMedianSeconds);
        }
        if (!rows.empty() && ImGui::BeginTable("Skills", 7, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn(Text(T_Topic));
            ImGui::TableSetupColumn(Text(T_Level));
            ImGui::TableSetupColumn(Text(T_StatCount));
            ImGui::TableSetupColumn(Text(T_FirstTryRate));
            ImGui::TableSetupColumn(Text(T_HistoryMedian));
            ImGui::TableSetupColumn(Text(T_RecentMedian));
            ImGui::TableSetupColumn(Text(T_Trend));
            ImGui::TableHeadersRow();
            for (const TopicStat* row : rows) {
                const TopicStat& stat = *row;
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

    // Filters: subject, a topic of that subject, result and time range. Each
    // one says what it filters when nothing is filtered.
    std::vector<const char*> subjects;
    subjects.push_back(Text(T_AllSubjects));
    for (int index = 1; index <= kSubjectCount; ++index) {
        subjects.push_back(SubjectName(static_cast<Subject>(index)));
    }
    std::vector<const char*> topics;
    std::vector<int> topicIds;
    topics.push_back(Text(T_AllTopicList));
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
    const char* const results[] = { Text(T_AllResults), Text(T_Correct), Text(T_Wrong), Text(T_FilterSkipped) };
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
    if (ImGui::Combo("##historyResult", &historyResult_, results, 4)) RefreshHistory();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.0f * s);
    if (ImGui::Combo("##historyRange", &historyRange_, ranges, 3)) RefreshHistory();
    const auto matches = [&](const AttemptRecord& record) {
        if (historySubject_ > 0 && static_cast<int>(record.question.subject) != historySubject_) return false;
        if (historyTopic_ > 0 && record.question.topic != topicIds[historyTopic_]) return false;
        // A question that was passed over is neither right nor wrong.
        if (historyResult_ == 1 && (!record.correct || record.skipped)) return false;
        if (historyResult_ == 2 && (record.correct || record.skipped)) return false;
        if (historyResult_ == 3 && !record.skipped) return false;
        return true;
    };
    int visible = 0;
    for (const AttemptRecord& record : history_) {
        if (matches(record)) ++visible;
    }
    ImGui::TextDisabled(Text(T_HistoryCount), visible);

    const float tableHeight = std::max(220.0f * s, ImGui::GetContentRegionAvail().y * 0.7f);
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
            ImGui::TableNextColumn();
            if (record.skipped) ImGui::TextDisabled("%s", Text(T_Dash));
            else ImGui::TextUnformatted(NumberText(record.givenAnswer).c_str());
            ImGui::TableNextColumn();
            if (record.skipped) {
                ImGui::TextColored(palette_.muted, "%s", Text(T_FilterSkipped));
            } else {
                ImGui::TextColored(record.correct ? palette_.correct : palette_.wrong, "%s",
                    record.correct ? Text(T_Correct) : Text(T_Wrong));
            }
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

#ifdef SMM_UI_TEST
void App::TestDeleteAccount(const std::string& name) {
    for (const ProfileInfo& info : database_.ListProfiles()) {
        if (info.name == name) {
            DeleteAccount(info.id);
            return;
        }
    }
}
#endif

} // namespace smm
