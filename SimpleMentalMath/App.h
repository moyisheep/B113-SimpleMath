#pragma once

#include "Database.h"
#include "Training.h"

#include <imgui.h>

#include <chrono>
#include <set>
#include <string>
#include <vector>

struct SDL_Window;
struct SDL_Renderer;

namespace smm {

class App {
public:
    App() = default;
    ~App();

    bool Initialize(SDL_Window* window, SDL_Renderer* renderer,
        const std::string& databasePath, float displayScale);
    void Shutdown();
    void Render();

private:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    enum class Page {
        Dashboard,
        Session,
        Summary,
        Statistics,
        Mistakes,
        Achievements,
        Settings
    };

    void LoadFonts(float displayScale);
    void RefreshData();
    void Navigate(Page page);
    void StartSession(TrainingSettings settings);
    void StartReview();
    void SubmitCurrentAnswer();
    void AdvanceAfterFeedback();
    void FinishSession();
    void EvaluateAchievements();
    double SessionSeconds(TimePoint now) const;

    void RenderSidebar();
    void RenderDashboard();
    void RenderSession();
    void RenderSummary();
    void RenderStatistics();
    void RenderMistakes();
    void RenderAchievements();
    void RenderSettings();
    void RenderToast();
    void ShowToast(const std::string& message, double seconds = 3.0);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    Database database_;
    std::string databasePath_;
    Profile profile_;
    Statistics statistics_;
    std::vector<Question> reviewQuestions_;
    std::set<std::string> achievements_;

    TrainingSettings configuration_;
    TrainingSettings lastConfiguration_;
    TrainingSession session_;
    SessionSummary lastSummary_;
    bool sessionActive_ = false;
    bool summaryValid_ = false;
    bool levelUp_ = false;
    int oldLevel_ = 1;
    int newLevel_ = 1;
    int dailyGoal_ = 30;
    Page page_ = Page::Dashboard;

    char answerBuffer_[32]{};
    bool focusAnswer_ = true;
    bool awaitingNext_ = false;
    AnswerResult feedback_;
    TimePoint feedbackReadyAt_{};
    TimePoint sessionStartedAt_{};
    TimePoint questionStartedAt_{};
    TimePoint pauseStartedAt_{};
    bool paused_ = false;

    ImFont* regularFont_ = nullptr;
    ImFont* headingFont_ = nullptr;
    ImFont* mathFont_ = nullptr;
    std::string toast_;
    TimePoint toastUntil_{};
    bool initialized_ = false;
};

} // namespace smm
