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

int RandomInt(std::mt19937& random, int minimum, int maximum) {
    return std::uniform_int_distribution<int>(minimum, maximum)(random);
}

bool Chance(std::mt19937& random, double probability) {
    return std::uniform_real_distribution<double>(0.0, 1.0)(random) < probability;
}

// The levels at which the title changes: often at first, then at every
// milestone, up to the last of the named titles. After that the last title
// stays and gains a realm every hundred levels, for as long as it is used.
const int kTitleLevels[] = {
    1, 3, 5, 8, 12, 16, 20, 25, 30, 36, 42, 50, 60, 70, 80, 90, 100, 125, 150, 200,
    250, 300, 400, 500, 600, 700, 800, 900, 999
};
constexpr int kTitleCount = static_cast<int>(sizeof(kTitleLevels) / sizeof(kTitleLevels[0]));
constexpr int kTitleRealmFrom = 1000;
constexpr int kTitleRealmStep = 100;

// What an operation can be good at: from the level it starts at to the top.
double ClampSkill(int operationId, double skill) {
    const OperationInfo* info = FindOperation(operationId);
    const double first = info ? static_cast<double>(info->firstLevel) : 1.0;
    return std::clamp(skill, first, static_cast<double>(kMaxDifficulty));
}

std::string Trimmed(char* text) {
    std::string value = text;
    while (value.size() > 1 && value.back() == '0') value.pop_back();
    if (!value.empty() && value.back() == '.') value.pop_back();
    return value;
}

} // namespace

double AnswerTolerance(double answer) {
    // A hair above the limit, so that a value that is exactly on the edge is
    // not lost to rounding in the last bit.
    return kAnswerTolerance + 1e-9;
}

bool Accepts(const Question& question, double given) {
    if (question.exact) return given == question.answer;
    return std::fabs(given - question.answer) <= AnswerTolerance(question.answer);
}

double FastLimit(const Question& question) {
    const OperationInfo* info = FindOperation(question.topic);
    return 1.5 + 1.2 * question.difficulty + (info ? info->extraSeconds : 0.0)
        + 0.5 * (std::max(2, question.terms) - 2);
}

double SteadyLimit(const Question& question) {
    const OperationInfo* info = FindOperation(question.topic);
    return 3.5 + 2.0 * question.difficulty + 2.0 * (info ? info->extraSeconds : 0.0)
        + 1.0 * (std::max(2, question.terms) - 2);
}

int XpForAnswer(const Question& question, bool firstTry, bool fast, int streak) {
    const OperationInfo* info = FindOperation(question.topic);
    const int base = 2 + 2 * question.difficulty + (info ? info->xpBonus : 0);
    if (!firstTry) return std::max(2, base / 2);
    return base + (fast ? 3 : 0) + 2 * std::min(5, streak / 3);
}

std::string Question::Expression() const {
    return prompt;
}

std::string Question::AnswerText() const {
    if (answerBase != 0) return DigitsInBase(std::llround(answer), answerBase);
    if (exact) {
        const long long whole = std::llround(answer);
        return whole < 0 ? u8"−" + std::to_string(-whole) : std::to_string(whole);
    }
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f", answer);
    std::string value = Trimmed(text);
    if (!value.empty() && value.front() == '-') value = u8"−" + value.substr(1);
    return value;
}

std::string Question::HintText() const {
    if (answerBase != 0 || exact) return AnswerText();
    char text[64];
    std::snprintf(text, sizeof(text), "%.2f", answer);
    std::string value = text;
    if (!value.empty() && value.front() == '-') value = u8"−" + value.substr(1);
    return value;
}

const char* Question::Title() const {
    return TopicTitle(topic);
}

void TrainingSession::Reset(const TrainingSettings& settings) {
    settings_ = settings;
    settings_.difficulty = ClampDifficulty(settings.difficulty);
    settings_.digits = std::clamp(settings.digits, 0, kMaxDigits);
    settings_.terms = std::clamp(settings.terms, 0, kMaxTerms);
    settings_.domain = std::clamp(settings.domain, 0, kMaxDomain);
    settings_.operationMask &= (1 << kOperationCount) - 1;
    settings_.questionCount = std::max(1, settings.questionCount);
    settings_.sprintSeconds = std::max(10, settings.sprintSeconds);
    attempts_.clear();
    replay_.clear();
    previousPrompt_.clear();
    currentIsReplay_ = false;
    sinceReplay_ = 100;
    // Every operation starts at the chosen level, but never below what it
    // has to offer.
    for (int index = 0; index < kOperationCount; ++index) {
        skill_[index] = ClampSkill(OperationAt(index).id, settings_.difficulty);
    }
    currentDifficulty_ = settings_.difficulty;
    answered_ = 0;
    correct_ = 0;
    retries_ = 0;
    skipped_ = 0;
    streak_ = 0;
    bestStreak_ = 0;
    xpEarned_ = 0;
    xpDelta_ = 0;
    active_ = true;
    finished_ = false;
}

void TrainingSession::Start(const TrainingSettings& settings) {
    Reset(settings);
    GenerateNext();
}

void TrainingSession::Seed(unsigned int seed) {
    random_.seed(seed);
}

void TrainingSession::GenerateNext() {
    ++sinceReplay_;
    if (replayEnabled_ && sinceReplay_ >= 3 && !replay_.empty()
        && Chance(random_, 0.15)) {
        // A question that was missed comes back, as if it were new. Only one
        // of what is being practised: a chosen operation stays chosen.
        const auto chosen = [&](const Question& queued) {
            return IsOperation(queued.topic)
                && (settings_.operationMask == 0
                    || (settings_.operationMask & (1 << OperationIndex(queued.topic))) != 0);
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
    const int operationId = PickOperation(settings_.operationMask, random_);
    int level = settings_.difficulty;
    if (settings_.mode == TrainingMode::Continuous) {
        level = std::clamp(static_cast<int>(std::lround(skill_[OperationIndex(operationId)])),
            1, kMaxDifficulty);
    }
    // The same question twice in a row is no practice.
    const std::string previous = previousPrompt_;
    for (int attempt = 0; attempt < 8; ++attempt) {
        GenerateQuestion(operationId, settings_.operationMask, level, settings_.digits, settings_.terms,
            settings_.domain, random_, currentQuestion_);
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
    if (!replayEnabled_ || !IsOperation(question.topic)) return;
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
    const int index = OperationIndex(currentQuestion_.topic);
    const bool smart = settings_.mode == TrainingMode::Continuous && index >= 0;

    if (result.correct) {
        ++correct_;
        ++streak_;
        bestStreak_ = std::max(bestStreak_, streak_);
        const bool fast = elapsedSeconds <= FastLimit(currentQuestion_);
        result.xpGained = XpForAnswer(currentQuestion_, firstTry, fast, streak_);
        result.xpDelta = result.xpGained;
        xpEarned_ += result.xpGained;
        if (smart) {
            skill_[index] += firstTry
                ? (fast ? 0.22 : (elapsedSeconds <= SteadyLimit(currentQuestion_) ? 0.15 : 0.09))
                : 0.04;
        }
    } else {
        ++retries_;
        ++currentQuestion_.retryCount;
        streak_ = 0;
        if (smart) skill_[index] -= 0.22;
        // Missing a question the first time is nothing to worry about: it
        // simply comes back a few questions later.
        if (firstTry && !currentIsReplay_) OfferReplay(currentQuestion_);
    }
    xpDelta_ += result.xpDelta;

    for (int slot = 0; slot < kOperationCount; ++slot) {
        skill_[slot] = ClampSkill(OperationAt(slot).id, skill_[slot]);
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
    return result;
}

void TrainingSession::Advance() {
    if (!active_ || finished_) return;
    if (currentQuestion_.retryCount > 0 && !attempts_.empty() && !attempts_.back().correct) {
        return;
    }
    GenerateNext();
}

void TrainingSession::SetOperationMask(int mask) {
    settings_.operationMask = mask & ((1 << kOperationCount) - 1);
}

void TrainingSession::SetTerms(int terms) {
    settings_.terms = std::clamp(terms, 0, kMaxTerms);
}

void TrainingSession::SetDomain(int domain) {
    settings_.domain = std::clamp(domain, 0, kMaxDomain);
}

void TrainingSession::SetDigits(int digits) {
    settings_.digits = std::clamp(digits, 0, kMaxDigits);
}

void TrainingSession::SetDifficulty(int difficulty) {
    settings_.difficulty = ClampDifficulty(difficulty);
    for (int index = 0; index < kOperationCount; ++index) {
        skill_[index] = ClampSkill(OperationAt(index).id, settings_.difficulty);
    }
}

void TrainingSession::EnableAdaptive() {
    if (settings_.mode == TrainingMode::Fixed) settings_.mode = TrainingMode::Continuous;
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

void TrainingSession::SetSkill(int operationId, double skill) {
    const int index = OperationIndex(operationId);
    if (index < 0) return;
    skill_[index] = ClampSkill(operationId, skill);
}

double TrainingSession::Skill(int operationId) const {
    const int index = OperationIndex(operationId);
    return index >= 0 ? skill_[index] : static_cast<double>(settings_.difficulty);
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

int TitleStep(int level) {
    level = std::max(1, level);
    if (level >= kTitleRealmFrom) {
        return kTitleCount + (level - kTitleRealmFrom) / kTitleRealmStep;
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
    const char* name = Text(static_cast<TextId>(T_Title01 + std::min(step, kTitleCount - 1)));
    if (step < kTitleCount) return name;
    // The last title stays; what grows is the realm it is held in.
    char realm[96];
    std::snprintf(realm, sizeof(realm), Text(T_TitleRealm), name, step - kTitleCount + 2);
    return realm;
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
    return kTitleRealmFrom + (index - kTitleCount) * kTitleRealmStep;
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
