#include "Training.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace smm {

namespace {
int ClampDifficulty(int difficulty) {
    return std::max(1, std::min(5, difficulty));
}

int RandomInt(std::mt19937& random, int minimum, int maximum) {
    std::uniform_int_distribution<int> distribution(minimum, maximum);
    return distribution(random);
}
} // namespace

const char* OperationSymbol(Operation operation) {
    switch (operation) {
    case Operation::Addition: return "+";
    case Operation::Subtraction: return u8"−";
    case Operation::Multiplication: return u8"×";
    case Operation::Division: return u8"÷";
    case Operation::Square: return u8"²";
    case Operation::SquareRoot: return u8"√";
    case Operation::Percentage: return "%";
    default: return "?";
    }
}

QuestionGenerator::QuestionGenerator() : random_(std::random_device{}()) {
}

QuestionGenerator::QuestionGenerator(unsigned int seed) : random_(seed) {
}

std::string Question::Expression() const {
    if (operation == Operation::Square) return std::to_string(left) + u8"²";
    if (operation == Operation::SquareRoot) return u8"√" + std::to_string(left);
    if (operation == Operation::Percentage) {
        return std::to_string(left) + "% × " + std::to_string(right);
    }
    return std::to_string(left) + " " + OperationSymbol(operation) + " " + std::to_string(right);
}

Question QuestionGenerator::Generate(Operation operation, int difficulty) {
    difficulty = ClampDifficulty(difficulty);
    if (operation == Operation::Mixed) {
        operation = static_cast<Operation>(RandomInt(random_, 1, 7));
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

    if (operation == Operation::Square) {
        static const int minimum[] = { 0, 2, 10, 20, 30, 50 };
        static const int maximum[] = { 0, 9, 20, 40, 60, 99 };
        question.left = RandomInt(random_, minimum[difficulty], maximum[difficulty]);
        question.right = 0;
        question.answer = question.left * question.left;
        return question;
    }

    if (operation == Operation::SquareRoot) {
        static const int rootMin[] = { 0, 4, 8, 12, 18, 30 };
        static const int rootMax[] = { 0, 10, 16, 25, 40, 60 };
        const int root = RandomInt(random_, rootMin[difficulty], rootMax[difficulty]);
        question.right = root;
        question.answer = root;
        question.left = root * root;
        return question;
    }

    if (operation == Operation::Percentage) {
        static const int percentMin[] = { 0, 5, 10, 12, 20, 25 };
        static const int percentMax[] = { 0, 20, 25, 40, 60, 90 };
        static const int baseMin[] = { 0, 20, 40, 80, 120, 200 };
        static const int baseMax[] = { 0, 50, 120, 250, 400, 900 };
        const int percent = RandomInt(random_, percentMin[difficulty], percentMax[difficulty]);
        // Keep the answer whole: the base is a multiple of 100 / gcd(percent, 100).
        const int step = 100 / std::gcd(percent, 100);
        const int lowest = (baseMin[difficulty] + step - 1) / step;
        const int highest = std::max(lowest, baseMax[difficulty] / step);
        question.left = percent;
        question.right = RandomInt(random_, lowest, highest) * step;
        question.answer = percent * question.right / 100;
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
    retries_ = 0;
    streak_ = 0;
    bestStreak_ = 0;
    lives_ = 3;
    xpEarned_ = 0;
    xpDelta_ = 0;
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
    // Taken before this submission is judged: a first wrong answer is still a
    // first try, and its record must say so.
    const int previousRetries = currentQuestion_.retryCount;
    const bool firstTry = previousRetries == 0;
    ++answered_;
    result.correctAnswer = currentQuestion_.answer;
    result.correct = answer == currentQuestion_.answer;

    if (result.correct) {
        ++correct_;
        ++streak_;
        bestStreak_ = std::max(bestStreak_, streak_);
        const int baseXp = settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Fixed
            ? 4 + currentQuestion_.difficulty * 4
            : 6 + currentQuestion_.difficulty * 3;
        const int comboXp = firstTry ? std::min(5, streak_ / 3) * 2 : 0;
        const int speedXp = firstTry
            && elapsedSeconds <= 1.5 + 1.2 * currentQuestion_.difficulty ? 3 : 0;
        result.xpGained = firstTry ? baseXp + comboXp + speedXp
            : std::max(2, baseXp / 2);
        result.xpDelta = result.xpGained;
        xpEarned_ += result.xpGained;
        if (settings_.mode == TrainingMode::Adaptive
            || settings_.mode == TrainingMode::Continuous) {
            const double fastLimit = 1.6 + 1.1 * currentQuestion_.difficulty;
            const double steadyLimit = 3.5 + 2.0 * currentQuestion_.difficulty;
            adaptiveSkill_ += firstTry
                ? (elapsedSeconds < fastLimit ? 0.34 : (elapsedSeconds < steadyLimit ? 0.22 : 0.12))
                : 0.04;
        }
    } else {
        ++retries_;
        ++currentQuestion_.retryCount;
        streak_ = 0;
        if (settings_.mode == TrainingMode::Survival) {
            --lives_;
        }
        if (settings_.mode == TrainingMode::Adaptive
            || settings_.mode == TrainingMode::Continuous) {
            adaptiveSkill_ -= 0.24;
        }
    }
    xpDelta_ += result.xpDelta;

    if (settings_.mode == TrainingMode::Adaptive
        || settings_.mode == TrainingMode::Continuous) {
        adaptiveSkill_ = std::max(1.0, std::min(5.0, adaptiveSkill_));
        currentDifficulty_ = std::max(1,
            std::min(difficultyCap_, static_cast<int>(std::lround(adaptiveSkill_))));
    }

    Attempt attempt;
    attempt.question = currentQuestion_;
    attempt.givenAnswer = answer;
    attempt.correct = result.correct;
    attempt.firstTry = firstTry;
    attempt.retryCount = previousRetries;
    attempt.elapsedSeconds = elapsedSeconds;
    attempt.xpEarned = result.xpGained;
    attempt.xpDelta = result.xpDelta;
    attempts_.push_back(attempt);

    const bool fixedCountFinished = settings_.mode != TrainingMode::Sprint
        && settings_.mode != TrainingMode::Survival
        && settings_.mode != TrainingMode::Continuous
        && settings_.mode != TrainingMode::Fixed
        && answered_ >= settings_.questionCount;
    const bool survivalFinished = settings_.mode == TrainingMode::Survival && lives_ <= 0;
    if (fixedCountFinished || survivalFinished) {
        Finish();
    }
    result.sessionComplete = finished_;
    return result;
}

void TrainingSession::Advance() {
    if (!active_ || finished_) return;
    if (currentQuestion_.retryCount > 0 && !attempts_.empty() && !attempts_.back().correct) {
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

void TrainingSession::SetOperation(Operation operation) {
    settings_.operation = operation;
}

void TrainingSession::SetDifficulty(int difficulty) {
    const int clamped = ClampDifficulty(difficulty);
    settings_.difficulty = clamped;
    currentDifficulty_ = clamped;
    adaptiveSkill_ = clamped;
    if (settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Fixed) {
        settings_.mode = TrainingMode::Fixed;
    }
}

void TrainingSession::SetDifficultyCap(int cap) {
    difficultyCap_ = ClampDifficulty(cap);
    if (settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Adaptive) {
        currentDifficulty_ = std::min(currentDifficulty_, difficultyCap_);
    }
}

void TrainingSession::EnableAdaptive() {
    if (settings_.mode == TrainingMode::Fixed) settings_.mode = TrainingMode::Continuous;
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
    summary.retries = retries_;
    summary.bestStreak = bestStreak_;
    summary.xpEarned = xpEarned_;
    summary.xpDelta = xpDelta_;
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

int DifficultyCap(int level) {
    int cap = 1;
    for (int difficulty = 1; difficulty <= 5; ++difficulty) {
        if (IsDifficultyUnlocked(difficulty, level)) cap = difficulty;
    }
    return cap;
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

const char* EvolutionName(int level) {
    if (level >= 75) return u8"心算大师";
    if (level >= 50) return u8"融会贯通";
    if (level >= 35) return u8"算无遗策";
    if (level >= 20) return u8"思维敏捷";
    if (level >= 10) return u8"稳步精进";
    if (level >= 5) return u8"渐入佳境";
    if (level >= 3) return u8"轻松上手";
    return u8"初露锋芒";
}

const char* OperationName(Operation operation) {
    switch (operation) {
    case Operation::Mixed: return u8"综合";
    case Operation::Addition: return u8"加法";
    case Operation::Subtraction: return u8"减法";
    case Operation::Multiplication: return u8"乘法";
    case Operation::Division: return u8"除法";
    case Operation::Square: return u8"平方";
    case Operation::SquareRoot: return u8"开方";
    case Operation::Percentage: return u8"百分比";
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
    case Operation::Square: return "square";
    case Operation::SquareRoot: return "square_root";
    case Operation::Percentage: return "percentage";
    }
    return "mixed";
}

const char* ModeName(TrainingMode mode) {
    switch (mode) {
    case TrainingMode::Practice: return u8"标准训练";
    case TrainingMode::Sprint: return u8"60 秒冲刺";
    case TrainingMode::Survival: return u8"生存挑战";
    case TrainingMode::Adaptive: return u8"自适应难度";
    case TrainingMode::Review: return u8"错题复练";
    case TrainingMode::Continuous: return u8"智能难度";
    case TrainingMode::Fixed: return u8"固定难度";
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
    case TrainingMode::Continuous: return "continuous";
    case TrainingMode::Fixed: return "fixed";
    }
    return "practice";
}

} // namespace smm
