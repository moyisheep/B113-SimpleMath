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

// The levels at which the title changes: every five at first, then at every
// milestone, up to the last of the named titles. After that the ladder goes
// on for ever, a step every hundred levels, going round the same names again.
const int kTitleLevels[] = {
    1, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 60, 70, 80, 90, 100, 125, 150, 200,
    250, 300, 400, 500, 600, 700, 800, 900, 999
};
constexpr int kTitleCount = static_cast<int>(sizeof(kTitleLevels) / sizeof(kTitleLevels[0]));
constexpr int kTitleRepeatFrom = 1000;
constexpr int kTitleRepeatStep = 100;

// The topics that exist, each once, in the order they were chosen.
std::vector<int> KnownTopics(const std::vector<int>& topics) {
    std::vector<int> kept;
    for (int id : topics) {
        const bool exists = (id >= 1 && id <= kOperationCount) || FindTopic(id) != nullptr;
        if (exists && std::find(kept.begin(), kept.end(), id) == kept.end()) kept.push_back(id);
    }
    return kept;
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

// A chain of one operation with `wanted` operands, such as 3 + 4 + 5. The
// answer is a whole number that stays small enough to type.
void BuildChain(std::mt19937& random, Operation operation, int size, double bias, int wanted, Question& question) {
    const int count = std::max(2, std::min(kMaxTerms, wanted));
    const char symbol = operation == Operation::Addition ? '+' : (operation == Operation::Subtraction ? '-' : '*');
    std::vector<int> terms;
    long long total = 0;
    if (operation == Operation::Multiplication) {
        // Long products are nobody's idea of mental arithmetic: the first
        // factor carries the size, the rest stay short.
        const int low = size == 1 ? 2 : 1;
        terms.push_back(BiasedNumber(random, count <= 3 ? std::min(size, 3) : std::min(size, 2), bias, low));
        for (int index = 1; index < count; ++index) {
            terms.push_back(BiasedNumber(random, count <= 3 ? std::max(1, std::min(size, 2)) : 1, bias, low));
        }
        total = 1;
        for (int term : terms) total *= term;
    } else if (operation == Operation::Addition) {
        const int digits = std::max(1, size - (count > 3 ? 1 : 0));
        for (int index = 0; index < count; ++index) terms.push_back(BiasedNumber(random, digits, bias, 1));
        for (int term : terms) total += term;
    } else {
        // a - b - c - ... never goes below zero: the first term covers the
        // others plus the result.
        const int digits = std::max(1, size - (count > 3 ? 1 : 0));
        long long rest = 0;
        for (int index = 1; index < count; ++index) {
            const int term = BiasedNumber(random, digits, bias, 1);
            terms.push_back(term);
            rest += term;
        }
        const int result = BiasedNumber(random, digits, bias, 1);
        total = result;
        terms.insert(terms.begin(), static_cast<int>(rest + result));
    }
    question.terms = terms;
    question.operators.assign(static_cast<std::size_t>(count - 1), symbol);
    question.left = terms.front();
    question.right = terms.size() > 1 ? terms[1] : 0;
    question.answer = static_cast<double>(total);
    question.exact = true;
}

} // namespace

// Pi to the precision a double holds.
constexpr double kPi = 3.14159265358979323846;

double AnswerTolerance(double answer) {
    // A hair above the limit, so a value that is exactly halfway between two
    // hundredths (0.625 typed as 0.63) is not lost to rounding in the last bit.
    return (std::fabs(answer) < 1.0 ? kAnswerTolerance * 0.5 : kAnswerTolerance) + 1e-9;
}

bool Accepts(const Question& question, double given) {
    if (question.exact) return given == question.answer;
    return std::fabs(given - question.answer) <= AnswerTolerance(question.answer);
}

double FastLimit(const Question& question) {
    const TopicInfo* info = FindTopic(question.topic);
    return 1.5 + 1.2 * question.difficulty + (info ? info->extraSeconds : 0.0);
}

double SteadyLimit(const Question& question) {
    const TopicInfo* info = FindTopic(question.topic);
    return 3.5 + 2.0 * question.difficulty + 2.0 * (info ? info->extraSeconds : 0.0);
}

const char* OperationSymbol(Operation operation) {
    switch (operation) {
    case Operation::Addition: return "+";
    case Operation::Subtraction: return u8"−";
    case Operation::Multiplication: return u8"×";
    case Operation::Division: return u8"÷";
    case Operation::Square: return u8"²";
    case Operation::Cube: return u8"³";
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

const char* Question::Title() const {
    return TopicTitle(topic);
}

std::string Question::Expression() const {
    if (!prompt.empty()) return prompt;
    if (operation == Operation::Sequence && terms.empty()) return std::to_string(left);
    // A chain of operands, whatever the operation: 3 + 4 + 5, 20 − 6 − 5.
    if (!terms.empty()) {
        std::string text = std::to_string(terms.front());
        for (std::size_t index = 0; index < operators.size() && index + 1 < terms.size(); ++index) {
            const char symbol = operators[index];
            text += symbol == '*' ? u8" × " : (symbol == '-' ? u8" − " : " + ");
            text += std::to_string(terms[index + 1]);
        }
        return text;
    }
    if (operation == Operation::Square) return std::to_string(left) + u8"²";
    if (operation == Operation::Cube) return std::to_string(left) + u8"³";
    if (operation == Operation::SquareRoot) return u8"√" + std::to_string(left);
    if (operation == Operation::Percentage) {
        return std::to_string(left) + "% × " + std::to_string(right);
    }
    if (operation == Operation::Circle) {
        return right == 1 ? u8"π × " + std::to_string(left) + u8"²" : u8"π × " + std::to_string(left);
    }
    return std::to_string(left) + " " + OperationSymbol(operation) + " " + std::to_string(right);
}

Question QuestionGenerator::Generate(Operation operation, int difficulty, int digits, int wanted) {
    difficulty = ClampDifficulty(difficulty);
    if (operation == Operation::Mixed) {
        operation = static_cast<Operation>(RandomInt(random_, 1, kOperationCount));
    }
    const int size = std::min(digits > 0 ? ClampDigits(digits) : LadderDigits(difficulty),
        MaxDigits(operation));
    const double bias = CarryBias(difficulty);

    Question question;
    question.operation = operation;
    question.subject = Subject::Arithmetic;
    question.topic = static_cast<int>(operation);
    // A fixed digit count is a difficulty of its own.
    question.difficulty = digits > 0 ? DifficultyForDigits(size) : difficulty;
    question.digits = size;

    // The same operation several times over: 3 + 4 + 5.
    if (wanted >= 3 && (operation == Operation::Addition || operation == Operation::Subtraction
        || operation == Operation::Multiplication)) {
        BuildChain(random_, operation, size, bias, wanted, question);
        return question;
    }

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
            // Keep it a real fraction: a whole answer belongs to the exact kind.
            do {
                question.left = BiasedNumber(random_, size + 1, bias, 1);
            } while (question.left % question.right == 0);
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
        const int count = wanted > 0 ? std::max(2, std::min(kMaxTerms, wanted))
            : 3 + (difficulty >= 3 ? 1 : 0) + (difficulty >= 6 ? 1 : 0) + (difficulty >= 9 ? 1 : 0);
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
    case Operation::Cube:
        question.left = BiasedNumber(random_, size, bias, size == 1 ? 2 : 1);
        question.answer = static_cast<double>(question.left) * question.left * question.left;
        return question;
    default:
        return question;
    }
}

Question QuestionGenerator::Generate(Subject subject, int topic, int difficulty, int digits, int wanted) {
    if (subject == Subject::Arithmetic) {
        const Operation operation = topic >= 1 && topic <= kOperationCount
            ? static_cast<Operation>(topic) : Operation::Mixed;
        return Generate(operation, difficulty, digits, wanted);
    }
    Question question;
    GenerateTopic(subject, topic, difficulty, random_, question);
    return question;
}

void TrainingSession::Reset(const TrainingSettings& settings) {
    settings_ = settings;
    settings_.difficulty = ClampDifficulty(settings_.difficulty);
    settings_.digits = std::max(0, std::min(kMaxDigits, settings_.digits));
    settings_.questionCount = std::max(1, settings_.questionCount);
    settings_.sprintSeconds = std::max(10, settings_.sprintSeconds);
    settings_.topics = KnownTopics(settings.topics);
    settings_.subjectMask = settings.subjectMask;
    settings_.terms = std::max(0, std::min(kMaxTerms, settings.terms));
    // A chosen topic brings its subject with it: an arithmetic operation was
    // chosen, or a topic of another subject. Otherwise the pool decides.
    settings_.subject = settings_.topics.empty() ? SubjectOfMask(settings_.subjectMask)
        : TopicSubject(settings_.topics.front());
    attempts_.clear();
    replay_.clear();
    previousPrompt_.clear();
    currentIsReplay_ = false;
    sinceReplay_ = 100;
    ladderDifficulty_ = settings_.difficulty;
    // Every subject starts at the chosen difficulty, but never below what it
    // has to offer.
    for (int index = 1; index <= kSubjectCount; ++index) {
        const Subject subject = static_cast<Subject>(index);
        skill_[index] = std::clamp(settings_.difficulty, LowestDifficulty(subject), kMaxDifficulty);
    }
    currentDifficulty_ = ladderDifficulty_;
    answered_ = 0;
    correct_ = 0;
    retries_ = 0;
    skipped_ = 0;
    streak_ = 0;
    bestStreak_ = 0;
    lives_ = 3;
    xpEarned_ = 0;
    xpDelta_ = 0;
    active_ = true;
    finished_ = false;
}

void TrainingSession::Start(const TrainingSettings& settings) {
    Reset(settings);
    // A fixed digit count replaces the ladder: fixed difficulty, no adaptation.
    if (settings_.digits > 0) settings_.mode = TrainingMode::Fixed;
    GenerateNext();
}

void TrainingSession::GenerateNext() {
    Subject subject = settings_.subject;
    int topic = 0;
    if (!settings_.topics.empty()) {
        topic = settings_.topics[RandomInt(generator_.random(), 0,
            static_cast<int>(settings_.topics.size()) - 1)];
        subject = TopicSubject(topic);
    } else if (subject == Subject::Mixed) {
        subject = PickSubject(Subject::Mixed, generator_.random(), settings_.subjectMask);
    }

    ++sinceReplay_;
    if (replayEnabled_ && sinceReplay_ >= 3 && !replay_.empty()
        && Chance(generator_.random(), 0.15)) {
        // A question that was missed comes back, as if it were new. Only one
        // of what is being practised: a chosen subject or topic stays chosen.
        const auto chosen = [&](const Question& queued) {
            return queued.subject == subject
                && (settings_.topics.empty()
                    || std::find(settings_.topics.begin(), settings_.topics.end(), queued.topic)
                        != settings_.topics.end());
        };
        const auto found = std::find_if(replay_.begin(), replay_.end(), chosen);
        if (found != replay_.end()) {
            currentQuestion_ = *found;
            replay_.erase(found);
            currentQuestion_.retryCount = 0;
            currentIsReplay_ = true;
            sinceReplay_ = 0;
            previousPrompt_ = currentQuestion_.Expression();
            currentDifficulty_ = currentQuestion_.difficulty;
            return;
        }
    }
    currentIsReplay_ = false;
    int difficulty = settings_.difficulty;
    if (settings_.mode == TrainingMode::Continuous) {
        difficulty = std::clamp(static_cast<int>(std::lround(skill_[static_cast<int>(subject)])),
            1, kMaxDifficulty);
    }
    // The same question twice in a row is no practice.
    const std::string previous = previousPrompt_;
    for (int attempt = 0; attempt < 8; ++attempt) {
        currentQuestion_ = generator_.Generate(subject, topic, difficulty, settings_.digits, settings_.terms);
        if (previous.empty() || currentQuestion_.Expression() != previous) break;
    }
    previousPrompt_ = currentQuestion_.Expression();
    currentDifficulty_ = currentQuestion_.difficulty;
}

void TrainingSession::EnableReplay(bool enabled) {
    replayEnabled_ = enabled;
    if (!enabled) replay_.clear();
}

void TrainingSession::OfferReplay(const Question& question) {
    if (!replayEnabled_) return;
    const std::string expression = question.Expression();
    for (const Question& queued : replay_) {
        if (queued.Expression() == expression) return;
    }
    replay_.push_back(question);
    if (replay_.size() > 15) replay_.pop_front();
    // A few questions pass before it comes back.
    sinceReplay_ = 0;
}

void TrainingSession::SeedReplay(const std::vector<Question>& questions) {
    for (const Question& question : questions) OfferReplay(question);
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
            ? 4 + currentQuestion_.difficulty * 3
            : 6 + currentQuestion_.difficulty * 3;
        const int comboXp = firstTry ? std::min(5, streak_ / 3) * 2 : 0;
        // Harder and longer questions deserve more time before they count as fast.
        const int speedXp = firstTry && elapsedSeconds <= FastLimit(currentQuestion_) ? 3 : 0;
        result.xpGained = firstTry ? baseXp + comboXp + speedXp
            : std::max(2, baseXp / 2);
        result.xpDelta = result.xpGained;
        xpEarned_ += result.xpGained;
        if (settings_.mode == TrainingMode::Adaptive
            || settings_.mode == TrainingMode::Continuous) {
            double& skill = skill_[static_cast<int>(currentQuestion_.subject)];
            skill += firstTry
                ? (elapsedSeconds < FastLimit(currentQuestion_) ? 0.22
                    : (elapsedSeconds < SteadyLimit(currentQuestion_) ? 0.15 : 0.09))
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
            skill_[static_cast<int>(currentQuestion_.subject)] -= 0.22;
        }
        // Missing a question the first time is nothing to worry about: it
        // simply comes back a few questions later.
        if (firstTry && !currentIsReplay_) OfferReplay(currentQuestion_);
    }
    xpDelta_ += result.xpDelta;

    for (double& skill : skill_) {
        skill = std::max(1.0, std::min(static_cast<double>(kMaxDifficulty), skill));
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
    GenerateNext();
}

void TrainingSession::SetSubject(Subject subject, int topic) {
    SetTopics(subject, topic > 0 ? std::vector<int>{ topic } : std::vector<int>{});
}

void TrainingSession::SetSubjects(int mask) {
    settings_.subjectMask = mask;
    settings_.subject = SubjectOfMask(mask);
    // Topics belong to one subject: they only hold while the pool is that
    // subject on its own.
    if (settings_.subject == Subject::Mixed) {
        settings_.topics.clear();
        return;
    }
    settings_.topics.erase(std::remove_if(settings_.topics.begin(), settings_.topics.end(),
        [&](int id) { return TopicSubject(id) != settings_.subject; }), settings_.topics.end());
}

void TrainingSession::SetTopics(std::vector<int> topics) {
    settings_.topics = KnownTopics(topics);
    if (settings_.topics.empty()) return;
    settings_.subject = TopicSubject(settings_.topics.front());
    settings_.subjectMask = 1 << static_cast<int>(settings_.subject);
}

void TrainingSession::SetTopics(Subject subject, std::vector<int> topics) {
    SetSubjects(subject == Subject::Mixed ? 0 : 1 << static_cast<int>(subject));
    SetTopics(std::move(topics));
}

void TrainingSession::SetTerms(int terms) {
    settings_.terms = std::max(0, std::min(kMaxTerms, terms));
}

void TrainingSession::SetOperation(Operation operation) {
    SetTopics(Subject::Arithmetic, operation == Operation::Mixed
        ? std::vector<int>{} : std::vector<int>{ static_cast<int>(operation) });
}

void TrainingSession::Replace() {
    if (!active_ || finished_) return;
    GenerateNext();
}

bool TrainingSession::Skip() {
    if (!active_ || finished_) return false;
    // Not known is not the same as wrong: the question comes back a few
    // questions later, and nothing is counted against the player.
    OfferReplay(currentQuestion_);
    ++skipped_;
    GenerateNext();
    return true;
}

void TrainingSession::SetDifficulty(int difficulty) {
    const int clamped = ClampDifficulty(difficulty);
    settings_.difficulty = clamped;
    settings_.digits = 0;
    ladderDifficulty_ = clamped;
    for (double& skill : skill_) skill = clamped;
    if (settings_.mode == TrainingMode::Continuous || settings_.mode == TrainingMode::Fixed) {
        settings_.mode = TrainingMode::Fixed;
    }
}

void TrainingSession::SetDigits(int digits) {
    const int clamped = std::max(0, std::min(kMaxDigits, digits));
    if (clamped > 0) {
        if (settings_.digits == 0) {
            // Remember where the ladder was, so "auto" can return to it.
            ladderDifficulty_ = settings_.difficulty;
            adaptiveBeforeDigits_ = settings_.mode == TrainingMode::Continuous;
        }
        settings_.digits = clamped;
        settings_.mode = TrainingMode::Fixed;
    } else {
        settings_.digits = 0;
        settings_.difficulty = ladderDifficulty_;
        if (adaptiveBeforeDigits_) settings_.mode = TrainingMode::Continuous;
    }
}

void TrainingSession::SetSkill(Subject subject, double skill) {
    const int index = static_cast<int>(subject);
    if (index < 1 || index > kSubjectCount) return;
    skill_[index] = std::max(1.0, std::min(static_cast<double>(kMaxDifficulty), skill));
}

double TrainingSession::Skill(Subject subject) const {
    const int index = static_cast<int>(subject);
    return index >= 1 && index <= kSubjectCount ? skill_[index] : static_cast<double>(ladderDifficulty_);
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

namespace {

// The experience a level starts at. Gentle at first: 100 for the second level,
// about 8700 for the twentieth, about 112000 for the seventy-fourth. From
// there on every level costs the same, so the pace never slows down and the
// ladder has no last level, however long the app is used.
constexpr int kSteadyFrom = 74;
constexpr int kSteadyCost = 3000;
constexpr int kSteadyXp = 20 * (kSteadyFrom - 1) * kSteadyFrom + 60 * (kSteadyFrom - 1);
// The highest level whose threshold still fits the experience an account can
// hold. It is a limit of the 32-bit counter, not of the ladder: it would take
// about 140 million right answers to get there.
constexpr int kTopLevel = kSteadyFrom + (std::numeric_limits<int>::max() - kSteadyXp) / kSteadyCost;

} // namespace

int XpForLevel(int level) {
    level = std::max(1, std::min(kTopLevel, level));
    if (level <= kSteadyFrom) return 20 * (level - 1) * level + 60 * (level - 1);
    return kSteadyXp + kSteadyCost * (level - kSteadyFrom);
}

LevelInfo GetLevelInfo(int totalXp) {
    LevelInfo info;
    info.totalXp = std::max(0, totalXp);
    // The level is worked out from the experience instead of being counted up
    // to, so it costs the same at level ten and at level ten thousand.
    int level = 1;
    if (info.totalXp >= kSteadyXp) {
        level = kSteadyFrom + (info.totalXp - kSteadyXp) / kSteadyCost;
    } else {
        // 20 L^2 + 40 L - 60 <= xp, solved for L.
        level = static_cast<int>(std::floor(-1.0 + std::sqrt(4.0 + info.totalXp / 20.0)));
    }
    level = std::max(1, std::min(kTopLevel, level));
    // Rounding can be one off at a threshold: settle it on the exact values.
    while (level > 1 && XpForLevel(level) > info.totalXp) --level;
    while (level < kTopLevel && XpForLevel(level + 1) <= info.totalXp) ++level;
    info.level = level;
    info.levelStartXp = XpForLevel(level);
    info.nextLevelXp = XpForLevel(level + 1);
    return info;
}

float LevelInfo::Fraction() const {
    const int needed = XpNeeded();
    return needed > 0 ? std::max(0.0f, std::min(1.0f, static_cast<float>(XpInLevel()) / needed)) : 1.0f;
}

int LadderDigits(int difficulty) {
    static const int digits[] = { 0, 1, 2, 3, 4, 5, 5, 6, 6, 6, 6 };
    return digits[ClampDifficulty(difficulty)];
}

double CarryBias(int difficulty) {
    static const double bias[] = { 0.0, 0.0, 0.0, 0.3, 0.3, 0.5, 0.7, 0.7, 0.85, 1.0, 1.0 };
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
    case Operation::Cube:
        return 3; // keeps the cube inside a nine-digit answer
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

int TitleStep(int level) {
    level = std::max(1, level);
    if (level >= kTitleRepeatFrom) {
        return kTitleCount + (level - kTitleRepeatFrom) / kTitleRepeatStep;
    }
    int index = 0;
    for (int step = 0; step < kTitleCount; ++step) {
        if (level >= kTitleLevels[step]) index = step;
    }
    return index;
}

std::string EvolutionName(int level) {
    // A keepsake, not a lock: nothing in the trainer depends on the title.
    const int step = TitleStep(level);
    const char* name = Text(static_cast<TextId>(T_Title01 + step % kTitleCount));
    if (step < kTitleCount) return name;
    // The ladder has gone round: the names come again, with the round on them.
    char round[96];
    std::snprintf(round, sizeof(round), Text(T_TitleRound), name, step / kTitleCount + 1);
    return round;
}

int NextTitleLevel(int level) {
    return TitleLevel(TitleStep(level) + 1);
}

int TitleCount() {
    return kTitleCount;
}

int TitleLevel(int index) {
    index = std::max(0, index);
    if (index < kTitleCount) return kTitleLevels[index];
    return kTitleRepeatFrom + (index - kTitleCount) * kTitleRepeatStep;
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
    case Operation::Cube: return Text(T_Cube);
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
    case Operation::Cube: return "cube";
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
