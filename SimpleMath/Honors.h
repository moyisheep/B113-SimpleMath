#pragma once

#include "Strings.h"

namespace smm {

// Honors are titles that are not earned by level but by doing something in
// particular. They are kept in a bit mask, so there can be up to 31 of them.
constexpr int kHonorCount = 15;

struct HonorInfo {
    TextId title;
    TextId hint; // what has to be done; shown while the honor is still locked
};

const HonorInfo& Honor(int index);

// What an account has done so far, as far as the honors look at it.
struct HonorProgress {
    int fastAnswers = 0;     // a question of level 3 or more, right within 1.2 s
    int comebacks = 0;       // right at the second or a later try
    int piAnswers = 0;       // answered 3.14 or 314
    int answer42 = 0;        // answered 42
    int palindromes = 0;     // answered a palindrome of three digits or more
    int bestStreak = 0;
    int todayAnswered = 0;
    long long totalAnswered = 0;
    int operationsSeen = 0;  // bit i: operation i has been practised
    int nightAnswers = 0;    // between midnight and five
    int dawnAnswers = 0;     // between five and seven
    int topLevelAnswers = 0; // right at the first try on the hardest level
    int dayStreak = 0;       // longest run of consecutive days
};

// Whether what has been done is enough for the honor.
bool HonorEarned(int index, const HonorProgress& progress);

} // namespace smm
