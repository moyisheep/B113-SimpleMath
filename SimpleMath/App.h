#pragma once

#include "Database.h"
#include "Effects.h"
#include "Honors.h"
#include "Strings.h"
#include "Theme.h"
#include "Training.h"

#include <SDL3/SDL_events.h>
#include <imgui.h>

#include <chrono>
#include <string>
#include <utility>
#include <vector>

struct SDL_Window;
struct SDL_Renderer;

namespace smm {

// Platform helpers shared by the entry point and the UI tests.
float WindowDisplayScale(SDL_Window* window);
void FitWindowToDisplay(SDL_Window* window, int desiredWidth, int desiredHeight,
    int minimumWidth, int minimumHeight);
// The language of the operating system: Chinese for a Chinese locale,
// English for everything else.
Language DetectSystemLanguage();

class App {
public:
    App() = default;
    ~App();

    bool Initialize(SDL_Window* window, const std::string& databasePath, float displayScale);
    void Shutdown();
    // Returns true when the application consumed the event. Enter and Escape
    // are handled here so they never reach the text field, which would make
    // it drop focus for a frame and lose the first digit of the next answer.
    bool HandleEvent(const SDL_Event& event);
    void Render();

    bool LoadWindowSize(int& width, int& height);
    void SaveWindowSize(int width, int height);

private:
    enum class Page { Practice, Library, Statistics, History, Settings };

    struct Layout {
        float left = 0.0f;
        float width = 0.0f;
        float top = 0.0f;
        float bottom = 0.0f;
    };

    struct HeroMetrics {
        float expressionWidth = 0.0f; // at the hero size
        float slotWidth = 0.0f;       // answer box width, at the answer size
        float padX = 0.0f;            // answer box padding, at the answer size
        float padY = 0.0f;
    };

    // One topic of the library, with a sample of what it asks.
    struct LibraryTopic {
        int id = 0;
        Subject subject = Subject::Arithmetic;
        TextId titleId = T_Count; // not set for arithmetic: its name is the operation's
        std::string example;
        int minDifficulty = 1;
    };

    // A table whose columns are as wide as their content needs. The slack goes
    // to the columns that are told to take it; text that still does not fit is
    // cut with an ellipsis and shown in full under the pointer.
    struct Grid {
        App* app = nullptr;
        ImDrawList* draw = nullptr;
        float left = 0.0f;   // screen x of the table's left edge
        float width = 0.0f;  // width of the whole table
        float rowHeight = 0.0f;
        int count = 0;
        float pad = 0.0f;
        std::vector<float> natural; // widest cell of each column, padding included
        std::vector<float> share;   // share of the slack; 0 keeps the column at its width
        std::vector<char> right;    // 1 when a column is right-aligned
        std::vector<float> x;       // left edge of each column, screen x
        std::vector<float> cell;    // width of each column
        float top = 0.0f;           // screen y of the row being drawn

        void Begin(App* owner, ImDrawList* list, float leftX, float totalWidth, int columns, float row);
        // The width a cell needs. Call it for the titles and for every cell
        // of the rows to be shown, then LayOut.
        void Measure(int column, const char* text, ImFont* font, float size);
        void LayOut();
        void Header(const char* const* titles, ImFont* font, float size, const ImVec4& color);
        // Starts a row at the cursor. Returns true when the pointer is on it.
        bool Row();
        void Cell(int column, const char* text, ImFont* font, float size, const ImVec4& color);
        // Where the free space of a cell begins, for a bar or a mark after its text.
        float Tail(int column, const char* text, ImFont* font, float size) const;
        void EndRow();
    };

    // A row of chips that flows from left to right and wraps, so every row
    // fits whatever language it is written in. Positions are relative to the
    // window the chips are drawn in.
    struct ChipFlow {
        const Palette* palette = nullptr;
        float left = 0.0f;       // where a row starts
        float right = 0.0f;      // where a row has to end
        float start = 0.0f;      // top of the first row
        float top = 0.0f;        // top of the current row
        float x = 0.0f;          // where the next chip goes
        float chipHeight = 34.0f;
        float gap = 10.0f;
        int rows = 1;
        // When set, nothing is drawn or clicked: the flow only works out how
        // many rows it needs, so a card can be measured before it is placed.
        bool measure = false;

        void Begin(const Palette& colors, float leftX, float rightX, float topY, float height, float spacing);
        // Draws one chip and reports whether it was clicked. `locked` greys
        // the chip out; `dot` puts a colour mark in front of the label.
        bool Chip(const char* id, const char* label, bool selected, bool locked = false,
            const ImVec4* dot = nullptr);
        // A block of small print where the chips would be, wrapped to the row.
        void Text(const char* text);
        float Bottom() const { return start + rows * chipHeight + (rows - 1) * gap; }
    };

    // One section of the settings page: a title, an optional hint and
    // labelled groups of chips. Sections are told apart by a hairline, never
    // by a card around each of them.
    struct Panel {
        App* app = nullptr;
        float left = 0.0f;
        float width = 0.0f;
        float top = 0.0f;
        float padX = 0.0f;
        float padY = 0.0f;
        float labelWidth = 0.0f;
        int sections = 0;
        int groups = 0;
        ChipFlow flow;

        void Begin(const char* title, const char* hint = nullptr);
        void Group(const char* label);
        void EndGroup();
        // Small print where the chips of a group would be.
        void RowText(const char* text);
        // A line of small print under the last group, in the chips column
        // and wrapped to the card.
        void Note(const char* text);
        void End();
    };

    static int InputCallback(ImGuiInputTextCallbackData* data);
    int FilterInput(ImGuiInputTextCallbackData* data);

    // Confetti from both ends of a line of text.
    void Celebrate(const ImVec2& anchor, int count, float speed, float seconds, unsigned int seed,
        FxShape shape = FxShape::Stick, float delay = 0.0f);
    // Pieces thrown from one point into `burst`. Nothing is cleared, so
    // several calls with different delays build one effect of several waves.
    void Throw(FxBurst& burst, const ImVec2& origin, int count, float direction, float spread,
        float minSpeed, float maxSpeed, float seconds, unsigned int seed, FxShape shape = FxShape::Stick,
        float gravity = 560.0f, float delay = 0.0f);
    // A ring that widens and fades.
    void Ripple(const ImVec2& origin, double startTime, float seconds, float fromRadius, float toRadius,
        float width, const ImVec4& color);
    // Two streaks of light that run from the middle of the stage to its edges.
    void Shockwave(float y, const ImVec4& color);
    // Three bursts that open in the air above a point, one after another.
    void Fireworks(const ImVec2& center, unsigned int seed);
    // The small effect that follows a right answer: the kinds take turns, so
    // no two answers in a row look the same.
    void AnswerEffect(int answered, unsigned int seed);
    // A hidden remark under the feedback line, at most one every few seconds.
    void ShowEgg(const std::string& text, const ImVec4& color);
    void RenderHeader(const Layout& layout);
    // The head of a page: its title, a line of small print, and a hairline
    // under them. Leaves the cursor on the content that follows.
    void PageHead(const Layout& layout, const char* title, const char* note);
    // A quiet button: plain text on the page, a faint pill under the pointer.
    bool TextButton(const char* id, const char* label, const ImVec2& size, const ImVec4& color);
    void RenderPractice(const Layout& layout);
    // The library: every topic of every subject as tiles to pick from.
    void RenderLibrary(const Layout& layout);
    void BuildLibrary();
    // What the pick says in a few words, cut to `maxWidth`.
    std::string PickSummary(float maxWidth) const;
    // The training settings as a card over the stage: opened from the label
    // above the question, gone again as soon as they are not needed.
    void RenderTrainingPanel();
    void OpenTrainingPanel();
    void CloseTrainingPanel();
    void RenderFooter(const Layout& layout);
    void RenderStatistics(const Layout& layout);
    void RenderHistory(const Layout& layout);
    void RenderSettings(const Layout& layout);
    void RenderSettingsAccount(Panel& panel);
    void RenderSettingsDisplay(Panel& panel);
    void RenderToast(const Layout& layout);
    HeroMetrics MeasureHero(const std::string& expression, const std::string& answer) const;
    std::string ContextLine(const Question& question) const;
    std::vector<std::string> BuildAdvice() const;
    static std::string TopicLabel(Subject subject, int topic);
    static std::string FitText(ImFont* font, float size, const std::string& text, float maxWidth);

    void SubmitCurrentAnswer(bool autoJudged);
    // The question was not known: pass over it. Nothing is counted, it costs
    // nothing, and it comes back a few questions later.
    void SkipCurrentQuestion();
    bool FullLengthReached(const Question& question, const char* text, double value) const;
    void ClearAnswer();
    void SaveActiveSession();
    void SaveSkills();
    void RetryPendingAttempts();
    void RefreshStatistics();
    void RefreshHistory();
    void RefreshAccounts();
    void Navigate(Page page);
    bool LoadAccount();
    void SwitchAccount(long long id);
    void SwitchAccount(const std::string& name);
    void RenameActiveAccount(const std::string& name);
    void CreateAccount(const std::string& name);
    void DeleteAccount(long long id);
    void ExportActiveAccount();
    // What is practised: a set of topics from any subject. Nothing picked
    // means everything. Any change brings a new question at once.
    void LoadPick();
    void SavePick();
    void SetPick(std::vector<int> topics);
    void TogglePick(int topic);
    bool IsPicked(int topic) const;
    int PickedInSubject(Subject subject) const;
    // Every topic a subject offers, as ids.
    static std::vector<int> TopicsOf(Subject subject);
    // Honors: what the account has done that they look at, the ones it has
    // earned (bit i is honor i), and the one it wears in place of its title.
    void LoadHonors();
    void SaveHonors();
    // Counts what the answer just given adds. Returns the first honor it
    // earned, or -1.
    int UpdateHonors(Subject subject, bool firstTry, double elapsed, int difficulty, bool eggPi, bool egg42,
        bool eggPalindrome);
    std::string WornTitle() const;
    void SaveDifficulty();
    // A new question in place of the current one, without counting anything.
    void ApplyQuestionChange();
    void SetOperation(Operation operation);
    void SetTerms(int terms, bool persist = true);
    // `persist` is false while a slider is still being dragged.
    void SetDifficulty(int difficulty, bool persist = true);
    void SetDigits(int digits, bool persist = true);
    void SetAdaptive(bool enabled);
    void SetAutoJudge(bool enabled);
    void SetReplay(bool enabled);
    void SetDark(bool enabled);
    void SetAccent(int index);
    void ApplyPalette();
    void SetLanguage(Language language);
    void ShowToast(const std::string& message, double seconds, bool error = false);

    SDL_Window* window_ = nullptr;
    Database database_;
    Profile profile_;
    Statistics statistics_;
    std::vector<AttemptRecord> history_;
    std::vector<std::string> advice_;
    std::vector<ProfileInfo> accounts_;
    LevelInfo level_;
    HonorProgress honors_;
    int honorsEarned_ = 0;
    int worn_ = -1;
    long long lifetimeAnswered_ = 0;
    bool honorsDirty_ = false;
    TrainingSettings configuration_;
    TrainingSession session_;
    Page page_ = Page::Practice;

    Palette palette_;
    Fonts fonts_;
    float uiScale_ = 1.0f;
    bool dark_ = false;
    bool autoJudge_ = true;
    bool replayEnabled_ = true;
    int accent_ = 0;
    int settingsTab_ = 0;
    int statsSubject_ = 0;
    // The library page: which subject is shown, and what is being looked for.
    int librarySubject_ = 1;
    char librarySearch_[64]{};
    bool focusSearch_ = false;
    // One sample question per topic, made when the library first shows it.
    std::vector<LibraryTopic> library_;

    // Answer field. The question clock only runs while the practice page is
    // visible and the window has focus.
    char answerBuffer_[32]{};
    ImGuiID answerId_ = 0;
    bool focusAnswer_ = true;
    bool enterRequested_ = false;
    bool clearRequested_ = false;
    bool backRequested_ = false;
    bool skipRequested_ = false;
    bool trainingPanel_ = false;
    double trainingOpenedAt_ = 0.0;
    // Which slider is being dragged: 0 none, 1 difficulty, 2 digits, 3 terms.
    int sliderMoved_ = 0;
    // The context line steps back while the level-up lines are squeezed
    // against it in a short window.
    float contextAlpha_ = 1.0f;
    bool wrongHeld_ = false;
    std::string wrongSnapshot_;
    double wrongClearAt_ = 0.0;
    double ignoreDigitsUntil_ = 0.0;
    int ignoreDigitFrames_ = 0;
    double questionElapsed_ = 0.0;
    double lastFrame_ = 0.0;
    double now_ = 0.0;
    float frameDelta_ = 0.0f;
    double lastInputAt_ = 0.0;
    int lastLength_ = 0;
    bool paused_ = false;
    float hintAlpha_ = 1.0f;

    // Accounts, as shown on the settings page.
    char nameBuffer_[64]{};
    char newAccountBuffer_[64]{};
    bool renaming_ = false;
    bool focusName_ = false;
    bool focusNewAccount_ = false;
    long long deleteConfirmId_ = 0;
    double deleteConfirmUntil_ = 0.0;
    std::string renameMessage_;
    std::string newAccountMessage_;

    // Persistence
    std::string databasePath_;
    std::string lastExportPath_;
    long long attemptEventId_ = 0;
    int savedAttempts_ = 0;
    double sessionStartedAt_ = 0.0;
    std::vector<Attempt> pendingAttempts_;
    int todayBase_ = 0;
    std::string toast_;
    bool toastError_ = false;
    double toastUntil_ = 0.0;

    // Row strings and measurements, rebuilt only when the question changes.
    bool questionCacheValid_ = false;
    Language cachedLanguage_ = Language::English;
    std::string cachedExpression_;
    std::string cachedAnswer_;
    std::string cachedContext_;
    HeroMetrics cachedMetrics_;

    // Text effects. Times are seconds on the steady clock.
    double questionShownAt_ = 0.0;
    double swapAt_ = -10.0;
    std::string swapExpression_;
    std::string swapAnswer_;
    double shakeAt_ = -10.0;
    double correctFlashAt_ = -10.0;
    double levelFlashAt_ = -10.0;
    double streakPulseAt_ = -10.0;
    float xpFractionShown_ = 0.0f;
    FxLine feedback_;
    FxLine praise_;
    FxLine banner_;
    FxLine bannerSub_;
    FxLine egg_;
    FxBurst burst_;
    FxBurst sparks_; // the small effects around the answer box
    std::vector<FxRing> rings_;
    FxSweep sweep_[2];
    FxBurst fireworks_[3];
    // How deep in the flow the streak is, eased from 0 to 1.
    float flowGlow_ = 0.0f;
    // No second hidden remark before this time, and the clicks on the brand
    // mark that are looking for its secret.
    double eggUntil_ = 0.0;
    int logoClicks_ = 0;
    double logoClickAt_ = -10.0;
    // Where the level-up line and the praise line were last laid out, so a
    // burst can start from them.
    ImVec2 bannerAnchor_{0.0f, 0.0f};
    ImVec2 praiseAnchor_{0.0f, 0.0f};
    AnswerResult lastResult_;

    int historySubject_ = 0;
    int historyTopic_ = 0;
    int historyResult_ = 0;
    int historyRange_ = 0;
    bool initialized_ = false;

    // Last rendered geometry, used by the UI tests.
    ImVec2 quickCenter_[6]{};
    int libraryShown_ = 0;
    std::vector<std::pair<int, ImVec2>> tileCenters_;
    ImVec2 selectAllCenter_{0.0f, 0.0f};
    ImVec2 clearCenter_{0.0f, 0.0f};
    ImVec2 honorCenter_[kHonorCount]{};
    ImVec2 heroCenter_{0.0f, 0.0f};
    ImVec2 heroMin_{0.0f, 0.0f};
    ImVec2 heroMax_{0.0f, 0.0f};
    ImVec2 slotMin_{0.0f, 0.0f};
    ImVec2 slotMax_{0.0f, 0.0f};
    float heroSize_ = 0.0f;
    float caretX_ = 0.0f;
    ImVec2 navCenter_[5]{};
    ImVec2 accountCenter_{0.0f, 0.0f};
    ImVec2 trainingToggleCenter_{0.0f, 0.0f};
    ImVec2 trainingCardMin_{0.0f, 0.0f};
    ImVec2 trainingCardMax_{0.0f, 0.0f};
    ImVec2 skipCenter_{0.0f, 0.0f};

    // Where the controls of the account page were drawn, for the UI tests.
    ImVec2 renameCenter_{0.0f, 0.0f};
    ImVec2 newAccountCenter_{0.0f, 0.0f};
    std::vector<std::pair<long long, ImVec2>> deleteCenters_;

#ifdef SMM_UI_TEST
public:
    int TestAnswered() const { return session_.answered(); }
    int TestCorrect() const { return session_.correct(); }
    int TestStreak() const { return session_.streak(); }
    int TestXp() const { return profile_.totalXp; }
    int TestLevel() const { return GetLevelInfo(profile_.totalXp).level; }
    int TestPending() const { return static_cast<int>(pendingAttempts_.size()); }
    int TestHistoryCount() const { return static_cast<int>(history_.size()); }
    const Question& TestQuestion() const { return session_.currentQuestion(); }
    std::string TestAnswerBuffer() const { return answerBuffer_; }
    bool TestWrongHeld() const { return wrongHeld_; }
    std::string TestAccountName() const { return database_.ActiveProfileName(); }
    int TestAccountCount() const { return database_.ProfileCount(); }
    void TestSwitchAccount(const std::string& name) { SwitchAccount(name); }
    void TestRenameAccount(const std::string& name) { RenameActiveAccount(name); }
    void TestCreateAccount(const std::string& name) { CreateAccount(name); }
    void TestDeleteAccount(const std::string& name);
    bool TestReplay() const { return session_.IsReplay(); }
    int TestPage() const { return static_cast<int>(page_); }
    void TestSetSettingsTab(int tab) { settingsTab_ = tab; }
    bool TestAutoJudge() const { return autoJudge_; }
    bool TestDark() const { return dark_; }
    Language TestLanguage() const { return GetLanguage(); }
    void TestSetLanguage(Language language) { SetLanguage(language); }
    // True when the font really carries the character, not a fallback mark.
    bool TestHeroHasGlyph(unsigned int codepoint) const {
        return fonts_.hero->FindGlyphNoFallback(static_cast<ImWchar>(codepoint)) != nullptr;
    }
    bool TestBodyHasGlyph(unsigned int codepoint) const {
        return fonts_.body->FindGlyphNoFallback(static_cast<ImWchar>(codepoint)) != nullptr;
    }
    ImVec2 TestHeroCenter() const { return heroCenter_; }
    ImVec2 TestHeroMin() const { return heroMin_; }
    ImVec2 TestHeroMax() const { return heroMax_; }
    ImVec2 TestSlotMin() const { return slotMin_; }
    ImVec2 TestSlotMax() const { return slotMax_; }
    float TestHeroSize() const { return heroSize_; }
    float TestCaretX() const { return caretX_; }
    ImVec2 TestNavCenter(int index) const { return navCenter_[index]; }
    ImVec2 TestAccountCenter() const { return accountCenter_; }
    ImVec2 TestTrainingToggleCenter() const { return trainingToggleCenter_; }
    ImVec2 TestSkipCenter() const { return skipCenter_; }
    ImVec2 TestRenameCenter() const { return renameCenter_; }
    ImVec2 TestNewAccountCenter() const { return newAccountCenter_; }
    // Where the delete button of the account with this name is drawn.
    ImVec2 TestDeleteCenter(const std::string& name) const {
        for (const ProfileInfo& info : accounts_) {
            if (info.name != name) continue;
            for (const auto& entry : deleteCenters_) {
                if (entry.first == info.id) return entry.second;
            }
        }
        return ImVec2(0.0f, 0.0f);
    }
    ImGuiID TestAnswerId() const { return answerId_; }
    bool TestFeedbackVisible() const { return feedback_.Visible(now_); }
    bool TestPraiseVisible() const { return praise_.Visible(now_); }
    bool TestBannerVisible() const { return banner_.Visible(now_); }
    bool TestBurstVisible() const { return burst_.Visible(now_); }
    float TestScale() const { return uiScale_; }
    // The library page, the way the tests reach it.
    void TestOpenLibrary(int subject) {
        librarySubject_ = subject;
        Navigate(Page::Library);
    }
    void TestSetSubject(Subject subject, int topic) {
        if (subject == Subject::Mixed) {
            SetPick({});
        } else {
            SetPick(topic > 0 ? std::vector<int>{ topic } : TopicsOf(subject));
        }
    }
    // An empty list means every topic of the subject.
    void TestSetTopics(Subject subject, std::vector<int> topics) {
        SetPick(topics.empty() ? TopicsOf(subject) : std::move(topics));
    }
    // The old way of choosing: whole subjects, 0 for all of them.
    void TestSetSubjects(int mask) {
        std::vector<int> topics;
        for (int index = 1; index <= kSubjectCount; ++index) {
            if (mask & (1 << index)) {
                const std::vector<int> all = TopicsOf(static_cast<Subject>(index));
                topics.insert(topics.end(), all.begin(), all.end());
            }
        }
        SetPick(std::move(topics));
    }
    // The subjects that have a topic picked; 0 means everything.
    int TestSubjectMask() const {
        if (configuration_.topics.empty()) return 0;
        int mask = 0;
        for (int id : configuration_.topics) mask |= 1 << static_cast<int>(TopicSubject(id));
        return mask;
    }
    std::vector<int> TestTopics() const { return configuration_.topics; }
    bool TestPicked(int topic) const { return IsPicked(topic); }
    int TestHonorsEarned() const { return honorsEarned_; }
    int TestWorn() const { return worn_; }
    ImVec2 TestHonorCenter(int index) const { return honorCenter_[index]; }
    void TestSetTerms(int terms) { SetTerms(terms); }
    int TestTerms() const { return configuration_.terms; }
    void TestSetOperation(Operation operation) { SetOperation(operation); }
    void TestSetDigits(int digits) { SetDigits(digits); }
    void TestSetDifficulty(int difficulty) { SetDifficulty(difficulty); }
    Subject TestSubject() const { return configuration_.subject; }
    int TestDigits() const { return configuration_.digits; }
    bool TestAdaptive() const { return configuration_.mode == TrainingMode::Continuous; }
    void TestSkip() { SkipCurrentQuestion(); }
    int TestSkipped() const { return session_.skipped(); }
    void TestTrainingPanel(bool open) {
        if (open) {
            OpenTrainingPanel();
        } else {
            CloseTrainingPanel();
        }
    }
    bool TestTrainingPanelOpen() const { return trainingPanel_; }
    // The quick row over the question, and the tiles of the library.
    ImVec2 TestQuickCenter(int index) const { return quickCenter_[index]; }
    int TestLibraryShown() const { return libraryShown_; }
    ImVec2 TestLibraryTileCenter(int id) const {
        for (const auto& entry : tileCenters_) {
            if (entry.first == id) return entry.second;
        }
        return ImVec2(0.0f, 0.0f);
    }
    ImVec2 TestLibrarySelectAllCenter() const { return selectAllCenter_; }
    ImVec2 TestLibraryClearCenter() const { return clearCenter_; }
    void TestSetLibrarySearch(const char* text) {
        std::snprintf(librarySearch_, sizeof(librarySearch_), "%s", text);
    }
    ImVec2 TestTrainingCardMin() const { return trainingCardMin_; }
    ImVec2 TestTrainingCardMax() const { return trainingCardMax_; }
    void TestExportActive() { ExportActiveAccount(); }
    const std::string& TestExportPath() const { return lastExportPath_; }
    void TestSetAutoJudge(bool enabled) { SetAutoJudge(enabled); }
    void TestSetDark(bool enabled) { SetDark(enabled); }
    int TestAccent() const { return accent_; }
    void TestSetAccent(int index) { SetAccent(index); }
    // The best streak as the statistics page shows it.
    int TestBestStreak() { return database_.LoadStatistics().bestStreak; }
    // How many questions the statistics page counts as passed over.
    int TestTotalSkipped() { return database_.LoadStatistics().totalSkipped; }
#endif
};

} // namespace smm
