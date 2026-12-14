#include "Honors.h"

#include "Topics.h"

#include <algorithm>

namespace smm {
namespace {

const HonorInfo kHonors[kHonorCount] = {
    { T_HonorQuick, T_HonorQuickHint },
    { T_HonorUnbowed, T_HonorUnbowedHint },
    { T_HonorPi, T_HonorPiHint },
    { T_Honor42, T_Honor42Hint },
    { T_HonorPalindrome, T_HonorPalindromeHint },
    { T_HonorLucky, T_HonorLuckyHint },
    { T_HonorHundredStreak, T_HonorHundredStreakHint },
    { T_HonorHundredDay, T_HonorHundredDayHint },
    { T_HonorThousand, T_HonorThousandHint },
    { T_HonorTenThousand, T_HonorTenThousandHint },
    { T_HonorAllRounder, T_HonorAllRounderHint },
    { T_HonorNight, T_HonorNightHint },
    { T_HonorDawn, T_HonorDawnHint },
    { T_HonorTop, T_HonorTopHint },
    { T_HonorTenDays, T_HonorTenDaysHint },
};

} // namespace

const HonorInfo& Honor(int index) {
    return kHonors[std::max(0, std::min(kHonorCount - 1, index))];
}

bool HonorEarned(int index, const HonorProgress& progress) {
    switch (index) {
    case 0: return progress.fastAnswers >= 20;
    case 1: return progress.comebacks >= 20;
    case 2: return progress.piAnswers >= 5;
    case 3: return progress.answer42 >= 5;
    case 4: return progress.palindromes >= 5;
    case 5: return progress.bestStreak >= 7;
    case 6: return progress.bestStreak >= 100;
    case 7: return progress.todayAnswered >= 100;
    case 8: return progress.totalAnswered >= 1000;
    case 9: return progress.totalAnswered >= 10000;
    case 10: return (progress.subjectsSeen & ((1 << (kSubjectCount + 1)) - 2)) == ((1 << (kSubjectCount + 1)) - 2);
    case 11: return progress.nightAnswers >= 1;
    case 12: return progress.dawnAnswers >= 1;
    case 13: return progress.topLevelAnswers >= 10;
    case 14: return progress.dayStreak >= 10;
    default: return false;
    }
}

} // namespace smm
