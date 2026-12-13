#include "Training.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace smm {

namespace {

int ClampDifficulty(int difficulty) {
    return std::max(1, std::min(kMaxDifficulty, difficulty));
}

int ClampDigits(int digits) {
    return std::max(1, std::min(kMaxDigits, digits));
}

int RandomInt(std::mt19937& random, int minimum, int maximum) {
    return std::uniform_int_distribution<int>(minimum, maximum)(random);
}

bool Chance(std::mt19937& random, double probability) {
    return std::uniform_real_distribution<double>(0.0, 1.0)(random) < probability;
}

// A number with exactly `digits` digits. Each digit is drawn from the top of
// the range with probability `bias`, which makes the arithmetic harder.
int BiasedNumber(std::mt19937& random, int digits, double bias, int lowDigit) {
    int value = 0;
    for (int position = 0; position < digits; ++position) {
        const int low = position == 0 ? std::max(1, lowDigit) : lowDigit;
        int digit = RandomInt(random, low, 9);
        if (bias > 0.0 && Chance(random, bias)) digit = RandomInt(random, std::max(low, 7), 9);
        value = value * 10 + digit;
    }
    return value;
}

// Two `digits`-digit numbers whose sum carries at each position with
// probability `bias`.
void BiasedPair(std::mt19937& random, int digits, double bias, int& first, int& second) {
    first = 0;
    second = 0;
    int carry = 0;
    int place = 1;
    for (int position = 0; position < digits; ++position) {
        const int low = position == digits - 1 ? 1 : 0;
        int a = RandomInt(random, low, 9);
        int b = RandomInt(random, low, 9);
        if (Chance(random, bias)) {
            // A zero cannot start a carry, so it is redrawn when one is wanted.
            if (10 - carry - a > 9) a = RandomInt(random, std::max(low, 1), 9);
            const int needed = 10 - carry - a; // smallest partner that produces a carry
            if (needed <= 9) b = RandomInt(random, std::max(needed, low), 9);
        }
        carry = (a + b + carry) / 10;
        first += a * place;
        second += b * place;
        place *= 10;
    }
}

// first - second = result, all with `digits` digits, borrowing at each
// position with probability `bias`. The pair is built as an addition
// (first = second + result), where each carry is a borrow in the subtraction.
void BiasedDifference(std::mt19937& random, int digits, double bias, int& first, int& second, int& result) {
    second = 0;
    result = 0;
    int carry = 0;
    int place = 1;
    for (int position = 0; position < digits; ++position) {
        const bool top = position == digits - 1;
        int b = top ? RandomInt(random, 1, 8) : RandomInt(random, 0, 9);
        int r = RandomInt(random, top ? 1 : 0, 9);
        if (!top && Chance(random, bias)) {
            // A zero cannot start a borrow, so it is redrawn when one is wanted.
            if (10 - carry - b > 9) b = RandomInt(random, 1, 9);
            const int needed = 10 - carry - b;
            if (needed <= 9) r = RandomInt(random, needed, 9);
        }
        carry = (b + r + carry) / 10;
        if (top && carry > 0) {
            // Keep the minuend within `digits` digits: nothing carries out of the top position.
            b = RandomInt(random, 1, 8 - carry);
            r = RandomInt(random, 1, 9 - b - carry);
            carry = 0;
        }
        second += b * place;
        result += r * place;
        place *= 10;
    }
    first = second + result;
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

Question QuestionGenerator::Generate(Operation operation, int difficulty, int digits) {
    difficulty = ClampDifficulty(difficulty);
    if (operation == Operation::Mixed) {
        operation = static_cast<Operation>(RandomInt(random_, 1, 7));
    }
    const int size = std::min(digits > 0 ? ClampDigits(digits) : LadderDigits(difficulty),
        MaxDigits(operation));
    const double bias = CarryBias(difficulty);

    Question question;
    question.operation = operation;
    question.difficulty = difficulty;
    question.digits = size;

    switch (operation) {
    case Operation::Addition:
        BiasedPair(random_, size, bias, question.left, question.right);
        question.answer = question.left + question.right;
        return question;
    case Operation::Subtraction: {
        int result = 0;
        BiasedDifference(random_, size, bias, question.left, question.right, result);
        question.answer = result;
        return question;
    }
    case Operation::Multiplication: {
        const int low = size == 1 ? 2 : 1;
        question.left = BiasedNumber(random_, size, bias, low);
        question.right = BiasedNumber(random_, std::max(1, size - 1), bias, low);
        question.answer = question.left * question.right;
        return question;
    }
    case Operation::Division: {
        const int low = size == 1 ? 2 : 1;
        question.right = BiasedNumber(random_, std::max(1, size - 1), bias, low);
        question.answer = BiasedNumber(random_, size, bias, low);
        question.left = question.right * question.answer;
        return question;
    }
    case Operation::Square:
        question.left = BiasedNumber(random_, size, bias, size == 1 ? 2 : 1);
        question.answer = question.left * question.left;
        return question;
    case Operation::SquareRoot: {
        const int root = BiasedNumber(random_, size, bias, size == 1 ? 2 : 1);
        question.right = root;
        question.answer = root;
        question.left = root * root;
        return question;
    }
    case Operation::Percentage: {
        static const int easy[] = { 5, 10, 15, 20, 25, 50 };
        static const int all[] = { 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95 };
        static const int awkward[] = { 15, 25, 35, 45, 55, 65, 75, 85, 95 };
        int percent = 0;
        if (size == 1) percent = easy[RandomInt(random_, 0, 5)];
        else if (Chance(random_, bias)) percent = awkward[RandomInt(random_, 0, 8)];
        else percent = all[RandomInt(random_, 0, 18)];
        // The base is one digit longer than the size and a multiple of
        // 100 / gcd(percent, 100), so the answer is always a whole number.
        const int step = 100 / std::gcd(percent, 100);
        int lowest = 1;
        for (int index = 0; index < size; ++index) lowest *= 10;
        int base = BiasedNumber(random_, size + 1, bias, 1);
        base -= base % step;
        if (base < lowest) base = ((lowest + step - 1) / step) * step;
        question.left = percent;
        question.right = base;
        question.answer = percent * base / 100;
        return question;
    }
    default:
        return question;
    }
}

void TrainingSession::Reset(const TrainingSettings& settings) {
    settings_ = settings;
    settings_.difficulty = ClampDifficulty(settings_.difficulty);
    settings_.digits = std::max(0, std::min(kMaxDigits, settings_.digits));
    settings_.questionCount = std::max(1, settings_.questionCount);
    settings_.sprintSeconds = std::max(10, settings_.sprintSeconds);
    reviewQuestions_.clear();
    attempts_.clear();
    reviewIndex_ = 0;
    ladderDifficulty_ = settings_.difficulty;
    adaptiveSkill_ = static_cast<double>(ladderDifficulty_);
    currentDifficulty_ = ladderDifficulty_;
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
    if (settings_.digits > 0) {
        // A fixed digit count replaces the ladder: fixed difficulty, no adaptation.
        settings_.mode = TrainingMode::Fixed;
        currentDifficulty_ = DifficultyForDigits(settings_.digits);
        settings_.difficulty = currentDifficulty_;
        adaptiveSkill_ = currentDifficulty_;
    }
    currentQuestion_ = generator_.Generate(settings_.operation, currentDifficulty_, settings_.digits);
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
        // Harder questions deserve more time before they count as fast.
        const int speedXp = firstTry
            && elapsedSeconds <= 1.5 + 1.2 * currentQuestion_.difficulty ? 3 : 0;
        result.xpGained = firstTry ? baseXp + comboXp + speedXp
            : std::max(2, baseXp / 2);
        result.xpDelta = result.xpGained;
        xpEarned_ += result.xpGained;
        if (settings_.mode == TrainingMode::Adaptive
            || settings_.mode == TrainingMode::Continuous) {
            const double fastLimit = 1.5 + 1.2 * currentQuestion_.difficulty;
            const double steadyLimit = 3.5 + 2.0 * currentQuestion_.difficulty;
            adaptiveSkill_ += firstTry
                ? (elapsedSeconds < fastLimit ? 0.22 : (elapsedSeconds < steadyLimit ? 0.15 : 0.09))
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
            adaptiveSkill_ -= 0.22;
        }
    }
    xpDelta_ += result.xpDelta;

    if (settings_.mode == TrainingMode::Adaptive
        || settings_.mode == TrainingMode::Continuous) {
        adaptiveSkill_ = std::max(1.0, std::min(static_cast<double>(kMaxDifficulty), adaptiveSkill_));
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
        currentQuestion_ = generator_.Generate(settings_.operation, currentDifficulty_, settings_.digits);
    }
}

void TrainingSession::SetOperation(Operation operation) {
    settings_.operation = operation;
}

void TrainingSession::SetDifficulty(int difficulty) {
    const int clamped = ClampDifficulty(difficulty);
    settings_.difficulty = clamped;
    settings_.digits = 0;
    ladderDifficulty_ = clamped;
    currentDifficulty_ = clamped;
    adaptiveSkill_ = clamped;
    if (settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Fixed) {
        settings_.mode = TrainingMode::Fixed;
    }
}

void TrainingSession::SetDigits(int digits) {
    const int clamped = std::max(0, std::min(kMaxDigits, digits));
    if (clamped > 0) {
        if (settings_.digits == 0) {
            // Remember where the ladder was, so "auto" can return to it.
            ladderDifficulty_ = currentDifficulty_;
            adaptiveBeforeDigits_ = settings_.mode == TrainingMode::Continuous;
        }
        settings_.digits = clamped;
        settings_.mode = TrainingMode::Fixed;
        currentDifficulty_ = DifficultyForDigits(clamped);
    } else {
        settings_.digits = 0;
        currentDifficulty_ = ladderDifficulty_;
        if (adaptiveBeforeDigits_) settings_.mode = TrainingMode::Continuous;
    }
    settings_.difficulty = currentDifficulty_;
    adaptiveSkill_ = currentDifficulty_;
}

void TrainingSession::SetDifficultyCap(int cap) {
    difficultyCap_ = ClampDifficulty(cap);
    if (settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Adaptive) {
        currentDifficulty_ = std::min(currentDifficulty_, difficultyCap_);
    }
}

void TrainingSession::EnableAdaptive() {
    settings_.digits = 0;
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

int LadderDigits(int difficulty) {
    static const int digits[] = { 0, 1, 2, 3, 4, 5, 5, 6, 6 };
    return digits[ClampDifficulty(difficulty)];
}

double CarryBias(int difficulty) {
    static const double bias[] = { 0.0, 0.0, 0.0, 0.35, 0.35, 0.5, 0.7, 0.7, 1.0 };
    return bias[ClampDifficulty(difficulty)];
}

int MaxDigits(Operation operation) {
    switch (operation) {
    case Operation::Multiplication:
    case Operation::Division:
        return 5; // keeps every product inside a 32-bit integer
    case Operation::Square:
    case Operation::SquareRoot:
        return 4;
    default:
        return kMaxDigits;
    }
}

int DifficultyForDigits(int digits) {
    static const int level[] = { 0, 1, 2, 3, 4, 5, 7 };
    return level[ClampDigits(digits)];
}

int RequiredLevelForDifficulty(int difficulty) {
    static const int levels[] = { 0, 1, 1, 3, 6, 10, 15, 21, 28 };
    return levels[ClampDifficulty(difficulty)];
}

bool IsDifficultyUnlocked(int difficulty, int level) {
    return level >= RequiredLevelForDifficulty(difficulty);
}

int DifficultyCap(int level) {
    int cap = 1;
    for (int difficulty = 1; difficulty <= kMaxDifficulty; ++difficulty) {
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
