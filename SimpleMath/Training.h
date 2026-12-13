#pragma once

#include <cstddef>
#include <random>
#include <string>
#include <vector>

namespace smm {

constexpr int kMaxDifficulty = 8;
constexpr int kMaxDigits = 6;
constexpr int kOperationCount = 9;             // concrete operations, from Addition to Circle
constexpr double kAnswerTolerance = 0.01;      // accepted error for answers that are not whole numbers

enum class Operation {
    Mixed = 0,
    Addition = 1,
    Subtraction = 2,
    Multiplication = 3,
    Division = 4,
    Square = 5,
    SquareRoot = 6,
    Percentage = 7,
    Sequence = 8, // several terms, for example 3 + 5 - 8 + 9
    Circle = 9    // circumference or area with pi
};

enum class TrainingMode {
    Practice = 0,
    Sprint = 1,
    Survival = 2,
    Adaptive = 3,
    Review = 4,
    Continuous = 5,
    Fixed = 6
};

struct TrainingSettings {
    Operation operation = Operation::Mixed;
    TrainingMode mode = TrainingMode::Practice;
    int difficulty = 1;
    int digits = 0; // 0 follows the difficulty ladder
    int questionCount = 20;
    int sprintSeconds = 60;
};

struct Question {
    int left = 0;
    int right = 0;
    double answer = 0.0; // expected value
    bool exact = true;   // the answer is a whole number and must be typed exactly
    int difficulty = 1;
    int digits = 0; // digit count of the leading operand
    int retryCount = 0;
    Operation operation = Operation::Addition;
    std::vector<int> terms; // Sequence: operands in order
    std::string operators;  // Sequence: one symbol between terms ('+', '-', '*')

    std::string Expression() const;
    std::string AnswerText() const; // "12", "3.5", "1.4142"
    std::string HintText() const;   // what the answer box is sized for: "12", "3.50"
};

// True when `given` counts as a correct answer for the question.
bool Accepts(const Question& question, double given);

class QuestionGenerator {
public:
    QuestionGenerator();
    explicit QuestionGenerator(unsigned int seed);

    // digits = 0 picks the size from the difficulty ladder.
    Question Generate(Operation operation, int difficulty, int digits = 0);

private:
    std::mt19937 random_;
};

struct Attempt {
    Question question;
    double givenAnswer = 0.0;
    bool correct = false;
    bool firstTry = false;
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
    void StartReview(const std::vector<Question>& questions);
    AnswerResult SubmitAnswer(double answer, double elapsedSeconds);
    bool IsCorrect(double answer) const { return Accepts(currentQuestion_, answer); }
    void Advance();
    void SetOperation(Operation operation);
    void SetDifficulty(int difficulty);
    void SetDigits(int digits);
    void SetDifficultyCap(int cap);
    void EnableAdaptive();
    void Finish();

    bool active() const { return active_; }
    bool finished() const { return finished_; }
    bool isReview() const { return review_; }
    int answered() const { return answered_; }
    int correct() const { return correct_; }
    int streak() const { return streak_; }
    int bestStreak() const { return bestStreak_; }
    int lives() const { return lives_; }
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

    QuestionGenerator generator_;
    TrainingSettings settings_;
    Question currentQuestion_;
    std::vector<Question> reviewQuestions_;
    std::vector<Attempt> attempts_;
    std::size_t reviewIndex_ = 0;
    double adaptiveSkill_ = 1.0;
    int currentDifficulty_ = 1;
    int ladderDifficulty_ = 1; // last difficulty chosen on the ladder
    bool adaptiveBeforeDigits_ = false;
    int difficultyCap_ = kMaxDifficulty;
    int answered_ = 0;
    int correct_ = 0;
    int retries_ = 0;
    int streak_ = 0;
    int bestStreak_ = 0;
    int lives_ = 3;
    int xpEarned_ = 0;
    int xpDelta_ = 0;
    bool active_ = false;
    bool finished_ = false;
    bool review_ = false;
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

int XpForLevel(int level);
LevelInfo GetLevelInfo(int totalXp);

// Difficulty is "size x carry density": each level has a default digit count
// and a chance that every digit position forces a carry, borrow or large digit.
int LadderDigits(int difficulty);
double CarryBias(int difficulty);
int MaxDigits(Operation operation);
int DifficultyForDigits(int digits);
int RequiredLevelForDifficulty(int difficulty);
bool IsDifficultyUnlocked(int difficulty, int level);
int DifficultyCap(int level); // highest difficulty adaptive training may reach at this level
const char* RankName(int level);
const char* EvolutionName(int level);
const char* OperationName(Operation operation);
const char* OperationSymbol(Operation operation);
const char* OperationKey(Operation operation);
const char* ModeName(TrainingMode mode);
const char* ModeKey(TrainingMode mode);

} // namespace smm
