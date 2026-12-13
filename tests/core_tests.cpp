#include "Database.h"
#include "Training.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void Check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "[失败] " << message << '\n';
    }
}

int DigitCount(int value) {
    int digits = 1;
    while (value >= 10) {
        value /= 10;
        ++digits;
    }
    return digits;
}

void TestQuestions() {
    smm::QuestionGenerator generator(20261213);
    for (int difficulty = 1; difficulty <= 5; ++difficulty) {
        for (int operation = 1; operation <= 7; ++operation) {
            const auto kind = static_cast<smm::Operation>(operation);
            for (int index = 0; index < 250; ++index) {
                const smm::Question question = generator.Generate(kind, difficulty);
                Check(question.operation == kind, "题目运算类型不匹配");
                Check(question.difficulty == difficulty, "题目难度不匹配");
                Check(!question.Expression().empty(), "题目表达式不能为空");
                Check(question.answer >= 0, "答案不能为负数");
                if (kind == smm::Operation::Addition) {
                    Check(question.answer == question.left + question.right, "加法答案错误");
                } else if (kind == smm::Operation::Subtraction) {
                    Check(question.answer == question.left - question.right, "减法结果错误");
                } else if (kind == smm::Operation::Multiplication) {
                    Check(question.answer == question.left * question.right, "乘法答案错误");
                } else if (kind == smm::Operation::Division) {
                    Check(question.right > 0 && question.left % question.right == 0
                        && question.answer == question.left / question.right, "除法必须整除");
                } else if (kind == smm::Operation::Square) {
                    Check(question.answer == question.left * question.left, "平方答案错误");
                } else if (kind == smm::Operation::SquareRoot) {
                    Check(question.left == question.answer * question.answer, "开方必须为完全平方数");
                } else {
                    Check(question.left > 0 && question.left <= 100 && question.right > 0
                        && question.left * question.right % 100 == 0
                        && question.answer == question.left * question.right / 100,
                        "百分比答案必须是整数");
                }
            }
        }
    }
}

void TestProgression() {
    Check(smm::XpForLevel(1) == 0 && smm::XpForLevel(2) == 100, "等级经验门槛错误");
    Check(smm::GetLevelInfo(0).level == 1, "零经验应为一级");
    Check(smm::GetLevelInfo(100).level == 2, "100 经验应升到二级");
    Check(smm::GetLevelInfo(300).level == 3, "300 经验应升到三级");
    Check(std::fabs(smm::GetLevelInfo(150).Fraction() - 0.25f) < 0.0001f, "等级进度错误");
    Check(smm::DifficultyCap(1) == 2 && smm::DifficultyCap(2) == 2, "一二级应开放到难度二");
    Check(smm::DifficultyCap(3) == 3 && smm::DifficultyCap(5) == 3, "三到五级应开放到难度三");
    Check(smm::DifficultyCap(6) == 4 && smm::DifficultyCap(11) == 4, "六级应开放到难度四");
    Check(smm::DifficultyCap(12) == 5 && smm::DifficultyCap(999) == 5, "十二级应开放全部难度");
    Check(std::string(smm::EvolutionName(1)) == u8"初露锋芒", "初始等级称谓错误");
    Check(std::string(smm::EvolutionName(5)) == u8"渐入佳境", "等级称谓错误");
}

void TestRetryAndContinuous() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.operation = smm::Operation::Addition;
    settings.difficulty = 1;
    smm::TrainingSession session;
    session.Start(settings);
    const std::string original = session.currentQuestion().Expression();
    const auto wrong = session.SubmitAnswer(session.currentQuestion().answer + 1, 2.0);
    Check(!wrong.correct && wrong.xpDelta == 0, "答错不应扣累计经验");
    Check(session.lastAttempt().firstTry && session.lastAttempt().retryCount == 0,
        "第一次提交即使答错也应记为首答");
    Check(session.retries() == 1 && session.streak() == 0, "答错应记录重试并中断连击");
    session.Advance();
    Check(session.currentQuestion().Expression() == original, "答错后必须保持原题重试");
    const auto correct = session.SubmitAnswer(session.currentQuestion().answer, 2.0);
    Check(correct.correct && correct.xpGained > 0, "重试答对应获得保底经验");
    const smm::Attempt& attempt = session.lastAttempt();
    Check(!attempt.firstTry && attempt.retryCount == 1, "重试标记保存错误");
    session.Advance();
    Check(session.currentQuestion().Expression() != original || session.currentQuestion().left != 0,
        "答对后应能进入下一题");

    // Experience: base 8 at difficulty 1, +3 only when the answer was fast.
    session.Start(settings);
    Check(session.SubmitAnswer(session.currentQuestion().answer, 10.0).xpGained == 8,
        "慢答只应获得难度基础经验");
    session.Start(settings);
    Check(session.SubmitAnswer(session.currentQuestion().answer, 2.0).xpGained == 11,
        "快答应额外获得速度奖励");

    // Continuous training never ends by question count and raises difficulty.
    session.Start(settings);
    session.SetDifficultyCap(2);
    for (int index = 0; index < 30; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 3.0);
        session.Advance();
    }
    Check(session.active() && !session.finished(), "连续训练不能按题数结算");
    Check(session.currentDifficulty() == 2, "智能难度应受等级上限约束，实际="
        + std::to_string(session.currentDifficulty()));
    session.SetDifficultyCap(5);
    session.SubmitAnswer(session.currentQuestion().answer, 3.0);
    session.Advance();
    Check(session.currentDifficulty() > 2, "上限提高后难度应继续上升");

    session.SetOperation(smm::Operation::SquareRoot);
    session.Advance();
    Check(session.currentQuestion().operation == smm::Operation::SquareRoot, "题型应从下一题切换");
    session.SetDifficulty(4);
    Check(session.settings().mode == smm::TrainingMode::Fixed && session.currentDifficulty() == 4,
        "固定难度应能设置，且不受上限影响");
    session.EnableAdaptive();
    Check(session.settings().mode == smm::TrainingMode::Continuous, "应能恢复智能难度");
}

void TestDatabase() {
    const auto directory = std::filesystem::current_path() / "core-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_core_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    {
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能创建");
        smm::TrainingSettings settings;
        settings.mode = smm::TrainingMode::Continuous;
        settings.operation = smm::Operation::Addition;
        Check(database.BeginSession(settings), "连续训练记录应能创建");
        for (int index = 0; index < 5; ++index) {
            smm::Attempt attempt;
            attempt.eventId = 100 + index;
            attempt.question = smm::Question{ 1, 2, 3, 1, 0, smm::Operation::Addition };
            attempt.correct = true;
            attempt.firstTry = true;
            attempt.elapsedSeconds = static_cast<double>(index + 1);
            attempt.xpDelta = 8;
            Check(database.SaveAttempt(attempt, 8, index + 1), "逐题记录应能保存");
        }
        smm::Attempt duplicate;
        duplicate.eventId = 100;
        duplicate.question = smm::Question{ 1, 2, 3, 1, 0, smm::Operation::Addition };
        duplicate.correct = true;
        duplicate.firstTry = true;
        duplicate.xpDelta = 8;
        Check(!database.SaveAttempt(duplicate, 8, 1), "重复事件不应重复保存");
        smm::Attempt wrong;
        wrong.eventId = 200;
        wrong.question = smm::Question{ 9, 4, 5, 2, 0, smm::Operation::Subtraction };
        wrong.correct = false;
        wrong.firstTry = true;
        wrong.elapsedSeconds = 30.0;
        Check(database.SaveAttempt(wrong, 0, 0), "答错提交也应保存");
        // A retry that succeeds is saved too, but never counts as a first-try answer.
        smm::Attempt retry;
        retry.eventId = 201;
        retry.question = smm::Question{ 9, 4, 5, 2, 1, smm::Operation::Subtraction };
        retry.correct = true;
        retry.firstTry = false;
        retry.retryCount = 1;
        retry.elapsedSeconds = 1.0;
        retry.xpDelta = 6;
        Check(database.SaveAttempt(retry, 6, 1), "重试答对应能保存");

        const auto stats = database.LoadStatistics();
        Check(stats.totalAnswered == 7 && stats.firstSubmissions == 6, "提交与首答计数错误");
        Check(stats.firstTryCorrect == 5, "首答答对计数错误");
        Check(std::fabs(stats.averageSeconds - 3.0) < 0.0001, "首答中位耗时应为三秒");
        Check(stats.operations.size() == 2, "应按题型和难度分组");
        if (stats.operations.size() == 2) {
            const smm::OperationStat& addition = stats.operations.front();
            Check(addition.operation == smm::Operation::Addition && addition.difficulty == 1,
                "加法专项应排在最前");
            Check(addition.samples == 5 && addition.recentSamples == 5, "专项样本数错误");
            Check(std::fabs(addition.medianSeconds - 3.0) < 0.0001, "专项中位数错误");
            const smm::OperationStat& subtraction = stats.operations.back();
            Check(subtraction.firstTry == 1 && subtraction.firstTryCorrect == 0 && subtraction.samples == 0,
                "重试答对不应计入首答专项");
        }
        Check(stats.week.size() == 7, "应给出最近七天");
        Check(database.GetSetting("difficulty", 1) == 1, "设置应返回默认值");
        Check(database.SetSetting("difficulty", 3), "设置应能保存");
        smm::SessionSummary summary;
        summary.answered = 7;
        summary.correct = 6;
        summary.bestStreak = 5;
        summary.xpDelta = 46;
        summary.durationSeconds = 42.0;
        Check(database.FinishSession(summary), "训练汇总应能保存");
        Check(database.LoadProfile().totalXp == 46, "累计经验保存错误");
    }
    {
        // A session that was interrupted before its summary was written is
        // rebuilt from its saved attempts when the database is opened again.
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能迁移并重新打开");
        Check(database.LoadProfile().totalXp == 46, "重开后经验必须保留");
        Check(database.GetSetting("difficulty", 1) == 3, "重开后设置必须保留");
        Check(database.LoadStatistics().totalAnswered == 7, "重开后记录必须保留");
        smm::TrainingSettings settings;
        Check(database.BeginSession(settings), "第二次训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 300;
        attempt.question = smm::Question{ 6, 7, 13, 1, 0, smm::Operation::Addition };
        attempt.correct = true;
        attempt.firstTry = true;
        attempt.elapsedSeconds = 2.0;
        attempt.xpDelta = 8;
        Check(database.SaveAttempt(attempt, 8, 1), "第二次训练的记录应能保存");
    }
    {
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能再次打开");
        const auto stats = database.LoadStatistics();
        Check(stats.totalAnswered == 8, "中断的训练记录必须保留");
        Check(stats.recentSessions.size() == 2, "应包含两次训练");
        if (stats.recentSessions.size() == 2) {
            Check(stats.recentSessions.front().answered == 1, "中断的训练汇总应被修复");
        }
    }
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
}

// Every non-ASCII character used by the sources must be listed in UiGlyphs.h,
// otherwise it would show up as a question mark in the interface.
void TestGlyphCoverage() {
    static const char* const files[] = {
        "App.cpp", "App.h", "Training.cpp", "Training.h", "Database.cpp", "Database.h",
        "Theme.cpp", "Theme.h", "Effects.cpp", "Effects.h", "main.cpp"
    };
    const auto sequences = [](const std::string& text) {
        std::set<std::string> result;
        for (std::size_t index = 0; index < text.size();) {
            const unsigned char lead = static_cast<unsigned char>(text[index]);
            if (lead < 0x80) {
                ++index;
                continue;
            }
            std::size_t length = 1;
            if ((lead & 0xF8) == 0xF0) length = 4;
            else if ((lead & 0xF0) == 0xE0) length = 3;
            else if ((lead & 0xE0) == 0xC0) length = 2;
            length = std::min(length, text.size() - index);
            result.insert(text.substr(index, length));
            index += length;
        }
        return result;
    };
    const auto read = [](const std::string& path) {
        std::ifstream stream(path, std::ios::binary);
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        return buffer.str();
    };
    const std::string directory = SMM_SOURCE_DIR;
    const std::set<std::string> available = sequences(read(directory + "/UiGlyphs.h"));
    std::string missing;
    int missingCount = 0;
    for (const char* file : files) {
        for (const std::string& sequence : sequences(read(directory + "/" + file))) {
            if (available.count(sequence) == 0 && missingCount < 20) {
                missing += sequence + " ";
                ++missingCount;
            }
        }
    }
    Check(missing.empty(), "字体字符集缺少界面用到的字符（运行 tools/gen_glyphs.py 重新生成）: " + missing);
}

} // namespace

int main() {
    TestQuestions();
    TestProgression();
    TestRetryAndContinuous();
    TestDatabase();
    TestGlyphCoverage();
    if (failures != 0) {
        std::cerr << failures << " 项核心测试失败\n";
        return 1;
    }
    std::cout << "全部核心测试通过：七类题型、错题重试、难度上限、成长、统计与数据库修复。\n";
    return 0;
}
