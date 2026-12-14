#include "Database.h"
#include "Honors.h"
#include "Strings.h"
#include "Topics.h"
#include "Training.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>

namespace {

int failures = 0;

// A failing generator can fail thousands of times the same way; print a few
// examples of each message and count them all.
void Check(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    static std::map<std::string, int> printed;
    const int seen = ++printed[message.substr(0, message.find(": ")) == message
        ? message : message.substr(0, message.find(": "))];
    if (seen <= 2) std::cerr << "[失败] " << message << '\n';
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
    question.subject = smm::Subject::Arithmetic;
    question.topic = static_cast<int>(operation);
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
    // A chain of operands, whatever the operation: 3 + 4 + 5, 20 − 6 − 5.
    if (!question.terms.empty()) {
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
    switch (question.operation) {
    case smm::Operation::Addition: return static_cast<double>(question.left) + question.right;
    case smm::Operation::Subtraction: return static_cast<double>(question.left) - question.right;
    case smm::Operation::Multiplication: return static_cast<double>(question.left) * question.right;
    case smm::Operation::Division: return static_cast<double>(question.left) / question.right;
    case smm::Operation::Square: return static_cast<double>(question.left) * question.left;
    case smm::Operation::Cube:
        return static_cast<double>(question.left) * question.left * question.left;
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
        const double tolerance = smm::AnswerTolerance(expected);
        Check(smm::Accepts(question, expected + tolerance * 0.9)
            && !smm::Accepts(question, expected + tolerance * 2),
            "非整数答案应在误差范围内判对");
    }
    switch (question.operation) {
    case smm::Operation::Addition:
        if (!question.terms.empty()) break; // a chain is checked below
        Check(DigitCount(question.left) == size && DigitCount(question.right) == size, "加法位数错误");
        break;
    case smm::Operation::Subtraction:
        if (!question.terms.empty()) break;
        Check(question.answer >= 1 && DigitCount(question.left) == size
            && DigitCount(question.right) == size, "减法结果或位数错误");
        break;
    case smm::Operation::Multiplication:
        if (!question.terms.empty()) break;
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
    case smm::Operation::Cube:
        Check(DigitCount(question.left) == size, "立方位数错误");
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
        Check(count >= 2 && count <= 6 && question.operators.size() + 1 == count, "多步运算项数错误");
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
    // A chain of one operation: 3 + 4 + 5.
    if (!question.terms.empty() && question.operation != smm::Operation::Sequence) {
        const std::size_t count = question.terms.size();
        Check(count >= 3 && count <= static_cast<std::size_t>(smm::kMaxTerms)
            && question.operators.size() + 1 == count, "多项题目的项数错误");
        Check(question.answer >= 0 && question.exact && question.answer < 1e12, "多项题目的结果应为不大的非负整数");
        Check(question.Expression().find(' ') != std::string::npos, "多项题目应包含运算符");
        const char symbol = question.operation == smm::Operation::Addition ? '+'
            : (question.operation == smm::Operation::Subtraction ? '-' : '*');
        Check(question.operators.find_first_not_of(symbol) == std::string::npos, "多项题目应只用同一种运算");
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
                const int expectedDifficulty = digits > 0 ? smm::DifficultyForDigits(size) : difficulty;
                for (int index = 0; index < 60; ++index) {
                    const smm::Question question = generator.Generate(kind, difficulty, digits);
                    Check(question.operation == kind, "题目运算类型不匹配");
                    Check(question.subject == smm::Subject::Arithmetic && question.topic == operation,
                        "算术题应标记为算术学科和对应题型");
                    Check(question.difficulty == expectedDifficulty, "题目难度不匹配");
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

// Subject topics: numbers and operators only, an answer that can be typed,
// and every difficulty from the topic's minimum upward.
void TestTopics() {
    std::mt19937 random(20261213);
    std::set<std::string> keys;
    std::set<int> ids;
    for (int index = 0; index < smm::TopicCount(); ++index) {
        const smm::TopicInfo& info = smm::Topic(index);
        Check(smm::FindTopic(info.id) == &info, "题型应能按编号查到");
        Check(keys.insert(info.key).second, "题型标识不能重复: " + std::string(info.key));
        Check(ids.insert(info.id).second, "题型编号不能重复");
        Check(info.minDifficulty >= 1 && info.minDifficulty <= smm::kMaxDifficulty, "题型起始难度越界");
        Check(std::string(smm::TopicKey(info.id)) == info.key, "题型标识应与编号对应");
        Check(smm::TopicSubject(info.id) == info.subject, "题型应属于声明的学科");
        Check(std::string(smm::TopicTitle(info.id)).size() > 0, "题型应有名称");
        for (int difficulty = 1; difficulty <= smm::kMaxDifficulty; ++difficulty) {
            for (int round = 0; round < 40; ++round) {
                smm::Question question;
                smm::GenerateTopic(info.subject, info.id, difficulty, random, question);
                const std::string text = question.Expression();
                Check(question.topic == info.id && question.subject == info.subject, "生成的题型不符");
                Check(question.difficulty == std::max(difficulty, info.minDifficulty), "题型难度不符");
                Check(!text.empty() && text == question.prompt, "学科题应使用数字算式");
                Check(text.find('=') == std::string::npos, "题目里不能出现等号或公式: " + text);
                Check(std::isfinite(question.answer) && question.answer >= 0.01,
                    "答案必须有限且不为零: " + text + " -> " + question.AnswerText());
                Check(question.exact == (std::floor(question.answer) == question.answer), "整数标记错误");
                // What the interface shows as the expected answer must be accepted.
                Check(smm::Accepts(question, std::strtod(question.AnswerText().c_str(), nullptr)),
                    "显示的标准答案应被判对: " + text + " -> " + question.AnswerText());
                if (!question.exact) {
                    const double typed = std::round(question.answer * 100.0) / 100.0;
                    Check(smm::Accepts(question, typed), "保留两位小数应被判对: " + text);
                }
            }
        }
    }
    Check(smm::TopicCount() >= 80, "题库应包含全部学科题型");
    Check(smm::FirstTopicOf(smm::Subject::Arithmetic) == -1, "算术没有学科题型条目");
    for (int index = 2; index <= smm::kSubjectCount; ++index) {
        const auto subject = static_cast<smm::Subject>(index);
        Check(smm::TopicsInSubject(subject) >= 6, "每个学科至少六个题型");
        Check(smm::LowestDifficulty(subject) >= 1 && smm::LowestDifficulty(subject) <= 3,
            "每个学科从低难度开始");
    }

    // The subject of a question is the one that was asked for.
    smm::QuestionGenerator generator(7);
    for (int index = 1; index <= smm::kSubjectCount; ++index) {
        const auto subject = static_cast<smm::Subject>(index);
        for (int round = 0; round < 30; ++round) {
            const smm::Question question = generator.Generate(subject, 0, 6, 0);
            Check(question.subject == subject, "题目学科不符");
            Check(question.topic >= 100 || subject == smm::Subject::Arithmetic, "学科题应带题型编号");
        }
    }
    // A level that is too low still gets a question, at the topic's minimum.
    for (int round = 0; round < 30; ++round) {
        const smm::Question question = generator.Generate(smm::Subject::Chemistry, 0, 1, 0);
        Check(question.topic >= 100 && question.difficulty >= 2, "低难度时应从该学科最简单的题型开始");
    }
}

void TestProgression() {
    Check(smm::XpForLevel(1) == 0 && smm::XpForLevel(2) == 100 && smm::XpForLevel(3) == 240,
        "等级经验门槛错误");
    Check(smm::XpForLevel(10) == 2340 && smm::XpForLevel(20) == 8740 && smm::XpForLevel(50) == 51940,
        "长期等级门槛错误");
    Check(smm::XpForLevel(74) == 112420 && smm::XpForLevel(75) == 115420 && smm::XpForLevel(100) == 190420
        && smm::XpForLevel(200) == 490420 && smm::XpForLevel(999) == 2887420
        && smm::XpForLevel(100000) == 299890420, "恒定节奏的等级门槛错误");
    // From level 74 on every level costs the same: the pace never slows down.
    for (int level = 74; level < 100000; level += 997) {
        Check(smm::XpForLevel(level + 1) - smm::XpForLevel(level) == 3000, "74 级以后每级所需应恒定");
    }
    Check(smm::GetLevelInfo(0).level == 1 && smm::GetLevelInfo(99).level == 1, "零经验应为一级");
    Check(smm::GetLevelInfo(100).level == 2 && smm::GetLevelInfo(239).level == 2
        && smm::GetLevelInfo(240).level == 3, "升级门槛错误");
    Check(std::fabs(smm::GetLevelInfo(135).Fraction() - 0.25f) < 0.0001f, "等级进度错误");
    // There is no last level: the level keeps rising with the experience.
    Check(smm::GetLevelInfo(100000000).level == 33369 && smm::GetLevelInfo(2147483647).level == 715864,
        "等级不应有上限");
    // The level is worked out directly, never counted up to, so it must agree
    // with the thresholds at every experience, however far along it is.
    for (int xp : { 0, 1, 99, 100, 101, 239, 240, 1000, 2339, 2340, 51939, 51940, 112419, 112420, 115419,
             115420, 2887419, 2887420, 100000000, 2147482419 }) {
        const smm::LevelInfo info = smm::GetLevelInfo(xp);
        Check(smm::XpForLevel(info.level) <= xp && xp < smm::XpForLevel(info.level + 1),
            "等级换算应与门槛一致");
    }
    Check(smm::LadderDigits(1) == 1 && smm::LadderDigits(10) == 6, "难度阶梯位数错误");
    Check(smm::CarryBias(1) == 0.0 && smm::CarryBias(10) == 1.0, "难度进位偏向错误");
    Check(smm::DifficultyForDigits(1) == 1 && smm::DifficultyForDigits(6) == 7, "位数对应难度错误");
    Check(smm::MaxDigits(smm::Operation::Addition) == 6 && smm::MaxDigits(smm::Operation::Multiplication) == 5
        && smm::MaxDigits(smm::Operation::Square) == 4, "各题型位数上限错误");
    Check(std::string(smm::EvolutionName(1)) == u8"初露锋芒", "初始等级称谓错误");
    Check(std::string(smm::EvolutionName(5)) == u8"渐入佳境", "等级称谓错误");
    Check(std::string(smm::EvolutionName(12)) == u8"进位骑士" && std::string(smm::EvolutionName(40)) == u8"估算诗人"
        && std::string(smm::EvolutionName(42)) == u8"宇宙知己"
        && std::string(smm::EvolutionName(999)) == u8"∞ 的邻居", "长期等级称谓错误");
    // From level 1000 on the last title stays and gains a realm.
    Check(std::string(smm::EvolutionName(1000)) == u8"∞ 的邻居 · 第 2 重"
        && std::string(smm::EvolutionName(3700)) == u8"∞ 的邻居 · 第 29 重"
        && std::string(smm::EvolutionName(3800)) == u8"∞ 的邻居 · 第 30 重", "无限称号阶梯错误");
    Check(smm::NextTitleLevel(1) == 3 && smm::NextTitleLevel(3) == 5 && smm::NextTitleLevel(5) == 8
        && smm::NextTitleLevel(42) == 50 && smm::NextTitleLevel(100) == 125
        && smm::NextTitleLevel(200) == 250 && smm::NextTitleLevel(998) == 999 && smm::NextTitleLevel(999) == 1000
        && smm::NextTitleLevel(1000) == 1100 && smm::NextTitleLevel(1099) == 1100
        && smm::NextTitleLevel(100000) == 100100, "下一称号的等级错误");
    // The ladder never runs dry.
    for (int level = 1; level < 200000; level += 37) {
        Check(smm::NextTitleLevel(level) > level, "任何等级都应有下一个称号");
    }
    Check(smm::TitleCount() == 29 && smm::TitleLevel(0) == 1 && smm::TitleLevel(1) == 3
        && smm::TitleLevel(smm::TitleCount() - 1) == 999 && smm::TitleLevel(smm::TitleCount()) == 1000
        && smm::TitleLevel(smm::TitleCount() + 1) == 1100, "称号阶梯错误");
    for (int step = 1; step < 400; ++step) {
        Check(smm::TitleLevel(step) > smm::TitleLevel(step - 1), "称号阶梯应逐级升高");
        // Each step is the title of its own level and of none before it.
        Check(smm::TitleStep(smm::TitleLevel(step)) == step
            && smm::TitleStep(smm::TitleLevel(step) - 1) == step - 1, "称号阶梯与等级应一一对应");
    }
    smm::SetLanguage(smm::Language::English);
    Check(std::string(smm::EvolutionName(1)) == "First steps", "英文等级称谓错误");
    Check(std::string(smm::OperationName(smm::Operation::Sequence)) == "Multi-step", "英文题型名称错误");
    Check(std::string(smm::SubjectName(smm::Subject::Physics)) == "Physics", "英文学科名称错误");
    smm::SetLanguage(smm::Language::Chinese);

    // Honors: each is earned by its own kind of doing, and by nothing else.
    smm::HonorProgress progress;
    for (int index = 0; index < smm::kHonorCount; ++index) {
        Check(!smm::HonorEarned(index, progress), "一项成就都不应凭空获得");
    }
    progress.fastAnswers = 20;
    Check(smm::HonorEarned(0, progress) && !smm::HonorEarned(1, progress), "闪电手应只看出手快慢");
    progress = smm::HonorProgress();
    progress.comebacks = 20;
    Check(smm::HonorEarned(1, progress), "不屈应看答错后重来");
    progress = smm::HonorProgress();
    progress.piAnswers = 5;
    progress.answer42 = 5;
    progress.palindromes = 5;
    Check(smm::HonorEarned(2, progress) && smm::HonorEarned(3, progress) && smm::HonorEarned(4, progress),
        "三个彩蛋称号应各自计数");
    progress = smm::HonorProgress();
    progress.bestStreak = 7;
    Check(smm::HonorEarned(5, progress) && !smm::HonorEarned(6, progress), "幸运星应只看七连");
    progress.bestStreak = 100;
    Check(smm::HonorEarned(6, progress), "百连应看一百连");
    progress = smm::HonorProgress();
    progress.todayAnswered = 100;
    progress.totalAnswered = 1000;
    Check(smm::HonorEarned(7, progress) && smm::HonorEarned(8, progress) && !smm::HonorEarned(9, progress),
        "百题斩与千题应各看各的数");
    progress.totalAnswered = 10000;
    Check(smm::HonorEarned(9, progress), "万题应看一万题");
    progress = smm::HonorProgress();
    progress.subjectsSeen = (1 << (smm::kSubjectCount + 1)) - 2;
    Check(smm::HonorEarned(10, progress), "全科生应看每个学科都练过");
    progress = smm::HonorProgress();
    progress.nightAnswers = 1;
    progress.dawnAnswers = 1;
    progress.topLevelAnswers = 10;
    progress.dayStreak = 10;
    Check(smm::HonorEarned(11, progress) && smm::HonorEarned(12, progress) && smm::HonorEarned(13, progress)
        && smm::HonorEarned(14, progress), "夜航、晨读、满级挑战与十日谈应各自成立");
    Check(smm::Honor(0).title == smm::T_HonorQuick && smm::Honor(smm::kHonorCount - 1).title == smm::T_HonorTenDays,
        "成就的称号应按顺序排列");
}

void TestRetryAndContinuous() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.subject = smm::Subject::Arithmetic;
    settings.topics = { static_cast<int>(smm::Operation::Addition) };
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

    // Experience: base 7 at difficulty 1, +3 only when the answer was fast.
    session.Start(settings);
    Check(session.SubmitAnswer(session.currentQuestion().answer, 10.0).xpGained == 7,
        "慢答只应获得难度基础经验");
    session.Start(settings);
    Check(session.SubmitAnswer(session.currentQuestion().answer, 2.0).xpGained == 10,
        "快答应额外获得速度奖励");

    // Continuous training never ends by question count and raises difficulty.
    session.Start(settings);
    for (int index = 0; index < 12; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        session.Advance();
    }
    Check(session.active() && !session.finished(), "连续训练不能按题数结算");
    Check(session.currentDifficulty() > 2, "持续快答难度应上升，实际="
        + std::to_string(session.currentDifficulty()));
    for (int index = 0; index < 80; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        session.Advance();
    }
    Check(session.currentDifficulty() == smm::kMaxDifficulty, "持续快答应能升到最高难度，实际="
        + std::to_string(session.currentDifficulty()));

    // A fixed digit count replaces the ladder.
    session.SetDigits(3);
    session.Advance();
    Check(session.settings().mode == smm::TrainingMode::Fixed
        && session.currentDifficulty() == smm::DifficultyForDigits(3), "固定位数应切换为固定难度");
    Check(session.currentQuestion().digits == 3, "固定位数后题目应为三位数");
    session.SetDigits(0);
    session.Advance();
    Check(session.currentDifficulty() == smm::kMaxDifficulty
        && session.settings().mode == smm::TrainingMode::Continuous,
        "取消固定位数应回到原来的智能难度");
    session.SetDifficulty(4);
    session.Advance();
    Check(session.settings().mode == smm::TrainingMode::Fixed && session.currentDifficulty() == 4,
        "固定难度应能设置");
    session.EnableAdaptive();
    Check(session.settings().mode == smm::TrainingMode::Continuous, "应能恢复智能难度");
    session.SetOperation(smm::Operation::SquareRoot);
    session.Advance();
    Check(session.currentQuestion().operation == smm::Operation::SquareRoot, "题型应从下一题切换");
}

// Smart difficulty keeps a separate skill for every subject, and mixed
// practice draws from all of them: no level ever locks a subject or a level.
void TestMixedSubjects() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.subject = smm::Subject::Mixed;
    settings.difficulty = 3;
    smm::TrainingSession session;
    session.Start(settings);
    std::set<int> seen;
    for (int index = 0; index < 3000; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        session.Advance();
        const smm::Question& question = session.currentQuestion();
        seen.insert(static_cast<int>(question.subject));
        Check(question.difficulty >= 1 && question.difficulty <= smm::kMaxDifficulty, "难度越界");
    }
    Check(static_cast<int>(seen.size()) == smm::kSubjectCount, "综合练习应覆盖全部学科，实际="
        + std::to_string(seen.size()));
    // Fast answers raise every subject's skill, and none stays behind.
    for (int index = 1; index <= smm::kSubjectCount; ++index) {
        Check(session.Skill(static_cast<smm::Subject>(index)) > 6.0,
            "持续快答应能提高每个学科的能力");
    }

    // A wrong answer lowers only the skill of the subject it belongs to.
    const smm::Question question = session.currentQuestion();
    const double before = session.Skill(question.subject);
    session.SubmitAnswer(question.answer + 1, 2.0);
    Check(session.Skill(question.subject) < before, "答错应降低该学科的能力");
    for (int index = 1; index <= smm::kSubjectCount; ++index) {
        const auto subject = static_cast<smm::Subject>(index);
        if (subject != question.subject) {
            Check(session.Skill(subject) >= 6.0, "其他学科的能力不应受影响");
        }
    }

    // A subject chosen directly is asked at once.
    session.SubmitAnswer(session.currentQuestion().answer, 1.0);
    session.SetSubject(smm::Subject::Computing, 0);
    session.Advance();
    Check(session.currentQuestion().subject == smm::Subject::Computing, "直接选择的学科应立即出题");
}

// A question missed on the first try comes back on its own, a few questions
// later, exactly once, and never when the replay is switched off.
void TestReplay() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.subject = smm::Subject::Arithmetic;
    settings.topics = { static_cast<int>(smm::Operation::Addition) };
    settings.difficulty = 1;
    smm::TrainingSession session;
    session.Start(settings);
    session.EnableReplay(true);
    const std::string missed = session.currentQuestion().Expression();
    session.SubmitAnswer(session.currentQuestion().answer + 1, 2.0);
    Check(session.lastAttempt().firstTry, "第一次答错仍记为首答");
    session.SubmitAnswer(session.currentQuestion().answer, 2.0);
    int seen = 0;
    for (int index = 0; index < 300; ++index) {
        session.Advance();
        const bool replay = session.IsReplay();
        if (replay) {
            Check(session.currentQuestion().Expression() == missed, "回练的应是之前答错的题");
            Check(index >= 2, "回练不应紧跟在答错之后");
            ++seen;
        }
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
    }
    Check(seen == 1, "同一道错题只回练一次，实际=" + std::to_string(seen));

    session.Start(settings);
    session.EnableReplay(false);
    session.SubmitAnswer(session.currentQuestion().answer + 1, 2.0);
    session.SubmitAnswer(session.currentQuestion().answer, 2.0);
    seen = 0;
    for (int index = 0; index < 300; ++index) {
        session.Advance();
        if (session.IsReplay()) ++seen;
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
    }
    Check(seen == 0, "关闭错题回练后不应回练");
}

// Several operations at once: every question is one of them, each of them
// comes up, and nothing else does.
// The number of operands can be chosen: chains of one operation (3 + 4 + 5)
// and multi-step questions with exactly that many terms.
void TestTerms() {
    smm::QuestionGenerator generator(4242);
    for (int difficulty = 1; difficulty <= smm::kMaxDifficulty; ++difficulty) {
        for (int digits = 0; digits <= smm::kMaxDigits; ++digits) {
            for (int terms = 2; terms <= smm::kMaxTerms; ++terms) {
                for (int operation = 1; operation <= smm::kOperationCount; ++operation) {
                    const auto kind = static_cast<smm::Operation>(operation);
                    const int size = std::min(digits > 0 ? digits : smm::LadderDigits(difficulty),
                        smm::MaxDigits(kind));
                    const bool chains = kind == smm::Operation::Addition || kind == smm::Operation::Subtraction
                        || kind == smm::Operation::Multiplication || kind == smm::Operation::Sequence;
                    for (int index = 0; index < 20; ++index) {
                        const smm::Question question = generator.Generate(kind, difficulty, digits, terms);
                        Check(question.operation == kind, "指定项数时题型不应改变");
                        CheckShape(question, size);
                        const bool ordinary = terms == 2 && kind != smm::Operation::Sequence;
                        if (chains && !ordinary) {
                            Check(static_cast<int>(question.terms.size()) == terms, "题目项数应等于指定项数，实际="
                                + std::to_string(question.terms.size()));
                        } else {
                            Check(question.terms.empty(), "没有多项形式的题型不应带项");
                        }
                    }
                }
            }
        }
    }
    // A session passes the choice on.
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Fixed;
    settings.subjectMask = 1 << static_cast<int>(smm::Subject::Arithmetic);
    settings.topics = { static_cast<int>(smm::Operation::Addition) };
    settings.terms = 4;
    settings.difficulty = 3;
    smm::TrainingSession session;
    session.Start(settings);
    for (int index = 0; index < 50; ++index) {
        Check(session.currentQuestion().terms.size() == 4, "训练应按指定项数出题");
        session.SubmitAnswer(session.currentQuestion().answer, 2.0);
        session.Advance();
    }
    session.SetTerms(0);
    session.Advance();
    Check(session.currentQuestion().terms.empty(), "项数为零时应回到两项");
    session.SetTerms(99);
    session.Advance();
    Check(session.currentQuestion().terms.size() == smm::kMaxTerms, "项数应被限制在上限内");
}

// Mixed practice can be limited to a few subjects.
void TestSubjectMask() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.difficulty = 3;
    const int mask = (1 << static_cast<int>(smm::Subject::Physics))
        | (1 << static_cast<int>(smm::Subject::Chemistry));
    settings.subjectMask = mask;
    smm::TrainingSession session;
    session.Start(settings);
    Check(session.settings().subject == smm::Subject::Mixed, "多个学科应算综合");
    std::set<int> seen;
    for (int index = 0; index < 400; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        session.Advance();
        const int subject = static_cast<int>(session.currentQuestion().subject);
        seen.insert(subject);
        Check(subject == static_cast<int>(smm::Subject::Physics)
            || subject == static_cast<int>(smm::Subject::Chemistry), "只应出现所选学科");
    }
    Check(seen.size() == 2, "所选学科都应出现");
    // One subject in the pool is that subject on its own.
    session.SetSubjects(1 << static_cast<int>(smm::Subject::Computing));
    session.Advance();
    Check(session.settings().subject == smm::Subject::Computing
        && session.currentQuestion().subject == smm::Subject::Computing, "只选一个学科时应直接出该学科");
    // Topics of another subject do not survive a change of pool.
    session.SetTopics({ 141, 143 });
    Check(session.settings().subject == smm::Subject::Physics && session.settings().topics.size() == 2,
        "选题型应切到该题型所属的学科");
    session.SetSubjects(1 << static_cast<int>(smm::Subject::Computing));
    Check(session.settings().topics.empty(), "换学科后不应保留别的学科的题型");
    session.SetSubjects(0);
    Check(session.settings().subject == smm::Subject::Mixed, "空掩码应算全部学科");
    Check(smm::SubjectOfMask(0) == smm::Subject::Mixed && smm::SubjectOfMask(mask) == smm::Subject::Mixed
        && smm::SubjectOfMask(1 << static_cast<int>(smm::Subject::Physics)) == smm::Subject::Physics,
        "掩码对应学科错误");
}

// A question that is not known can be passed over: it is not counted, costs
// nothing, and comes back a few questions later.
void TestSkip() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Continuous;
    settings.subjectMask = 1 << static_cast<int>(smm::Subject::Arithmetic);
    settings.topics = { static_cast<int>(smm::Operation::Addition) };
    settings.difficulty = 3;
    smm::TrainingSession session;
    session.Start(settings);
    session.EnableReplay(true);
    for (int index = 0; index < 5; ++index) {
        session.SubmitAnswer(session.currentQuestion().answer, 2.0);
        session.Advance();
    }
    const int answered = session.answered();
    const int xp = session.xpEarned();
    const std::string missed = session.currentQuestion().Expression();
    Check(session.Skip(), "应能跳过");
    Check(session.answered() == answered && session.streak() == 5 && session.xpEarned() == xp,
        "跳过不应计入答题、连击或经验");
    Check(session.skipped() == 1, "应记录跳过的题数");
    int seen = 0;
    for (int index = 0; index < 300; ++index) {
        session.Advance();
        if (session.IsReplay()) {
            Check(session.currentQuestion().Expression() == missed, "跳过的题应被回练");
            ++seen;
        }
        session.SubmitAnswer(session.currentQuestion().answer, 1.0);
    }
    Check(seen == 1, "跳过的题应回练一次");
    // A wrong answer followed by a skip keeps the submission and moves on.
    session.Start(settings);
    session.EnableReplay(false);
    session.SubmitAnswer(session.currentQuestion().answer + 1, 2.0);
    Check(session.Skip(), "答错后也应能跳过");
    Check(session.retries() == 1 && session.answered() == 1 && session.skipped() == 1, "跳过不改变已记录的提交");
    Check(session.currentQuestion().retryCount == 0, "跳过后应是新题");
}

void TestMultiTopics() {
    smm::TrainingSettings settings;
    settings.mode = smm::TrainingMode::Fixed;
    settings.subject = smm::Subject::Arithmetic;
    settings.topics = { static_cast<int>(smm::Operation::Addition), static_cast<int>(smm::Operation::Subtraction),
        static_cast<int>(smm::Operation::Multiplication) };
    settings.difficulty = 3;
    smm::TrainingSession session;
    session.Start(settings);
    std::set<int> seen;
    for (int index = 0; index < 600; ++index) {
        const smm::Question& question = session.currentQuestion();
        Check(question.subject == smm::Subject::Arithmetic && question.topic >= 1 && question.topic <= 3,
            "多选运算时只应出现选中的运算，实际题型=" + std::to_string(question.topic));
        seen.insert(question.topic);
        session.SubmitAnswer(question.answer, 2.0);
        session.Advance();
    }
    Check(seen.size() == 3, "多选的三种运算都应出现");

    // Several topics of a subject; the subject follows its topics.
    settings.subject = smm::Subject::Physics;
    settings.topics = { 141, 143 };
    session.Start(settings);
    for (int index = 0; index < 200; ++index) {
        const smm::Question& question = session.currentQuestion();
        Check(question.subject == smm::Subject::Physics && (question.topic == 141 || question.topic == 143),
            "多选题型时只应出现选中的题型");
        session.SubmitAnswer(question.answer, 2.0);
        session.Advance();
    }

    // Unknown ids and duplicates are dropped; an empty list is everything.
    session.SetTopics(smm::Subject::Arithmetic, { 3, 3, 99, 1 });
    Check(session.settings().topics.size() == 2, "重复或未知题型应被去掉");
    session.SetTopics(smm::Subject::Arithmetic, {});
    session.Advance();
    std::set<int> kinds;
    for (int index = 0; index < 400; ++index) {
        kinds.insert(session.currentQuestion().topic);
        session.SubmitAnswer(session.currentQuestion().answer, 2.0);
        session.Advance();
    }
    Check(static_cast<int>(kinds.size()) == smm::kOperationCount, "空的多选列表应出全部运算");

    // Skip replaces the question, even one that is waiting for a retry.
    session.SetTopics(smm::Subject::Arithmetic, { static_cast<int>(smm::Operation::Addition) });
    session.Advance();
    const std::string first = session.currentQuestion().Expression();
    session.SubmitAnswer(session.currentQuestion().answer + 1, 2.0);
    session.Advance();
    Check(session.currentQuestion().Expression() == first, "答错后应保持原题");
    bool replaced = false;
    for (int index = 0; index < 20 && !replaced; ++index) {
        session.Skip();
        replaced = session.currentQuestion().Expression() != first;
    }
    Check(replaced, "切换题型应立即换题");
    Check(session.currentQuestion().retryCount == 0, "换上的题应是新题");
}

// Accounts are nothing but a name; experience and history stay apart.
// A question read back from the database is shown and judged exactly as it
// was asked, whatever its kind: a multi-step expression cannot be rebuilt
// from two operands, so it must come back with its own text.
void TestReplayStorage() {
    const auto directory = std::filesystem::current_path() / "core-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_replay_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    {
        smm::Database database;
        Check(database.Open(path.string()), "回练测试数据库应能创建");
        smm::TrainingSettings settings;
        Check(database.BeginSession(settings), "回练测试训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 1;
        attempt.question.subject = smm::Subject::Arithmetic;
        attempt.question.topic = static_cast<int>(smm::Operation::Sequence);
        attempt.question.operation = smm::Operation::Sequence;
        attempt.question.terms = { 3, 5, 8, 9 };
        attempt.question.operators = "+-+";
        attempt.question.left = 3;
        attempt.question.right = 5;
        attempt.question.answer = 9.0;
        attempt.question.exact = true;
        attempt.question.difficulty = 4;
        attempt.question.digits = 1;
        attempt.givenAnswer = 10.0;
        attempt.correct = false;
        attempt.firstTry = true;
        attempt.elapsedSeconds = 3.0;
        Check(database.SaveAttempt(attempt, 0, 0), "多步错题应能保存");

        const std::string expected = u8"3 + 5 − 8 + 9";
        const auto review = database.LoadReviewQuestions(10);
        Check(review.size() == 1, "多步错题应能读回");
        const auto recent = database.LoadRecentAttempts(10);
        Check(recent.size() == 1, "多步记录应能读回");
        if (review.size() == 1 && recent.size() == 1) {
            const smm::Question& question = review.front();
            Check(question.Expression() == expected, "多步错题应原样读回: " + question.Expression());
            Check(smm::Accepts(question, 9.0) && !smm::Accepts(question, 10.0), "多步错题应能判对");
            Check(recent.front().question.Expression() == expected, "历史里的多步题应原样读回");
        }

        smm::TrainingSession session;
        settings.mode = smm::TrainingMode::Continuous;
        settings.subjectMask = 1 << static_cast<int>(smm::Subject::Arithmetic);
        settings.difficulty = 3;
        session.Start(settings);
        session.SeedReplay(review);
        bool seen = false;
        for (int index = 0; index < 300 && !seen; ++index) {
            session.Advance();
            if (session.IsReplay()) {
                seen = true;
                Check(session.currentQuestion().Expression() == expected, "回练时应显示原题");
                Check(session.IsCorrect(9.0), "回练时应能判对");
            } else {
                session.SubmitAnswer(session.currentQuestion().answer, 1.0);
            }
        }
        Check(seen, "读回的错题应能被回练");
    }
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
}

void TestAccounts() {
    const auto directory = std::filesystem::current_path() / "core-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_account_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    {
        smm::Database database;
        Check(database.Open(path.string(), u8"闪电 4821"), "账号测试数据库应能创建");
        Check(database.ActiveProfileName() == u8"闪电 4821", "第一个账号应使用给定名字");
        const long long first = database.ActiveProfile();
        smm::TrainingSettings settings;
        Check(database.BeginSession(settings), "账号测试训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 1;
        attempt.question = MakeQuestion(1, 2, 3, 1, 1, smm::Operation::Addition);
        attempt.correct = true;
        attempt.firstTry = true;
        attempt.elapsedSeconds = 2.0;
        attempt.xpDelta = 50;
        Check(database.SaveAttempt(attempt, 50, 1), "账号一记录应能保存");

        const long long second = database.SwitchProfile("Ming");
        Check(second > 0 && second != first, "新名字应新建账号");
        Check(database.ActiveProfileName() == "Ming", "应切换到新账号");
        Check(database.LoadProfile().totalXp == 0, "新账号经验应为零");
        Check(database.LoadStatistics().totalAnswered == 0, "新账号不应看到别人的记录");
        Check(database.SwitchProfile("  Ming ") == second, "名字前后空格不算新账号");
        Check(database.SwitchProfile("MING") == second, "名字不区分大小写");
        Check(database.SwitchProfile("") == 0, "空名字不应切换");
        Check(database.ListProfiles().size() == 2, "应列出两个账号");

        Check(database.SwitchProfile(first), "应能切回账号一");
        Check(database.LoadProfile().totalXp == 50, "账号一经验应保留");
        Check(database.LoadStatistics().totalAnswered == 1, "账号一记录应保留");
        // Settings belong to the account, and fall back to the old global value.
        Check(database.GetSetting("digits", 0) == 0, "准备全局设置");
        Check(database.SetSetting("digits", 3), "全局设置应能保存");
        Check(database.GetProfileSetting("digits", 0) == 3, "账号应沿用旧版本的全局设置");
        Check(database.SetProfileSetting("digits", 5), "账号设置应能保存");
        Check(database.SwitchProfile(second) && database.GetProfileSetting("digits", 0) == 3,
            "别的账号应有自己独立的设置");
        Check(database.SwitchProfile(first) && database.GetProfileSetting("digits", 0) == 5,
            "切回后账号设置应保留");

        // An account is only a name: it can be looked up, given another name,
        // added and removed.
        Check(database.FindProfile("Ming") == second && database.FindProfile("Nobody") == 0, "应能按名字查账号");
        Check(!database.RenameProfile(first, "MING"), "改成已存在的名字应失败");
        Check(!database.RenameProfile(first, "   "), "空名字不能改名");
        Check(database.RenameProfile(first, u8"小 明"), "账号应能改名");
        Check(database.ActiveProfileName() == u8"小 明" && database.FindProfile(u8"小 明") == first,
            "改名后应按新名字找到账号");
        Check(database.LoadProfile().totalXp == 50, "改名不应影响经验");
        Check(database.CreateProfile("Ming") == 0, "重名账号不能新建");
        Check(database.CreateProfile("  ") == 0, "空名字不能新建账号");
        const long long third = database.CreateProfile("Hong");
        Check(third > 0 && database.ProfileCount() == 3 && database.ActiveProfile() == first,
            "新建账号不应切换当前账号");
        Check(database.SwitchProfile(third) && database.LoadProfile().totalXp == 0, "新账号经验为零");
        Check(database.DeleteProfile(third) && database.ProfileCount() == 2, "账号应能删除");
        Check(database.FindProfile("Hong") == 0 && database.ActiveProfile() == first,
            "删除当前账号后应切到剩下的账号");
        Check(database.DeleteProfile(second) && database.ProfileCount() == 1, "别的账号也应能删除");
        Check(!database.DeleteProfile(first), "只剩一个账号时不能删除");
    }
    {
        smm::Database database;
        Check(database.Open(path.string()), "账号数据库应能重新打开");
        Check(database.ActiveProfileName() == u8"小 明", "重开后应沿用上次的账号");
        Check(database.LoadProfile().totalXp == 50, "重开后经验应保留");
    }
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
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
        settings.subject = smm::Subject::Arithmetic;
        settings.topics = { static_cast<int>(smm::Operation::Addition) };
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
        // Same topic and difficulty, different digit count: one group.
        smm::Attempt wide;
        wide.eventId = 202;
        wide.question = MakeQuestion(12, 13, 25, 1, 2, smm::Operation::Addition);
        wide.correct = true;
        wide.firstTry = true;
        wide.elapsedSeconds = 9.0;
        wide.xpDelta = 8;
        Check(database.SaveAttempt(wide, 8, 2), "不同位数的记录应能保存");
        // A question that was passed over is kept, but never counts as a submission.
        smm::Attempt passed;
        passed.eventId = 203;
        passed.question = MakeQuestion(7, 8, 56, 2, 1, smm::Operation::Multiplication);
        passed.skipped = true;
        passed.firstTry = true;
        passed.elapsedSeconds = 4.0;
        Check(database.SaveAttempt(passed, 0, 2), "跳过的题应能保存");
        Check(database.LoadProfile().totalXp == 54 && database.LoadProfile().bestStreak == 5,
            "跳过不应改变经验或最高连击");

        const auto stats = database.LoadStatistics();
        Check(stats.totalSkipped == 1 && stats.todaySkipped == 1, "跳过的题应单独计数");
        Check(stats.totalAnswered == 8 && stats.firstSubmissions == 7, "提交与首答计数错误");
        Check(stats.bestStreak == 5, "统计里的最高连击应为五，实际=" + std::to_string(stats.bestStreak));
        Check(stats.firstTryCorrect == 6, "首答答对计数错误");
        Check(std::fabs(stats.averageSeconds - 3.5) < 0.0001 && stats.medianSamples == 6,
            "首答中位耗时应为三点五秒");
        Check(stats.topics.size() == 2, "应按学科、题型和难度分组");
        if (stats.topics.size() == 2) {
            const smm::TopicStat& addition = stats.topics.front();
            Check(addition.subject == smm::Subject::Arithmetic
                && addition.topic == static_cast<int>(smm::Operation::Addition)
                && addition.difficulty == 1, "一位数加法应排在最前");
            Check(addition.samples == 6 && addition.recentSamples == 6, "专项样本数错误");
            Check(std::fabs(addition.medianSeconds - 3.5) < 0.0001, "专项中位数错误");
            const smm::TopicStat& subtraction = stats.topics.back();
            Check(subtraction.topic == static_cast<int>(smm::Operation::Subtraction)
                && subtraction.firstTry == 1 && subtraction.firstTryCorrect == 0
                && subtraction.samples == 0, "重试答对不应计入首答专项");
        }
        Check(stats.week.size() == 7, "应给出最近七天");
        Check(stats.totalDays == 1 && stats.longestStreak == 1, "今天有练习时累计天数应为一天");
        const auto recent = database.LoadRecentAttempts(10);
        Check(recent.size() == 9 && recent.front().skipped && recent.back().question.digits == 1,
            "历史记录应带回位数并包含跳过的题");
        // Everything the account did can be written out as a table.
        int exported = 0;
        const auto csv = directory / "simple_math_export_tests.csv";
        Check(database.ExportAttempts(csv.string(), exported) && exported == 9, "应能导出全部记录");
        std::ostringstream content;
        {
            std::ifstream file(csv, std::ios::binary);
            content << file.rdbuf();
        }
        const std::string table = content.str();
        Check(table.find("time,question,topic,level,answer,result,first_try,seconds,xp") != std::string::npos,
            "导出应有表头");
        Check(table.find("\"skipped\"") != std::string::npos && table.find("\"correct\"") != std::string::npos,
            "导出应区分跳过与答对");
        std::filesystem::remove(csv);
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

// A question from a subject topic keeps its expression, subject and topic.
void TestTopicStorage() {
    const auto directory = std::filesystem::current_path() / "core-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_topic_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    {
        smm::Database database;
        Check(database.Open(path.string()), "学科题数据库应能创建");
        smm::TrainingSettings settings;
        settings.subject = smm::Subject::Physics;
        Check(database.BeginSession(settings), "学科题训练应能创建");
        smm::Attempt attempt;
        attempt.eventId = 1;
        attempt.question.subject = smm::Subject::Physics;
        attempt.question.topic = 110;
        attempt.question.difficulty = 4;
        attempt.question.prompt = u8"72 ÷ 3.6";
        attempt.question.answer = 20.0;
        attempt.question.exact = true;
        attempt.givenAnswer = 25.0;
        attempt.correct = false;
        attempt.firstTry = true;
        attempt.elapsedSeconds = 3.0;
        Check(database.SaveAttempt(attempt, 0, 0), "学科题记录应能保存");

        const auto recent = database.LoadRecentAttempts(10);
        Check(recent.size() == 1, "学科题记录应能读回");
        if (recent.size() == 1) {
            const smm::AttemptRecord& record = recent.front();
            Check(record.question.subject == smm::Subject::Physics && record.question.topic == 110,
                "学科与题型应原样读回");
            Check(record.question.Expression() == u8"72 ÷ 3.6" && !record.storedExpression.empty(),
                "学科题算式应原样读回");
            Check(record.question.difficulty == 4 && record.question.answer == 20.0,
                "难度与答案应原样读回");
        }
        const auto stats = database.LoadStatistics();
        Check(stats.topics.size() == 1, "学科题应有独立的统计分组");
        if (stats.topics.size() == 1) {
            Check(stats.topics.front().topic == 110 && stats.topics.front().answered == 1
                && stats.topics.front().firstTryCorrect == 0, "学科题统计分组错误");
        }
        const auto review = database.LoadReviewQuestions(10);
        Check(review.size() == 1 && review.front().topic == 110
            && review.front().Expression() == u8"72 ÷ 3.6", "错题重练应带回学科题原题");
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

// Prints one example of every topic at three difficulties: a quick look at
// what the trainer asks, without opening the window.
void DumpTopics() {
    std::mt19937 random(12345);
    for (int index = 0; index < smm::TopicCount(); ++index) {
        const smm::TopicInfo& info = smm::Topic(index);
        std::cout << smm::SubjectKey(info.subject) << " / " << info.key << " (min "
            << info.minDifficulty << ")" << std::endl;
        for (int difficulty : { 1, 5, 9 }) {
            smm::Question question;
            smm::GenerateTopic(info.subject, info.id, difficulty, random, question);
            std::cout << "    d" << question.difficulty << "  " << question.Expression()
                << "  =  " << question.AnswerText() << std::endl;
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    smm::SetLanguage(smm::Language::Chinese);
    if (argc > 1 && std::string(argv[1]) == "dump") {
        DumpTopics();
        return 0;
    }
    std::cerr << "-- TestQuestions" << std::endl;
    TestQuestions();
    std::cerr << "-- TestTopics" << std::endl;
    TestTopics();
    std::cerr << "-- TestProgression" << std::endl;
    TestProgression();
    std::cerr << "-- TestRetryAndContinuous" << std::endl;
    TestRetryAndContinuous();
    std::cerr << "-- TestMixedSubjects" << std::endl;
    TestMixedSubjects();
    std::cerr << "-- TestReplay" << std::endl;
    TestReplay();
    std::cerr << "-- TestTerms" << std::endl;
    TestTerms();
    std::cerr << "-- TestSubjectMask" << std::endl;
    TestSubjectMask();
    std::cerr << "-- TestSkip" << std::endl;
    TestSkip();
    std::cerr << "-- TestMultiTopics" << std::endl;
    TestMultiTopics();
    std::cerr << "-- TestReplayStorage" << std::endl;
    TestReplayStorage();
    std::cerr << "-- TestAccounts" << std::endl;
    TestAccounts();
    std::cerr << "-- TestDatabase" << std::endl;
    TestDatabase();
    std::cerr << "-- TestTopicStorage" << std::endl;
    TestTopicStorage();
    std::cerr << "-- TestDecimalStorage" << std::endl;
    TestDecimalStorage();
    std::cerr << "-- TestDatabaseMigration" << std::endl;
    TestDatabaseMigration();
    std::cerr << "-- TestGlyphCoverage" << std::endl;
    TestGlyphCoverage();
    if (failures != 0) {
        std::cerr << failures << " 项核心测试失败\n";
        return 1;
    }
    std::cout << "全部核心测试通过：十级难度、学科题库、位数选择、错题重试、成长、统计与数据库修复。\n";
    return 0;
}
