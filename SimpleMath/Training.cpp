#include "Training.h"

#include "Strings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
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

// Pi to the precision a double holds.
constexpr double kPi = 3.14159265358979323846;

bool Accepts(const Question& question, double given) {
    if (question.exact) return given == question.answer;
    return std::fabs(given - question.answer) <= kAnswerTolerance;
}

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

std::string Question::AnswerText() const {
    if (exact) return std::to_string(static_cast<long long>(std::llround(answer)));
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f", answer);
    std::string value = text;
    while (value.size() > 1 && value.back() == '0') value.pop_back();
    if (!value.empty() && value.back() == '.') value.pop_back();
    return value;
}

std::string Question::HintText() const {
    if (exact) return AnswerText();
    char text[64];
    std::snprintf(text, sizeof(text), "%.2f", answer);
    return text;
}

std::string Question::Expression() const {
    if (operation == Operation::Square) return std::to_string(left) + u8"²";
    if (operation == Operation::SquareRoot) return u8"√" + std::to_string(left);
    if (operation == Operation::Percentage) {
        return std::to_string(left) + "% × " + std::to_string(right);
    }
    if (operation == Operation::Circle) {
        return right == 1 ? u8"π × " + std::to_string(left) + u8"²" : u8"π × " + std::to_string(left);
    }
    if (operation == Operation::Sequence) {
        std::string text = std::to_string(terms.front());
        for (std::size_t index = 0; index < operators.size() && index + 1 < terms.size(); ++index) {
            const char symbol = operators[index];
            text += symbol == '*' ? u8" × " : (symbol == '-' ? u8" − " : " + ");
            text += std::to_string(terms[index + 1]);
        }
        return text;
    }
    return std::to_string(left) + " " + OperationSymbol(operation) + " " + std::to_string(right);
}

Question QuestionGenerator::Generate(Operation operation, int difficulty, int digits) {
    difficulty = ClampDifficulty(difficulty);
    if (operation == Operation::Mixed) {
        operation = static_cast<Operation>(RandomInt(random_, 1, kOperationCount));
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
        if (difficulty >= 4 && Chance(random_, 0.3)) {
            // A division that does not come out even: the answer is a decimal.
            static const int divisors[] = { 2, 4, 5, 8, 10, 20, 25 };
            question.right = divisors[RandomInt(random_, 0, 6)];
            question.left = BiasedNumber(random_, size + 1, bias, 1);
            question.answer = static_cast<double>(question.left) / question.right;
            question.exact = false;
            return question;
        }
        question.right = BiasedNumber(random_, std::max(1, size - 1), bias, low);
        const int quotient = BiasedNumber(random_, size, bias, low);
        question.left = question.right * quotient;
        question.answer = quotient;
        return question;
    }
    case Operation::Square:
        question.left = BiasedNumber(random_, size, bias, size == 1 ? 2 : 1);
        question.answer = question.left * question.left;
        return question;
    case Operation::SquareRoot: {
        if (difficulty >= 3 && Chance(random_, 0.4)) {
            // Not a perfect square: the answer is irrational.
            int radicand = BiasedNumber(random_, size + 1, bias, 1);
            const int root = static_cast<int>(std::sqrt(static_cast<double>(radicand)));
            if (root * root == radicand) ++radicand;
            question.left = radicand;
            question.answer = std::sqrt(static_cast<double>(radicand));
            question.exact = false;
            return question;
        }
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
        const bool whole = difficulty < 3 || !Chance(random_, 0.4);
        if (whole) {
            base -= base % step;
            if (base < lowest) base = ((lowest + step - 1) / step) * step;
        }
        question.left = percent;
        question.right = base;
        if (whole) {
            question.answer = percent * base / 100;
        } else {
            question.answer = percent * base / 100.0;
            question.exact = percent * base % 100 == 0;
        }
        return question;
    }
    case Operation::Sequence: {
        const int count = 3 + (difficulty >= 3 ? 1 : 0) + (difficulty >= 6 ? 1 : 0);
        const int termDigits = std::max(1, size - 1);
        const bool allowMultiply = difficulty >= 5;
        for (int attempt = 0; attempt < 60; ++attempt) {
            std::vector<int> terms;
            std::string operators;
            terms.push_back(BiasedNumber(random_, termDigits, bias, 1));
            for (int index = 1; index < count; ++index) {
                const bool multiply = allowMultiply && terms.back() <= 99 && Chance(random_, 0.3);
                operators.push_back(multiply ? '*' : (Chance(random_, 0.5) ? '+' : '-'));
                terms.push_back(multiply ? RandomInt(random_, 2, 9)
                    : BiasedNumber(random_, termDigits, bias, 1));
            }
            // Products bind tighter than sums.
            long long total = 0;
            long long product = terms.front();
            for (std::size_t index = 0; index < operators.size(); ++index) {
                if (operators[index] == '*') {
                    product *= terms[index + 1];
                } else {
                    total += product;
                    product = operators[index] == '+' ? terms[index + 1]
                        : -static_cast<long long>(terms[index + 1]);
                }
            }
            total += product;
            if (total < 0 || total > std::numeric_limits<int>::max()) continue;
            question.terms = terms;
            question.operators = operators;
            question.left = terms.front();
            question.right = terms[1];
            question.answer = static_cast<double>(total);
            return question;
        }
        // Could not find a chain with a non-negative result: fall back to additions.
        question.terms.clear();
        question.operators.clear();
        long long total = 0;
        for (int index = 0; index < count; ++index) {
            const int term = BiasedNumber(random_, termDigits, bias, 1);
            if (index > 0) question.operators.push_back('+');
            question.terms.push_back(term);
            total += term;
        }
        question.left = question.terms.front();
        question.right = question.terms[1];
        question.answer = static_cast<double>(total);
        return question;
    }
    case Operation::Circle: {
        // Circumference (pi x diameter) or area (pi x radius squared).
        const bool area = Chance(random_, 0.5);
        const int value = BiasedNumber(random_, std::min(size, 4), bias, size == 1 ? 2 : 1);
        question.left = value;
        question.right = area ? 1 : 0;
        question.answer = area ? kPi * value * value : kPi * value;
        question.exact = false;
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

AnswerResult TrainingSession::SubmitAnswer(double answer, double elapsedSeconds) {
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
    result.correct = Accepts(currentQuestion_, answer);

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
    case Operation::Circle:
        return 2; // keeps pi x radius squared within a five-digit answer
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
    if (level >= 75) return Text(T_RankGrandmaster);
    if (level >= 50) return Text(T_RankMaster);
    if (level >= 35) return Text(T_RankExpert);
    if (level >= 20) return Text(T_RankSkilled);
    if (level >= 10) return Text(T_RankPractitioner);
    if (level >= 5) return Text(T_RankApprentice);
    return Text(T_RankNovice);
}

const char* EvolutionName(int level) {
    if (level >= 75) return Text(T_TitleMaster);
    if (level >= 50) return Text(T_TitleFluent);
    if (level >= 35) return Text(T_TitleSharp);
    if (level >= 20) return Text(T_TitleQuick);
    if (level >= 10) return Text(T_TitleSteady);
    if (level >= 5) return Text(T_TitleGroove);
    if (level >= 3) return Text(T_TitleComfortable);
    return Text(T_TitleFirstSteps);
}

const char* OperationName(Operation operation) {
    switch (operation) {
    case Operation::Mixed: return Text(T_Mixed);
    case Operation::Addition: return Text(T_Addition);
    case Operation::Subtraction: return Text(T_Subtraction);
    case Operation::Multiplication: return Text(T_Multiplication);
    case Operation::Division: return Text(T_Division);
    case Operation::Square: return Text(T_Square);
    case Operation::SquareRoot: return Text(T_SquareRoot);
    case Operation::Percentage: return Text(T_Percentage);
    case Operation::Sequence: return Text(T_Sequence);
    case Operation::Circle: return Text(T_Circle);
    }
    return Text(T_UnknownOperation);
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
    case Operation::Sequence: return "sequence";
    case Operation::Circle: return "circle";
    }
    return "mixed";
}

const char* ModeName(TrainingMode mode) {
    switch (mode) {
    case TrainingMode::Practice: return Text(T_ModePractice);
    case TrainingMode::Sprint: return Text(T_ModeSprint);
    case TrainingMode::Survival: return Text(T_ModeSurvival);
    case TrainingMode::Adaptive: return Text(T_ModeAdaptive);
    case TrainingMode::Review: return Text(T_ModeReview);
    case TrainingMode::Continuous: return Text(T_ModeSmart);
    case TrainingMode::Fixed: return Text(T_ModeFixed);
    }
    return Text(T_ModeUnknown);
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
