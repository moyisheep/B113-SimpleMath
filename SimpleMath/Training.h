#pragma once

#include "Topics.h"

#include <array>
#include <cstddef>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace smm {

constexpr int kMaxDifficulty = 10;
constexpr int kMaxDigits = 6;
constexpr int kMaxTerms = 6;                   // most operands a chain can have
constexpr int kOperationCount = 10;            // concrete operations, from Addition to Cube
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
    Circle = 9,   // circumference or area with pi
    Cube = 10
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
    Subject subject = Subject::Mixed;
    // The topics to ask. Empty means every topic the subject offers; one or
    // more ids (1..kOperationCount for arithmetic, 100+ for subject topics)
    // keep the questions to those topics. A chosen topic brings its subject
    // with it, so several operations or several topics can be practised
    // together while everything else stays as it was.
    std::vector<int> topics;
    // The subjects mixed practice draws from: bit i is subject i, 0 means
    // every subject. One subject in the mask is that subject on its own.
    int subjectMask = 0;
    // How many operands a question has: 0 leaves it to the kind of question
    // (two for the four rules, three to six for multi-step ones), 2..kMaxTerms
    // asks for exactly that many wherever a chain makes sense.
    int terms = 0;
    TrainingMode mode = TrainingMode::Practice;
    int difficulty = 1;
    int digits = 0; // 0 follows the difficulty ladder
    int questionCount = 20;
    int sprintSeconds = 60;
};

struct Question {
    Subject subject = Subject::Arithmetic;
    int topic = 0;          // 1..9 arithmetic operations, 100+ subject topics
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
    std::string prompt;     // subject topics: the whole expression, numbers and operators only

    std::string Expression() const; // what is shown above the answer box
    std::string AnswerText() const; // "12", "3.5", "1.4142"
    std::string HintText() const;   // what the answer box is sized for: "12", "3.50"
    const char* Title() const;      // "动能", "Kinetic energy"
};

// Accepted error for an answer that is not a whole number: one hundredth, or
// half of that for answers below one so that small values stay meaningful.
double AnswerTolerance(double answer);
// True when `given` counts as a correct answer for the question.
bool Accepts(const Question& question, double given);
// Seconds within which a first-try answer counts as fast, and as steady.
double FastLimit(const Question& question);
double SteadyLimit(const Question& question);

class QuestionGenerator {
public:
    QuestionGenerator();
    explicit QuestionGenerator(unsigned int seed);

    // Arithmetic. digits = 0 picks the size from the difficulty ladder; terms
    // is the number of operands (0 = whatever the kind of question uses).
    Question Generate(Operation operation, int difficulty, int digits = 0, int terms = 0);
    // One question of a subject; topic 0 lets the generator choose.
    Question Generate(Subject subject, int topic, int difficulty, int digits = 0, int terms = 0);
    std::mt19937& random() { return random_; }

private:
    std::mt19937 random_;
};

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
    AnswerResult SubmitAnswer(double answer, double elapsedSeconds);
    bool IsCorrect(double answer) const { return Accepts(currentQuestion_, answer); }
    void Advance();
    // One topic of a subject; topic 0 means every topic the subject offers.
    void SetSubject(Subject subject, int topic);
    // Several topics at once; an empty list means every topic of the subject.
    void SetTopics(Subject subject, std::vector<int> topics);
    // Topics of the subject the pool holds; they make the pool that subject.
    void SetTopics(std::vector<int> topics);
    // The subjects to practise: bit i is subject i, 0 means all of them.
    void SetSubjects(int mask);
    // How many operands a question has; 0 leaves it to the kind of question.
    void SetTerms(int terms);
    void SetOperation(Operation operation);
    // A new question in place of the current one, whatever state it is in.
    // Changing what is practised uses this: the question on screen would
    // never be asked again.
    void Replace();
    // The current question was not known: it comes back a few questions
    // later, and nothing is counted against the player.
    bool Skip();
    // Questions passed over in this session.
    int skipped() const { return skipped_; }
    void SetDifficulty(int difficulty);
    void SetDigits(int digits);
    void EnableAdaptive();
    // Missed questions come back on their own: one that was wrong on the
    // first try waits in a short queue and is asked again a few questions
    // later. Nothing in the interface has to be pressed for it.
    void EnableReplay(bool enabled);
    void OfferReplay(const Question& question);
    void SeedReplay(const std::vector<Question>& questions);
    bool IsReplay() const { return currentIsReplay_; }
    // Per-subject skill, from 1 to kMaxDifficulty. Smart difficulty moves it
    // after every answer and uses it for the next question of that subject.
    void SetSkill(Subject subject, double skill);
    double Skill(Subject subject) const;
    void Finish();

    bool active() const { return active_; }
    bool finished() const { return finished_; }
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
    void GenerateNext();

    QuestionGenerator generator_;
    TrainingSettings settings_;
    Question currentQuestion_;
    std::vector<Attempt> attempts_;
    std::array<double, kSubjectCount + 1> skill_{};
    std::deque<Question> replay_;
    std::string previousPrompt_;
    int currentDifficulty_ = 1;
    int ladderDifficulty_ = 1; // last difficulty chosen on the ladder
    bool adaptiveBeforeDigits_ = false;
    bool replayEnabled_ = true;
    bool currentIsReplay_ = false;
    int sinceReplay_ = 100;
    int answered_ = 0;
    int correct_ = 0;
    int retries_ = 0;
    int skipped_ = 0;
    int streak_ = 0;
    int bestStreak_ = 0;
    int lives_ = 3;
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

// Difficulty is "size x carry density": each level has a default digit count
// and a chance that every digit position forces a carry, borrow or large digit.
int LadderDigits(int difficulty);
double CarryBias(int difficulty);
int MaxDigits(Operation operation);
int DifficultyForDigits(int digits);
// The step of the title ladder a level has reached.
int TitleStep(int level);
// The title of a level. The named titles come first; from level 1000 on the
// ladder goes round the same names again, a step every hundred levels.
std::string EvolutionName(int level);
// The level at which the title next changes. There is always one.
int NextTitleLevel(int level);
// The named steps of the title ladder, and the level of any step: the named
// ones, then one every hundred levels from 1000 on.
int TitleCount();
int TitleLevel(int index);
const char* OperationName(Operation operation);
const char* OperationSymbol(Operation operation);
const char* OperationKey(Operation operation);
const char* ModeName(TrainingMode mode);
const char* ModeKey(TrainingMode mode);

} // namespace smm
