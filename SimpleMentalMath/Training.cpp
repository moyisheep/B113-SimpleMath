#include "Training.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace smm {
namespace {

int ClampDifficulty(int difficulty) {
    return std::max(1, std::min(5, difficulty));
}

int RandomInt(std::mt19937& random, int minimum, int maximum) {
    std::uniform_int_distribution<int> distribution(minimum, maximum);
    return distribution(random);
}

const char* OperationSymbol(Operation operation) {
    switch (operation) {
    case Operation::Addition: return "+";
    case Operation::Subtraction: return "-";
    case Operation::Multiplication: return u8"×";
    case Operation::Division: return u8"÷";
    default: return "?";
    }
}

} // namespace

QuestionGenerator::QuestionGenerator() : random_(std::random_device{}()) {
}

QuestionGenerator::QuestionGenerator(unsigned int seed) : random_(seed) {
}

std::string Question::Expression() const {
    return std::to_string(left) + " " + OperationSymbol(operation) + " " + std::to_string(right);
}

Question QuestionGenerator::Generate(Operation operation, int difficulty) {
    difficulty = ClampDifficulty(difficulty);
    if (operation == Operation::Mixed) {
        operation = static_cast<Operation>(RandomInt(random_, 1, 4));
    }

    Question question;
    question.operation = operation;
    question.difficulty = difficulty;

    if (operation == Operation::Addition || operation == Operation::Subtraction) {
        static const int minimum[] = { 0, 1, 10, 100, 1000, 10000 };
        static const int maximum[] = { 0, 10, 99, 999, 9999, 99999 };
        question.left = RandomInt(random_, minimum[difficulty], maximum[difficulty]);
        question.right = RandomInt(random_, minimum[difficulty], maximum[difficulty]);
        if (operation == Operation::Subtraction && question.right > question.left) {
            std::swap(question.left, question.right);
        }
        question.answer = operation == Operation::Addition
            ? question.left + question.right
            : question.left - question.right;
        return question;
    }

    if (operation == Operation::Multiplication) {
        static const int leftMin[] = { 0, 2, 10, 10, 100, 100 };
        static const int leftMax[] = { 0, 9, 25, 99, 999, 999 };
        static const int rightMin[] = { 0, 2, 2, 3, 3, 10 };
        static const int rightMax[] = { 0, 9, 9, 12, 20, 99 };
        question.left = RandomInt(random_, leftMin[difficulty], leftMax[difficulty]);
        question.right = RandomInt(random_, rightMin[difficulty], rightMax[difficulty]);
        question.answer = question.left * question.right;
        return question;
    }

    static const int divisorMin[] = { 0, 2, 2, 3, 5, 10 };
    static const int divisorMax[] = { 0, 9, 12, 20, 30, 99 };
    static const int quotientMin[] = { 0, 2, 10, 10, 100, 100 };
    static const int quotientMax[] = { 0, 9, 25, 99, 999, 999 };
    question.right = RandomInt(random_, divisorMin[difficulty], divisorMax[difficulty]);
    question.answer = RandomInt(random_, quotientMin[difficulty], quotientMax[difficulty]);
    question.left = question.right * question.answer;
    return question;
}

void TrainingSession::Reset(const TrainingSettings& settings) {
    settings_ = settings;
    settings_.difficulty = ClampDifficulty(settings_.difficulty);
    settings_.questionCount = std::max(1, settings_.questionCount);
    settings_.sprintSeconds = std::max(10, settings_.sprintSeconds);
    reviewQuestions_.clear();
    attempts_.clear();
    reviewIndex_ = 0;
    adaptiveSkill_ = static_cast<double>(settings_.difficulty);
    currentDifficulty_ = settings_.difficulty;
    answered_ = 0;
    correct_ = 0;
    streak_ = 0;
    bestStreak_ = 0;
    lives_ = 3;
    xpEarned_ = 0;
    active_ = true;
    finished_ = false;
    review_ = false;
}

void TrainingSession::Start(const TrainingSettings& settings) {
    Reset(settings);
    currentQuestion_ = generator_.Generate(settings_.operation, currentDifficulty_);
}

void TrainingSession::StartReview(const std::vector<Question>& questions) {
    TrainingSettings settings;
    settings.mode = TrainingMode::Review;
    settings.operation = Operation::Mixed;
    settings.questionCount = static_cast<int>(questions.size());
    Reset(settings);
    review_ = true;
    reviewQuestions_ = questions;
    if (reviewQuestions_.empty()) {
        active_ = false;
        finished_ = true;
        return;
    }
    currentQuestion_ = reviewQuestions_.front();
    currentDifficulty_ = currentQuestion_.difficulty;
}

AnswerResult TrainingSession::SubmitAnswer(int answer, double elapsedSeconds) {
    AnswerResult result;
    if (!active_ || finished_) {
        return result;
    }

    elapsedSeconds = std::max(0.0, elapsedSeconds);
    ++answered_;
    result.correctAnswer = currentQuestion_.answer;
    result.correct = answer == currentQuestion_.answer;

    if (result.correct) {
        ++correct_;
        ++streak_;
        bestStreak_ = std::max(bestStreak_, streak_);
        const int baseXp = 6 + currentQuestion_.difficulty * 3;
        const int comboXp = std::min(5, streak_ / 3) * 2;
        const int speedXp = elapsedSeconds <= std::max(2.0, 7.0 - currentQuestion_.difficulty) ? 3 : 0;
        result.xpGained = baseXp + comboXp + speedXp;
        xpEarned_ += result.xpGained;
        if (settings_.mode == TrainingMode::Adaptive) {
            adaptiveSkill_ += elapsedSeconds < 4.0 ? 0.25 : 0.16;
        }
    } else {
        streak_ = 0;
        if (settings_.mode == TrainingMode::Survival) {
            --lives_;
        }
        if (settings_.mode == TrainingMode::Adaptive) {
            adaptiveSkill_ -= 0.34;
        }
    }

    if (settings_.mode == TrainingMode::Adaptive) {
        adaptiveSkill_ = std::max(1.0, std::min(5.0, adaptiveSkill_));
        currentDifficulty_ = static_cast<int>(std::lround(adaptiveSkill_));
    }

    Attempt attempt;
    attempt.question = currentQuestion_;
    attempt.givenAnswer = answer;
    attempt.correct = result.correct;
    attempt.elapsedSeconds = elapsedSeconds;
    attempt.xpEarned = result.xpGained;
    attempts_.push_back(attempt);

    const bool fixedCountFinished = settings_.mode != TrainingMode::Sprint
        && settings_.mode != TrainingMode::Survival
        && answered_ >= settings_.questionCount;
    const bool survivalFinished = settings_.mode == TrainingMode::Survival && lives_ <= 0;
    if (fixedCountFinished || survivalFinished) {
        Finish();
    }
    result.sessionComplete = finished_;
    return result;
}

void TrainingSession::Advance() {
    if (!active_ || finished_) {
        return;
    }
    if (review_) {
        if (reviewIndex_ + 1 >= reviewQuestions_.size()) {
            Finish();
            return;
        }
        ++reviewIndex_;
        currentQuestion_ = reviewQuestions_[reviewIndex_];
    } else {
        currentQuestion_ = generator_.Generate(settings_.operation, currentDifficulty_);
    }
}

void TrainingSession::Finish() {
    active_ = false;
    finished_ = true;
}

SessionSummary TrainingSession::Summary(double durationSeconds) const {
    SessionSummary summary;
    summary.settings = settings_;
    summary.answered = answered_;
    summary.correct = correct_;
    summary.bestStreak = bestStreak_;
    summary.xpEarned = xpEarned_;
    summary.durationSeconds = std::max(0.0, durationSeconds);
    summary.attempts = attempts_;
    return summary;
}

int XpForLevel(int level) {
    level = std::max(1, std::min(1000, level));
    return 50 * (level - 1) * level;
}

LevelInfo GetLevelInfo(int totalXp) {
    LevelInfo info;
    info.totalXp = std::max(0, totalXp);
    while (info.level < 1000 && info.totalXp >= XpForLevel(info.level + 1)) {
        ++info.level;
    }
    info.levelStartXp = XpForLevel(info.level);
    info.nextLevelXp = XpForLevel(info.level + 1);
    return info;
}

float LevelInfo::Fraction() const {
    const int needed = XpNeeded();
    return needed > 0 ? std::max(0.0f, std::min(1.0f, static_cast<float>(XpInLevel()) / needed)) : 1.0f;
}

int RequiredLevelForDifficulty(int difficulty) {
    static const int levels[] = { 0, 1, 1, 3, 6, 12 };
    return levels[ClampDifficulty(difficulty)];
}

bool IsDifficultyUnlocked(int difficulty, int level) {
    return level >= RequiredLevelForDifficulty(difficulty);
}

const char* RankName(int level) {
    if (level >= 75) return u8"最强大脑";
    if (level >= 50) return u8"心算宗师";
    if (level >= 35) return u8"数字大师";
    if (level >= 20) return u8"计算达人";
    if (level >= 10) return u8"速算熟手";
    if (level >= 5) return u8"心算学徒";
    return u8"数字新手";
}

const char* OperationName(Operation operation) {
    switch (operation) {
    case Operation::Mixed: return u8"混合运算";
    case Operation::Addition: return u8"加法";
    case Operation::Subtraction: return u8"减法";
    case Operation::Multiplication: return u8"乘法";
    case Operation::Division: return u8"除法";
    }
    return u8"未知";
}

const char* OperationKey(Operation operation) {
    switch (operation) {
    case Operation::Mixed: return "mixed";
    case Operation::Addition: return "addition";
    case Operation::Subtraction: return "subtraction";
    case Operation::Multiplication: return "multiplication";
    case Operation::Division: return "division";
    }
    return "mixed";
}

const char* ModeName(TrainingMode mode) {
    switch (mode) {
    case TrainingMode::Practice: return u8"标准训练";
    case TrainingMode::Sprint: return u8"60 秒冲刺";
    case TrainingMode::Survival: return u8"生存挑战";
    case TrainingMode::Adaptive: return u8"自适应训练";
    case TrainingMode::Review: return u8"错题复练";
    }
    return u8"训练";
}

const char* ModeKey(TrainingMode mode) {
    switch (mode) {
    case TrainingMode::Practice: return "practice";
    case TrainingMode::Sprint: return "sprint";
    case TrainingMode::Survival: return "survival";
    case TrainingMode::Adaptive: return "adaptive";
    case TrainingMode::Review: return "review";
    }
    return "practice";
}

} // namespace smm
