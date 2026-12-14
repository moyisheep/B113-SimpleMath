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

// The part of a number after the decimal point, always in [0, 1).
float Frac(float value) {
    return value - std::floor(value);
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

// Length in bytes of the UTF-8 sequence that starts at `text`.
std::size_t SequenceLength(const char* text, const char* end) {
    const unsigned char lead = static_cast<unsigned char>(*text);
    std::size_t length = 1;
    if ((lead & 0xF8) == 0xF0) length = 4;
    else if ((lead & 0xF0) == 0xE0) length = 3;
    else if ((lead & 0xE0) == 0xC0) length = 2;
    return text + length <= end ? length : static_cast<std::size_t>(end - text);
}

// Whether `sequence` is one of the '|'-separated marks.
bool IsMark(const char* sequence, std::size_t length, const char* marks) {
    for (const char* mark = marks; *mark != '\0';) {
        const char* stop = std::strchr(mark, '|');
        const std::size_t size = stop != nullptr ? static_cast<std::size_t>(stop - mark) : std::strlen(mark);
        if (size == length && std::memcmp(mark, sequence, size) == 0) return true;
        if (stop == nullptr) break;
        mark = stop + 1;
    }
    return false;
}

// Breaks `text` into lines no wider than `maxWidth`. Latin words move down
// whole; Chinese breaks anywhere. A mark that may not open a line hangs past
// the right edge instead, and one that may not end a line goes down with what
// follows it, so a line never starts with 。，） or ends with （「.
std::vector<std::string> WrapLines(const char* text, float maxWidth) {
    static const char* const noStart = u8"。|，|、|；|：|！|？|）|」|』|】|》|〉|”|’|…|％|%|,|.|;|:|!|?";
    static const char* const noEnd = u8"（|「|『|【|《|〈|“|‘|(|[|{";
    std::vector<std::string> lines;
    const char* const end = text + std::strlen(text);
    const char* lineStart = text;
    const char* cursor = text;
    const char* lastSpace = nullptr;
    while (cursor < end) {
        const std::size_t length = SequenceLength(cursor, end);
        const bool space = length == 1 && *cursor == ' ';
        if (cursor > lineStart && ImGui::CalcTextSize(lineStart, cursor + length).x > maxWidth) {
            const char* cut = cursor;
            if (IsMark(cursor, length, noStart)) {
                cut = cursor + length;
            } else if (lastSpace != nullptr && !space) {
                cut = lastSpace + 1;
            }
            while (cut > lineStart) {
                const char* before = cut - 1;
                while (before > lineStart && (static_cast<unsigned char>(*before) & 0xC0) == 0x80) --before;
                if (before == lineStart || !IsMark(before, static_cast<std::size_t>(cut - before), noEnd)) break;
                cut = before;
            }
            const char* lineEnd = cut;
            while (lineEnd > lineStart && lineEnd[-1] == ' ') --lineEnd;
            lines.emplace_back(lineStart, lineEnd);
            lineStart = cut;
            lastSpace = nullptr;
            cursor = cut;
            continue;
        }
        if (space) lastSpace = cursor;
        cursor += length;
    }
    lines.emplace_back(lineStart, end);
    return lines;
}

// Small print, wrapped at `rightX` (an x relative to the window).
void WrappedText(const char* text, float rightX) {
    for (const std::string& line : WrapLines(text, rightX - ImGui::GetCursorPosX())) {
        ImGui::TextDisabled("%s", line.c_str());
    }
}

// Chains of terms are asked for by the number of terms, so multi-step sums
// have no topic of their own to choose.
bool SelectableOperation(int operation) {
    return operation != static_cast<int>(Operation::Sequence);
}

// The topics chosen for a subject are remembered as a bit mask: bit i is the
// i-th topic of the subject (for arithmetic, the i-th operation).
std::vector<int> TopicsOfMask(Subject subject, int mask) {
    std::vector<int> topics;
    if (subject == Subject::Arithmetic) {
        for (int operation = 1; operation <= kOperationCount; ++operation) {
            if (SelectableOperation(operation) && (mask & (1 << (operation - 1)))) topics.push_back(operation);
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
            if (id >= 1 && id <= kOperationCount && SelectableOperation(id)) mask |= 1 << (id - 1);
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

std::string TopicSettingKey(Subject subject) {
    return subject == Subject::Arithmetic ? "ops" : "topics." + std::to_string(static_cast<int>(subject));
}

// Lower-case copy, for searching.
std::string Lowered(const std::string& text) {
    std::string result = text;
    for (char& character : result) {
        if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
    }
    return result;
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

// What the account had chosen. The topics are kept one mask per subject, so
// a pick can span subjects; an empty pick means everything is practised.
void App::LoadPick() {
    configuration_.topics.clear();
    configuration_.subjectMask = 0;
    configuration_.subject = Subject::Mixed;
    const auto add = [this](const std::vector<int>& ids) {
        configuration_.topics.insert(configuration_.topics.end(), ids.begin(), ids.end());
    };
    if (database_.GetProfileSetting("pick.v", -1) >= 0) {
        for (int index = 1; index <= kSubjectCount; ++index) {
            const Subject subject = static_cast<Subject>(index);
            add(TopicsOfMask(subject, database_.GetProfileSetting("pick." + std::to_string(index), 0)));
        }
        return;
    }
    // Earlier versions chose a pool of subjects and, for one subject on its
    // own, the topics it had picked; the oldest chose one operation.
    const bool hasPool = database_.GetProfileSetting("subjects", -1) >= 0;
    const bool hasSubject = !hasPool && database_.GetProfileSetting("subject", -1) >= 0;
    if (!hasPool && !hasSubject) {
        const int operation = std::clamp(database_.GetProfileSetting("operation", 0), 0, kOperationCount);
        if (operation >= 1) configuration_.topics = { operation };
        return;
    }
    int mask = 0;
    if (hasPool) {
        mask = database_.GetProfileSetting("subjects", 0);
    } else {
        const int subject = std::clamp(database_.GetProfileSetting("subject", 0), 0, kSubjectCount);
        mask = subject >= 1 ? 1 << subject : 0;
    }
    // A single topic, which versions before the pool kept next to the subject.
    const int single = database_.GetProfileSetting("topic", 0);
    const bool hasSingle = single >= 1 && single <= kOperationCount;
    if (mask == 0) {
        // Mixed practice next to an operation meant that operation on its own.
        if (hasSubject && hasSingle) configuration_.topics = { single };
        return;
    }
    for (int index = 1; index <= kSubjectCount; ++index) {
        if ((mask & (1 << index)) == 0) continue;
        const Subject subject = static_cast<Subject>(index);
        const int stored = database_.GetProfileSetting(TopicSettingKey(subject), -1);
        std::vector<int> ids = stored >= 0 ? TopicsOfMask(subject, stored) : std::vector<int>{};
        const bool singleHere = (hasSingle || FindTopic(single) != nullptr) && TopicSubject(single) == subject;
        if (stored < 0 && singleHere) ids = { single };
        // No topic picked meant the whole subject.
        add(ids.empty() ? TopicsOf(subject) : ids);
    }
}

void App::SavePick() {
    for (int index = 1; index <= kSubjectCount; ++index) {
        const Subject subject = static_cast<Subject>(index);
        database_.SetProfileSetting("pick." + std::to_string(index), MaskOfTopics(subject, configuration_.topics));
    }
    database_.SetProfileSetting("pick.v", 1);
}

std::vector<int> App::TopicsOf(Subject subject) {
    if (subject == Subject::Arithmetic) {
        std::vector<int> ids;
        for (int operation = 1; operation <= kOperationCount; ++operation) {
            if (SelectableOperation(operation)) ids.push_back(operation);
        }
        return ids;
    }
    std::vector<int> ids;
    const int first = FirstTopicOf(subject);
    for (int index = 0; first >= 0 && index < TopicsInSubject(subject); ++index) {
        ids.push_back(Topic(first + index).id);
    }
    return ids;
}

bool App::IsPicked(int topic) const {
    return Contains(configuration_.topics, topic);
}

int App::PickedInSubject(Subject subject) const {
    int count = 0;
    for (int id : configuration_.topics) {
        if (TopicSubject(id) == subject) ++count;
    }
    return count;
}

// What the account has done that the honors look at. The record already in
// the database stands for an account that was here before they were counted.
void App::LoadHonors() {
    honors_ = HonorProgress();
    honorsDirty_ = false;
    lifetimeAnswered_ = statistics_.totalAnswered;
    honors_.totalAnswered = lifetimeAnswered_;
    honors_.bestStreak = profile_.bestStreak;
    honors_.todayAnswered = statistics_.todayAnswered;
    honors_.dayStreak = statistics_.longestStreak;
    for (const TopicStat& topic : statistics_.topics) {
        honors_.subjectsSeen |= 1 << static_cast<int>(topic.subject);
    }
    const int stored = database_.GetProfileSetting("honors.earned", -1);
    if (stored >= 0) {
        honorsEarned_ = stored;
        honors_.fastAnswers = database_.GetProfileSetting("honors.fast", 0);
        honors_.comebacks = database_.GetProfileSetting("honors.comeback", 0);
        honors_.piAnswers = database_.GetProfileSetting("honors.pi", 0);
        honors_.answer42 = database_.GetProfileSetting("honors.42", 0);
        honors_.palindromes = database_.GetProfileSetting("honors.palindrome", 0);
        honors_.nightAnswers = database_.GetProfileSetting("honors.night", 0);
        honors_.dawnAnswers = database_.GetProfileSetting("honors.dawn", 0);
        honors_.topLevelAnswers = database_.GetProfileSetting("honors.top", 0);
    } else {
        honorsEarned_ = 0;
        for (int index = 0; index < kHonorCount; ++index) {
            if (HonorEarned(index, honors_)) honorsEarned_ |= 1 << index;
        }
        honorsDirty_ = honorsEarned_ != 0;
    }
    worn_ = database_.GetProfileSetting("honors.worn", -1);
    if (worn_ < 0 || worn_ >= kHonorCount || (honorsEarned_ & (1 << worn_)) == 0) worn_ = -1;
}

void App::SaveHonors() {
    database_.SetProfileSetting("honors.earned", honorsEarned_);
    database_.SetProfileSetting("honors.fast", honors_.fastAnswers);
    database_.SetProfileSetting("honors.comeback", honors_.comebacks);
    database_.SetProfileSetting("honors.pi", honors_.piAnswers);
    database_.SetProfileSetting("honors.42", honors_.answer42);
    database_.SetProfileSetting("honors.palindrome", honors_.palindromes);
    database_.SetProfileSetting("honors.night", honors_.nightAnswers);
    database_.SetProfileSetting("honors.dawn", honors_.dawnAnswers);
    database_.SetProfileSetting("honors.top", honors_.topLevelAnswers);
    database_.SetProfileSetting("honors.worn", worn_);
    honorsDirty_ = false;
}

// Counts what the answer just given adds. Returns the first honor it earned,
// or -1.
int App::UpdateHonors(Subject subject, bool firstTry, double elapsed, int difficulty, bool eggPi, bool egg42,
    bool eggPalindrome) {
    if (firstTry && difficulty >= 3 && elapsed < 1.2) ++honors_.fastAnswers;
    if (!firstTry) ++honors_.comebacks;
    if (firstTry && difficulty >= kMaxDifficulty) ++honors_.topLevelAnswers;
    if (eggPi) ++honors_.piAnswers;
    if (egg42) ++honors_.answer42;
    if (eggPalindrome) ++honors_.palindromes;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_MSC_VER)
    localtime_s(&local, &now);
#else
    local = *std::localtime(&now);
#endif
    const int hour = local.tm_hour;
    if (hour < 5) {
        ++honors_.nightAnswers;
    } else if (hour < 7) {
        ++honors_.dawnAnswers;
    }
    honors_.subjectsSeen |= 1 << static_cast<int>(subject);
    honors_.bestStreak = std::max(profile_.bestStreak, session_.streak());
    ++lifetimeAnswered_;
    honors_.totalAnswered = lifetimeAnswered_;
    honors_.todayAnswered = todayBase_ + session_.answered();
    honors_.dayStreak = std::max(honors_.dayStreak, statistics_.longestStreak);
    honorsDirty_ = true;
    int earned = -1;
    for (int index = 0; index < kHonorCount; ++index) {
        if ((honorsEarned_ & (1 << index)) != 0 || !HonorEarned(index, honors_)) continue;
        honorsEarned_ |= 1 << index;
        if (earned < 0) earned = index;
    }
    // A new title is never lost, whatever happens to the window.
    if (earned >= 0) SaveHonors();
    return earned;
}

// The title shown beside the level: the honor the account wears, or the one
// its level has earned.
std::string App::WornTitle() const {
    if (worn_ >= 0 && worn_ < kHonorCount && (honorsEarned_ & (1 << worn_)) != 0) {
        return Text(Honor(worn_).title);
    }
    return EvolutionName(level_.level);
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
    // Which topics to practise; nothing picked means everything.
    LoadPick();
    LoadHonors();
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
    if (honorsDirty_) SaveHonors();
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
    sparks_.Clear();
    rings_.clear();
    sweep_[0].Clear();
    sweep_[1].Clear();
    for (FxBurst& fireworks : fireworks_) fireworks.Clear();
    egg_.Clear();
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
    if (honorsDirty_) SaveHonors();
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
        // Escape first puts away the training settings, then clears the answer.
        if (trainingPanel_) {
            CloseTrainingPanel();
        } else {
            clearRequested_ = true;
        }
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
    Layout layout;
    layout.width = std::min(920.0f * s, width - margin * 2.0f);
    layout.left = (width - layout.width) * 0.5f;
    layout.top = (kHeaderHeight + (page_ == Page::Practice ? 16.0f : 12.0f)) * s;
    layout.bottom = page_ == Page::Practice ? height - kFooterHeight * s : height - 22.0f * s;

    // Nothing under the training settings can be used while they are open.
    ImGui::BeginDisabled(page_ == Page::Practice && trainingPanel_);
    RenderHeader(layout);
    ImGui::EndDisabled();
    if (page_ == Page::Practice) {
        RenderPractice(layout);
        RenderFooter(layout);
        if (trainingPanel_) RenderTrainingPanel();
    } else if (page_ == Page::Library) {
        RenderLibrary(layout);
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

// Pieces thrown from one point. The seed makes each effect repeatable: the
// same level or streak always looks the same.
void App::Throw(FxBurst& burst, const ImVec2& origin, int count, float direction, float spread,
    float minSpeed, float maxSpeed, float seconds, unsigned int seed, FxShape shape, float gravity,
    float delay) {
    std::mt19937 random(seed);
    const std::vector<ImVec4> colors = { palette_.gold, palette_.accent,
        Mix(palette_.gold, palette_.accent, 0.5f), palette_.correct };
    burst.Launch(origin, count, direction, spread, minSpeed, maxSpeed, colors, random, now_, seconds,
        shape, gravity, delay);
}

// Confetti thrown up and outwards from both ends of a line of text.
void App::Celebrate(const ImVec2& anchor, int count, float speed, float seconds, unsigned int seed,
    FxShape shape, float delay) {
    const float side = 64.0f * uiScale_;
    const int half = std::max(1, count / 2);
    burst_.Clear();
    Throw(burst_, ImVec2(anchor.x - side, anchor.y), half, -2.36f, 1.2f, speed * 0.45f, speed,
        seconds, seed, shape, 560.0f, delay);
    Throw(burst_, ImVec2(anchor.x + side, anchor.y), half, -0.79f, 1.2f, speed * 0.45f, speed,
        seconds, seed + 1u, shape, 560.0f, delay);
}

// A ring that widens and fades. Only a few are ever alive at once.
void App::Ripple(const ImVec2& origin, double startTime, float seconds, float fromRadius, float toRadius,
    float width, const ImVec4& color) {
    rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [this](const FxRing& ring) {
        return now_ - ring.start > ring.seconds;
    }), rings_.end());
    if (rings_.size() >= 12) rings_.erase(rings_.begin());
    FxRing ring;
    ring.Launch(origin, startTime, seconds, fromRadius, toRadius, width, color);
    rings_.push_back(ring);
}

// Two streaks of light that run from the middle of the stage to its edges.
void App::Shockwave(float y, const ImVec4& color) {
    const float s = uiScale_;
    const float half = ImGui::GetWindowWidth() * 0.46f;
    const float middle = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() * 0.5f;
    for (int index = 0; index < 2; ++index) {
        const float to = index == 0 ? middle - half : middle + half;
        sweep_[index].Launch(ImVec2(middle, y), ImVec2(to, y), now_, 0.6f, 140.0f * s, 1.5f * s, color);
    }
}

// Three bursts that open in the air above a point, one after another.
void App::Fireworks(const ImVec2& center, unsigned int seed) {
    const float s = uiScale_;
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (int index = 0; index < 3; ++index) {
        fireworks_[index].Clear();
        const ImVec2 at(center.x + (unit(random) - 0.5f) * 380.0f * s, center.y - (20.0f + unit(random) * 70.0f) * s);
        Throw(fireworks_[index], at, 26, -1.5708f, 6.2832f, 150.0f * s, 400.0f * s, 1.3f,
            seed + static_cast<unsigned int>(index) * 31u, FxShape::Dot, 160.0f, index * 0.2f);
    }
}

// The small effect that follows a right answer. Six kinds take turns, so no
// two answers in a row look the same, and every sixth one rests.
void App::AnswerEffect(int answered, unsigned int seed) {
    const float s = uiScale_;
    const ImVec2 bottom((slotMin_.x + slotMax_.x) * 0.5f, slotMax_.y);
    const ImVec2 center((slotMin_.x + slotMax_.x) * 0.5f, (slotMin_.y + slotMax_.y) * 0.5f);
    const float halfHeight = (slotMax_.y - slotMin_.y) * 0.5f;
    sparks_.Clear();
    switch (answered % 6) {
    case 0: // dots drifting up from under the box
        Throw(sparks_, bottom, 12, -1.5708f, 2.2f, 90.0f * s, 230.0f * s, 0.9f, seed, FxShape::Dot, -90.0f, 0.0f);
        break;
    case 1: // one ring
        Ripple(center, now_, 0.55f, halfHeight * 0.6f, halfHeight + 44.0f * s, 2.0f * s, palette_.correct);
        break;
    case 2: // two rings, the second a beat later
        Ripple(center, now_, 0.55f, halfHeight * 0.6f, halfHeight + 34.0f * s, 2.0f * s, palette_.correct);
        Ripple(center, now_ + 0.13, 0.6f, halfHeight * 0.6f, halfHeight + 58.0f * s, 1.5f * s, palette_.accent);
        break;
    case 3: // a streak of light under the box
        sweep_[0].Launch(ImVec2(slotMin_.x, slotMax_.y + 3.0f * s), ImVec2(slotMax_.x, slotMax_.y + 3.0f * s),
            now_, 0.55f, 70.0f * s, 2.0f * s, palette_.correct);
        break;
    case 4: // plus signs from the two lower corners
        Throw(sparks_, ImVec2(slotMin_.x, slotMax_.y), 5, -1.9f, 0.9f, 80.0f * s, 200.0f * s, 0.9f, seed,
            FxShape::Plus, -110.0f, 0.0f);
        Throw(sparks_, ImVec2(slotMax_.x, slotMax_.y), 5, -1.24f, 0.9f, 80.0f * s, 200.0f * s, 0.9f, seed + 7u,
            FxShape::Plus, -110.0f, 0.0f);
        break;
    default: // a rest
        break;
    }
}

// A hidden remark under the feedback line. One at a time, and not too often.
void App::ShowEgg(const std::string& text, const ImVec4& color) {
    egg_.Show({ { text, fonts_.body, fonts_.body->FontSize, color } }, now_, 0.25f, 2.2f, 0.4f,
        8.0f * uiScale_, 0.02f, false);
    eggUntil_ = now_ + 15.0;
}

// The head of a page: its title, a line of small print, and a hairline under
// them. Leaves the cursor on the content that follows.
void App::PageHead(const Layout& layout, const char* title, const char* note) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left, origin.y + layout.top));
    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (note != nullptr && note[0] != '\0') {
        ImGui::SetCursorPosX(layout.left);
        ImGui::TextDisabled("%s", note);
    }
    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(at, ImVec2(at.x + layout.width, at.y), Rgba(palette_.hairline), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
}

// A quiet button: plain text on the page, a faint pill under the pointer.
bool App::TextButton(const char* id, const char* label, const ImVec2& size, const ImVec4& color) {
    const ImVec4 nothing(0.0f, 0.0f, 0.0f, 0.0f);
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_Button, nothing);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    ImGui::PopID();
    return clicked;
}

void App::Grid::Begin(App* owner, ImDrawList* list, float leftX, float totalWidth, int columns, float row) {
    app = owner;
    draw = list;
    left = leftX;
    width = totalWidth;
    rowHeight = row;
    count = columns;
    pad = 12.0f * owner->uiScale_;
    natural.assign(columns, 0.0f);
    share.assign(columns, 0.0f);
    right.assign(columns, 0);
    x.assign(columns, 0.0f);
    cell.assign(columns, 0.0f);
}

void App::Grid::Measure(int column, const char* text, ImFont* font, float size) {
    const float inside = (column == 0 ? 0.0f : pad) + (column == count - 1 ? 0.0f : pad);
    natural[column] = std::max(natural[column], TextWidth(font, size, text) + inside);
}

void App::Grid::LayOut() {
    float total = 0.0f;
    float fixed = 0.0f;
    float flexible = 0.0f;
    float shares = 0.0f;
    for (int index = 0; index < count; ++index) {
        total += natural[index];
        shares += share[index];
        if (share[index] > 0.0f) flexible += natural[index];
        else fixed += natural[index];
    }
    // Too narrow for everything: the columns that can give way shrink first,
    // down to two fifths of their width; only then does every column give a little.
    float give = 1.0f;
    float all = 1.0f;
    if (total > width) {
        const float floor = fixed + flexible * 0.4f;
        if (floor <= width && flexible > 0.0f) {
            give = (width - fixed) / flexible;
        } else if (floor > 0.0f) {
            give = 0.4f;
            all = width / floor;
        }
    }
    const float slack = std::max(0.0f, width - total);
    float at = left;
    for (int index = 0; index < count; ++index) {
        const float scale = (share[index] > 0.0f ? give : 1.0f) * all;
        cell[index] = natural[index] * scale + (shares > 0.0f ? slack * share[index] / shares : 0.0f);
        x[index] = at;
        at += cell[index];
    }
}

void App::Grid::Header(const char* const* titles, ImFont* font, float size, const ImVec4& color) {
    top = ImGui::GetCursorScreenPos().y;
    ImGui::Dummy(ImVec2(width, rowHeight));
    for (int index = 0; index < count; ++index) Cell(index, titles[index], font, size, color);
    draw->AddLine(ImVec2(left, top + rowHeight), ImVec2(left + width, top + rowHeight),
        Rgba(app->palette_.hairline), 1.0f);
}

bool App::Grid::Row() {
    top = ImGui::GetCursorScreenPos().y;
    ImGui::Dummy(ImVec2(width, rowHeight));
    const bool hovered = ImGui::IsMouseHoveringRect(ImVec2(left, top),
        ImVec2(left + width, top + rowHeight));
    if (hovered) {
        draw->AddRectFilled(ImVec2(left, top), ImVec2(left + width, top + rowHeight),
            Rgba(WithAlpha(app->palette_.surfaceHover, 0.7f)));
    }
    return hovered;
}

void App::Grid::Cell(int column, const char* text, ImFont* font, float size, const ImVec4& color) {
    const float padLeft = column == 0 ? 0.0f : pad;
    const float padRight = column == count - 1 ? 0.0f : pad;
    const float room = cell[column] - padLeft - padRight;
    const float textTop = top + (rowHeight - size * 1.36f) * 0.5f;
    std::string shown = text;
    if (TextWidth(font, size, text) > room) {
        shown = app->FitText(font, size, text, room);
        // What was cut away is still there, under the pointer.
        if (ImGui::IsMouseHoveringRect(ImVec2(x[column], top), ImVec2(x[column] + cell[column], top + rowHeight))) {
            ImGui::SetTooltip("%s", text);
        }
    }
    const float textWidth = TextWidth(font, size, shown.c_str());
    const float at = right[column] ? x[column] + cell[column] - padRight - textWidth : x[column] + padLeft;
    draw->AddText(font, size, ImVec2(at, textTop), Rgba(color), shown.c_str());
}

float App::Grid::Tail(int column, const char* text, ImFont* font, float size) const {
    const float padLeft = column == 0 ? 0.0f : pad;
    const float padRight = column == count - 1 ? 0.0f : pad;
    const float room = cell[column] - padLeft - padRight;
    const float textWidth = std::min(room, TextWidth(font, size, text));
    return right[column] ? x[column] + padLeft : x[column] + padLeft + textWidth + pad;
}

void App::Grid::EndRow() {
    draw->AddLine(ImVec2(left, top + rowHeight), ImVec2(left + width, top + rowHeight),
        Rgba(app->palette_.hairline), 1.0f);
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
    const char* const labels[5] = {
        Text(T_NavPractice), Text(T_NavLibrary), Text(T_NavStatistics), Text(T_NavHistory), Text(T_NavSettings)
    };
    const Page pages[5] = { Page::Practice, Page::Library, Page::Statistics, Page::History, Page::Settings };
    const float headingSize = fonts_.heading->FontSize;
    const float bodySize = fonts_.body->FontSize;
    const float padding = 14.0f * s;
    const float tabHeight = 34.0f * s;
    const float spacing = 4.0f * s;
    float widths[5];
    float total = 0.0f;
    for (int index = 0; index < 5; ++index) {
        widths[index] = TextWidth(fonts_.body, bodySize, labels[index]) + padding * 2.0f;
        total += widths[index] + (index > 0 ? spacing : 0.0f);
    }
    const float tabLeft = x + layout.width - total;
    const float tabTop = top + 15.0f * s;

    // Brand and level. In a narrow window the pieces give way in turn so the
    // navigation is never overlapped: the account name first, then the title,
    // then the brand's name, leaving its mark.
    const float brandTop = top + 21.0f * s;
    const float markRight = x + 20.0f * s;
    const float brandWidth = 20.0f * s + TextWidth(fonts_.heading, headingSize, Text(T_Brand));
    char levelText[32];
    std::snprintf(levelText, sizeof(levelText), Text(T_LevelFormat), level.level);
    const float levelWidth = TextWidth(fonts_.body, bodySize, levelText);
    const std::string title = WornTitle();
    const float titleWidth = TextWidth(fonts_.body, bodySize, title.c_str());
    const std::string& account = database_.ActiveProfileName();
    const float levelGap = 26.0f * s;
    const float titleGap = 10.0f * s;
    const float nameGap = 14.0f * s;
    const float room = tabLeft - x - 24.0f * s;
    const float withoutName = brandWidth + levelGap + levelWidth + titleGap + titleWidth;
    const bool showBrand = room >= brandWidth + levelGap + levelWidth;
    const bool showTitle = showBrand && room >= withoutName;
    const float nameRoom = room - withoutName - nameGap;
    const bool showAccount = showTitle && !account.empty() && nameRoom >= 36.0f * s;

    draw->AddRectFilled(ImVec2(x, brandTop + 9.0f * s), ImVec2(x + 10.0f * s, brandTop + 19.0f * s),
        Rgba(palette_.accent), 3.0f * s);
    if (showBrand) {
        DrawText(draw, fonts_.heading, headingSize, ImVec2(markRight, brandTop), Rgba(palette_.ink), Text(T_Brand));
    }
    // The brand keeps a secret: five quick clicks say hello.
    ImGui::SetCursorScreenPos(ImVec2(x - 4.0f * s, brandTop - 2.0f * s));
    if (ImGui::InvisibleButton("##brand", ImVec2((showBrand ? brandWidth : 10.0f * s) + 8.0f * s, 26.0f * s))) {
        logoClicks_ = now_ - logoClickAt_ < 1.5 ? logoClicks_ + 1 : 1;
        logoClickAt_ = now_;
        if (logoClicks_ >= 5) {
            logoClicks_ = 0;
            ShowToast(Text(T_EggHello), 3.5);
        }
    }

    // The level swells in gold for a moment after a level up.
    const float bump = flashing ? std::sin(3.14159f * std::min(1.0f, flash / 0.5f)) : 0.0f;
    const float levelSize = bodySize * (1.0f + 0.3f * bump);
    const float levelX = (showBrand ? x + brandWidth : markRight) + levelGap;
    const float levelTop = brandTop + fonts_.heading->Ascent - fonts_.body->Ascent;
    DrawText(draw, fonts_.body, levelSize, ImVec2(levelX, levelTop - (levelSize - bodySize)),
        Rgba(flashing ? Mix(palette_.gold, palette_.accent, flash / kLevelFlashSeconds) : palette_.accent),
        levelText);
    const float titleX = levelX + levelWidth + titleGap;
    if (showTitle) {
        DrawText(draw, fonts_.body, bodySize, ImVec2(titleX, levelTop), Rgba(palette_.inkSoft), title.c_str());
    }

    // The account in use, small and quiet, and the way to change it. Drawn
    // with the name font, which carries every common Chinese character.
    if (showAccount) {
        const float nameX = titleX + titleWidth + nameGap;
        const std::string shown = FitText(fonts_.name, bodySize, account, nameRoom);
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
    for (int index = 0; index < 5; ++index) {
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
    if (measure) {
        x += width + gap;
        return false;
    }
    ImGui::SetCursorPos(ImVec2(x, top));
    // Buttons in different groups may share a label ("1" as a level and as a
    // digit count), so every group has its own identifier scope.
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, (chipHeight - size) * 0.5f));
    // A chosen chip is a tinted outline, never a solid block: the page stays
    // calm however many of them are on.
    const ImVec4 nothing(0.0f, 0.0f, 0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, selected ? colors.accentSoft : nothing);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, locked ? nothing
        : (selected ? WithAlpha(colors.accent, 0.16f) : colors.surfaceHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,
        selected ? WithAlpha(colors.accent, 0.22f) : colors.surfaceHover);
    ImGui::PushStyleColor(ImGuiCol_Text,
        locked ? colors.faint : (selected ? colors.accent : colors.inkSoft));
    const bool clicked = ImGui::Button(label, ImVec2(width, chipHeight));
    const ImVec2 boxMin = ImGui::GetItemRectMin();
    const ImVec2 boxMax = ImGui::GetItemRectMax();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::GetWindowDrawList()->AddRect(boxMin, boxMax,
        Rgba(selected ? WithAlpha(colors.accent, 0.6f) : (locked ? WithAlpha(colors.hairline, 0.6f) : colors.hairline)),
        ImGui::GetStyle().FrameRounding, ImDrawFlags_None, 1.0f);
    if (dot != nullptr) {
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(boxMin.x + 14.0f * scale, boxMin.y + chipHeight * 0.5f), 5.0f * scale, Rgba(*dot));
    }
    ImGui::PopID();
    x += width + gap;
    return clicked;
}

void App::ChipFlow::Text(const char* text) {
    const std::vector<std::string> lines = WrapLines(text, right - left);
    rows = static_cast<int>(lines.size());
    x = left;
    if (measure) return;
    ImGui::SetCursorPos(ImVec2(left, top));
    for (const std::string& line : lines) {
        ImGui::TextDisabled("%s", line.c_str());
    }
}

void App::Panel::Begin(const char* title, const char* hint) {
    const float s = app->uiScale_;
    left = ImGui::GetCursorPosX();
    if (sections++ > 0) {
        const ImVec2 origin = ImGui::GetWindowPos();
        const float y = ImGui::GetCursorScreenPos().y - 11.0f * s;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(origin.x + left, y), ImVec2(origin.x + left + width, y),
            Rgba(app->palette_.hairline), 1.0f);
    }
    top = ImGui::GetCursorPosY();
    groups = 0;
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
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 22.0f * app->uiScale_);
}

void App::RenderSettings(const Layout& layout) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float bodySize = fonts_.body->FontSize;
    const ImVec2 padding = ImGui::GetStyle().WindowPadding;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left, origin.y + layout.top));

    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(Text(T_SettingsTitle));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

    // Tabs: who is using the computer, and how the window looks. What to
    // practise lives beside the question, on the practice page. Every line
    // starts at the page's left edge, wherever the line above it ended.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* const tabLabels[2] = { Text(T_SettingsAccount), Text(T_SettingsDisplay) };
    const float tabHeight = 34.0f * s;
    const float tabTop = ImGui::GetCursorPosY();
    ImGui::SetCursorPosX(layout.left);
    for (int index = 0; index < 2; ++index) {
        if (index > 0) ImGui::SameLine(0.0f, 4.0f * s);
        const bool active = settingsTab_ == index;
        const float width = TextWidth(fonts_.body, bodySize, tabLabels[index]) + 24.0f * s;
        if (TextButton("tab", tabLabels[index], ImVec2(width, tabHeight),
            active ? palette_.accent : palette_.muted)) {
            settingsTab_ = index;
        }
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        if (active) {
            draw->AddRectFilled(ImVec2(boxMin.x + 12.0f * s, boxMax.y - 2.0f * s),
                ImVec2(boxMax.x - 12.0f * s, boxMax.y), Rgba(palette_.accent), 2.0f * s);
        }
    }
    // A hairline under the tabs, across the page, as on every other page.
    ImGui::SetCursorPos(ImVec2(layout.left, tabTop + tabHeight));
    const ImVec2 under = ImGui::GetCursorScreenPos();
    draw->AddLine(under, ImVec2(under.x + layout.width, under.y), Rgba(palette_.hairline), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

    // The title and the tabs stay where they are; the sections under them
    // scroll. The child starts one padding to the left, so its content lines
    // up with the title above it.
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left - padding.x,
        ImGui::GetCursorScreenPos().y - padding.y));
    // Child windows ignore WindowPadding unless this flag is set; without it
    // the page text sits flush against the left edge.
    ImGui::BeginChild("MainContent",
        ImVec2(layout.width + padding.x * 2.0f, ImGui::GetContentRegionAvail().y + padding.y),
        ImGuiChildFlags_AlwaysUseWindowPadding);

    Panel panel;
    panel.app = this;
    // A column of comfortable reading width, however wide the window is.
    panel.width = std::min(ImGui::GetContentRegionAvail().x, 720.0f * s);
    panel.labelWidth = 86.0f * s;
    if (settingsTab_ == 0) {
        RenderSettingsAccount(panel);
    } else {
        RenderSettingsDisplay(panel);
    }
    ImGui::EndChild();
}

void App::OpenTrainingPanel() {
    if (trainingPanel_) return;
    trainingPanel_ = true;
    trainingOpenedAt_ = now_;
}

void App::CloseTrainingPanel() {
    if (sliderMoved_ != 0) {
        // The card went away while a slider was held: store what it was set to.
        SaveDifficulty();
        if (sliderMoved_ == 3) database_.SetProfileSetting("terms", configuration_.terms);
        sliderMoved_ = 0;
    }
    trainingPanel_ = false;
}

// Every topic of every subject, with one sample question each. Built once:
// the samples are the same every time the library is opened.
void App::BuildLibrary() {
    if (!library_.empty()) return;
    QuestionGenerator generator(20261214u);
    for (int subjectIndex = 1; subjectIndex <= kSubjectCount; ++subjectIndex) {
        const Subject subject = static_cast<Subject>(subjectIndex);
        for (int id : TopicsOf(subject)) {
            LibraryTopic topic;
            topic.id = id;
            topic.subject = subject;
            if (subject == Subject::Arithmetic) {
                topic.example = generator.Generate(static_cast<Operation>(id), 2).Expression();
            } else {
                const TopicInfo* info = FindTopic(id);
                topic.titleId = info->title;
                topic.minDifficulty = info->minDifficulty;
                topic.example = generator.Generate(subject, id, std::max(info->minDifficulty, 2)).Expression();
            }
            library_.push_back(std::move(topic));
        }
    }
}

// What the pick says in a few words: everything, a few names, or a count.
std::string App::PickSummary(float maxWidth) const {
    char text[200];
    if (configuration_.topics.empty()) {
        std::snprintf(text, sizeof(text), Text(T_PickAll), kOperationCount - 1 + TopicCount());
        return text;
    }
    if (configuration_.topics.size() > 3) {
        std::snprintf(text, sizeof(text), Text(T_PickCount), static_cast<int>(configuration_.topics.size()));
        return text;
    }
    std::string names;
    for (std::size_t index = 0; index < configuration_.topics.size(); ++index) {
        if (index > 0) names += Text(T_ListSeparator);
        const int id = configuration_.topics[index];
        names += TopicSubject(id) == Subject::Arithmetic
            ? OperationName(static_cast<Operation>(id)) : TopicTitle(id);
    }
    return FitText(fonts_.body, fonts_.body->FontSize, names, maxWidth);
}

// The library: every topic of every subject as tiles to pick. Nothing picked
// means everything is practised. One subject is shown at a time, chosen in
// the rail, or all of them stacked; the search narrows what is shown.
void App::RenderLibrary(const Layout& layout) {
    BuildLibrary();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float bodySize = fonts_.body->FontSize;
    const float bodyLine = bodySize * 1.36f;
    const float captionSize = fonts_.caption->FontSize;
    const float captionLine = captionSize * 1.36f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float left = origin.x + layout.left;
    const float right = left + layout.width;
    const ImVec4 nothing(0.0f, 0.0f, 0.0f, 0.0f);

    // A quiet button: plain text, a faint pill under the pointer.
    const auto ghost = [&](const char* id, const char* label, float x, float top, float height,
        const ImVec4& color, float size) {
        const float width = TextWidth(fonts_.body, size, label) + 24.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(x, top));
        return TextButton(id, label, ImVec2(width, height), color);
    };

    // Title, the way back to the question, and a line of small print.
    ImGui::SetCursorScreenPos(ImVec2(left, origin.y + layout.top));
    ImGui::PushFont(fonts_.heading);
    ImGui::TextUnformatted(Text(T_LibraryTitle));
    ImGui::PopFont();
    {
        const float width = TextWidth(fonts_.body, bodySize, Text(T_StartPractice)) + 24.0f * s;
        if (ghost("##start", Text(T_StartPractice), right - width, origin.y + layout.top - 3.0f * s,
            38.0f * s, palette_.accent, bodySize)) {
            Navigate(Page::Practice);
        }
        // The one action on the page that is meant to be found: a thin outline.
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        draw->AddRect(boxMin, boxMax, Rgba(WithAlpha(palette_.accent, 0.55f)), 19.0f * s, ImDrawFlags_None, 1.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(left, ImGui::GetCursorScreenPos().y));
    ImGui::TextDisabled("%s", Text(T_LibraryNote));

    // Search at the left, what is picked at the right.
    const float searchTop = ImGui::GetCursorScreenPos().y + 12.0f * s;
    ImGui::SetCursorScreenPos(ImVec2(left, searchTop));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, nothing);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, nothing);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, nothing);
    ImGui::SetNextItemWidth(260.0f * s);
    ImGui::InputTextWithHint("##search", Text(T_SearchTopics), librarySearch_, sizeof(librarySearch_));
    const ImVec2 fieldMin = ImGui::GetItemRectMin();
    const ImVec2 fieldMax = ImGui::GetItemRectMax();
    ImGui::PopStyleColor(3);
    draw->AddLine(ImVec2(fieldMin.x, fieldMax.y), ImVec2(fieldMax.x, fieldMax.y),
        Rgba(ImGui::IsItemActive() ? palette_.accent : palette_.hairline), 1.0f);

    const float resetWidth = TextWidth(fonts_.body, bodySize, Text(T_ResetPick)) + 24.0f * s;
    const float summaryRight = configuration_.topics.empty() ? right : right - resetWidth - 2.0f * s;
    const std::string summary = PickSummary(summaryRight - fieldMax.x - 20.0f * s);
    DrawRight(draw, fonts_.body, bodySize, summaryRight,
        searchTop + (fieldMax.y - fieldMin.y - bodyLine) * 0.5f, Rgba(palette_.inkSoft), summary.c_str());
    if (!configuration_.topics.empty()
        && ghost("##reset", Text(T_ResetPick), right - resetWidth, searchTop + 1.0f * s,
            fieldMax.y - fieldMin.y - 2.0f * s, palette_.accent, bodySize)) {
        SetPick({});
    }

    // The rail: which subject is shown, and how much of it is picked.
    const float bodyTop = fieldMax.y + 22.0f * s;
    const float railWidth = 150.0f * s;
    const float railRow = 32.0f * s;
    const std::string needle = Lowered(librarySearch_);
    for (int index = 0; index <= kSubjectCount; ++index) {
        const float top = bodyTop + index * railRow;
        const bool active = librarySubject_ == index;
        ImGui::SetCursorScreenPos(ImVec2(left, top));
        ImGui::PushID(index);
        const bool clicked = ImGui::InvisibleButton("##rail", ImVec2(railWidth, railRow));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        if (ImGui::IsItemHovered() && !active) {
            draw->AddRectFilled(boxMin, ImVec2(boxMin.x + railWidth, boxMin.y + railRow),
                Rgba(palette_.surfaceHover), 8.0f * s);
        }
        if (active) {
            draw->AddRectFilled(ImVec2(boxMin.x, boxMin.y + 9.0f * s),
                ImVec2(boxMin.x + 3.0f * s, boxMin.y + railRow - 9.0f * s), Rgba(palette_.accent), 1.5f * s);
        }
        const char* name = index == 0 ? Text(T_AllSubjectsRail) : SubjectName(static_cast<Subject>(index));
        draw->AddText(fonts_.body, bodySize, ImVec2(boxMin.x + 14.0f * s, boxMin.y + (railRow - bodyLine) * 0.5f),
            Rgba(active ? palette_.accent : palette_.inkSoft), name);
        int total = 0;
        int picked = 0;
        for (const LibraryTopic& topic : library_) {
            if (index != 0 && static_cast<int>(topic.subject) != index) continue;
            ++total;
            if (IsPicked(topic.id)) ++picked;
        }
        char count[32];
        std::snprintf(count, sizeof(count), "%d/%d", picked, total);
        DrawRight(draw, fonts_.caption, captionSize, boxMin.x + railWidth - 10.0f * s,
            boxMin.y + (railRow - captionLine) * 0.5f, Rgba(palette_.muted), count);
        if (clicked) librarySubject_ = index;
        ImGui::PopID();
    }

    // The tiles, in the only scrollbar on the page.
    const float gridLeft = left + railWidth + 30.0f * s;
    ImGui::SetCursorScreenPos(ImVec2(gridLeft, bodyTop));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, nothing);
    ImGui::BeginChild("LibraryGrid", ImVec2(right - gridLeft, ImGui::GetContentRegionAvail().y));
    ImDrawList* grid = ImGui::GetWindowDrawList();
    const ImVec2 gridOrigin = ImGui::GetWindowPos();
    const float gridWidth = ImGui::GetContentRegionAvail().x;
    const float gap = 10.0f * s;
    const float tileHeight = 88.0f * s;
    const float headerHeight = 40.0f * s;
    const int columns = std::clamp(static_cast<int>((gridWidth + gap) / (200.0f * s)), 1, 4);
    const float tileWidth = (gridWidth - gap * (columns - 1)) / columns;
    float y = 0.0f;
    bool any = false;
    tileCenters_.clear();
    libraryShown_ = 0;
    for (int subjectIndex = 1; subjectIndex <= kSubjectCount; ++subjectIndex) {
        if (librarySubject_ != 0 && librarySubject_ != subjectIndex) continue;
        const Subject subject = static_cast<Subject>(subjectIndex);
        std::vector<const LibraryTopic*> shown;
        std::vector<int> ids;
        for (const LibraryTopic& topic : library_) {
            if (topic.subject != subject) continue;
            ids.push_back(topic.id);
            // The name is read every time, so it follows the language.
            const std::string title = topic.subject == Subject::Arithmetic
                ? OperationName(static_cast<Operation>(topic.id)) : Text(topic.titleId);
            if (needle.empty() || Lowered(title).find(needle) != std::string::npos) {
                shown.push_back(&topic);
            }
        }
        if (shown.empty()) continue;
        any = true;

        // The subject, with the two things that can be done to all of it.
        const float headerTop = gridOrigin.y + y;
        grid->AddText(fonts_.body, bodySize, ImVec2(gridOrigin.x, headerTop + (headerHeight - bodyLine) * 0.5f),
            Rgba(palette_.ink), SubjectName(subject));
        const float clearWidth = TextWidth(fonts_.caption, captionSize, Text(T_ClearAll)) + 24.0f * s;
        const float selectWidth = TextWidth(fonts_.caption, captionSize, Text(T_SelectAll)) + 24.0f * s;
        ImGui::PushID(subjectIndex);
        if (ghost("##clear", Text(T_ClearAll), gridOrigin.x + gridWidth - clearWidth, headerTop + 4.0f * s,
            headerHeight - 8.0f * s, palette_.muted, captionSize)) {
            std::vector<int> kept;
            for (int id : configuration_.topics) {
                if (TopicSubject(id) != subject) kept.push_back(id);
            }
            SetPick(std::move(kept));
        }
        if (ghost("##select", Text(T_SelectAll), gridOrigin.x + gridWidth - clearWidth - selectWidth,
            headerTop + 4.0f * s, headerHeight - 8.0f * s, palette_.muted, captionSize)) {
            std::vector<int> merged = configuration_.topics;
            merged.insert(merged.end(), ids.begin(), ids.end());
            SetPick(std::move(merged));
        }
        selectAllCenter_ = ImVec2(gridOrigin.x + gridWidth - clearWidth - selectWidth * 0.5f,
            headerTop + headerHeight * 0.5f);
        clearCenter_ = ImVec2(gridOrigin.x + gridWidth - clearWidth * 0.5f, headerTop + headerHeight * 0.5f);
        ImGui::PopID();
        y += headerHeight;

        for (std::size_t index = 0; index < shown.size(); ++index) {
            const LibraryTopic& topic = *shown[index];
            const float x = gridOrigin.x + static_cast<float>(index % columns) * (tileWidth + gap);
            const float top = gridOrigin.y + y + static_cast<float>(index / columns) * (tileHeight + gap);
            const bool picked = IsPicked(topic.id);
            ImGui::SetCursorScreenPos(ImVec2(x, top));
            ImGui::PushID(topic.id);
            const bool clicked = ImGui::InvisibleButton("##tile", ImVec2(tileWidth, tileHeight));
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 boxMin = ImGui::GetItemRectMin();
            const ImVec2 boxMax = ImGui::GetItemRectMax();
            // A picked tile is an outline in the accent with a faint tint; an
            // unpicked one is a hairline, so the page never fills with blocks.
            if (picked || hovered) {
                grid->AddRectFilled(boxMin, boxMax,
                    Rgba(picked ? WithAlpha(palette_.accent, 0.09f) : palette_.surfaceHover), 10.0f * s);
            }
            grid->AddRect(boxMin, boxMax, Rgba(picked ? WithAlpha(palette_.accent, 0.7f) : palette_.hairline),
                10.0f * s, ImDrawFlags_None, picked ? 1.5f * s : 1.0f);
            const std::string name = topic.subject == Subject::Arithmetic
                ? OperationName(static_cast<Operation>(topic.id)) : Text(topic.titleId);
            const std::string title = FitText(fonts_.body, bodySize, name, tileWidth - 44.0f * s);
            grid->AddText(fonts_.body, bodySize, ImVec2(boxMin.x + 14.0f * s, boxMin.y + 12.0f * s),
                Rgba(picked ? palette_.accent : palette_.ink), title.c_str());
            if (picked) {
                const float markX = boxMax.x - 22.0f * s;
                const float markY = boxMin.y + 20.0f * s;
                grid->AddLine(ImVec2(markX - 5.0f * s, markY), ImVec2(markX - 1.5f * s, markY + 3.5f * s),
                    Rgba(palette_.accent), 1.8f * s);
                grid->AddLine(ImVec2(markX - 1.5f * s, markY + 3.5f * s), ImVec2(markX + 5.0f * s, markY - 4.0f * s),
                    Rgba(palette_.accent), 1.8f * s);
            }
            const float sampleSize = 21.0f * s;
            const std::string sample = FitText(fonts_.hero, sampleSize, topic.example, tileWidth - 28.0f * s);
            grid->AddText(fonts_.hero, sampleSize, ImVec2(boxMin.x + 14.0f * s, boxMin.y + 14.0f * s + bodyLine),
                Rgba(palette_.inkSoft), sample.c_str());
            if (topic.minDifficulty > 1) {
                char from[64];
                std::snprintf(from, sizeof(from), Text(T_FromLevel), topic.minDifficulty);
                grid->AddText(fonts_.caption, captionSize,
                    ImVec2(boxMin.x + 14.0f * s, boxMax.y - 12.0f * s - captionLine), Rgba(palette_.muted), from);
            }
            if (clicked) TogglePick(topic.id);
            tileCenters_.emplace_back(topic.id,
                ImVec2((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f));
            ++libraryShown_;
            ImGui::PopID();
        }
        y += static_cast<float>((shown.size() + columns - 1) / columns) * (tileHeight + gap) + 14.0f * s;
    }
    if (!any) {
        ImGui::SetCursorPos(ImVec2(0.0f, y + 8.0f * s));
        ImGui::TextDisabled("%s", Text(T_NoMatch));
        y += bodyLine + 16.0f * s;
    }
    ImGui::SetCursorPos(ImVec2(0.0f, y));
    ImGui::Dummy(ImVec2(gridWidth, 1.0f));
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// Everything about how the questions are asked, as a card over the stage. It
// opens from the label above the question and leaves on Escape, on a click
// outside, or as soon as the next answer is typed, so nothing of it stays on
// screen while practising and the question never moves. Changing anything
// brings a new question at once. Drawn last, over everything else; the
// controls under it are disabled while it is there.
void App::RenderTrainingPanel() {
    const float s = uiScale_;
    const ImVec2 viewMin = ImGui::GetWindowPos();
    const ImVec2 viewSize(ImGui::GetWindowWidth(), ImGui::GetWindowHeight());
    const float appear = EaseOutCubic(Clamp01(static_cast<float>(now_ - trainingOpenedAt_) / 0.16f));
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const float bodySize = fonts_.body->FontSize;
    const float lineHeight = ImGui::GetTextLineHeight();
    const float lineSpacing = ImGui::GetStyle().ItemSpacing.y;
    const float padX = 28.0f * s;
    const float cardWidth = std::min(720.0f * s, viewSize.x - 48.0f * s);
    const float inner = cardWidth - padX * 2.0f;
    const float chipHeight = 32.0f * s;
    const float gap = 8.0f * s;
    const float labelColumn = 14.0f * s + std::max({ TextWidth(fonts_.body, bodySize, Text(T_Level)),
        TextWidth(fonts_.body, bodySize, Text(T_Digits)), TextWidth(fonts_.body, bodySize, Text(T_Terms)) });

    // The vertical rhythm. A short window gets a tighter one, measured in a
    // second pass, so that the whole card still fits instead of being cut off.
    float padY = 0.0f;
    float titleGap = 0.0f;
    float labelGap = 0.0f;
    float groupGap = 0.0f;
    float rowHeight = 0.0f;
    float rowGap = 0.0f;
    float sectionGap = 0.0f;
    const auto setRhythm = [&](bool tight) {
        padY = (tight ? 16.0f : 24.0f) * s;
        titleGap = (tight ? 10.0f : 18.0f) * s;
        labelGap = (tight ? 2.0f : 6.0f) * s;
        groupGap = (tight ? 10.0f : 16.0f) * s;
        rowHeight = (tight ? 36.0f : 40.0f) * s;
        rowGap = (tight ? 3.0f : 6.0f) * s;
        sectionGap = (tight ? 4.0f : 10.0f) * s;
    };
    setRhythm(false);

    // A label, a switch between "smart" and a fixed value, and a slider. The
    // question follows when the slider is let go, not while it is dragged.
    struct SliderRow {
        bool switchClicked = false;
        bool moved = false;
        bool released = false;
        int value = 0;
    };
    // What was let go is stored, and the question on screen is replaced.
    const auto settle = [&]() {
        if (sliderMoved_ == 0) return;
        const int moved = sliderMoved_;
        sliderMoved_ = 0;
        SaveDifficulty();
        if (moved == 3) database_.SetProfileSetting("terms", configuration_.terms);
        ApplyQuestionChange();
    };

    ChipFlow flow;
    // Lays the card out and draws it, or only measures it when `measure` is
    // set. Returns the height of the content.
    const auto content = [&](bool measure) {
        flow.measure = measure;
        // Positions are relative to the card's top-left corner; `y` ends at
        // the bottom of the last line.
        float y = padY;
        const auto place = [&](float x, float top) {
            if (!measure) ImGui::SetCursorPos(ImVec2(padX + x, top));
        };
        const auto smallPrint = [&](const char* text) {
            const std::vector<std::string> lines = WrapLines(text, inner);
            place(0.0f, y);
            if (!measure) {
                for (const std::string& line : lines) ImGui::TextDisabled("%s", line.c_str());
            }
            y += lines.size() * lineHeight + (lines.size() - 1) * lineSpacing;
        };
        // A hairline across the card, at a height relative to its top.
        const auto rule = [&](float atY) {
            if (measure) return;
            const ImVec2 origin = ImGui::GetWindowPos();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(origin.x + padX, origin.y + atY),
                ImVec2(origin.x + padX + inner, origin.y + atY), Rgba(palette_.hairline), 1.0f);
        };

        // Title, and the way out.
        if (!measure) {
            ImGui::SetCursorPos(ImVec2(padX, padY));
            ImGui::PushFont(fonts_.heading);
            ImGui::TextUnformatted(Text(T_TrainingSettings));
            ImGui::PopFont();
            ImGui::SetCursorPos(ImVec2(padX + inner - 34.0f * s, padY - 7.0f * s));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.accentSoft);
            ImGui::PushStyleColor(ImGuiCol_Text, palette_.muted);
            const bool closeClicked = ImGui::Button(u8"×", ImVec2(34.0f * s, 34.0f * s));
            ImGui::PopStyleColor(4);
            if (closeClicked) CloseTrainingPanel();
        }
        y += 34.0f * s + titleGap;
        rule(padY + 34.0f * s + titleGap * 0.5f);

        const auto begin = [&](const char* label) {
            place(0.0f, y);
            if (!measure) ImGui::TextDisabled("%s", label);
            y += lineHeight + labelGap;
            flow.Begin(palette_, padX, padX + inner, y, chipHeight, gap);
        };
        const auto end = [&]() { y = flow.Bottom() + groupGap; };

        // What is practised is picked in the library. The card says what the
        // pick is and leads there.
        {
            const float height = 34.0f * s;
            const float changeWidth = TextWidth(fonts_.body, bodySize, Text(T_ChangeLibrary)) + 24.0f * s;
            place(labelColumn, y + (height - lineHeight) * 0.5f);
            if (!measure) {
                const std::string summary = PickSummary(inner - labelColumn - changeWidth - 14.0f * s);
                ImGui::TextUnformatted(summary.c_str());
                ImGui::SetCursorPos(ImVec2(padX + inner - changeWidth, y));
                if (TextButton("library", Text(T_ChangeLibrary), ImVec2(changeWidth, height), palette_.accent)) {
                    CloseTrainingPanel();
                    Navigate(Page::Library);
                }
            }
            place(0.0f, y + (height - lineHeight) * 0.5f);
            if (!measure) ImGui::TextDisabled("%s", Text(T_TrainingLibrary));
            y += height + groupGap;
        }

        // A label, a switch between "smart" and a fixed value, a thin track
        // with a round knob, and the value at its end. The question follows
        // when the knob is let go, not while it is dragged.
        const auto sliderRow = [&](const char* label, const char* id, const char* switchLabel, bool switchOn,
            int value, int low, int high) {
            SliderRow row;
            row.value = value;
            place(0.0f, y + (rowHeight - lineHeight) * 0.5f);
            if (!measure) ImGui::TextDisabled("%s", label);
            const float switchWidth = 64.0f * s;
            const float switchTop = y + (rowHeight - 30.0f * s) * 0.5f;
            flow.Begin(palette_, padX + labelColumn, padX + labelColumn + switchWidth, switchTop, 30.0f * s, gap);
            if (!measure) row.switchClicked = flow.Chip(id, switchLabel, switchOn);
            const float valueColumn = 30.0f * s;
            const float sliderX = labelColumn + switchWidth + gap + 6.0f * s;
            const float sliderWidth = std::max(60.0f * s, inner - sliderX - valueColumn - 10.0f * s);
            place(sliderX, y);
            if (!measure) {
                ImGui::InvisibleButton((std::string("##") + id).c_str(), ImVec2(sliderWidth, rowHeight));
                const bool held = ImGui::IsItemActive();
                const ImVec2 boxMin = ImGui::GetItemRectMin();
                const float radius = 6.0f * s;
                const float trackY = boxMin.y + rowHeight * 0.5f;
                const float from = boxMin.x + radius;
                const float to = boxMin.x + sliderWidth - radius;
                if (held) {
                    const float t = Clamp01((ImGui::GetIO().MousePos.x - from) / std::max(1.0f, to - from));
                    row.value = low + static_cast<int>(std::lround(t * static_cast<float>(high - low)));
                    row.moved = row.value != value;
                }
                const float knob = from + (to - from) * (high > low
                    ? static_cast<float>(row.value - low) / static_cast<float>(high - low) : 0.0f);
                ImDrawList* track = ImGui::GetWindowDrawList();
                track->AddRectFilled(ImVec2(boxMin.x, trackY - s), ImVec2(boxMin.x + sliderWidth, trackY + s),
                    Rgba(palette_.hairline), s);
                track->AddRectFilled(ImVec2(boxMin.x, trackY - s), ImVec2(knob, trackY + s),
                    Rgba(palette_.accent), s);
                const float knobRadius = radius + (held ? 1.5f * s : 0.0f);
                track->AddCircleFilled(ImVec2(knob, trackY), knobRadius,
                    Rgba(held ? palette_.accent : palette_.surface));
                track->AddCircle(ImVec2(knob, trackY), knobRadius, Rgba(palette_.accent), 0, 2.0f * s);
                row.released = ImGui::IsItemDeactivated();
                char number[16];
                std::snprintf(number, sizeof(number), "%d", row.value);
                const float numberWidth = TextWidth(ImGui::GetFont(), ImGui::GetFontSize(), number);
                place(inner - numberWidth, y + (rowHeight - lineHeight) * 0.5f);
                ImGui::TextUnformatted(number);
            }
            y += rowHeight + rowGap;
            return row;
        };

        const bool adaptive = configuration_.mode == TrainingMode::Continuous;
        const SliderRow level = sliderRow(Text(T_Level), "smart", Text(T_Smart), adaptive,
            adaptive ? session_.currentQuestion().difficulty : configuration_.difficulty, 1, kMaxDifficulty);
        if (level.switchClicked) {
            SetAdaptive(true);
            ApplyQuestionChange();
        } else if (level.moved) {
            SetDifficulty(level.value, false);
            sliderMoved_ = 1;
        }
        if (level.released) settle();

        const SliderRow digits = sliderRow(Text(T_Digits), "auto", Text(T_Auto), configuration_.digits == 0,
            configuration_.digits, 0, kMaxDigits);
        if (digits.switchClicked) {
            SetDigits(0);
            ApplyQuestionChange();
        } else if (digits.moved) {
            SetDigits(digits.value, false);
            sliderMoved_ = 2;
        }
        if (digits.released) settle();

        // How many operands a question has. Only arithmetic has chains; the
        // setting is kept whatever is picked.
        const SliderRow terms = sliderRow(Text(T_Terms), "terms", Text(T_Auto), configuration_.terms == 0,
            configuration_.terms, 0, kMaxTerms);
        if (terms.switchClicked) {
            SetTerms(0);
        } else if (terms.moved) {
            SetTerms(terms.value, false);
            sliderMoved_ = 3;
        }
        if (terms.released) settle();
        rule(y + sectionGap * 0.5f);
        y += sectionGap;

        // How an answer is judged, and what happens to a missed question.
        begin(Text(T_CardAnswering));
        if (flow.Chip("judge", Text(T_AutoJudge), autoJudge_)) SetAutoJudge(!autoJudge_);
        if (flow.Chip("replay", Text(T_Replay), replayEnabled_)) SetReplay(!replayEnabled_);
        end();

        y += 2.0f * s;
        smallPrint(Text(T_TrainingHint));
        y += 4.0f * s;
        smallPrint(Text(T_TrainingCloseHint));
        return y;
    };

    float contentBottom = content(true);
    // The card lives on the stage, between the header and the footer. Measured
    // at the roomy rhythm, and again with the tight one where the stage is too
    // short for it.
    const float stageTop = viewMin.y + kHeaderHeight * s;
    const float stageBottom = viewMin.y + viewSize.y - kFooterHeight * s;
    const float maxHeight = stageBottom - stageTop - 32.0f * s;
    if (contentBottom + padY > maxHeight) {
        setRhythm(true);
        contentBottom = content(true);
    }
    const float cardHeight = std::min(contentBottom + padY, maxHeight);
    const ImVec2 cardMin(viewMin.x + (viewSize.x - cardWidth) * 0.5f,
        stageTop + (stageBottom - stageTop - cardHeight) * 0.5f + (1.0f - appear) * 12.0f * s);
    const ImVec2 cardMax(cardMin.x + cardWidth, cardMin.y + cardHeight);
    trainingCardMin_ = cardMin;
    trainingCardMax_ = cardMax;

    // The stage steps back while the card is there: a faint scrim, one soft
    // shadow, and the card itself.
    const ImVec4 black(0.0f, 0.0f, 0.0f, 1.0f);
    draw->AddRectFilled(viewMin, ImVec2(viewMin.x + viewSize.x, viewMin.y + viewSize.y),
        Rgba(dark_ ? black : palette_.ink, (dark_ ? 0.36f : 0.12f) * appear));
    for (int layer = 2; layer >= 1; --layer) {
        const float grow = layer * 7.0f * s;
        draw->AddRectFilled(ImVec2(cardMin.x - grow, cardMin.y - grow + 8.0f * s),
            ImVec2(cardMax.x + grow, cardMax.y + grow + 8.0f * s), Rgba(black, 0.04f * appear), 18.0f * s + grow);
    }
    draw->AddRectFilled(cardMin, cardMax, Rgba(palette_.surface, appear), 18.0f * s);
    draw->AddRect(cardMin, cardMax, Rgba(palette_.hairline, appear), 18.0f * s, ImDrawFlags_None, 1.0f);

    // The content sits in a child of the card's size: it scrolls when a short
    // window leaves it less room than it needs.
    ImGui::SetCursorScreenPos(cardMin);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, appear);
    ImGui::BeginChild("TrainingCard", ImVec2(cardWidth, cardHeight), ImGuiChildFlags_None,
        contentBottom + padY > maxHeight + 0.5f ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoScrollbar);
    content(false);
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    // A click anywhere else closes the card and does nothing more.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseHoveringRect(cardMin, cardMax)) {
        CloseTrainingPanel();
    }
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
    // Text fields are a line to write on, not a box: nothing is filled in.
    const auto field = [&](const char* id, const char* hint, char* buffer, std::size_t size) {
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::SetNextItemWidth(240.0f * s);
        const bool entered = hint != nullptr
            ? ImGui::InputTextWithHint(id, hint, buffer, size, ImGuiInputTextFlags_EnterReturnsTrue)
            : ImGui::InputText(id, buffer, size, ImGuiInputTextFlags_EnterReturnsTrue);
        const ImVec2 fieldMin = ImGui::GetItemRectMin();
        const ImVec2 fieldMax = ImGui::GetItemRectMax();
        ImGui::PopStyleColor(3);
        draw->AddLine(ImVec2(fieldMin.x, fieldMax.y), ImVec2(fieldMax.x, fieldMax.y),
            Rgba(ImGui::IsItemActive() ? palette_.accent : palette_.hairline), 1.0f);
        return entered;
    };
    // The buttons of the name rows line up in one column, to the right of the
    // fields they go with, and level with them.
    const float actionLeft = panel.left + panel.padX + 240.0f * s + 10.0f * s;
    const auto action = [&](const char* label, float x, float top, bool accent) {
        ImGui::SetCursorPos(ImVec2(x, top));
        return TextButton(label, label, ImVec2(0.0f, 0.0f), accent ? palette_.accent : palette_.inkSoft);
    };
    if (renaming_) {
        if (focusName_) {
            ImGui::SetKeyboardFocusHere();
            focusName_ = false;
        }
        ImGui::PushFont(fonts_.name);
        const bool entered = field("##rename", nullptr, nameBuffer_, sizeof(nameBuffer_));
        const float rowTop = ImGui::GetItemRectMin().y - ImGui::GetWindowPos().y;
        if (action(Text(T_Save), actionLeft, rowTop, true) || entered) RenameActiveAccount(nameBuffer_);
        const float saveWidth = ImGui::GetItemRectSize().x;
        if (action(Text(T_Cancel), actionLeft + saveWidth + 4.0f * s, rowTop, false)) {
            renaming_ = false;
            renameMessage_.clear();
        }
        ImGui::PopFont();
    } else {
        const std::string& name = database_.ActiveProfileName();
        const float rowTop = ImGui::GetCursorPosY();
        const ImVec2 position = ImGui::GetCursorScreenPos();
        const std::string shown = FitText(fonts_.name, bodySize, name, 240.0f * s);
        draw->AddText(fonts_.name, bodySize, position, Rgba(palette_.ink), shown.c_str());
        ImGui::Dummy(ImVec2(TextWidth(fonts_.name, bodySize, shown.c_str()), bodySize * 1.36f));
        if (action(Text(T_Rename), actionLeft, rowTop, false)) {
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
    std::snprintf(text, sizeof(text), Text(T_NextTitle), nextTitle, EvolutionName(nextTitle).c_str(),
        nextTitle - level_.level);
    line(text);
    int honors = 0;
    for (int index = 0; index < kHonorCount; ++index) {
        if ((honorsEarned_ & (1 << index)) != 0) ++honors;
    }
    std::snprintf(text, sizeof(text), Text(T_HonorsCount), honors, kHonorCount);
    line(text);
    if (nextAccent >= 0) {
        std::snprintf(text, sizeof(text), Text(T_NextAccent), AccentUnlockLevel(nextAccent),
            Text(static_cast<TextId>(T_ColorIndigo + nextAccent)));
        line(text);
    }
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
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette_.surfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette_.surfaceHover);
        const float rowWidth = panel.width - panel.padX * 2.0f - (removable ? deleteWidth + 8.0f * s : 0.0f);
        const bool clicked = ImGui::Button("##account", ImVec2(rowWidth, rowHeight));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        const ImVec2 boxMax = ImGui::GetItemRectMax();
        ImGui::PopStyleColor(3);
        const float textTop = boxMin.y + (rowHeight - bodySize * 1.36f) * 0.5f;
        char stats[96];
        std::snprintf(stats, sizeof(stats), Text(T_AccountRow), GetLevelInfo(info.totalXp).level, info.answered);
        const float statsWidth = TextWidth(fonts_.body, bodySize, stats);
        const float nameLeft = boxMin.x + 20.0f * s;
        const std::string shown = FitText(fonts_.name, bodySize, info.name, rowWidth - statsWidth - 44.0f * s);
        // The account in use is marked by a dot, so no row needs a fill.
        if (active) {
            draw->AddCircleFilled(ImVec2(boxMin.x + 6.0f * s, boxMin.y + rowHeight * 0.5f), 3.0f * s,
                Rgba(palette_.accent));
        }
        draw->AddText(fonts_.name, bodySize, ImVec2(nameLeft, textTop),
            Rgba(active ? palette_.accent : palette_.ink), shown.c_str());
        DrawRight(draw, fonts_.body, bodySize, boxMax.x - 8.0f * s, textTop, Rgba(palette_.muted), stats);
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
    const bool entered = field("##newAccount", Text(T_NewAccountHint), newAccountBuffer_, sizeof(newAccountBuffer_));
    newAccountCenter_ = center();
    const float newRowTop = ImGui::GetItemRectMin().y - ImGui::GetWindowPos().y;
    if (action(Text(T_Create), actionLeft, newRowTop, false) || entered) CreateAccount(newAccountBuffer_);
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

    // In the flow: a long streak warms the stage with a soft glow and a few
    // slow motes. Both come up and leave slowly, so nothing flickers.
    const float flowTarget = Clamp01((static_cast<float>(session_.streak()) - 3.0f) / 17.0f);
    flowGlow_ += (flowTarget - flowGlow_) * std::min(1.0f, frameDelta_ * 1.5f);
    if (flowGlow_ > 0.01f) {
        const ImVec2 glowCenter(centerX, (heroTop + slotMax.y) * 0.5f);
        for (int layer = 6; layer >= 1; --layer) {
            draw->AddCircleFilled(glowCenter, (40.0f + layer * 40.0f) * s, Rgba(palette_.accent, 0.011f * flowGlow_), 48);
        }
        const float spanY = layout.bottom - layout.top;
        const float time = static_cast<float>(std::fmod(now_, 3600.0));
        for (int index = 0; index < 22; ++index) {
            const float seed = static_cast<float>(index) * 12.9898f;
            const float h1 = Frac(std::sin(seed) * 43758.5453f);
            const float h2 = Frac(std::sin(seed + 7.1f) * 12543.123f);
            const float travel = Frac(h2 + time * (0.012f + 0.018f * h1));
            const float x = origin.x + layout.left + layout.width * h1 + std::sin(time * 0.6f + seed) * 14.0f * s;
            const float y = origin.y + layout.top + spanY * (1.0f - travel);
            // A mote fades in from the bottom and out at the top.
            const float edge = std::min(1.0f, travel * 6.0f) * std::min(1.0f, (1.0f - travel) * 6.0f);
            draw->AddCircleFilled(ImVec2(x, y), (1.3f + 1.8f * h2) * s,
                Rgba(palette_.accent, (0.10f + 0.22f * h1) * flowGlow_ * edge), 8);
        }
    }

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
        const bool typed = length > lastLength_;
        lastLength_ = length;
        lastInputAt_ = now_;
        // Typing means the settings are done: the card goes away, and the
        // digits belong to the question behind it.
        if (trainingPanel_ && length > 0) CloseTrainingPanel();
        // A key pressed leaves a small ring where the caret now is.
        if (typed && !wrongHeld_) {
            const float at = slotLeft + shake + padX + TextWidth(fonts_.hero, answerSize, answerBuffer_);
            Ripple(ImVec2(at, textTop + lift + answerSize * 0.5f), now_, 0.3f, 3.0f * s, 24.0f * s, 1.2f * s,
                WithAlpha(palette_.accent, 0.55f));
        }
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
    const float headingSize = fonts_.heading->FontSize;
    const float stageTop = origin.y + layout.top;
    const float bannerY = std::max(contextTop - 58.0f * s - headingSize * 0.62f, stageTop + 48.0f * s);
    const float praiseY = contextTop - 26.0f * s - headingSize * 0.62f;
    // In a short window the second line of a level up would touch the context
    // line: the context line steps back until the banner is gone.
    const bool squeezed = banner_.Visible(now_) && bannerY + 34.0f * s + bodySize + 6.0f * s > contextTop;
    contextAlpha_ += ((squeezed ? 0.0f : 1.0f) - contextAlpha_) * std::min(1.0f, frameDelta_ * 14.0f);
    const float contextAlpha = enter * contextAlpha_;

    // Context line: what is being practised, and the way to change it. A quiet
    // pill; clicking it opens the training settings over the stage.
    const float contextWidth = TextWidth(fonts_.body, bodySize, cachedContext_.c_str());
    const float pillWidth = contextWidth + 44.0f * s;
    const float pillHeight = bodyLine + 8.0f * s;
    const ImVec2 pillMin(centerX - pillWidth * 0.5f, contextTop - 4.0f * s);
    ImGui::SetCursorScreenPos(pillMin);
    ImGui::BeginDisabled(trainingPanel_);
    const bool contextClicked = ImGui::InvisibleButton("##context", ImVec2(pillWidth, pillHeight));
    const bool contextHovered = ImGui::IsItemHovered();
    ImGui::EndDisabled();
    const bool contextActive = contextHovered || trainingPanel_;
    if (contextActive) {
        draw->AddRectFilled(pillMin, ImVec2(pillMin.x + pillWidth, pillMin.y + pillHeight),
            Rgba(trainingPanel_ ? palette_.accentSoft : palette_.surfaceHover, contextAlpha), pillHeight * 0.5f);
    }
    draw->AddText(fonts_.body, bodySize, ImVec2(pillMin.x + 12.0f * s, contextTop),
        Rgba(contextActive ? palette_.accent : palette_.inkSoft, contextAlpha), cachedContext_.c_str());
    // A chevron says that there is more behind the label.
    const float chevronX = pillMin.x + 22.0f * s + contextWidth + 10.0f * s;
    const float chevronY = contextTop + bodyLine * 0.5f;
    const ImU32 chevron = Rgba(contextActive ? palette_.accent : palette_.muted, contextAlpha);
    draw->AddLine(ImVec2(chevronX - 4.0f * s, chevronY - 2.0f * s), ImVec2(chevronX, chevronY + 2.0f * s),
        chevron, 1.5f * s);
    draw->AddLine(ImVec2(chevronX, chevronY + 2.0f * s), ImVec2(chevronX + 4.0f * s, chevronY - 2.0f * s),
        chevron, 1.5f * s);
    if (contextClicked) OpenTrainingPanel();
    trainingToggleCenter_ = ImVec2(centerX, contextTop + bodyLine * 0.5f);

    // The quick row: the four rules, for the times when only one kind of sum
    // is wanted, and the way back to everything. The library has the rest.
    {
        const float chipHeight = 28.0f * s;
        const float chipGap = 6.0f * s;
        const char* const labels[6] = { Text(T_AllTopics), "+", u8"−", u8"×", u8"÷", Text(T_QuickMore) };
        const int operations[6] = { 0, 1, 2, 3, 4, -1 };
        const float windowWidth = ImGui::GetWindowWidth();
        ChipFlow quick;
        quick.Begin(palette_, 0.0f, windowWidth, 0.0f, chipHeight, chipGap);
        quick.measure = true;
        for (int index = 0; index < 6; ++index) quick.Chip("quick", labels[index], false);
        const float rowWidth = quick.x - quick.gap;
        quick.measure = false;
        quick.Begin(palette_, (windowWidth - rowWidth) * 0.5f, windowWidth, layout.top + 6.0f * s,
            chipHeight, chipGap);
        const bool everything = configuration_.topics.empty();
        ImGui::BeginDisabled(trainingPanel_);
        for (int index = 0; index < 6; ++index) {
            const bool selected = index == 0 ? everything
                : (operations[index] > 0 && !everything && IsPicked(operations[index]));
            if (quick.Chip("quick", labels[index], selected)) {
                if (index == 0) {
                    SetPick({});
                } else if (operations[index] > 0) {
                    // From "everything", the first pick narrows to that rule.
                    if (everything) {
                        SetPick({ operations[index] });
                    } else {
                        TogglePick(operations[index]);
                    }
                } else {
                    Navigate(Page::Library);
                }
            }
            if (operations[index] > 0 && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", OperationName(static_cast<Operation>(operations[index])));
            }
            const ImVec2 boxMin = ImGui::GetItemRectMin();
            const ImVec2 boxMax = ImGui::GetItemRectMax();
            quickCenter_[index] = ImVec2((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f);
        }
        ImGui::EndDisabled();
    }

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
        ImGui::BeginDisabled(trainingPanel_);
        const bool clicked = ImGui::Button("##skip", ImVec2(boxWidth, boxHeight));
        const ImVec2 boxMin = ImGui::GetItemRectMin();
        ImGui::EndDisabled();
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
    bannerAnchor_ = ImVec2(centerX, bannerY);
    praiseAnchor_ = ImVec2(centerX, praiseY);
    if (banner_.Visible(now_)) {
        banner_.Draw(draw, now_, centerX, bannerY);
        bannerSub_.Draw(draw, now_, centerX, std::max(bannerY + 34.0f * s, bannerY + 30.0f * s));
    } else {
        praise_.Draw(draw, now_, centerX, praiseY);
    }
    burst_.Draw(draw, now_);
    sparks_.Draw(draw, now_);
    for (const FxRing& ring : rings_) ring.Draw(draw, now_);
    sweep_[0].Draw(draw, now_);
    sweep_[1].Draw(draw, now_);
    for (const FxBurst& fireworks : fireworks_) fireworks.Draw(draw, now_);

    const float feedbackY = slotMax.y + 34.0f * s;
    egg_.Draw(draw, now_, centerX, feedbackY + bodyLine + 4.0f * s);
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
    if (level.XpNeeded() <= 0) {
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
        // A small effect around the answer box; a retry earns none.
        if (attempt.firstTry) {
            AnswerEffect(session_.answered(), static_cast<unsigned int>(session_.answered()) * 2654435761u);
        }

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
        const unsigned int streakSeed = static_cast<unsigned int>(streak) * 2654435761u;
        const int nextDifficulty = session_.currentQuestion().difficulty;
        std::vector<FxSegment> praise;
        char count[32];
        if (recordBefore > 0 && streak > recordBefore && streak >= 5) {
            std::snprintf(count, sizeof(count), Text(T_NewRecord), streak);
            praise.push_back({ count, fonts_.heading, headingSize, palette_.gold });
            Celebrate(praiseAnchor_, 16, 420.0f * s, 1.2f, streakSeed, FxShape::Star);
        } else if (IsStreakMilestone(streak)) {
            std::snprintf(count, sizeof(count), "%d", streak);
            praise.push_back({ Text(T_StreakPrefix), fonts_.heading, headingSize, palette_.ink });
            praise.push_back({ count, fonts_.display, displaySize, palette_.accent });
            praise.push_back({ u8"  ", fonts_.heading, headingSize, palette_.accent });
            praise.push_back({ StreakWord(streak), fonts_.heading, headingSize, palette_.accent });
            Shockwave(praiseAnchor_.y + headingSize * 0.5f, palette_.accent);
            // Every milestone has its own way of celebrating.
            if (streak == 5) {
                sparks_.Clear();
                Ripple(praiseAnchor_, now_, 0.6f, 10.0f * s, 56.0f * s, 2.0f * s, palette_.accent);
                Throw(sparks_, praiseAnchor_, 12, -1.5708f, 2.6f, 100.0f * s, 240.0f * s, 0.9f, streakSeed,
                    FxShape::Dot, -80.0f, 0.0f);
            } else if (streak == 10) {
                // A fountain from under the answer box.
                sparks_.Clear();
                Throw(sparks_, ImVec2((slotMin_.x + slotMax_.x) * 0.5f, slotMax_.y), 24, -1.5708f, 1.1f,
                    300.0f * s, 620.0f * s, 1.2f, streakSeed, FxShape::Dot, 560.0f, 0.0f);
            } else if (streak == 15) {
                Celebrate(praiseAnchor_, 18, 420.0f * s, 1.2f, streakSeed, FxShape::Plus);
            } else if (streak == 20) {
                Celebrate(praiseAnchor_, 22, 460.0f * s, 1.3f, streakSeed, FxShape::Star);
            } else if (streak == 30) {
                // Three bursts, left, right and centre, one after another.
                burst_.Clear();
                for (int wave = 0; wave < 3; ++wave) {
                    Throw(burst_, ImVec2(praiseAnchor_.x + (wave - 1) * 70.0f * s, praiseAnchor_.y), 12,
                        -1.5708f, 1.3f, 220.0f * s, 480.0f * s, 1.3f + 0.24f, streakSeed + wave,
                        FxShape::Stick, 560.0f, wave * 0.12f);
                }
            } else {
                Celebrate(praiseAnchor_, 48, 720.0f * s, 2.0f, streakSeed, FxShape::Ribbon);
                Fireworks(praiseAnchor_, streakSeed);
                Ripple(praiseAnchor_, now_, 0.8f, 12.0f * s, 100.0f * s, 1.6f * s, palette_.gold);
            }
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

        // Hidden remarks for answers that mean something: one at a time, and
        // not too often, so finding one stays a small surprise. The honors
        // count these answers whether or not the remark is shown.
        const bool is42 = swapAnswer_ == "42";
        const bool isPi = swapAnswer_ == "3.14" || swapAnswer_ == "314";
        std::string digits = swapAnswer_;
        digits.erase(std::remove_if(digits.begin(), digits.end(), [](char character) {
            return character == '.' || character == '-';
        }), digits.end());
        const std::ptrdiff_t half = static_cast<std::ptrdiff_t>(digits.size() / 2);
        const bool isPalindrome = digits.size() >= 3
            && std::equal(digits.begin(), digits.begin() + half, digits.rbegin());
        if (attempt.firstTry && now_ >= eggUntil_) {
            // Answers that mean something to somebody.
            struct Remark {
                const char* typed;
                TextId text;
            };
            static const Remark remarks[] = {
                { "1337", T_Egg1337 }, { "2048", T_Egg2048 }, { "1024", T_Egg1024 },
                { "1.618", T_EggPhi }, { "1.6180", T_EggPhi }, { "2.718", T_EggEuler },
                { "404", T_Egg404 }, { "666", T_Egg666 }, { "888", T_Egg888 }, { "365", T_Egg365 },
            };
            bool shown = false;
            for (const Remark& remark : remarks) {
                if (swapAnswer_ != remark.typed) continue;
                ShowEgg(Text(remark.text), palette_.gold);
                shown = true;
                break;
            }
            if (!shown) {
                const std::time_t now = std::time(nullptr);
                std::tm local{};
#if defined(_MSC_VER)
                localtime_s(&local, &now);
#else
                local = *std::localtime(&now);
#endif
                const int year = local.tm_year + 1900;
                char text[96];
                if (swapAnswer_ == std::to_string(year)) {
                    std::snprintf(text, sizeof(text), Text(T_EggYear), year);
                    ShowEgg(text, palette_.accent);
                } else if (is42) {
                    ShowEgg(Text(T_Egg42), palette_.gold);
                } else if (isPi) {
                    ShowEgg(Text(T_EggPi), palette_.accent);
                } else if (isPalindrome) {
                    ShowEgg(Text(T_EggPalindrome), palette_.accent);
                } else if (streak == 7) {
                    ShowEgg(Text(T_EggLucky), palette_.gold);
                } else if (streak == 42) {
                    ShowEgg(Text(T_EggStreak42), palette_.gold);
                } else if (local.tm_hour == local.tm_min && local.tm_min == local.tm_sec) {
                    // Eleven past eleven, and so on: six times a day.
                    std::snprintf(text, sizeof(text), Text(T_EggClock), local.tm_hour, local.tm_min, local.tm_sec);
                    ShowEgg(text, palette_.accent);
                } else if (session_.answered() >= 10 && difficultyBefore >= 3 && elapsed < 1.2) {
                    std::snprintf(text, sizeof(text), Text(T_EggFast), elapsed);
                    ShowEgg(text, palette_.correct);
                }
            }
        }
        const int honor = UpdateHonors(question.subject, attempt.firstTry, elapsed, difficultyBefore,
            isPi, is42, isPalindrome);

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
            const bool newTitle = TitleStep(levelAfter) != TitleStep(levelBefore);
            const int accent = AccentUnlockedAt(levelAfter);
            const int nextTitle = NextTitleLevel(levelAfter);
            if (honor >= 0) {
                sub.push_back({ Text(T_HonorUnlocked), fonts_.body, bodySize, palette_.gold });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.gold });
                sub.push_back({ Text(Honor(honor).title), fonts_.heading, headingSize, palette_.ink });
            } else if (newTitle) {
                sub.push_back({ Text(T_NewTitle), fonts_.body, bodySize, palette_.gold });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.gold });
                sub.push_back({ EvolutionName(levelAfter), fonts_.heading, headingSize, palette_.ink });
            } else if (accent >= 0) {
                sub.push_back({ Text(T_AccentUnlocked), fonts_.body, bodySize, palette_.muted });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.muted });
                sub.push_back({ Text(static_cast<TextId>(T_ColorIndigo + accent)), fonts_.heading,
                    headingSize, palette_.ink });
            } else {
                // The ladder has no end: there is always a next title.
                char next[48];
                std::snprintf(next, sizeof(next), Text(T_NextStop), nextTitle);
                sub.push_back({ next, fonts_.body, bodySize, palette_.muted });
                sub.push_back({ u8"  ", fonts_.body, bodySize, palette_.muted });
                sub.push_back({ EvolutionName(nextTitle), fonts_.heading, headingSize, palette_.inkSoft });
            }
            bannerSub_.Show(std::move(sub), now_ + 0.15, 0.2f, hold - 0.15f, 0.4f, 8.0f * s, 0.03f, false);
            // The bigger news takes the place of the praise for a moment.
            praise_.Clear();
            levelFlashAt_ = now_;
            // A level that brings a title or a colour, or ends a five, is a
            // bigger occasion than an ordinary one.
            const bool special = milestone || newTitle || accent >= 0;
            const unsigned int levelSeed = static_cast<unsigned int>(levelAfter) * 40503u + streak;
            if (special) {
                // Five small bursts one after another, and a ring of gold.
                const float side = 64.0f * s;
                burst_.Clear();
                for (int wave = 0; wave < 5; ++wave) {
                    const bool left = wave % 2 == 0;
                    const float reach = side * (1.0f - wave * 0.18f);
                    Throw(burst_, ImVec2(bannerAnchor_.x + (left ? -reach : reach), bannerAnchor_.y), 13,
                        left ? -2.36f : -0.79f, 1.2f, 280.0f * s, 720.0f * s, 2.2f + 0.56f, levelSeed + wave,
                        wave % 2 == 0 ? FxShape::Ribbon : FxShape::Star, 560.0f, wave * 0.14f);
                }
                Ripple(bannerAnchor_, now_ + 0.1, 0.9f, 20.0f * s, 120.0f * s, 1.6f * s, palette_.gold);
                if (levelAfter % 10 == 0) Fireworks(bannerAnchor_, levelSeed);
            } else if (levelAfter % 3 == 0) {
                Celebrate(bannerAnchor_, 36, 620.0f * s, 1.7f, levelSeed);
            } else if (levelAfter % 3 == 1) {
                // A fountain of dots from under the line.
                burst_.Clear();
                Throw(burst_, ImVec2(bannerAnchor_.x, bannerAnchor_.y + 18.0f * s), 40, -1.5708f, 1.5f,
                    260.0f * s, 640.0f * s, 1.9f, levelSeed, FxShape::Dot, 520.0f, 0.0f);
                Ripple(bannerAnchor_, now_, 0.8f, 16.0f * s, 90.0f * s, 1.6f * s, palette_.accent);
            } else {
                Celebrate(bannerAnchor_, 36, 640.0f * s, 1.8f, levelSeed, FxShape::Star);
                Ripple(bannerAnchor_, now_, 0.8f, 16.0f * s, 90.0f * s, 1.6f * s, palette_.gold);
            }
            // The bar starts full and gold, then drains to where the new level
            // begins.
            xpFractionShown_ = 1.0f;
        } else if (honor >= 0) {
            // A title earned by doing, not by level: it gets a banner of its own.
            banner_.Show({ { Text(T_HonorUnlocked), fonts_.body, bodySize, palette_.gold },
                { u8"  ", fonts_.body, bodySize, palette_.gold },
                { Text(Honor(honor).title), fonts_.heading, headingSize, palette_.gold } },
                now_, 0.2f, 2.2f, 0.4f, 10.0f * s, 0.04f, true);
            bannerSub_.Clear();
            praise_.Clear();
            // A seal comes down: a ring that closes on the title, then one
            // that opens from it.
            Ripple(bannerAnchor_, now_, 0.45f, 130.0f * s, 44.0f * s, 3.0f * s, palette_.gold);
            Ripple(bannerAnchor_, now_ + 0.4, 0.7f, 44.0f * s, 100.0f * s, 1.6f * s, palette_.gold);
            Celebrate(bannerAnchor_, 40, 560.0f * s, 1.8f, static_cast<unsigned int>(honor) * 7919u + streak,
                FxShape::Star);
            Ripple(bannerAnchor_, now_, 0.8f, 16.0f * s, 90.0f * s, 1.6f * s, palette_.gold);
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
    } else if (page == Page::Library) {
        // The account that opens the library from the practice page wants to
        // pick a topic, not to type in the search box.
        focusSearch_ = false;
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
void App::SetPick(std::vector<int> topics) {
    configuration_.topics = std::move(topics);
    // Ids rise with their subject, so the pick reads in the order of the
    // library, and a topic can only be in it once.
    std::sort(configuration_.topics.begin(), configuration_.topics.end());
    configuration_.topics.erase(std::unique(configuration_.topics.begin(), configuration_.topics.end()),
        configuration_.topics.end());
    SavePick();
    ApplyQuestionChange();
}

void App::TogglePick(int topic) {
    std::vector<int> topics = configuration_.topics;
    const auto found = std::find(topics.begin(), topics.end(), topic);
    if (found != topics.end()) {
        topics.erase(found);
    } else {
        topics.push_back(topic);
    }
    SetPick(std::move(topics));
}

void App::SetTerms(int terms, bool persist) {
    terms = std::clamp(terms, 0, kMaxTerms);
    if (persist && terms == configuration_.terms) return;
    configuration_.terms = terms;
    session_.SetTerms(terms);
    if (persist) {
        database_.SetProfileSetting("terms", terms);
        ApplyQuestionChange();
    }
}

// A new question in place of the one on screen, without counting anything:
// what is practised has changed, and the old question would never be asked.
void App::ApplyQuestionChange() {
    // A pick may span subjects: the session draws from it as it is, and from
    // every subject when it is empty.
    session_.SetSubjects(0);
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
    SetPick(operation == Operation::Mixed
        ? TopicsOf(Subject::Arithmetic) : std::vector<int>{ static_cast<int>(operation) });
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
    sparks_.Clear();
    rings_.clear();
    sweep_[0].Clear();
    sweep_[1].Clear();
    for (FxBurst& fireworks : fireworks_) fireworks.Clear();
    egg_.Clear();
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
    PageHead(layout, Text(T_StatsTitle), Text(T_StatsNote));

    // The title stays where it is; everything under it scrolls. The child
    // starts one padding to the left, so its content lines up with the title.
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left - padding.x,
        ImGui::GetCursorScreenPos().y - padding.y));
    // Child windows ignore WindowPadding unless this flag is set; without it
    // the page text sits flush against the left edge.
    ImGui::BeginChild("MainContent",
        ImVec2(layout.width + padding.x * 2.0f, ImGui::GetContentRegionAvail().y + padding.y),
        ImGuiChildFlags_AlwaysUseWindowPadding);
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // No card anywhere on this page: sections are told apart by a hairline.
    const auto rule = [&]() {
        ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        draw->AddLine(at, ImVec2(at.x + width, at.y), Rgba(palette_.hairline), 1.0f);
        ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
    };

    // Growth: where the level stands, how far the next one is, and the titles
    // still ahead. The same numbers the practice page shows in one line.
    {
        const float headingSize = fonts_.heading->FontSize;
        const float bodySize = ImGui::GetFont()->FontSize;
        const float headingLine = headingSize * 1.36f;
        const float bodyLine = bodySize * 1.36f;
        const float barHeight = 3.0f * s;
        const float chipHeight = 28.0f * s;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float inner = ImGui::GetContentRegionAvail().x;
        char levelText[32];
        std::snprintf(levelText, sizeof(levelText), Text(T_LevelFormat), level_.level);
        draw->AddText(fonts_.heading, headingSize, top, Rgba(palette_.accent), levelText);
        draw->AddText(fonts_.heading, headingSize,
            ImVec2(top.x + TextWidth(fonts_.heading, headingSize, levelText) + 14.0f * s, top.y),
            Rgba(palette_.ink), EvolutionName(level_.level).c_str());
        const bool capped = level_.XpNeeded() <= 0;
        char numbers[64];
        if (capped) {
            std::snprintf(numbers, sizeof(numbers), "%s", Text(T_FooterMaxLevel));
        } else {
            std::snprintf(numbers, sizeof(numbers), Text(T_GrowthXp), level_.XpInLevel(), level_.XpNeeded());
        }
        DrawRight(draw, fonts_.body, bodySize, top.x + inner, top.y + (headingLine - bodyLine) * 0.5f,
            Rgba(palette_.inkSoft), numbers);

        // The progress of the level as a single thin line.
        const float barTop = top.y + headingLine + 14.0f * s;
        draw->AddRectFilled(ImVec2(top.x, barTop), ImVec2(top.x + inner, barTop + barHeight),
            Rgba(palette_.hairline), barHeight * 0.5f);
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

        const float ladderTop = lineTop + bodyLine + 14.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(top.x, ladderTop));
        ImGui::TextDisabled("%s", Text(T_GrowthLadder));
        // The step after the one the account is on: the titles still ahead.
        const int step = TitleStep(level_.level) + 1;
        const float labelWidth = TextWidth(fonts_.body, bodySize, Text(T_GrowthLadder));
        const float flowLeft = ImGui::GetCursorPosX() + labelWidth + 12.0f * s;
        const float flowRight = ImGui::GetCursorPosX() + inner;
        ChipFlow flow;
        flow.Begin(palette_, flowLeft, flowRight, ImGui::GetCursorPosY() - 4.0f * s, chipHeight, 8.0f * s);
        // As many upcoming titles as fit on the one row the section has for them.
        float used = 0.0f;
        for (int ahead = 0; ahead < 3; ++ahead) {
            const int titleLevel = TitleLevel(step + ahead);
            char label[96];
            std::snprintf(label, sizeof(label), Text(T_TitleStep), titleLevel,
                EvolutionName(titleLevel).c_str());
            const float chipWidth = std::max(TextWidth(fonts_.body, bodySize, label) + 26.0f * chipHeight / 34.0f,
                42.0f * chipHeight / 34.0f);
            if (ahead > 0 && used + chipWidth > flowRight - flowLeft) break;
            flow.Chip("ladder", label, ahead == 0, ahead > 0);
            used += chipWidth + 8.0f * s;
        }
        ImGui::SetCursorScreenPos(ImVec2(top.x, ladderTop + std::max(ImGui::GetTextLineHeight(), chipHeight)));

        // Honors: titles earned by doing, not by level. One of them can be worn
        // in place of the level's own.
        const float honorsTop = ladderTop + std::max(ImGui::GetTextLineHeight(), chipHeight) + 12.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(top.x, honorsTop));
        ImGui::TextDisabled("%s", Text(T_HonorsTitle));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Text(T_HonorsNote));
        const float honorsLabel = TextWidth(fonts_.body, bodySize, Text(T_HonorsTitle));
        ChipFlow honors;
        honors.Begin(palette_, ImGui::GetCursorPosX() + honorsLabel + 12.0f * s, ImGui::GetCursorPosX() + inner,
            ImGui::GetCursorPosY() - 4.0f * s, chipHeight, 8.0f * s);
        int locked = 0;
        for (int index = 0; index < kHonorCount; ++index) {
            const bool has = (honorsEarned_ & (1 << index)) != 0;
            if (!has) {
                ++locked;
                continue;
            }
            if (honors.Chip("honor", Text(Honor(index).title), worn_ == index)) {
                worn_ = worn_ == index ? -1 : index;
                SaveHonors();
            }
            const ImVec2 chipMin = ImGui::GetItemRectMin();
            const ImVec2 chipMax = ImGui::GetItemRectMax();
            honorCenter_[index] = ImVec2((chipMin.x + chipMax.x) * 0.5f, (chipMin.y + chipMax.y) * 0.5f);
        }
        if (locked > 0) {
            // The ones still to be found are one quiet chip; what each asks
            // for is listed under the pointer.
            char label[64];
            std::snprintf(label, sizeof(label), Text(T_HonorsLockedCount), locked);
            honors.Chip("honor", label, false, true);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                for (int index = 0; index < kHonorCount; ++index) {
                    if ((honorsEarned_ & (1 << index)) == 0) ImGui::TextUnformatted(Text(Honor(index).hint));
                }
                ImGui::EndTooltip();
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(top.x, ImGui::GetWindowPos().y + honors.Bottom()));
    }
    rule();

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

    // Four figures in a row, told apart by a thin upright line.
    const float column = width / 4.0f;
    const ImVec2 figuresTop = ImGui::GetCursorScreenPos();
    float figuresHeight = 0.0f;
    for (int index = 0; index < 4; ++index) {
        const float x = figuresTop.x + column * index + (index > 0 ? 20.0f * s : 0.0f);
        // Text starts a new line at the left margin on its own, so every line
        // is put where its column begins.
        const auto at = [&](float top) { ImGui::SetCursorScreenPos(ImVec2(x, top)); };
        at(figuresTop.y);
        ImGui::TextDisabled("%s", tiles[index].label);
        at(ImGui::GetCursorScreenPos().y);
        ImGui::PushFont(fonts_.heading);
        ImGui::TextUnformatted(tiles[index].value);
        ImGui::PopFont();
        at(ImGui::GetCursorScreenPos().y);
        ImGui::TextDisabled("%s", tiles[index].sub);
        if (tiles[index].sub2[0] != '\0') {
            at(ImGui::GetCursorScreenPos().y);
            ImGui::TextDisabled("%s", tiles[index].sub2);
        }
        figuresHeight = std::max(figuresHeight, ImGui::GetCursorScreenPos().y - figuresTop.y);
    }
    for (int index = 1; index < 4; ++index) {
        const float x = figuresTop.x + column * index;
        draw->AddLine(ImVec2(x, figuresTop.y + 2.0f * s), ImVec2(x, figuresTop.y + figuresHeight - 2.0f * s),
            Rgba(palette_.hairline), 1.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(figuresTop.x, figuresTop.y + figuresHeight));
    rule();

    // Last seven days: one bar per day, the median first-try time underneath.
    ImGui::TextUnformatted(Text(T_Last7));
    ImGui::TextDisabled("%s", Text(T_ChartNote));
    const ImVec2 plot = ImGui::GetCursorScreenPos();
    const float plotWidth = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(plotWidth, 1.0f));
    {
        const float captionSize = fonts_.caption->FontSize;
        const float labelHeight = captionSize * 1.36f;
        const float barMax = 58.0f * s;
        const float topY = plot.y + labelHeight;
        const float floorY = topY + barMax + 6.0f * s;
        int peak = 1;
        for (const DailyStat& day : statistics_.week) peak = std::max(peak, day.answered);
        const float dayColumn = plotWidth / 7.0f;
        const float barWidth = std::min(26.0f * s, dayColumn * 0.4f);
        draw->AddLine(ImVec2(plot.x, floorY), ImVec2(plot.x + plotWidth, floorY), Rgba(palette_.hairline), 1.0f);
        for (std::size_t index = 0; index < statistics_.week.size() && index < 7; ++index) {
            const DailyStat& day = statistics_.week[index];
            const float center = plot.x + dayColumn * (static_cast<float>(index) + 0.5f);
            const bool today = index + 1 == statistics_.week.size();
            if (day.answered > 0) {
                const float barHeight = std::max(3.0f * s, barMax * day.answered / peak);
                draw->AddRectFilled(ImVec2(center - barWidth * 0.5f, floorY - barHeight),
                    ImVec2(center + barWidth * 0.5f, floorY),
                    Rgba(today ? palette_.accent : WithAlpha(palette_.accent, 0.42f)),
                    4.0f * s, ImDrawFlags_RoundCornersTop);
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
    ImGui::SetCursorScreenPos(ImVec2(plot.x, plot.y + (fonts_.caption->FontSize * 1.36f) * 2.0f
        + 58.0f * s + 6.0f * s + 6.0f * s + (fonts_.caption->FontSize * 1.36f)));
    rule();

    // Speed by subject, topic and difficulty. Years of practice fill this
    // table with hundreds of rows, so it can be narrowed to one subject and
    // is ordered by how much was practised.
    ImGui::TextUnformatted(Text(T_SkillTitle));
    ImGui::TextDisabled("%s", Text(T_SkillNote));
    if (statistics_.topics.empty()) {
        ImGui::TextDisabled("%s", Text(T_SkillEmpty));
    } else {
        ChipFlow flow;
        const float tableLeft = ImGui::GetCursorPosX();
        flow.Begin(palette_, tableLeft, tableLeft + width,
            ImGui::GetCursorPosY() + 4.0f * s, 30.0f * s, 8.0f * s);
        if (flow.Chip("subject", Text(T_AllTopics), statsSubject_ == 0)) statsSubject_ = 0;
        for (int index = 1; index <= kSubjectCount; ++index) {
            if (flow.Chip("subject", SubjectName(static_cast<Subject>(index)), statsSubject_ == index)) {
                statsSubject_ = index;
            }
        }
        // The table starts at the left edge again, under the chips.
        ImGui::SetCursorPos(ImVec2(tableLeft, flow.Bottom() + 8.0f * s));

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
        if (!rows.empty()) {
            const char* const headings[7] = { Text(T_Topic), Text(T_Level), Text(T_StatCount),
                Text(T_FirstTryRate), Text(T_HistoryMedian), Text(T_RecentMedian), Text(T_Trend) };
            const bool right[7] = { false, true, true, true, true, false, false };
            // Every cell is written out once, then measured and drawn.
            struct Row {
                std::string cells[7];
                ImVec4 colors[7];
                bool recent = false;
                double fraction = 0.0;
            };
            std::vector<Row> table;
            table.reserve(rows.size());
            char text[48];
            for (const TopicStat* row : rows) {
                const TopicStat& stat = *row;
                Row line;
                for (ImVec4& color : line.colors) color = palette_.ink;
                line.cells[0] = TopicLabel(stat.subject, stat.topic);
                std::snprintf(text, sizeof(text), "%d", stat.difficulty);
                line.cells[1] = text;
                std::snprintf(text, sizeof(text), "%d", stat.answered);
                line.cells[2] = text;
                if (stat.firstTry > 0) {
                    std::snprintf(text, sizeof(text), "%.0f%%", 100.0 * stat.firstTryCorrect / stat.firstTry);
                    line.cells[3] = text;
                } else {
                    line.cells[3] = Text(T_Dash);
                    line.colors[3] = palette_.muted;
                }
                if (stat.samples > 0) {
                    std::snprintf(text, sizeof(text), Text(T_Seconds), stat.medianSeconds);
                    line.cells[4] = text;
                } else {
                    line.cells[4] = Text(T_Dash);
                    line.colors[4] = palette_.muted;
                }
                line.recent = stat.recentSamples > 0;
                if (line.recent) {
                    std::snprintf(text, sizeof(text), Text(T_Seconds), stat.recentMedianSeconds);
                    line.cells[5] = text;
                    line.fraction = std::min(1.0, stat.recentMedianSeconds / slowest);
                } else {
                    line.cells[5] = Text(T_Dash);
                    line.colors[5] = palette_.muted;
                }
                if (stat.samples >= 10 && stat.recentSamples >= 5) {
                    if (stat.speedChange <= -0.03) {
                        std::snprintf(text, sizeof(text), Text(T_TrendFaster), -stat.speedChange * 100.0);
                        line.cells[6] = text;
                        line.colors[6] = palette_.correct;
                    } else if (stat.speedChange >= 0.03) {
                        std::snprintf(text, sizeof(text), Text(T_TrendSlower), stat.speedChange * 100.0);
                        line.cells[6] = text;
                        line.colors[6] = palette_.wrong;
                    } else {
                        line.cells[6] = Text(T_Steady);
                        line.colors[6] = palette_.muted;
                    }
                } else {
                    line.cells[6] = Text(T_Collecting);
                    line.colors[6] = palette_.muted;
                }
                table.push_back(std::move(line));
            }
            const float bodySize = fonts_.body->FontSize;
            const float rowHeight = 36.0f * s;
            const float barWidth = 96.0f * s;
            Grid grid;
            grid.Begin(this, draw, ImGui::GetCursorScreenPos().x, width, 7, rowHeight);
            // The topic takes whatever room is left over.
            grid.share[0] = 1.0f;
            for (int index = 0; index < 7; ++index) {
                grid.right[index] = right[index];
                grid.Measure(index, headings[index], fonts_.body, bodySize);
            }
            for (const Row& line : table) {
                for (int index = 0; index < 7; ++index) {
                    grid.Measure(index, line.cells[index].c_str(), fonts_.body, bodySize);
                }
            }
            // Room for the bar beside the recent median.
            grid.natural[5] += barWidth + grid.pad;
            grid.LayOut();
            grid.Header(headings, fonts_.body, bodySize, palette_.muted);
            for (const Row& line : table) {
                grid.Row();
                for (int index = 0; index < 7; ++index) {
                    grid.Cell(index, line.cells[index].c_str(), fonts_.body, bodySize, line.colors[index]);
                }
                if (line.recent) {
                    // A bar makes the slowest specialisations obvious at a glance.
                    const float barX = grid.Tail(5, line.cells[5].c_str(), fonts_.body, bodySize);
                    const float barY = grid.top + (rowHeight - 3.0f * s) * 0.5f;
                    draw->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barWidth, barY + 3.0f * s),
                        Rgba(palette_.hairline), 1.5f * s);
                    draw->AddRectFilled(ImVec2(barX, barY),
                        ImVec2(barX + barWidth * static_cast<float>(line.fraction), barY + 3.0f * s),
                        Rgba(palette_.accent, 0.75f), 1.5f * s);
                }
                grid.EndRow();
            }
        }
    }
    rule();

    ImGui::TextUnformatted(Text(T_AdviceTitle));
    for (const std::string& line : advice_) ImGui::TextColored(palette_.inkSoft, "%s", line.c_str());

    ImGui::EndChild();
}

void App::RenderHistory(const Layout& layout) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float s = uiScale_;
    const float bodySize = fonts_.body->FontSize;
    const ImVec2 padding = ImGui::GetStyle().WindowPadding;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    PageHead(layout, Text(T_HistoryTitle), Text(T_HistoryNote));

    // Filters: subject, a topic of that subject, result and time range. Each
    // one says what it filters when nothing is filtered. A filter is a line to
    // write on, with nothing filled in behind it.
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

    const auto select = [&](const char* id, int* current, const char* const* items, int count, float width) {
        const ImVec4 nothing(0.0f, 0.0f, 0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, nothing);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, nothing);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, nothing);
        ImGui::PushStyleColor(ImGuiCol_Text, palette_.inkSoft);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 7.0f * s));
        ImGui::SetNextItemWidth(width * s);
        const bool changed = ImGui::Combo(id, current, items, count);
        const ImVec2 fieldMin = ImGui::GetItemRectMin();
        const ImVec2 fieldMax = ImGui::GetItemRectMax();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        draw->AddLine(ImVec2(fieldMin.x, fieldMax.y), ImVec2(fieldMax.x, fieldMax.y), Rgba(palette_.hairline), 1.0f);
        return changed;
    };
    const float rowTop = ImGui::GetCursorPosY();
    ImGui::SetCursorPosX(layout.left);
    if (select("##historySubject", &historySubject_, subjects.data(), static_cast<int>(subjects.size()), 142.0f)) {
        historyTopic_ = 0;
        RefreshHistory();
    }
    ImGui::SameLine(0.0f, 26.0f * s);
    if (select("##historyTopic", &historyTopic_, topics.data(), static_cast<int>(topics.size()), 162.0f)) {
        RefreshHistory();
    }
    ImGui::SameLine(0.0f, 26.0f * s);
    if (select("##historyResult", &historyResult_, results, 4, 132.0f)) RefreshHistory();
    ImGui::SameLine(0.0f, 26.0f * s);
    if (select("##historyRange", &historyRange_, ranges, 3, 142.0f)) RefreshHistory();
    const float filtersEnd = ImGui::GetItemRectMax().x - origin.x;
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
    // The count closes the row of filters, at its far end, when there is room
    // for it there; otherwise it takes a line of its own.
    char count[160];
    std::snprintf(count, sizeof(count), Text(T_HistoryCount), visible);
    const float countWidth = TextWidth(ImGui::GetFont(), ImGui::GetFontSize(), count);
    const float rowBottom = rowTop + ImGui::GetFrameHeight();
    if (filtersEnd + 24.0f * s + countWidth <= layout.left + layout.width) {
        ImGui::SameLine();
        ImGui::SetCursorPos(ImVec2(layout.left + layout.width - countWidth, rowTop + 7.0f * s));
        ImGui::TextDisabled("%s", count);
        ImGui::SetCursorPosY(rowBottom);
    } else {
        ImGui::SetCursorPos(ImVec2(layout.left, rowBottom));
        ImGui::TextDisabled("%s", count);
    }
    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));

    // The title and the filters stay where they are; the record scrolls under
    // them, in the only scrollbar on the page. The child starts one padding to
    // the left, so its content lines up with the title above it.
    ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.left - padding.x,
        ImGui::GetCursorScreenPos().y - padding.y));
    // Child windows ignore WindowPadding unless this flag is set; without it
    // the page text sits flush against the left edge.
    ImGui::BeginChild("MainContent",
        ImVec2(layout.width + padding.x * 2.0f, ImGui::GetContentRegionAvail().y + padding.y),
        ImGuiChildFlags_AlwaysUseWindowPadding);
    ImDrawList* content = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    const float rowHeight = 36.0f * s;
    char text[64];

    if (visible == 0) {
        ImGui::TextDisabled("%s", Text(T_HistoryEmpty));
    }
    // Every row is written out once, then measured and drawn: the columns are
    // as wide as what they hold, so nothing is cut that does not have to be.
    struct Row {
        std::string cells[8];
        ImVec4 colors[8];
    };
    std::vector<Row> rows;
    rows.reserve(std::min(visible, 200));
    for (const AttemptRecord& record : history_) {
        if (!matches(record)) continue;
        Row row;
        row.cells[0] = record.displayTime;
        row.cells[1] = record.displayExpression;
        row.cells[2] = TopicLabel(record.question.subject, record.question.topic);
        row.cells[3] = record.skipped ? Text(T_Dash) : NumberText(record.givenAnswer);
        row.cells[4] = record.skipped ? Text(T_FilterSkipped) : (record.correct ? Text(T_Correct) : Text(T_Wrong));
        row.cells[5] = record.firstTry ? Text(T_Yes) : Text(T_No);
        std::snprintf(text, sizeof(text), Text(T_Seconds), record.elapsedSeconds);
        row.cells[6] = text;
        std::snprintf(text, sizeof(text), "%+d", record.xpEarned);
        row.cells[7] = text;
        for (ImVec4& color : row.colors) color = palette_.ink;
        row.colors[3] = record.skipped ? palette_.muted : palette_.ink;
        row.colors[4] = record.skipped ? palette_.muted : (record.correct ? palette_.correct : palette_.wrong);
        row.colors[7] = record.xpEarned == 0 ? palette_.muted : palette_.ink;
        rows.push_back(std::move(row));
        if (rows.size() >= 200) break;
    }
    if (!rows.empty()) {
        const char* const headings[8] = { Text(T_Time), Text(T_Question), Text(T_Topic), Text(T_YourAnswer),
            Text(T_Result), Text(T_FirstTry), Text(T_Elapsed), Text(T_Xp) };
        const bool right[8] = { false, false, false, true, false, false, true, true };
        Grid grid;
        grid.Begin(this, content, ImGui::GetCursorScreenPos().x, width, 8, rowHeight);
        // The question and the topic take whatever room is left over.
        grid.share[1] = 0.6f;
        grid.share[2] = 0.4f;
        for (int index = 0; index < 8; ++index) {
            grid.right[index] = right[index];
            grid.Measure(index, headings[index], fonts_.body, bodySize);
        }
        for (const Row& row : rows) {
            for (int index = 0; index < 8; ++index) grid.Measure(index, row.cells[index].c_str(), fonts_.body, bodySize);
        }
        grid.LayOut();
        grid.Header(headings, fonts_.body, bodySize, palette_.muted);
        for (const Row& row : rows) {
            grid.Row();
            for (int index = 0; index < 8; ++index) {
                grid.Cell(index, row.cells[index].c_str(), fonts_.body, bodySize, row.colors[index]);
            }
            grid.EndRow();
        }
    }

    // What was done in one sitting, most recent first.
    ImGui::Dummy(ImVec2(0.0f, 26.0f * s));
    ImGui::TextUnformatted(Text(T_SessionsTitle));
    if (statistics_.recentSessions.empty()) {
        ImGui::TextDisabled("%s", Text(T_SessionsEmpty));
    }
    if (!statistics_.recentSessions.empty()) {
        const char* const headings[5] = { Text(T_StartTime), Text(T_SubmittedCorrect), Text(T_Duration),
            Text(T_Xp), Text(T_Mode) };
        const bool right[5] = { false, true, true, true, false };
        Grid grid;
        grid.Begin(this, content, ImGui::GetCursorScreenPos().x, width, 5, rowHeight);
        grid.share[4] = 1.0f;
        for (int index = 0; index < 5; ++index) {
            grid.right[index] = right[index];
            grid.Measure(index, headings[index], fonts_.body, bodySize);
        }
        for (const SessionRecord& session : statistics_.recentSessions) {
            std::snprintf(text, sizeof(text), "%d / %d", session.answered, session.correct);
            grid.Measure(1, text, fonts_.body, bodySize);
            std::snprintf(text, sizeof(text), Text(T_SecondsWhole), session.durationSeconds);
            grid.Measure(2, text, fonts_.body, bodySize);
            std::snprintf(text, sizeof(text), "%+d", session.xpEarned);
            grid.Measure(3, text, fonts_.body, bodySize);
            grid.Measure(4, ModeName(session.mode), fonts_.body, bodySize);
        }
        grid.LayOut();
        grid.Header(headings, fonts_.body, bodySize, palette_.muted);
        for (const SessionRecord& session : statistics_.recentSessions) {
            grid.Row();
            grid.Cell(0, ShortTime(session.startedAt).c_str(), fonts_.body, bodySize, palette_.ink);
            std::snprintf(text, sizeof(text), "%d / %d", session.answered, session.correct);
            grid.Cell(1, text, fonts_.body, bodySize, palette_.ink);
            std::snprintf(text, sizeof(text), Text(T_SecondsWhole), session.durationSeconds);
            grid.Cell(2, text, fonts_.body, bodySize, palette_.ink);
            std::snprintf(text, sizeof(text), "%+d", session.xpEarned);
            grid.Cell(3, text, fonts_.body, bodySize, palette_.ink);
            grid.Cell(4, ModeName(session.mode), fonts_.body, bodySize, palette_.ink);
            grid.EndRow();
        }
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
