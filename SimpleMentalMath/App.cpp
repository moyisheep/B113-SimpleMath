#include "App.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace smm {
namespace {

ImVec4 Rgb(int red, int green, int blue, int alpha = 255) {
    return ImVec4(red / 255.0f, green / 255.0f, blue / 255.0f, alpha / 255.0f);
}

float Accuracy(int correct, int answered) {
    return answered > 0 ? 100.0f * static_cast<float>(correct) / answered : 0.0f;
}

std::string FormatDuration(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", total / 60, total % 60);
    return buffer;
}

bool AccentButton(const char* label, const ImVec2& size = ImVec2(0, 0), bool teal = false) {
    ImGui::PushStyleColor(ImGuiCol_Button, teal ? Rgb(27, 157, 143) : Rgb(112, 86, 220));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
        teal ? Rgb(37, 181, 163) : Rgb(132, 105, 237));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,
        teal ? Rgb(23, 133, 121) : Rgb(93, 69, 190));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

void MetricCard(const char* id, const char* label, const std::string& value,
    ImFont* font, float width) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(24, 31, 52));
    ImGui::BeginChild(id, ImVec2(width, 94), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("%s", label);
    ImGui::Dummy(ImVec2(1, 3));
    ImGui::PushFont(font);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void CenterText(const char* text, ImFont* font = nullptr) {
    if (font) ImGui::PushFont(font);
    const float width = ImGui::CalcTextSize(text).x;
    const float available = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (available - width) * 0.5f));
    ImGui::TextUnformatted(text);
    if (font) ImGui::PopFont();
}

struct AchievementDefinition {
    const char* id;
    const char* name;
    const char* description;
};

const std::array<AchievementDefinition, 8>& AchievementDefinitions() {
    static const std::array<AchievementDefinition, 8> definitions = { {
        { "first_session", u8"启程", u8"完成第一次训练" },
        { "streak_10", u8"势不可挡", u8"单次训练达成 10 连击" },
        { "hundred", u8"百题历练", u8"累计回答 100 道题" },
        { "accurate", u8"精准心智", u8"至少 20 题且正确率达到 90%" },
        { "level_5", u8"渐入佳境", u8"心算等级达到 Lv.5" },
        { "daily_3", u8"习惯养成", u8"连续 3 天进行训练" },
        { "thousand", u8"千题突破", u8"累计回答 1000 道题" },
        { "review_master", u8"查漏补缺", u8"满分完成一次错题复练" }
    } };
    return definitions;
}

void SetupTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(18, 18);
    style.FramePadding = ImVec2(12, 9);
    style.ItemSpacing = ImVec2(10, 10);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 8.0f;
    style.PopupRounding = 8.0f;
    style.GrabRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.Colors[ImGuiCol_WindowBg] = Rgb(12, 17, 30);
    style.Colors[ImGuiCol_ChildBg] = Rgb(19, 26, 44);
    style.Colors[ImGuiCol_Border] = Rgb(45, 55, 79);
    style.Colors[ImGuiCol_Text] = Rgb(233, 237, 247);
    style.Colors[ImGuiCol_TextDisabled] = Rgb(145, 155, 178);
    style.Colors[ImGuiCol_Button] = Rgb(42, 52, 76);
    style.Colors[ImGuiCol_ButtonHovered] = Rgb(58, 70, 99);
    style.Colors[ImGuiCol_ButtonActive] = Rgb(69, 82, 115);
    style.Colors[ImGuiCol_FrameBg] = Rgb(30, 39, 61);
    style.Colors[ImGuiCol_FrameBgHovered] = Rgb(40, 51, 77);
    style.Colors[ImGuiCol_FrameBgActive] = Rgb(48, 60, 88);
    style.Colors[ImGuiCol_Header] = Rgb(66, 58, 110);
    style.Colors[ImGuiCol_HeaderHovered] = Rgb(87, 73, 143);
    style.Colors[ImGuiCol_HeaderActive] = Rgb(105, 85, 174);
    style.Colors[ImGuiCol_SliderGrab] = Rgb(143, 116, 245);
    style.Colors[ImGuiCol_SliderGrabActive] = Rgb(165, 143, 250);
    style.Colors[ImGuiCol_PlotHistogram] = Rgb(116, 91, 225);
    style.Colors[ImGuiCol_PlotHistogramHovered] = Rgb(151, 127, 245);
    style.Colors[ImGuiCol_TableHeaderBg] = Rgb(31, 40, 62);
    style.Colors[ImGuiCol_TableRowBgAlt] = Rgb(22, 29, 48, 130);
}

} // namespace

App::~App() {
    Shutdown();
}

bool App::Initialize(SDL_Window* window, SDL_Renderer* renderer,
    const std::string& databasePath, float displayScale) {
    window_ = window;
    renderer_ = renderer;
    databasePath_ = databasePath;
    if (!database_.Open(databasePath_)) {
        return false;
    }

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    SetupTheme();
    ImGui::GetStyle().ScaleAllSizes(std::max(1.0f, displayScale));
    LoadFonts(std::max(1.0f, displayScale));

    profile_ = database_.LoadProfile();
    dailyGoal_ = std::max(10, std::min(200, database_.GetSetting("daily_goal", 30)));
    configuration_.operation = static_cast<Operation>(
        std::max(0, std::min(4, database_.GetSetting("operation", 0))));
    configuration_.difficulty = std::max(1,
        std::min(5, database_.GetSetting("difficulty", 1)));
    configuration_.questionCount = database_.GetSetting("question_count", 20);
    if (configuration_.questionCount != 10 && configuration_.questionCount != 20
        && configuration_.questionCount != 30 && configuration_.questionCount != 50) {
        configuration_.questionCount = 20;
    }
    RefreshData();
    initialized_ = true;
    return true;
}

void App::LoadFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    static ImVector<ImWchar> commonRanges;
    static ImVector<ImWchar> mathRanges;
    ImFontGlyphRangesBuilder commonBuilder;
    commonBuilder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    commonBuilder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    commonBuilder.AddText(u8"×÷←●○★☆");
    commonBuilder.BuildRanges(&commonRanges);
    ImFontGlyphRangesBuilder mathBuilder;
    mathBuilder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    mathBuilder.AddText(u8"×÷= ?");
    mathBuilder.BuildRanges(&mathRanges);

    const std::array<const char*, 7> paths = { {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "/System/Library/Fonts/PingFang.ttc",
        "/Library/Fonts/Arial Unicode.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
    } };
    std::string selectedPath;
    for (const char* path : paths) {
        regularFont_ = io.Fonts->AddFontFromFileTTF(path, 18.0f * scale,
            nullptr, commonRanges.Data);
        if (regularFont_) {
            selectedPath = path;
            break;
        }
    }
    if (regularFont_) {
        headingFont_ = io.Fonts->AddFontFromFileTTF(selectedPath.c_str(), 28.0f * scale,
            nullptr, commonRanges.Data);
        mathFont_ = io.Fonts->AddFontFromFileTTF(selectedPath.c_str(), 54.0f * scale,
            nullptr, mathRanges.Data);
    } else {
        ImFontConfig regularConfig;
        regularConfig.SizePixels = 18.0f * scale;
        regularFont_ = io.Fonts->AddFontDefault(&regularConfig);
        ImFontConfig headingConfig;
        headingConfig.SizePixels = 28.0f * scale;
        headingFont_ = io.Fonts->AddFontDefault(&headingConfig);
        ImFontConfig mathConfig;
        mathConfig.SizePixels = 54.0f * scale;
        mathFont_ = io.Fonts->AddFontDefault(&mathConfig);
    }
    io.FontDefault = regularFont_;
}

void App::Shutdown() {
    if (!initialized_) return;
    if (sessionActive_) FinishSession();
    database_.SetSetting("daily_goal", dailyGoal_);
    database_.SetSetting("operation", static_cast<int>(configuration_.operation));
    database_.SetSetting("difficulty", configuration_.difficulty);
    database_.SetSetting("question_count", configuration_.questionCount);
    database_.Close();
    initialized_ = false;
}

void App::RefreshData() {
    profile_ = database_.LoadProfile();
    statistics_ = database_.LoadStatistics();
    reviewQuestions_ = database_.LoadReviewQuestions();
    achievements_ = database_.LoadAchievements();
}

void App::ShowToast(const std::string& message, double seconds) {
    toast_ = message;
    toastUntil_ = Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000));
}

void App::Navigate(Page page) {
    if (sessionActive_ && page != Page::Session) {
        FinishSession();
        return;
    }
    page_ = page;
}

void App::StartSession(TrainingSettings settings) {
    if (sessionActive_) return;
    const int level = GetLevelInfo(profile_.totalXp).level;
    if (!IsDifficultyUnlocked(settings.difficulty, level)) {
        settings.difficulty = 1;
    }
    session_.Start(settings);
    sessionActive_ = true;
    summaryValid_ = false;
    levelUp_ = false;
    lastConfiguration_ = settings;
    std::memset(answerBuffer_, 0, sizeof(answerBuffer_));
    focusAnswer_ = true;
    awaitingNext_ = false;
    paused_ = false;
    sessionStartedAt_ = Clock::now();
    questionStartedAt_ = sessionStartedAt_;
    page_ = Page::Session;
}

void App::StartReview() {
    if (reviewQuestions_.empty()) {
        ShowToast(u8"错题本还是空的，先去完成一组训练吧。");
        return;
    }
    TrainingSettings settings;
    settings.mode = TrainingMode::Review;
    settings.questionCount = static_cast<int>(reviewQuestions_.size());
    StartSession(settings);
    session_.StartReview(reviewQuestions_);
    lastConfiguration_ = settings;
}

void App::SubmitCurrentAnswer() {
    if (!sessionActive_ || awaitingNext_ || paused_ || answerBuffer_[0] == '\0') return;
    const long value = std::strtol(answerBuffer_, nullptr, 10);
    const auto now = Clock::now();
    const double elapsed = std::chrono::duration<double>(now - questionStartedAt_).count();
    feedback_ = session_.SubmitAnswer(static_cast<int>(value), elapsed);
    awaitingNext_ = true;
    feedbackReadyAt_ = now + std::chrono::milliseconds(700);
}

void App::AdvanceAfterFeedback() {
    awaitingNext_ = false;
    if (feedback_.sessionComplete || !session_.active()) {
        FinishSession();
        return;
    }
    session_.Advance();
    std::memset(answerBuffer_, 0, sizeof(answerBuffer_));
    questionStartedAt_ = Clock::now();
    focusAnswer_ = true;
}

double App::SessionSeconds(TimePoint now) const {
    if (paused_) now = pauseStartedAt_;
    return std::max(0.0, std::chrono::duration<double>(now - sessionStartedAt_).count());
}

void App::FinishSession() {
    if (!sessionActive_) return;
    const double duration = SessionSeconds(Clock::now());
    session_.Finish();
    lastSummary_ = session_.Summary(duration);
    oldLevel_ = GetLevelInfo(profile_.totalXp).level;
    const int totalXp = profile_.totalXp + lastSummary_.xpEarned;
    if (lastSummary_.answered > 0
        && !database_.SaveSession(lastSummary_, totalXp)) {
        ShowToast(u8"训练记录保存失败：" + database_.LastError(), 5.0);
    }
    sessionActive_ = false;
    summaryValid_ = true;
    RefreshData();
    newLevel_ = GetLevelInfo(profile_.totalXp).level;
    levelUp_ = newLevel_ > oldLevel_;
    EvaluateAchievements();
    page_ = Page::Summary;
}

void App::EvaluateAchievements() {
    std::string unlockedNames;
    for (const auto& definition : AchievementDefinitions()) {
        const std::string id = definition.id;
        bool condition = false;
        if (id == "first_session") condition = statistics_.totalSessions >= 1;
        if (id == "streak_10") condition = profile_.bestStreak >= 10;
        if (id == "hundred") condition = statistics_.totalAnswered >= 100;
        if (id == "accurate") {
            condition = lastSummary_.answered >= 20
                && lastSummary_.correct * 10 >= lastSummary_.answered * 9;
        }
        if (id == "level_5") condition = newLevel_ >= 5;
        if (id == "daily_3") condition = statistics_.dailyStreak >= 3;
        if (id == "thousand") condition = statistics_.totalAnswered >= 1000;
        if (id == "review_master") {
            condition = lastSummary_.settings.mode == TrainingMode::Review
                && lastSummary_.answered > 0
                && lastSummary_.correct == lastSummary_.answered;
        }
        if (condition && database_.UnlockAchievement(id)) {
            if (!unlockedNames.empty()) unlockedNames += u8"、";
            unlockedNames += definition.name;
        }
    }
    if (!unlockedNames.empty()) {
        achievements_ = database_.LoadAchievements();
        ShowToast(u8"成就解锁：" + unlockedNames, 4.0);
    }
}

void App::Render() {
    if (!initialized_) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("MentalMathRoot", nullptr, flags);
    ImGui::PopStyleVar();

    RenderSidebar();
    ImGui::SameLine();
    ImGui::BeginChild("Content", ImVec2(0, 0), ImGuiChildFlags_None,
        ImGuiWindowFlags_AlwaysVerticalScrollbar);

    const char* title = u8"训练主页";
    if (page_ == Page::Session) title = u8"专注训练";
    if (page_ == Page::Summary) title = u8"训练结算";
    if (page_ == Page::Statistics) title = u8"数据中心";
    if (page_ == Page::Mistakes) title = u8"错题复习";
    if (page_ == Page::Achievements) title = u8"成就与等级";
    if (page_ == Page::Settings) title = u8"偏好设置";
    ImGui::PushFont(headingFont_);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    const LevelInfo level = GetLevelInfo(profile_.totalXp);
    char profileText[96];
    std::snprintf(profileText, sizeof(profileText), "Lv.%d  %s  ·  %d XP",
        level.level, RankName(level.level), profile_.totalXp);
    const float textWidth = ImGui::CalcTextSize(profileText).x;
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
        ImGui::GetWindowContentRegionMax().x - textWidth));
    ImGui::TextColored(Rgb(174, 156, 250), "%s", profileText);
    ImGui::TextDisabled("%s", page_ == Page::Session
        ? u8"保持节奏，正确比速度更重要。"
        : u8"每天一点练习，让计算成为直觉。");
    ImGui::Dummy(ImVec2(1, 8));

    switch (page_) {
    case Page::Dashboard: RenderDashboard(); break;
    case Page::Session: RenderSession(); break;
    case Page::Summary: RenderSummary(); break;
    case Page::Statistics: RenderStatistics(); break;
    case Page::Mistakes: RenderMistakes(); break;
    case Page::Achievements: RenderAchievements(); break;
    case Page::Settings: RenderSettings(); break;
    }
    ImGui::EndChild();
    ImGui::End();
    RenderToast();
}

void App::RenderSidebar() {
    const float width = ImGui::GetContentRegionAvail().x < 980 ? 184.0f : 216.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(15, 21, 37));
    ImGui::BeginChild("Sidebar", ImVec2(width, 0), ImGuiChildFlags_None);
    ImGui::PushFont(headingFont_);
    ImGui::TextColored(Rgb(159, 135, 250), "MIND+");
    ImGui::PopFont();
    ImGui::TextDisabled("MENTAL MATH");
    ImGui::Dummy(ImVec2(1, 18));

    const auto navButton = [this](Page page, const char* label) {
        const bool selected = page_ == page;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, Rgb(72, 57, 126));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Rgb(82, 65, 143));
        }
        if (ImGui::Button(label, ImVec2(-FLT_MIN, 42))) Navigate(page);
        if (selected) ImGui::PopStyleColor(2);
    };
    navButton(Page::Dashboard, u8"  训练主页");
    navButton(Page::Statistics, u8"  数据中心");
    navButton(Page::Mistakes, u8"  错题复习");
    navButton(Page::Achievements, u8"  成就等级");
    navButton(Page::Settings, u8"  偏好设置");

    const float remaining = ImGui::GetContentRegionAvail().y;
    ImGui::Dummy(ImVec2(1, std::max(0.0f, remaining - 132.0f)));
    const LevelInfo info = GetLevelInfo(profile_.totalXp);
    ImGui::TextDisabled("%s", RankName(info.level));
    char levelText[64];
    std::snprintf(levelText, sizeof(levelText), "Lv.%d", info.level);
    ImGui::PushFont(headingFont_);
    ImGui::TextUnformatted(levelText);
    ImGui::PopFont();
    char overlay[64];
    std::snprintf(overlay, sizeof(overlay), "%d / %d XP", info.XpInLevel(), info.XpNeeded());
    ImGui::ProgressBar(info.Fraction(), ImVec2(-FLT_MIN, 9), overlay);
    ImGui::TextDisabled(u8"连续训练 %d 天", statistics_.dailyStreak);
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::RenderDashboard() {
    char today[64];
    char accuracy[64];
    char streak[64];
    char total[64];
    std::snprintf(today, sizeof(today), "%d / %d", statistics_.todayAnswered, dailyGoal_);
    std::snprintf(accuracy, sizeof(accuracy), "%.0f%%",
        Accuracy(statistics_.todayCorrect, statistics_.todayAnswered));
    std::snprintf(streak, sizeof(streak), "%d", profile_.bestStreak);
    std::snprintf(total, sizeof(total), "%d", statistics_.totalAnswered);

    const float available = ImGui::GetContentRegionAvail().x;
    const int columns = available < 650 ? 2 : 4;
    const float cardWidth = (available - (columns - 1) * 10.0f) / columns;
    const std::array<const char*, 4> labels = { {
        u8"今日答题", u8"今日正确率", u8"最高连击", u8"累计答题"
    } };
    const std::array<const char*, 4> values = { {
        today, accuracy, streak, total
    } };
    for (int index = 0; index < 4; ++index) {
        if (index > 0 && index % columns != 0) ImGui::SameLine();
        MetricCard((std::string("Metric") + std::to_string(index)).c_str(),
            labels[index], values[index], headingFont_, cardWidth);
    }
    ImGui::Dummy(ImVec2(1, 8));

    // Reuse a simple two-column layout on wide windows and stack on narrow ones.
    const bool twoColumns = available >= 820;
    const float leftWidth = twoColumns ? available * 0.62f - 6.0f : available;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(21, 28, 48));
    ImGui::BeginChild("TrainingSetup", ImVec2(leftWidth, 510), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(u8"开始一组训练");
    ImGui::TextDisabled(u8"选择模式与运算类型，Enter 提交答案");
    ImGui::Dummy(ImVec2(1, 4));

    const float modeWidth = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
    const std::array<TrainingMode, 4> modes = { {
        TrainingMode::Practice, TrainingMode::Sprint,
        TrainingMode::Survival, TrainingMode::Adaptive
    } };
    for (int index = 0; index < 4; ++index) {
        if (index % 2 == 1) ImGui::SameLine();
        const bool selected = configuration_.mode == modes[index];
        if (selected) ImGui::PushStyleColor(ImGuiCol_Header, Rgb(92, 71, 172));
        if (ImGui::Selectable(ModeName(modes[index]), selected, 0, ImVec2(modeWidth, 42))) {
            configuration_.mode = modes[index];
        }
        if (selected) ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(1, 4));
    ImGui::TextDisabled(u8"运算类型");
    int operation = static_cast<int>(configuration_.operation);
    const char* operationNames[] = {
        u8"混合运算", u8"加法", u8"减法", u8"乘法", u8"除法"
    };
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##operation", &operation, operationNames, 5)) {
        configuration_.operation = static_cast<Operation>(operation);
        database_.SetSetting("operation", operation);
    }

    ImGui::TextDisabled(u8"难度等级");
    const LevelInfo level = GetLevelInfo(profile_.totalXp);
    const float difficultyWidth = (ImGui::GetContentRegionAvail().x - 40.0f) / 5.0f;
    for (int difficulty = 1; difficulty <= 5; ++difficulty) {
        if (difficulty > 1) ImGui::SameLine();
        const bool unlocked = IsDifficultyUnlocked(difficulty, level.level);
        const bool selected = configuration_.difficulty == difficulty;
        char label[32];
        if (unlocked) {
            std::snprintf(label, sizeof(label), u8"难度 %d", difficulty);
        } else {
            std::snprintf(label, sizeof(label), "Lv.%d", RequiredLevelForDifficulty(difficulty));
        }
        ImGui::BeginDisabled(!unlocked);
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, Rgb(103, 79, 194));
        if (ImGui::Button(label, ImVec2(difficultyWidth, 34))) {
            configuration_.difficulty = difficulty;
            database_.SetSetting("difficulty", difficulty);
        }
        if (selected) ImGui::PopStyleColor();
        ImGui::EndDisabled();
    }

    if (configuration_.mode == TrainingMode::Practice
        || configuration_.mode == TrainingMode::Adaptive) {
        ImGui::TextDisabled(u8"每组题数");
        const char* counts[] = { "10", "20", "30", "50" };
        int countIndex = configuration_.questionCount == 10 ? 0
            : configuration_.questionCount == 30 ? 2
            : configuration_.questionCount == 50 ? 3 : 1;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::Combo("##questionCount", &countIndex, counts, 4)) {
            configuration_.questionCount = (countIndex + 1 == 4) ? 50 : (countIndex + 1) * 10;
            database_.SetSetting("question_count", configuration_.questionCount);
        }
    } else if (configuration_.mode == TrainingMode::Sprint) {
        ImGui::Text(u8"限时 60 秒 · 不限题数 · 速度与正确率并重");
    } else {
        ImGui::Text(u8"三次机会 · 不限题数 · 答错立即失去一条生命");
    }
    ImGui::Dummy(ImVec2(1, 4));
    if (AccentButton(u8"开始训练  →", ImVec2(-FLT_MIN, 46))) {
        StartSession(configuration_);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (twoColumns) ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(21, 28, 48));
    ImGui::BeginChild("DailyGoal", ImVec2(twoColumns ? 0.0f : available,
        twoColumns ? 390.0f : 300.0f), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(u8"今日目标");
    ImGui::TextDisabled(u8"小步前进，稳定积累");
    const float goalProgress = std::min(1.0f,
        static_cast<float>(statistics_.todayAnswered) / dailyGoal_);
    ImGui::Dummy(ImVec2(1, 8));
    ImGui::PushFont(headingFont_);
    ImGui::Text("%d", statistics_.todayAnswered);
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextDisabled(u8"/ %d 题", dailyGoal_);
    ImGui::ProgressBar(goalProgress, ImVec2(-FLT_MIN, 12));
    ImGui::TextDisabled(u8"连续训练 %d 天 · 今日获得 %d XP",
        statistics_.dailyStreak, statistics_.week.empty() ? 0 : statistics_.week.back().xp);
    ImGui::Dummy(ImVec2(1, 10));
    ImGui::Separator();
    ImGui::TextUnformatted(u8"最近训练");
    if (statistics_.recentSessions.empty()) {
        ImGui::TextDisabled(u8"还没有记录，完成第一组训练吧。");
    }
    const std::size_t count = std::min<std::size_t>(3, statistics_.recentSessions.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& record = statistics_.recentSessions[index];
        ImGui::Text("%s", ModeName(record.mode));
        ImGui::SameLine();
        ImGui::TextDisabled(u8"%d 题 · %.0f%% · +%d XP", record.answered,
            Accuracy(record.correct, record.answered), record.xpEarned);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::RenderSession() {
    const auto now = Clock::now();
    if (awaitingNext_ && !paused_ && now >= feedbackReadyAt_) {
        AdvanceAfterFeedback();
        if (!sessionActive_) return;
    }
    if (configuration_.mode == TrainingMode::Sprint) {
        // configuration_ may differ from the active run after a review; use the session settings.
    }
    const TrainingMode mode = session_.settings().mode;
    if (mode == TrainingMode::Sprint && SessionSeconds(now) >= session_.settings().sprintSeconds) {
        FinishSession();
        return;
    }

    if (ImGui::Button(u8"结束训练", ImVec2(110, 34))) {
        FinishSession();
        return;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(mode == TrainingMode::Sprint || awaitingNext_);
    if (ImGui::Button(paused_ ? u8"继续" : u8"暂停", ImVec2(90, 34))) {
        if (!paused_) {
            paused_ = true;
            pauseStartedAt_ = now;
        } else {
            const auto pauseDuration = now - pauseStartedAt_;
            sessionStartedAt_ += pauseDuration;
            questionStartedAt_ += pauseDuration;
            if (awaitingNext_) feedbackReadyAt_ += pauseDuration;
            paused_ = false;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s · %s", ModeName(mode), OperationName(session_.settings().operation));

    const double elapsed = SessionSeconds(now);
    char counter[96];
    if (mode == TrainingMode::Sprint) {
        const double remaining = std::max(0.0, session_.settings().sprintSeconds - elapsed);
        std::snprintf(counter, sizeof(counter), u8"剩余 %s · 已答 %d 题",
            FormatDuration(remaining).c_str(), session_.answered());
        ImGui::ProgressBar(static_cast<float>(elapsed / session_.settings().sprintSeconds),
            ImVec2(-FLT_MIN, 10), counter);
    } else if (mode == TrainingMode::Survival) {
        std::snprintf(counter, sizeof(counter), u8"已答 %d 题 · 用时 %s",
            session_.answered(), FormatDuration(elapsed).c_str());
        ImGui::ProgressBar(std::min(1.0f, session_.streak() / 10.0f),
            ImVec2(-FLT_MIN, 10), counter);
    } else {
        std::snprintf(counter, sizeof(counter), u8"进度 %d / %d · 用时 %s",
            session_.answered(), session_.settings().questionCount,
            FormatDuration(elapsed).c_str());
        ImGui::ProgressBar(static_cast<float>(session_.answered())
            / session_.settings().questionCount, ImVec2(-FLT_MIN, 10), counter);
    }
    ImGui::Text(u8"正确 %d   ·   连击 %d   ·   本次 +%d XP",
        session_.correct(), session_.streak(), session_.xpEarned());
    if (mode == TrainingMode::Survival) {
        ImGui::SameLine();
        ImGui::TextColored(Rgb(246, 117, 137), u8"生命 %d / 3", session_.lives());
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(23, 31, 52));
    ImGui::BeginChild("QuestionCard", ImVec2(0, 246), ImGuiChildFlags_Borders);
    ImGui::TextDisabled(u8"%s · 难度 %d", OperationName(session_.currentQuestion().operation),
        session_.currentQuestion().difficulty);
    ImGui::Dummy(ImVec2(1, 30));
    if (paused_) {
        CenterText(u8"训练已暂停", mathFont_);
        CenterText(u8"点击“继续”回到题目");
    } else {
        const std::string expression = session_.currentQuestion().Expression() + " = ?";
        CenterText(expression.c_str(), mathFont_);
        if (awaitingNext_) {
            if (feedback_.correct) {
                char text[96];
                std::snprintf(text, sizeof(text), u8"回答正确  +%d XP", feedback_.xpGained);
                ImGui::PushStyleColor(ImGuiCol_Text, Rgb(78, 214, 164));
                CenterText(text);
                ImGui::PopStyleColor();
            } else {
                char text[128];
                std::snprintf(text, sizeof(text), u8"正确答案是 %d", feedback_.correctAnswer);
                ImGui::PushStyleColor(ImGuiCol_Text, Rgb(248, 117, 137));
                CenterText(text);
                ImGui::PopStyleColor();
            }
        } else {
            CenterText(u8"算出结果，按 Enter 提交");
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::BeginDisabled(awaitingNext_ || paused_);
    const float inputWidth = std::min(330.0f, ImGui::GetContentRegionAvail().x - 116.0f);
    const float rowWidth = inputWidth + 106.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()
        + std::max(0.0f, (ImGui::GetContentRegionAvail().x - rowWidth) * 0.5f));
    if (focusAnswer_) {
        ImGui::SetKeyboardFocusHere();
        focusAnswer_ = false;
    }
    ImGui::SetNextItemWidth(inputWidth);
    const bool enterPressed = ImGui::InputText("##answer", answerBuffer_, sizeof(answerBuffer_),
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((AccentButton(u8"提交", ImVec2(96, 40)) || enterPressed)
        && answerBuffer_[0] != '\0') {
        SubmitCurrentAnswer();
    }

    const float keyWidth = 82.0f;
    const float keypadWidth = keyWidth * 3 + 20.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()
        + std::max(0.0f, (ImGui::GetContentRegionAvail().x - keypadWidth) * 0.5f));
    ImGui::BeginChild("Keypad", ImVec2(keypadWidth, 188), ImGuiChildFlags_None,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
    const auto appendDigit = [this](char digit) {
        const std::size_t length = std::strlen(answerBuffer_);
        if (length < 9) {
            answerBuffer_[length] = digit;
            answerBuffer_[length + 1] = '\0';
        }
    };
    for (int number = 1; number <= 9; ++number) {
        if (number % 3 != 1) ImGui::SameLine();
        char label[2] = { static_cast<char>('0' + number), '\0' };
        if (ImGui::Button(label, ImVec2(keyWidth, 40))) {
            appendDigit(label[0]);
        }
    }
    if (ImGui::Button(u8"清空", ImVec2(keyWidth, 40))) {
        std::memset(answerBuffer_, 0, sizeof(answerBuffer_));
    }
    ImGui::SameLine();
    if (ImGui::Button("0", ImVec2(keyWidth, 40))) appendDigit('0');
    ImGui::SameLine();
    if (ImGui::Button("<-", ImVec2(keyWidth, 40))) {
        const std::size_t length = std::strlen(answerBuffer_);
        if (length > 0) answerBuffer_[length - 1] = '\0';
    }
    ImGui::EndChild();
    ImGui::EndDisabled();
    if (awaitingNext_) {
        if (AccentButton(u8"下一题", ImVec2(130, 36))) AdvanceAfterFeedback();
    }
}

void App::RenderSummary() {
    if (!summaryValid_) {
        Navigate(Page::Dashboard);
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(23, 31, 52));
    ImGui::BeginChild("SummaryCard", ImVec2(0, 0), ImGuiChildFlags_Borders);
    CenterText(levelUp_ ? u8"等级提升！" : u8"训练完成", headingFont_);
    if (levelUp_) {
        char levelText[96];
        std::snprintf(levelText, sizeof(levelText), u8"Lv.%d  →  Lv.%d · %s",
            oldLevel_, newLevel_, RankName(newLevel_));
        ImGui::PushStyleColor(ImGuiCol_Text, Rgb(174, 156, 250));
        CenterText(levelText);
        ImGui::PopStyleColor();
    } else {
        CenterText(u8"每一次认真计算，都在拓宽你的能力边界。");
    }
    ImGui::Dummy(ImVec2(1, 16));

    char answered[64];
    char accuracy[64];
    char experience[64];
    char streak[64];
    std::snprintf(answered, sizeof(answered), "%d", lastSummary_.answered);
    std::snprintf(accuracy, sizeof(accuracy), "%.0f%%",
        Accuracy(lastSummary_.correct, lastSummary_.answered));
    std::snprintf(experience, sizeof(experience), "+%d", lastSummary_.xpEarned);
    std::snprintf(streak, sizeof(streak), "%d", lastSummary_.bestStreak);
    const float width = ImGui::GetContentRegionAvail().x;
    const float cardWidth = (width - 30.0f) / 4.0f;
    const char* labels[] = { u8"完成题数", u8"正确率", u8"获得经验", u8"最高连击" };
    const char* values[] = { answered, accuracy, experience, streak };
    for (int index = 0; index < 4; ++index) {
        if (index > 0) ImGui::SameLine();
        ImGui::BeginChild((std::string("SummaryMetric") + std::to_string(index)).c_str(),
            ImVec2(cardWidth, 94), ImGuiChildFlags_Borders);
        ImGui::TextDisabled("%s", labels[index]);
        ImGui::PushFont(headingFont_);
        ImGui::TextUnformatted(values[index]);
        ImGui::PopFont();
        ImGui::EndChild();
    }
    ImGui::Dummy(ImVec2(1, 12));
    ImGui::Text(u8"训练模式：%s", ModeName(lastSummary_.settings.mode));
    ImGui::SameLine();
    ImGui::TextDisabled(u8"用时 %s · 答对 %d / %d",
        FormatDuration(lastSummary_.durationSeconds).c_str(),
        lastSummary_.correct, lastSummary_.answered);

    std::vector<Attempt> wrongAttempts;
    for (const Attempt& attempt : lastSummary_.attempts) {
        if (!attempt.correct) wrongAttempts.push_back(attempt);
    }
    if (!wrongAttempts.empty()) {
        ImGui::Dummy(ImVec2(1, 8));
        ImGui::TextColored(Rgb(248, 172, 111), u8"本组错题");
        const std::size_t count = std::min<std::size_t>(5, wrongAttempts.size());
        for (std::size_t index = 0; index < count; ++index) {
            const Attempt& attempt = wrongAttempts[index];
            ImGui::Text("%s = %d", attempt.question.Expression().c_str(), attempt.question.answer);
            ImGui::SameLine();
            ImGui::TextDisabled(u8"你的答案：%d", attempt.givenAnswer);
        }
    }
    ImGui::Dummy(ImVec2(1, 18));
    if (AccentButton(u8"再来一组", ImVec2(160, 44))) {
        if (lastConfiguration_.mode == TrainingMode::Review) StartReview();
        else StartSession(lastConfiguration_);
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"返回主页", ImVec2(160, 44))) Navigate(Page::Dashboard);
    ImGui::SameLine();
    if (ImGui::Button(u8"查看错题本", ImVec2(160, 44))) Navigate(Page::Mistakes);
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::RenderStatistics() {
    char sessions[64];
    char accuracy[64];
    char average[64];
    char streak[64];
    std::snprintf(sessions, sizeof(sessions), "%d", statistics_.totalSessions);
    std::snprintf(accuracy, sizeof(accuracy), "%.0f%%",
        Accuracy(statistics_.totalCorrect, statistics_.totalAnswered));
    std::snprintf(average, sizeof(average), "%.1fs", statistics_.averageSeconds);
    std::snprintf(streak, sizeof(streak), "%d", statistics_.bestStreak);
    const float width = ImGui::GetContentRegionAvail().x;
    const float cardWidth = (width - 30.0f) / 4.0f;
    const char* labels[] = { u8"训练场次", u8"总正确率", u8"平均用时", u8"最高连击" };
    const char* values[] = { sessions, accuracy, average, streak };
    for (int index = 0; index < 4; ++index) {
        if (index > 0) ImGui::SameLine();
        ImGui::BeginChild((std::string("StatMetric") + std::to_string(index)).c_str(),
            ImVec2(cardWidth, 94), ImGuiChildFlags_Borders);
        ImGui::TextDisabled("%s", labels[index]);
        ImGui::PushFont(headingFont_);
        ImGui::TextUnformatted(values[index]);
        ImGui::PopFont();
        ImGui::EndChild();
    }
    ImGui::Dummy(ImVec2(1, 10));
    ImGui::TextUnformatted(u8"最近 7 天答题量");
    std::array<float, 7> valuesByDay{};
    for (std::size_t index = 0; index < statistics_.week.size() && index < valuesByDay.size(); ++index) {
        valuesByDay[index] = static_cast<float>(statistics_.week[index].answered);
    }
    ImGui::PlotHistogram("##week", valuesByDay.data(), static_cast<int>(valuesByDay.size()),
        0, nullptr, 0.0f, FLT_MAX, ImVec2(-FLT_MIN, 130));
    if (!statistics_.week.empty()) {
        for (const DailyStat& day : statistics_.week) {
            ImGui::TextDisabled("%s  %d/%d", day.day.c_str(), day.correct, day.answered);
        }
    }
    ImGui::Dummy(ImVec2(1, 8));
    ImGui::TextUnformatted(u8"最近训练记录");
    if (ImGui::BeginTable("RecentSessions", 6,
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn(u8"时间");
        ImGui::TableSetupColumn(u8"模式");
        ImGui::TableSetupColumn(u8"题数");
        ImGui::TableSetupColumn(u8"正确率");
        ImGui::TableSetupColumn(u8"用时");
        ImGui::TableSetupColumn(u8"经验");
        ImGui::TableHeadersRow();
        for (const SessionRecord& record : statistics_.recentSessions) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(record.startedAt.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ModeName(record.mode));
            ImGui::TableNextColumn();
            ImGui::Text("%d", record.answered);
            ImGui::TableNextColumn();
            ImGui::Text("%.0f%%", Accuracy(record.correct, record.answered));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FormatDuration(record.durationSeconds).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("+%d XP", record.xpEarned);
        }
        ImGui::EndTable();
    }
    if (!statistics_.operations.empty()) {
        ImGui::Dummy(ImVec2(1, 8));
        ImGui::TextUnformatted(u8"各运算掌握情况");
        for (const OperationStat& operation : statistics_.operations) {
            ImGui::Text("%s  ·  %d/%d  ·  平均 %.1f 秒", OperationName(operation.operation),
                operation.correct, operation.answered, operation.averageSeconds);
        }
    }
}

void App::RenderMistakes() {
    ImGui::TextDisabled(u8"系统自动收集答错的题目，相同题目会合并。复练答对后仍保留历史记录。 ");
    if (AccentButton(u8"开始错题复练", ImVec2(180, 42), true)) StartReview();
    ImGui::SameLine();
    ImGui::TextDisabled(u8"当前可复练 %d 题", static_cast<int>(reviewQuestions_.size()));
    ImGui::Dummy(ImVec2(1, 8));
    if (reviewQuestions_.empty()) {
        ImGui::BeginChild("EmptyReview", ImVec2(0, 220), ImGuiChildFlags_Borders);
        ImGui::Dummy(ImVec2(1, 65));
        CenterText(u8"错题本空空如也", headingFont_);
        CenterText(u8"完成训练后，答错的题目会出现在这里。");
        ImGui::EndChild();
        return;
    }
    if (ImGui::BeginTable("ReviewQuestions", 4,
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
        ImVec2(0, 0))) {
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn(u8"题目");
        ImGui::TableSetupColumn(u8"正确答案");
        ImGui::TableSetupColumn(u8"难度");
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < reviewQuestions_.size(); ++index) {
            const Question& question = reviewQuestions_[index];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", static_cast<int>(index + 1));
            ImGui::TableNextColumn();
            ImGui::Text("%s = ?", question.Expression().c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d", question.answer);
            ImGui::TableNextColumn();
            ImGui::Text("Lv.%d", question.difficulty);
        }
        ImGui::EndTable();
    }
}

void App::RenderAchievements() {
    const LevelInfo info = GetLevelInfo(profile_.totalXp);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(42, 34, 72));
    ImGui::BeginChild("LevelHero", ImVec2(0, 158), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("CURRENT LEVEL");
    char level[64];
    std::snprintf(level, sizeof(level), "Lv.%d  %s", info.level, RankName(info.level));
    ImGui::PushFont(headingFont_);
    ImGui::TextUnformatted(level);
    ImGui::PopFont();
    char progress[96];
    std::snprintf(progress, sizeof(progress), u8"%d / %d XP · 累计 %d XP",
        info.XpInLevel(), info.XpNeeded(), profile_.totalXp);
    ImGui::ProgressBar(info.Fraction(), ImVec2(-FLT_MIN, 14), progress);
    ImGui::TextDisabled(u8"难度三 Lv.3 解锁 · 难度四 Lv.6 解锁 · 难度五 Lv.12 解锁");
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(1, 12));
    ImGui::Text(u8"已解锁 %d / %d 个成就", static_cast<int>(achievements_.size()),
        static_cast<int>(AchievementDefinitions().size()));
    ImGui::Dummy(ImVec2(1, 4));
    const auto& definitions = AchievementDefinitions();
    for (std::size_t index = 0; index < definitions.size(); ++index) {
        const auto& definition = definitions[index];
        const bool unlocked = achievements_.count(definition.id) != 0;
        ImGui::PushStyleColor(ImGuiCol_ChildBg,
            unlocked ? Rgb(26, 49, 55) : Rgb(22, 28, 44));
        ImGui::BeginChild((std::string("Achievement") + definition.id).c_str(),
            ImVec2(0, 92), ImGuiChildFlags_Borders);
        ImGui::TextColored(unlocked ? Rgb(80, 214, 164) : Rgb(132, 141, 160),
            "%s  %s", unlocked ? "[OK]" : "[--]", definition.name);
        ImGui::TextDisabled("%s", definition.description);
        ImGui::TextDisabled("%s", unlocked ? u8"已解锁" : u8"尚未解锁");
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
}

void App::RenderSettings() {
    ImGui::BeginChild("Preferences", ImVec2(0, 230), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(u8"训练偏好");
    ImGui::TextDisabled(u8"每日目标题数（10 - 200）");
    ImGui::SetNextItemWidth(std::min(420.0f, ImGui::GetContentRegionAvail().x));
    if (ImGui::SliderInt("##dailyGoal", &dailyGoal_, 10, 200)) {
        database_.SetSetting("daily_goal", dailyGoal_);
    }
    ImGui::Text(u8"当前目标：每天 %d 题", dailyGoal_);
    ImGui::Separator();
    ImGui::TextUnformatted(u8"操作方式");
    ImGui::BulletText(u8"数字键输入答案，Enter 提交，也可使用屏幕数字键盘。 ");
    ImGui::BulletText(u8"F11 切换全屏；标准、生存与自适应训练支持暂停。 ");
    ImGui::BulletText(u8"答题后自动进入下一题，也可点击“下一题”跳过反馈等待。 ");
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(1, 12));
    ImGui::BeginChild("DataInfo", ImVec2(0, 190), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(u8"本地数据");
    ImGui::TextDisabled(u8"所有训练数据仅保存在本机 SQLite 数据库中。 ");
    ImGui::TextWrapped("%s", databasePath_.c_str());
    ImGui::TextColored(Rgb(80, 214, 164), "%s", database_.IsOpen() ? u8"数据库连接正常" : u8"数据库未连接");
    ImGui::TextDisabled("SDL3 · Dear ImGui · SQLite3 · C++17");
    ImGui::EndChild();
}

void App::RenderToast() {
    if (toast_.empty() || Clock::now() >= toastUntil_) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 22,
        viewport->WorkPos.y + 22), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, Rgb(42, 55, 75));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration
        | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("Toast", nullptr, flags)) {
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextUnformatted(toast_.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

} // namespace smm
