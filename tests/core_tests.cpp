#include "Database.h"
#include "Strings.h"
#include "Training.h"

#include <algorithm>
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

int DigitCount(long long value) {
    int digits = 1;
    value = std::llabs(value);
    while (value >= 10) {
        value /= 10;
        ++digits;
    }
    return digits;
}

smm::Question MakeQuestion(int left, int right, double answer, int difficulty, int digits,
    smm::Operation operation) {
    smm::Question question;
    question.left = left;
    question.right = right;
    question.answer = answer;
    question.exact = std::floor(answer) == answer;
    question.difficulty = difficulty;
    question.digits = digits;
    question.operation = operation;
    return question;
}

// The value the expression must equal, computed independently of the generator.
double Expected(const smm::Question& question) {
    switch (question.operation) {
    case smm::Operation::Addition: return static_cast<double>(question.left) + question.right;
    case smm::Operation::Subtraction: return static_cast<double>(question.left) - question.right;
    case smm::Operation::Multiplication: return static_cast<double>(question.left) * question.right;
    case smm::Operation::Division: return static_cast<double>(question.left) / question.right;
    case smm::Operation::Square: return static_cast<double>(question.left) * question.left;
    case smm::Operation::SquareRoot: return std::sqrt(static_cast<double>(question.left));
    case smm::Operation::Percentage: return question.left * question.right / 100.0;
    case smm::Operation::Circle:
        return 3.14159265358979323846 * question.left * (question.right == 1 ? question.left : 1);
    case smm::Operation::Sequence: {
        long long total = 0;
        long long product = question.terms.front();
        for (std::size_t index = 0; index < question.operators.size(); ++index) {
            if (question.operators[index] == '*') {
                product *= question.terms[index + 1];
            } else {
                total += product;
                product = question.operators[index] == '+' ? question.terms[index + 1]
                    : -static_cast<long long>(question.terms[index + 1]);
            }
        }
        return static_cast<double>(total + product);
    }
    default: return 0.0;
    }
}

// The answer must be right and the operands must have the digit counts the
// size level promises.
void CheckShape(const smm::Question& question, int size) {
    const double expected = Expected(question);
    if (question.exact) {
        Check(question.answer == expected && std::floor(expected) == expected, "整数答案必须精确");
    } else {
        Check(std::fabs(question.answer - expected) <= 1e-9, "非整数答案数值错误");
        Check(smm::Accepts(question, expected + 0.009) && !smm::Accepts(question, expected + 0.02),
            "非整数答案应在误差范围内判对");
    }
    switch (question.operation) {
    case smm::Operation::Addition:
        Check(DigitCount(question.left) == size && DigitCount(question.right) == size, "加法位数错误");
        break;
    case smm::Operation::Subtraction:
        Check(question.answer >= 1 && DigitCount(question.left) == size
            && DigitCount(question.right) == size, "减法结果或位数错误");
        break;
    case smm::Operation::Multiplication:
        Check(DigitCount(question.left) == size
            && DigitCount(question.right) == std::max(1, size - 1), "乘法位数错误");
        break;
    case smm::Operation::Division:
        if (question.exact) {
            Check(question.right > 0 && question.left % question.right == 0
                && DigitCount(question.right) == std::max(1, size - 1)
                && DigitCount(std::llround(question.answer)) == size, "除法必须整除");
        } else {
            Check(DigitCount(question.left) == size + 1 && question.right >= 2, "小数除法位数错误");
        }
        break;
    case smm::Operation::Square:
        Check(DigitCount(question.left) == size, "平方位数错误");
        break;
    case smm::Operation::SquareRoot:
        if (question.exact) {
            Check(DigitCount(std::llround(question.answer)) == size, "开方位数错误");
        } else {
            const int root = static_cast<int>(std::sqrt(static_cast<double>(question.left)));
            Check(root * root != question.left && DigitCount(question.left) == size + 1,
                "无理数开方的被开方数应不是完全平方数");
        }
        break;
    case smm::Operation::Percentage:
        Check(question.left > 0 && question.left <= 95 && question.left % 5 == 0
            && DigitCount(question.right) == size + 1, "百分比格式错误");
        break;
    case smm::Operation::Sequence: {
        const std::size_t count = question.terms.size();
        Check(count >= 3 && count <= 5 && question.operators.size() + 1 == count, "多步运算项数错误");
        Check(question.answer >= 0 && question.exact, "多步运算结果应为非负整数");
        Check(question.Expression().find(' ') != std::string::npos, "多步运算表达式应包含运算符");
        break;
    }
    case smm::Operation::Circle:
        Check(!question.exact && DigitCount(question.left) == std::min(size, smm::MaxDigits(smm::Operation::Circle))
            && (question.right == 0 || question.right == 1), "圆周率题目格式错误");
        break;
    default:
        Check(false, "未知题型");
        break;
    }
}

void TestQuestions() {
    smm::QuestionGenerator generator(20261213);
    for (int difficulty = 1; difficulty <= smm::kMaxDifficulty; ++difficulty) {
        for (int operation = 1; operation <= smm::kOperationCount; ++operation) {
            const auto kind = static_cast<smm::Operation>(operation);
            for (int digits = 0; digits <= smm::kMaxDigits; ++digits) {
                const int size = std::min(digits > 0 ? digits : smm::LadderDigits(difficulty),
                    smm::MaxDigits(kind));
                for (int index = 0; index < 60; ++index) {
                    const smm::Question question = generator.Generate(kind, difficulty, digits);
                    Check(question.operation == kind, "题目运算类型不匹配");
                    Check(question.difficulty == difficulty, "题目难度不匹配");
                    Check(question.digits == size, "题目位数与设定不符");
                    Check(question.answer >= 0, "答案不能为负数");
                    Check(!question.Expression().empty(), "题目表达式不能为空");
                    CheckShape(question, size);
                    if (difficulty == smm::kMaxDifficulty && size >= 2
                        && kind == smm::Operation::Addition) {
                        Check(question.left % 10 + question.right % 10 >= 10,
                            "最高难度下每个数位都应进位");
                    }
                    if (difficulty == smm::kMaxDifficulty && size >= 2
                        && kind == smm::Operation::Subtraction) {
                        Check(question.left % 10 < question.right % 10, "最高难度下每个数位都应借位");
                    }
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
    Check(smm::DifficultyCap(6) == 4 && smm::DifficultyCap(9) == 4, "六级应开放到难度四");
    Check(smm::DifficultyCap(10) == 5 && smm::DifficultyCap(14) == 5, "十级应开放到难度五");
    Check(smm::DifficultyCap(15) == 6 && smm::DifficultyCap(20) == 6, "十五级应开放到难度六");
    Check(smm::DifficultyCap(21) == 7 && smm::DifficultyCap(27) == 7, "二十一级应开放到难度七");
    Check(smm::DifficultyCap(28) == 8 && smm::DifficultyCap(999) == 8, "二十八级应开放全部难度");
    Check(smm::LadderDigits(1) == 1 && smm::LadderDigits(8) == 6, "难度阶梯位数错误");
    Check(smm::CarryBias(1) == 0.0 && smm::CarryBias(8) == 1.0, "难度进位偏向错误");
    Check(smm::DifficultyForDigits(1) == 1 && smm::DifficultyForDigits(6) == 7, "位数对应难度错误");
    Check(smm::MaxDigits(smm::Operation::Addition) == 6 && smm::MaxDigits(smm::Operation::Multiplication) == 5
        && smm::MaxDigits(smm::Operation::Square) == 4, "各题型位数上限错误");
    Check(std::string(smm::EvolutionName(1)) == u8"初露锋芒", "初始等级称谓错误");
    Check(std::string(smm::EvolutionName(5)) == u8"渐入佳境", "等级称谓错误");
    smm::SetLanguage(smm::Language::English);
    Check(std::string(smm::EvolutionName(1)) == "First steps", "英文等级称谓错误");
    Check(std::string(smm::OperationName(smm::Operation::Sequence)) == "Multi-step", "英文题型名称错误");
    smm::SetLanguage(smm::Language::Chinese);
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
    session.SetDifficultyCap(smm::kMaxDifficulty);
    for (int index = 0; index < 80; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        session.Advance();
    }
    Check(session.currentDifficulty() == smm::kMaxDifficulty, "持续快答应能升到最高难度，实际="
        + std::to_string(session.currentDifficulty()));

    // A fixed digit count replaces the ladder.
    session.SetDigits(3);
    Check(session.settings().mode == smm::TrainingMode::Fixed
        && session.currentDifficulty() == smm::DifficultyForDigits(3), "固定位数应切换为固定难度");
    session.Advance();
    Check(session.currentQuestion().digits == 3, "固定位数后题目应为三位数");
    session.SetDigits(0);
    Check(session.currentDifficulty() == smm::kMaxDifficulty
        && session.settings().mode == smm::TrainingMode::Continuous,
        "取消固定位数应回到原来的智能难度");
    session.SetDifficulty(4);
    Check(session.settings().mode == smm::TrainingMode::Fixed && session.currentDifficulty() == 4,
        "固定难度应能设置");
    session.EnableAdaptive();
    Check(session.settings().mode == smm::TrainingMode::Continuous, "应能恢复智能难度");
    session.SetOperation(smm::Operation::SquareRoot);
    session.Advance();
    Check(session.currentQuestion().operation == smm::Operation::SquareRoot, "题型应从下一题切换");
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
            attempt.question = MakeQuestion(1, 2, 3, 1, 1, smm::Operation::Addition);
            attempt.correct = true;
            attempt.firstTry = true;
            attempt.elapsedSeconds = static_cast<double>(index + 1);
            attempt.xpDelta = 8;
            Check(database.SaveAttempt(attempt, 8, index + 1), "逐题记录应能保存");
        }
        smm::Attempt duplicate;
        duplicate.eventId = 100;
        duplicate.question = MakeQuestion(1, 2, 3, 1, 1, smm::Operation::Addition);
        duplicate.correct = true;
        duplicate.firstTry = true;
        duplicate.xpDelta = 8;
        Check(!database.SaveAttempt(duplicate, 8, 1), "重复事件不应重复保存");
        smm::Attempt wrong;
        wrong.eventId = 200;
        wrong.question = MakeQuestion(9, 4, 5, 2, 2, smm::Operation::Subtraction);
        wrong.correct = false;
        wrong.firstTry = true;
        wrong.elapsedSeconds = 30.0;
        Check(database.SaveAttempt(wrong, 0, 0), "答错提交也应保存");
        // A retry that succeeds is saved too, but never counts as a first-try answer.
        smm::Attempt retry;
        retry.eventId = 201;
        retry.question = MakeQuestion(9, 4, 5, 2, 2, smm::Operation::Subtraction);
        retry.correct = true;
        retry.firstTry = false;
        retry.retryCount = 1;
        retry.elapsedSeconds = 1.0;
        retry.xpDelta = 6;
        Check(database.SaveAttempt(retry, 6, 1), "重试答对应能保存");
        // Same operation and difficulty, different digit count: its own group.
        smm::Attempt wide;
        wide.eventId = 202;
        wide.question = MakeQuestion(12, 13, 25, 1, 2, smm::Operation::Addition);
        wide.correct = true;
        wide.firstTry = true;
        wide.elapsedSeconds = 9.0;
        wide.xpDelta = 8;
        Check(database.SaveAttempt(wide, 8, 2), "不同位数的记录应能保存");

        const auto stats = database.LoadStatistics();
        Check(stats.totalAnswered == 8 && stats.firstSubmissions == 7, "提交与首答计数错误");
        Check(stats.firstTryCorrect == 6, "首答答对计数错误");
        Check(std::fabs(stats.averageSeconds - 3.5) < 0.0001 && stats.medianSamples == 6,
            "首答中位耗时应为三点五秒");
        Check(stats.operations.size() == 3, "应按题型、难度和位数分组");
        if (stats.operations.size() == 3) {
            const smm::OperationStat& addition = stats.operations.front();
            Check(addition.operation == smm::Operation::Addition && addition.difficulty == 1
                && addition.digits == 1, "一位数加法应排在最前");
            Check(addition.samples == 5 && addition.recentSamples == 5, "专项样本数错误");
            Check(std::fabs(addition.medianSeconds - 3.0) < 0.0001, "专项中位数错误");
            const smm::OperationStat& subtraction = stats.operations.back();
            Check(subtraction.firstTry == 1 && subtraction.firstTryCorrect == 0 && subtraction.samples == 0,
                "重试答对不应计入首答专项");
        }
        Check(stats.week.size() == 7, "应给出最近七天");
        Check(stats.dailyStreak == 1, "今天有练习时连续天数应为一天");
        const auto recent = database.LoadRecentAttempts(10);
        Check(recent.size() == 8 && recent.front().question.digits == 2, "历史记录应带回位数");
        Check(database.GetSetting("difficulty", 1) == 1, "设置应返回默认值");
        Check(database.SetSetting("difficulty", 3), "设置应能保存");
        smm::SessionSummary summary;
        summary.answered = 8;
        summary.correct = 7;
        summary.bestStreak = 5;
        summary.xpDelta = 54;
        summary.durationSeconds = 42.0;
        Check(database.FinishSession(summary), "训练汇总应能保存");
        Check(database.LoadProfile().totalXp == 54, "累计经验保存错误");
    }
    {
        // A session that was interrupted before its summary was written is
        // rebuilt from its saved attempts when the database is opened again.
        smm::Database database;
        Check(database.Open(path.string()), "数据库应能迁移并重新打开");
        Check(database.LoadProfile().totalXp == 54, "重开后经验必须保留");
        Check(database.GetSetting("difficulty", 1) == 3, "重开后设置必须保留");
        Check(database.LoadStatistics().totalAnswered == 8, "重开后记录必须保留");
        smm::TrainingSettings settings;
        Check(database.BeginSession(settings), "第二次训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 300;
        attempt.question = MakeQuestion(6, 7, 13, 1, 1, smm::Operation::Addition);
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
        Check(stats.totalAnswered == 9, "中断的训练记录必须保留");
        Check(stats.recentSessions.size() == 2, "应包含两次训练");
        if (stats.recentSessions.size() == 2) {
            Check(stats.recentSessions.front().answered == 1, "中断的训练汇总应被修复");
        }
    }
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
}

// An answer with decimals must survive a save and load unchanged.
void TestDecimalStorage() {
    const auto directory = std::filesystem::current_path() / "core-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_decimal_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    {
        smm::Database database;
        Check(database.Open(path.string()), "小数测试数据库应能创建");
        smm::TrainingSettings settings;
        Check(database.BeginSession(settings), "小数测试训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 1;
        attempt.question = MakeQuestion(2, 0, std::sqrt(2.0), 3, 1, smm::Operation::SquareRoot);
        attempt.question.exact = false;
        attempt.givenAnswer = 1.41;
        attempt.correct = true;
        attempt.firstTry = true;
        attempt.elapsedSeconds = 2.0;
        attempt.xpDelta = 16;
        Check(database.SaveAttempt(attempt, 16, 1), "小数答案记录应能保存");
        const auto recent = database.LoadRecentAttempts(10);
        Check(recent.size() == 1, "小数答案记录应能读回");
        if (recent.size() == 1) {
            Check(std::fabs(recent.front().question.answer - std::sqrt(2.0)) < 1e-12
                && !recent.front().question.exact, "小数答案应原样读回");
            Check(std::fabs(recent.front().givenAnswer - 1.41) < 1e-12, "输入的小数应原样读回");
            Check(!recent.front().storedExpression.empty(), "表达式文本应随记录保存");
        }
    }
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
}

// A database left by the previous project name must be moved to the new
// location on first launch, with its write-ahead files, and left alone once
// the new database exists.
void TestDatabaseMigration() {
    const auto root = std::filesystem::current_path() / "core-test" / "migration";
    std::filesystem::remove_all(root);
    const auto roaming = root / "Roaming";
    const auto currentDirectory = roaming / "SimpleMath" / "SimpleMath";
    const auto legacyDirectory = roaming / "SimpleMentalMath" / "MentalMath";
    std::filesystem::create_directories(currentDirectory);
    std::filesystem::create_directories(legacyDirectory);
    const std::string directory = currentDirectory.string() + "\\"; // SDL returns a trailing separator
    const auto current = currentDirectory / "simplemath.db";
    const auto legacy = legacyDirectory / "mental_math.db";
    const auto write = [](const std::filesystem::path& path, const std::string& text) {
        std::ofstream stream(path, std::ios::binary);
        stream << text;
    };
    const auto read = [](const std::filesystem::path& path) {
        std::ifstream stream(path, std::ios::binary);
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        return buffer.str();
    };

    Check(smm::ResolveDatabasePath(directory) == current.string(),
        "没有旧数据库时应使用新位置");
    write(legacy, "old");
    write(std::filesystem::path(legacy.string() + "-wal"), "w");
    write(std::filesystem::path(legacy.string() + "-shm"), "s");
    Check(smm::ResolveDatabasePath(directory) == current.string(), "旧数据库应被迁到新位置");
    Check(std::filesystem::exists(current) && !std::filesystem::exists(legacy), "旧数据库文件应被移走");
    Check(read(current) == "old", "迁移后内容必须不变");
    Check(std::filesystem::exists(std::filesystem::path(current.string() + "-wal"))
        && !std::filesystem::exists(std::filesystem::path(legacy.string() + "-wal")),
        "日志文件应一起迁移");
    write(legacy, "again");
    Check(smm::ResolveDatabasePath(directory) == current.string(), "新数据库存在时不应再迁移");
    Check(std::filesystem::exists(legacy), "新数据库存在时旧文件应保持原样");
    std::filesystem::remove_all(root);
}

// Every non-ASCII character used by the sources must be listed in UiGlyphs.h,
// otherwise it would show up as a question mark in the interface.
void TestGlyphCoverage() {
    static const char* const files[] = {
        "App.cpp", "App.h", "Training.cpp", "Training.h", "Database.cpp", "Database.h",
        "Theme.cpp", "Theme.h", "Effects.cpp", "Effects.h", "main.cpp",
        "Strings.cpp", "Strings.h", "Strings.def", "Topics.cpp", "Topics.h"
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
    const auto read = [](const std::string& file) {
        std::ifstream stream(file, std::ios::binary);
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
    smm::SetLanguage(smm::Language::Chinese);
    TestQuestions();
    TestProgression();
    TestRetryAndContinuous();
    TestDatabase();
    TestDecimalStorage();
    TestDatabaseMigration();
    TestGlyphCoverage();
    if (failures != 0) {
        std::cerr << failures << " 项核心测试失败\n";
        return 1;
    }
    std::cout << "全部核心测试通过：八级难度、位数选择、错题重试、成长、统计与数据库修复。\n";
    return 0;
}
