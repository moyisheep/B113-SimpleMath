#include "Database.h"
#include "Training.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int failures = 0;

void Check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "[失败] " << message << '\n';
    }
}

void TestQuestions() {
    smm::QuestionGenerator generator(20261213);
    for (int difficulty = 1; difficulty <= 5; ++difficulty) {
        for (int operation = 1; operation <= 4; ++operation) {
            const auto kind = static_cast<smm::Operation>(operation);
            for (int index = 0; index < 250; ++index) {
                const smm::Question question = generator.Generate(kind, difficulty);
                Check(question.operation == kind, "题目运算类型不匹配");
                Check(question.difficulty == difficulty, "题目难度不匹配");
                Check(!question.Expression().empty(), "题目表达式不能为空");
                if (kind == smm::Operation::Addition) {
                    Check(question.answer == question.left + question.right, "加法答案错误");
                } else if (kind == smm::Operation::Subtraction) {
                    Check(question.answer == question.left - question.right, "减法答案错误");
                    Check(question.answer >= 0, "减法结果必须非负");
                } else if (kind == smm::Operation::Multiplication) {
                    Check(question.answer == question.left * question.right, "乘法答案错误");
                } else {
                    Check(question.right > 0, "除数必须大于零");
                    Check(question.left % question.right == 0, "除法必须整除");
                    Check(question.answer == question.left / question.right, "除法答案错误");
                }
            }
        }
    }
}

void TestProgression() {
    Check(smm::XpForLevel(1) == 0, "一级经验起点错误");
    Check(smm::XpForLevel(2) == 100, "二级经验门槛错误");
    Check(smm::GetLevelInfo(0).level == 1, "零经验应为一级");
    Check(smm::GetLevelInfo(99).level == 1, "99 经验应为一级");
    Check(smm::GetLevelInfo(100).level == 2, "100 经验应升到二级");
    Check(smm::GetLevelInfo(300).level == 3, "300 经验应升到三级");
    Check(std::fabs(smm::GetLevelInfo(150).Fraction() - 0.25f) < 0.0001f,
        "等级进度比例错误");
    Check(smm::IsDifficultyUnlocked(2, 1), "难度二应默认解锁");
    Check(!smm::IsDifficultyUnlocked(4, 5), "难度四应要求六级");
    Check(smm::IsDifficultyUnlocked(5, 12), "难度五应在十二级解锁");
}

void TestSession(smm::SessionSummary& savedSummary) {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Practice;
    settings.operation = smm::Operation::Addition;
    settings.difficulty = 2;
    settings.questionCount = 3;

    smm::TrainingSession session;
    session.Start(settings);
    const auto first = session.SubmitAnswer(session.currentQuestion().answer, 2.0);
    Check(first.correct && first.xpGained > 0, "正确答案应获得经验");
    session.Advance();
    const int wrongAnswer = session.currentQuestion().answer + 1;
    const auto second = session.SubmitAnswer(wrongAnswer, 3.0);
    Check(!second.correct && second.xpGained == 0, "错误答案不应获得经验");
    Check(second.correctAnswer == session.currentQuestion().answer, "判题应返回正确答案");
    session.Advance();
    const auto third = session.SubmitAnswer(session.currentQuestion().answer, 4.0);
    Check(third.sessionComplete && session.finished(), "固定题数完成后应结束");
    Check(session.answered() == 3 && session.correct() == 2, "训练计数错误");
    Check(session.bestStreak() == 1, "连击记录错误");
    Check(session.SubmitAnswer(0, 1.0).xpGained == 0, "结束后不能重复提交");
    savedSummary = session.Summary(12.5);
    Check(savedSummary.attempts.size() == 3, "答题明细数量错误");

    smm::TrainingSession survival;
    settings.mode = smm::TrainingMode::Survival;
    survival.Start(settings);
    for (int life = 2; life >= 0; --life) {
        survival.SubmitAnswer(survival.currentQuestion().answer + 1, 1.0);
        Check(survival.lives() == life, "生存模式生命扣除错误");
        if (life > 0) survival.Advance();
    }
    Check(survival.finished(), "生命耗尽后应结束训练");

    smm::Question one{ 12, 7, 19, 2, smm::Operation::Addition };
    smm::Question two{ 42, 6, 7, 2, smm::Operation::Division };
    smm::TrainingSession review;
    review.StartReview({ one, two });
    Check(review.isReview() && review.currentQuestion().left == 12, "错题复练首题错误");
    review.SubmitAnswer(19, 1.0);
    review.Advance();
    Check(review.currentQuestion().operation == smm::Operation::Division, "错题复练顺序错误");
    review.SubmitAnswer(7, 1.0);
    Check(review.finished(), "错题复练应按队列长度结束");
}

void TestDatabase(const smm::SessionSummary& summary) {
    const auto path = std::filesystem::temp_directory_path() / "simple_mental_math_core_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);

    {
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能创建");
        Check(database.GetSetting("daily_goal", 30) == 30, "设置应返回默认值");
        Check(database.SetSetting("daily_goal", 50), "设置应能保存");
        Check(database.SaveSession(summary, summary.xpEarned), "训练记录应能保存");
        const auto profile = database.LoadProfile();
        Check(profile.totalXp == summary.xpEarned, "累计经验保存错误");
        Check(profile.bestStreak == summary.bestStreak, "历史最高连击保存错误");
        const auto statistics = database.LoadStatistics();
        Check(statistics.totalSessions == 1, "训练场次统计错误");
        Check(statistics.totalAnswered == 3 && statistics.totalCorrect == 2, "答题统计错误");
        Check(statistics.todayAnswered == 3, "今日答题统计错误");
        Check(statistics.week.size() == 7, "周统计应始终包含七天");
        Check(statistics.recentSessions.size() == 1, "最近训练记录错误");
        Check(!statistics.operations.empty(), "运算分类统计不能为空");
        Check(!database.LoadReviewQuestions().empty(), "错题本应包含答错题目");
        Check(database.UnlockAchievement("first_session"), "成首次解锁应成功");
        Check(!database.UnlockAchievement("first_session"), "成就不应重复解锁");
    }

    {
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能重新打开");
        Check(database.LoadProfile().totalXp == summary.xpEarned, "重开后经验必须保留");
        Check(database.GetSetting("daily_goal", 30) == 50, "重开后设置必须保留");
        Check(database.LoadAchievements().count("first_session") == 1, "重开后成就必须保留");
    }

    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
}

} // namespace

int main() {
    TestQuestions();
    TestProgression();
    smm::SessionSummary summary;
    TestSession(summary);
    TestDatabase(summary);
    if (failures != 0) {
        std::cerr << failures << " 项核心测试失败\n";
        return 1;
    }
    std::cout << "全部核心测试通过：出题、判题、成长、训练模式与 SQLite 持久化。\n";
    return 0;
}
