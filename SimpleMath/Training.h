#pragma once

#include "Topics.h"

#include <array>
#include <cstddef>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace smm {

constexpr double kAnswerTolerance = 0.005; // accepted error for an answer that is not a whole number

// How a session was run. Only the last two are still used; the others stay
// so that sessions from earlier versions keep their name in history.
enum class TrainingMode {
    Practice = 0,
    Sprint = 1,
    Survival = 2,
    Adaptive = 3,
    Review = 4,
    Continuous = 5, // smart: the level follows what each operation is good at
    Fixed = 6       // the level is the one that was set
};

struct TrainingSettings {
    // The operations to practise: bit i is operation i, 0 means all seven.
    int operationMask = 0;
    int difficulty = 1; // the level of the course when it is not smart
    // The three knobs, 0 leaving each to the course: how many digits the
    // leading operand has, how many operands a question has, and how far the
    // number field may reach.
    int digits = 0;
    int terms = 0;
    int domain = 0;
    TrainingMode mode = TrainingMode::Continuous;
    int questionCount = 20;
    int sprintSeconds = 60;
};

struct Question {
    int topic = 0;        // an operation id; older rows keep retired ids
    int difficulty = 1;   // the level the question is really asked at
    int digits = 0;       // digits of the leading operand
    int terms = 2;        // operands
    int domain = 1;       // the highest number field layer that was drawn from
    int answerBase = 0;   // 0 for decimal, otherwise the base the answer is typed in
    double answer = 0.0;  // expected value, always in decimal
    bool exact = true;    // the answer is a whole number and must be typed exactly
    TextId note = T_Count; // what the question asks besides the expression
    int retryCount = 0;
    std::string prompt;   // the whole expression, numbers and operators only

    std::string Expression() const; // what is shown above the answer box
    std::string AnswerText() const; // "12", "3.5", "1.4142", "1011"
    std::string HintText() const;   // what the answer box is sized for: "12", "3.50"
    const char* Title() const;      // "加法", "对数"
};

// Accepted error for an answer that is not a whole number.
double AnswerTolerance(double answer);
// True when `given` counts as a correct answer for the question.
bool Accepts(const Question& question, double given);
// Seconds within which a first-try answer counts as fast, and as steady.
double FastLimit(const Question& question);
double SteadyLimit(const Question& question);
// The experience a right answer earns: 2 + 2 per level, plus what the
// operation is worth, a bonus for a fast answer and one for a streak. A
// retry earns half as much.
int XpForAnswer(const Question& question, bool firstTry, bool fast, int streak);

struct Attempt {
    Question question;
    double givenAnswer = 0.0;
    bool correct = false;
    bool firstTry = false;
    // The question was not known and was passed over: it is neither right nor
    // wrong, costs nothing and comes back a few questions later.
    bool skipped = false;
    long long eventId = 0;
    int retryCount = 0;
    double elapsedSeconds = 0.0;
    int xpEarned = 0;
    int xpDelta = 0;
};

struct AnswerResult {
    bool correct = false;
    double correctAnswer = 0.0;
    int xpGained = 0;
    int xpDelta = 0;
    bool sessionComplete = false;
};

struct SessionSummary {
    TrainingSettings settings;
    int answered = 0;
    int correct = 0;
    int retries = 0;
    int bestStreak = 0;
    int xpEarned = 0;
    int xpDelta = 0;
    double durationSeconds = 0.0;
    std::vector<Attempt> attempts;
};

class TrainingSession {
public:
    void Start(const TrainingSettings& settings);
    // The same questions every time, for the tests.
    void Seed(unsigned int seed);
    AnswerResult SubmitAnswer(double answer, double elapsedSeconds);
    bool IsCorrect(double answer) const { return Accepts(currentQuestion_, answer); }
    void Advance();
    // The operations to practise: bit i is operation i, 0 means all seven.
    void SetOperationMask(int mask);
    void SetTerms(int terms);
    void SetDomain(int domain);
    void SetDigits(int digits);
    void SetDifficulty(int difficulty);
    void EnableAdaptive();
    // A new question in place of the current one, whatever state it is in.
    // Changing what is practised uses this: the question on screen would
    // never be asked again.
    void Replace();
    // The current question was not known: it comes back a few questions
    // later, and nothing is counted against the player.
    bool Skip();
    // Questions passed over in this session.
    int skipped() const { return skipped_; }
    // Missed questions come back on their own: one that was wrong on the
    // first try waits in a short queue and is asked again a few questions
    // later. Nothing in the interface has to be pressed for it.
    void EnableReplay(bool enabled);
    void OfferReplay(const Question& question);
    void SeedReplay(const std::vector<Question>& questions);
    bool IsReplay() const { return currentIsReplay_; }
    // What each operation is good at, from its first level to kMaxDifficulty.
    // Smart difficulty moves it after every answer and uses it for the next
    // question of that operation.
    void SetSkill(int operationId, double skill);
    double Skill(int operationId) const;
    void Finish();

    bool active() const { return active_; }
    bool finished() const { return finished_; }
    int answered() const { return answered_; }
    int correct() const { return correct_; }
    int streak() const { return streak_; }
    int bestStreak() const { return bestStreak_; }
    int xpEarned() const { return xpEarned_; }
    int xpDelta() const { return xpDelta_; }
    int retries() const { return retries_; }
    int currentDifficulty() const { return currentDifficulty_; }
    const TrainingSettings& settings() const { return settings_; }
    const Question& currentQuestion() const { return currentQuestion_; }
    const Attempt& lastAttempt() const { return attempts_.back(); }
    SessionSummary Summary(double durationSeconds) const;

private:
    void Reset(const TrainingSettings& settings);
    void GenerateNext();

    std::mt19937 random_{ std::random_device{}() };
    TrainingSettings settings_;
    Question currentQuestion_;
    std::vector<Attempt> attempts_;
    std::array<double, kOperationCount> skill_{};
    std::deque<Question> replay_;
    std::string previousPrompt_;
    int currentDifficulty_ = 1;
    bool replayEnabled_ = true;
    bool currentIsReplay_ = false;
    int sinceReplay_ = 100;
    int answered_ = 0;
    int correct_ = 0;
    int retries_ = 0;
    int skipped_ = 0;
    int streak_ = 0;
    int bestStreak_ = 0;
    int xpEarned_ = 0;
    int xpDelta_ = 0;
    bool active_ = false;
    bool finished_ = false;
};

struct LevelInfo {
    int level = 1;
    int totalXp = 0;
    int levelStartXp = 0;
    int nextLevelXp = 100;

    float Fraction() const;
    int XpInLevel() const { return totalXp - levelStartXp; }
    int XpNeeded() const { return nextLevelXp - levelStartXp; }
};

// The experience a level starts at, and the level an account is on. There is
// no last level: the ladder goes on for as long as the app is used.
int XpForLevel(int level);
LevelInfo GetLevelInfo(int totalXp);

// The step of the title ladder a level has reached.
int TitleStep(int level);
// The title of a level. The named titles come first; from level 1000 on the
// last of them stays and gains a realm every hundred levels.
std::string EvolutionName(int level);
// The level at which the title next changes. There is always one.
int NextTitleLevel(int level);
// The named steps of the title ladder, and the level of any step: the named
// ones, then one every hundred levels from 1000 on.
int TitleCount();
int TitleLevel(int index);
const char* ModeName(TrainingMode mode);
const char* ModeKey(TrainingMode mode);

} // namespace smm
