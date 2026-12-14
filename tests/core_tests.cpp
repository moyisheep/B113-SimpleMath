#include "Database.h"
#include "Honors.h"
#include "Strings.h"
#include "Topics.h"
#include "Training.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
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

bool IsWhole(double value) {
    return std::isfinite(value) && std::floor(value) == value;
}

// ------------------------------------------------------- Reading a prompt ----
// The generator writes an expression as text; this reads the text back and
// works out its value on its own, so that every answer is checked against the
// question that was shown and not against the generator's own arithmetic.

struct Reader {
    const std::string& text;
    std::size_t at = 0;

    void Skip() {
        while (at < text.size() && text[at] == ' ') ++at;
    }
    bool Peek(const char* literal) {
        Skip();
        return text.compare(at, std::strlen(literal), literal) == 0;
    }
    bool Eat(const char* literal) {
        if (!Peek(literal)) return false;
        at += std::strlen(literal);
        return true;
    }
    bool PeekChar(char character) {
        Skip();
        return at < text.size() && text[at] == character;
    }
    bool PeekNumber() {
        Skip();
        return at < text.size() && text[at] >= '0' && text[at] <= '9';
    }
};

bool ReadExpr(Reader& reader, double& value);
bool ReadAtom(Reader& reader, double& value);

// The digits written as a subscript: the base of a number.
bool ReadSubscript(Reader& reader, int& base) {
    reader.Skip();
    base = 0;
    bool any = false;
    while (reader.at + 2 < reader.text.size()) {
        const unsigned char a = static_cast<unsigned char>(reader.text[reader.at]);
        const unsigned char b = static_cast<unsigned char>(reader.text[reader.at + 1]);
        const unsigned char c = static_cast<unsigned char>(reader.text[reader.at + 2]);
        if (a != 0xE2 || b != 0x82 || c < 0x80 || c > 0x89) break;
        base = base * 10 + (c - 0x80);
        reader.at += 3;
        any = true;
    }
    return any;
}

// The digits written as a superscript: a power.
bool ReadSuperscript(Reader& reader, int& power) {
    reader.Skip();
    power = 0;
    bool any = false;
    for (;;) {
        const unsigned char a = static_cast<unsigned char>(reader.text[reader.at]);
        // ⁰ and ⁴ to ⁹ live in the superscripts block; ¹ ² ³ are Latin-1.
        if (reader.at + 2 < reader.text.size() && a == 0xE2
            && static_cast<unsigned char>(reader.text[reader.at + 1]) == 0x81) {
            const unsigned char c = static_cast<unsigned char>(reader.text[reader.at + 2]);
            if (c == 0xB0 || (c >= 0xB4 && c <= 0xB9)) {
                power = power * 10 + (c - 0xB0);
                reader.at += 3;
                any = true;
                continue;
            }
            break;
        }
        if (reader.at + 1 < reader.text.size() && a == 0xC2) {
            const unsigned char c = static_cast<unsigned char>(reader.text[reader.at + 1]);
            if (c == 0xB9 || c == 0xB2 || c == 0xB3) {
                power = power * 10 + (c == 0xB9 ? 1 : (c == 0xB2 ? 2 : 3));
                reader.at += 2;
                any = true;
                continue;
            }
        }
        break;
    }
    return any;
}

bool ReadAtom(Reader& reader, double& value) {
    reader.Skip();
    if (reader.at >= reader.text.size()) return false;
    if (reader.PeekChar('(')) {
        reader.at += 1;
        const bool negative = reader.Eat(u8"−");
        if (!ReadExpr(reader, value)) return false;
        if (!reader.Eat(")")) return false;
        if (negative) value = -value;
        return true;
    }
    if (reader.Eat(u8"√")) {
        double inner = 0.0;
        if (!ReadAtom(reader, inner) || inner < 0.0) return false;
        value = std::sqrt(inner);
        return true;
    }
    if (reader.Eat("log")) {
        int base = 0;
        if (!ReadSubscript(reader, base) || base < 2) return false;
        double argument = 0.0;
        if (!ReadAtom(reader, argument) || argument <= 0.0) return false;
        value = std::log(argument) / std::log(static_cast<double>(base));
        return true;
    }
    if (reader.Eat("ln")) {
        if (!reader.Eat("e")) return false;
        int power = 0;
        if (!ReadSuperscript(reader, power)) return false;
        value = power;
        return true;
    }
    if (reader.Eat(u8"π")) {
        value = 3.14159265358979323846;
        return true;
    }
    if (reader.Eat(u8"φ")) {
        value = 1.61803398874989484820;
        return true;
    }
    if (reader.PeekChar('e')) {
        reader.at += 1;
        value = 2.71828182845904523536;
        return true;
    }
    // A number: decimal, or digits in the base written after it.
    reader.Skip();
    const bool startsWithDigit = reader.at < reader.text.size()
        && ((reader.text[reader.at] >= '0' && reader.text[reader.at] <= '9')
            || (reader.text[reader.at] >= 'A' && reader.text[reader.at] <= 'F'));
    if (!startsWithDigit) return false;
    std::string digits;
    bool point = false;
    while (reader.at < reader.text.size()) {
        const char character = reader.text[reader.at];
        if (character >= '0' && character <= '9') {
            digits += character;
        } else if (character >= 'A' && character <= 'F') {
            digits += character;
        } else if (character == '.' && !point) {
            point = true;
            digits += character;
        } else {
            break;
        }
        ++reader.at;
    }
    int base = 0;
    if (ReadSubscript(reader, base)) {
        if (point || base < 2 || base > 16) return false;
        double parsed = 0.0;
        if (!smm::ParseInBase(digits.c_str(), base, parsed)) return false;
        value = parsed;
        return true;
    }
    for (char character : digits) {
        if (character < '0' || character > '9') {
            if (character != '.') return false;
        }
    }
    value = std::strtod(digits.c_str(), nullptr);
    return true;
}

bool ReadTerm(Reader& reader, double& value) {
    if (!ReadAtom(reader, value)) return false;
    for (;;) {
        if (reader.Eat(u8"×")) {
            double right = 0.0;
            if (!ReadAtom(reader, right)) return false;
            value *= right;
        } else if (reader.Eat(u8"÷") || reader.Eat("/")) {
            // A fraction is a quotient written with a slash.
            double right = 0.0;
            if (!ReadAtom(reader, right) || right == 0.0) return false;
            value /= right;
        } else {
            return true;
        }
    }
}

bool ReadExpr(Reader& reader, double& value) {
    if (!ReadTerm(reader, value)) return false;
    for (;;) {
        if (reader.Eat("+")) {
            double right = 0.0;
            if (!ReadTerm(reader, right)) return false;
            value += right;
        } else if (reader.Eat(u8"−")) {
            double right = 0.0;
            if (!ReadTerm(reader, right)) return false;
            value -= right;
        } else {
            return true;
        }
    }
}

bool Evaluate(const std::string& text, double& value) {
    Reader reader{ text, 0 };
    if (!ReadExpr(reader, value)) return false;
    reader.Skip();
    return reader.at == text.size();
}

// Only what a question may be made of: numbers, the signs between them, and
// the few symbols that stand for an operation or a constant.
bool OnlyAllowedCharacters(const std::string& text) {
    static const char* const allowed[] = {
        u8"×", u8"÷", u8"−", u8"√", u8"π", u8"φ",
        u8"₀", u8"₁", u8"₂", u8"₃", u8"₄", u8"₅", u8"₆", u8"₇", u8"₈", u8"₉",
        u8"⁰", u8"¹", u8"²", u8"³", u8"⁴", u8"⁵", u8"⁶", u8"⁷", u8"⁸", u8"⁹"
    };
    for (std::size_t index = 0; index < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[index]);
        if (lead < 0x80) {
            const char character = static_cast<char>(lead);
            const bool fine = (character >= '0' && character <= '9') || (character >= 'A' && character <= 'F')
                || character == ' ' || character == '+' || character == '.' || character == '/'
                || character == '(' || character == ')' || character == 'e' || character == 'l'
                || character == 'o' || character == 'g' || character == 'n';
            if (!fine) return false;
            ++index;
            continue;
        }
        bool found = false;
        for (const char* symbol : allowed) {
            const std::size_t length = std::strlen(symbol);
            if (text.compare(index, length, symbol) == 0) {
                index += length;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

int CountSigns(const std::string& text) {
    int count = 0;
    for (const char* sign : { " + ", u8" − ", u8" × ", u8" ÷ " }) {
        for (std::size_t at = text.find(sign); at != std::string::npos; at = text.find(sign, at + 1)) ++count;
    }
    return count;
}

// ------------------------------------------------------------- The course ----

void TestOperations() {
    Check(smm::kOperationCount == 7, "运算应为七种");
    const int ids[] = { smm::kOpAddition, smm::kOpSubtraction, smm::kOpMultiplication, smm::kOpDivision,
        smm::kOpSquareRoot, smm::kOpLogarithm, smm::kOpRadix };
    for (int index = 0; index < smm::kOperationCount; ++index) {
        const smm::OperationInfo& info = smm::OperationAt(index);
        Check(info.id == ids[index], "运算顺序不对: " + std::to_string(info.id));
        Check(smm::IsOperation(info.id), "运算应被识别: " + std::to_string(info.id));
        Check(smm::OperationIndex(info.id) == index, "运算序号不对");
        Check(std::strlen(info.key) > 0 && std::strlen(smm::TopicTitle(info.id)) > 0, "运算应有名字和键");
        Check(info.firstLevel >= 1 && info.firstLevel <= smm::kMaxDifficulty, "运算起始难度应在 1..10");
    }
    Check(!smm::IsOperation(5) && !smm::IsOperation(7) && !smm::IsOperation(8) && !smm::IsOperation(9)
        && !smm::IsOperation(10), "退役的运算不应再被问到");
    Check(smm::OperationIndex(5) == -1 && smm::OperationIndex(140) == -1, "未知运算的序号应为 -1");
    // The five retired operations and the topics of the dropped subjects keep
    // their name for history.
    Check(std::string(smm::TopicTitle(5)) != std::string(smm::TopicTitle(999)), "退役运算应有名字");
    Check(std::string(smm::TopicTitle(140)).size() > 0 && std::string(smm::TopicKey(140)).size() > 0,
        "旧题型应有名字和键");
    Check(smm::TopicSubject(140) == smm::Subject::Physics, "旧题型应保留学科");
    Check(smm::TopicSubject(smm::kOpRadix) == smm::Subject::Arithmetic, "运算属于算术");
}

void TestCourse() {
    Check(smm::CourseAt(1).digits == 1 && smm::CourseAt(10).digits == 6, "课程表首尾位数");
    Check(smm::CourseAt(1).domain == 1 && smm::CourseAt(10).domain == smm::kMaxDomain, "课程表首尾数域");
    Check(smm::CourseAt(1).terms == 2 && smm::CourseAt(10).terms == 4, "课程表首尾项数");
    for (int level = 1; level <= smm::kMaxDifficulty; ++level) {
        const smm::Course& course = smm::CourseAt(level);
        Check(course.digits >= 1 && course.digits <= smm::kMaxDigits, "课程位数越界");
        Check(course.domain >= 1 && course.domain <= smm::kMaxDomain, "课程数域越界");
        Check(course.carryBias >= 0.0 && course.carryBias <= 1.0, "进位偏向越界");
        Check(course.terms >= 2 && course.terms <= smm::kMaxTerms, "课程项数越界");
        Check(smm::CarryBias(level) == course.carryBias, "进位偏向应来自课程表");
    }
    // Every knob left alone: the level is the difficulty.
    for (int level = 1; level <= smm::kMaxDifficulty; ++level) {
        Check(smm::EffectiveDifficulty(level, 0, 0, 0) == level, "全自动时难度应等于等级");
    }
    // Otherwise the knobs add up, and an automatic one counts for what the
    // course gives it at that level.
    Check(smm::EffectiveDifficulty(1, 1, 2, 1) == 1, "最小旋钮组合难度为 1");
    Check(smm::EffectiveDifficulty(1, 6, 6, 5) == smm::kMaxDifficulty, "最大旋钮组合难度封顶 10");
    Check(smm::EffectiveDifficulty(1, 3, 2, 1) == 3, "三位数是难度 3");
    Check(smm::EffectiveDifficulty(1, 1, 2, 3) == 3, "小数是难度 3");
    Check(smm::EffectiveDifficulty(1, 1, 4, 1) == 3, "四项是难度 3");
    for (int level = 1; level <= smm::kMaxDifficulty; ++level) {
        for (int digits = 0; digits <= smm::kMaxDigits; ++digits) {
            for (int terms = 0; terms <= smm::kMaxTerms; ++terms) {
                for (int domain = 0; domain <= smm::kMaxDomain; ++domain) {
                    const int difficulty = smm::EffectiveDifficulty(level, digits, terms, domain);
                    Check(difficulty >= 1 && difficulty <= smm::kMaxDifficulty, "有效难度越界");
                }
            }
        }
    }
}

// --------------------------------------------------------------- Questions ----

void TestQuestions() {
    std::mt19937 random(20240607);
    int generated = 0;
    for (int index = 0; index < smm::kOperationCount; ++index) {
        const int id = smm::OperationAt(index).id;
        for (int level = 1; level <= smm::kMaxDifficulty; ++level) {
            for (int terms = 0; terms <= smm::kMaxTerms; ++terms) {
                for (int domain = 0; domain <= smm::kMaxDomain; ++domain) {
                    for (int digits = 0; digits <= smm::kMaxDigits; ++digits) {
                        for (int round = 0; round < 3; ++round) {
                            smm::Question question;
                            smm::GenerateQuestion(id, 0, level, digits, terms, domain, random, question);
                            ++generated;
                            const std::string shown = question.Expression();
                            const std::string where = shown + " (op " + std::to_string(id) + ", level "
                                + std::to_string(level) + ", terms " + std::to_string(terms) + ", domain "
                                + std::to_string(domain) + ", digits " + std::to_string(digits) + ")";
                            Check(!shown.empty(), "题目不能为空: " + where);
                            Check(OnlyAllowedCharacters(shown), "题目只能由数字和运算符组成: " + where);
                            Check(question.topic == id, "题目的运算不对: " + where);
                            Check(question.difficulty >= 1 && question.difficulty <= smm::kMaxDifficulty,
                                "难度越界: " + where);
                            Check(question.digits >= 1 && question.digits <= smm::kMaxDigits, "位数越界: " + where);
                            Check(question.terms >= 2 && question.terms <= smm::kMaxTerms, "项数越界: " + where);
                            Check(question.domain >= 1 && question.domain <= smm::kMaxDomain, "数域越界: " + where);
                            Check(std::isfinite(question.answer) && std::fabs(question.answer) < 1e9,
                                "答案越界: " + where);
                            Check(smm::Accepts(question, question.answer), "正确答案应被接受: " + where);
                            if (question.exact) {
                                Check(IsWhole(question.answer), "整数答案必须是整数: " + where);
                                Check(!smm::Accepts(question, question.answer + 0.5), "整数答案不能有误差: " + where);
                            } else {
                                const double two = std::round(question.answer * 100.0) / 100.0;
                                Check(std::fabs(question.answer - two) <= 0.0045 + 1e-9,
                                    "非整数答案应离两位小数足够近: " + where);
                                Check(smm::Accepts(question, two), "两位小数的答案应被接受: " + where);
                                Check(!smm::Accepts(question, two + 0.01), "相邻的小数不应被接受: " + where);
                            }
                            if (question.answerBase != 0) {
                                const std::string typed = smm::DigitsInBase(std::llround(question.answer),
                                    question.answerBase);
                                double parsed = 0.0;
                                Check(smm::ParseInBase(typed.c_str(), question.answerBase, parsed)
                                    && parsed == question.answer, "进制答案应能按该进制读回: " + where);
                                Check(question.AnswerText() == typed, "进制答案的写法不对: " + where);
                                Check(typed.front() != '0', "进制答案不能有前导零: " + where);
                            } else {
                                Check(question.answerBase == 0, "只有进制题才用其他进制作答: " + where);
                            }
                            double expected = 0.0;
                            const bool understood = Evaluate(shown, expected);
                            Check(understood, "题目应能被读回: " + where);
                            if (understood) {
                                Check(std::fabs(expected - question.answer) <= 1e-6,
                                    "答案与题目不符: " + where + " = " + question.AnswerText() + "，读回 "
                                        + std::to_string(expected));
                            }
                        }
                    }
                }
            }
        }
    }
    Check(generated > 50000, "应生成足够多的题目");
}

// The three knobs mean what they say.
void TestKnobs() {
    std::mt19937 random(7);
    for (int digits = 1; digits <= smm::kMaxDigits; ++digits) {
        for (int round = 0; round < 40; ++round) {
            smm::Question question;
            smm::GenerateQuestion(smm::kOpAddition, 0, 1, digits, 2, 1, random, question);
            const std::string first = question.Expression().substr(0, question.Expression().find(' '));
            Check(first.size() == static_cast<std::size_t>(digits)
                && first.find_first_not_of("0123456789") == std::string::npos,
                "位数旋钮应决定首项位数: " + question.Expression());
        }
    }
    for (int terms = 2; terms <= smm::kMaxTerms; ++terms) {
        for (int index = 0; index < smm::kOperationCount; ++index) {
            const int id = smm::OperationAt(index).id;
            for (int round = 0; round < 20; ++round) {
                smm::Question question;
                smm::GenerateQuestion(id, 0, 5, 0, terms, 0, random, question);
                const int signs = CountSigns(question.Expression());
                Check(question.terms == terms, "项数旋钮应决定操作数个数: " + question.Expression());
                // A root, a logarithm or a number in another base is one
                // operand of its own, with no sign in front of it.
                Check(signs == terms - 1 || (signs == 0 && terms == 2),
                    "表达式应有项数减一个符号: " + question.Expression());
            }
        }
    }
    for (int index = 0; index < smm::kOperationCount; ++index) {
        const int id = smm::OperationAt(index).id;
        for (int round = 0; round < 60; ++round) {
            smm::Question question;
            smm::GenerateQuestion(id, 0, 10, 0, 0, 1, random, question);
            const std::string shown = question.Expression();
            Check(shown.find('.') == std::string::npos && shown.find('/') == std::string::npos
                && shown.find(u8"π") == std::string::npos && shown.find(u8"φ") == std::string::npos
                && shown.find(u8"(−") == std::string::npos,
                "自然数数域不应出现小数、分数、负数和常数: " + shown);
            Check(IsWhole(question.answer) && question.answer >= 0.0 && question.exact,
                "自然数数域的答案应是非负整数: " + shown);
        }
    }
    // A number field asked for is honoured whatever the level: constants at level 1.
    bool constants = false;
    for (int round = 0; round < 200 && !constants; ++round) {
        smm::Question question;
        smm::GenerateQuestion(smm::kOpAddition, 0, 1, 0, 2, smm::kMaxDomain, random, question);
        constants = question.Expression().find(u8"π") != std::string::npos
            || question.Expression().find("e") != std::string::npos
            || question.Expression().find(u8"√") != std::string::npos
            || question.Expression().find(u8"φ") != std::string::npos;
    }
    Check(constants, "手动数域应在低难度也出现常数");
    // A pool of one operation never mixes in another; a pool of two does.
    for (int round = 0; round < 100; ++round) {
        smm::Question question;
        smm::GenerateQuestion(smm::kOpMultiplication, 1 << 2, 6, 0, 4, 0, random, question);
        const std::string shown = question.Expression();
        Check(shown.find(u8"÷") == std::string::npos, "只练乘法时不应出现除法: " + shown);
        Check(shown.find(u8"√") == std::string::npos && shown.find("log") == std::string::npos,
            "只练乘法时不应出现开方和对数: " + shown);
    }
    bool mixed = false;
    for (int round = 0; round < 300 && !mixed; ++round) {
        smm::Question question;
        smm::GenerateQuestion(smm::kOpAddition, (1 << 0) | (1 << 2), 6, 0, 4, 0, random, question);
        mixed = question.Expression().find(u8"×") != std::string::npos;
    }
    Check(mixed, "同时练加法和乘法时应出现混合链");
}

void TestAnswers() {
    smm::Question question;
    question.answer = 12.0;
    question.exact = true;
    Check(smm::Accepts(question, 12.0) && !smm::Accepts(question, 12.01), "整数答案应完全相等");
    question.answer = -5.0;
    question.exact = true;
    Check(smm::Accepts(question, -5.0) && !smm::Accepts(question, 5.0), "负整数答案");
    question.answer = 3.5;
    question.exact = false;
    Check(smm::Accepts(question, 3.5) && smm::Accepts(question, 3.504) && !smm::Accepts(question, 3.51),
        "小数答案的容差");
    question.answer = std::sqrt(2.0);
    question.exact = false;
    Check(smm::Accepts(question, 1.41) && !smm::Accepts(question, 1.42), "无理数答案只接受四舍五入的两位小数");
    // What is typed in another base.
    question.answer = 11.0;
    question.exact = true;
    question.answerBase = 2;
    Check(question.AnswerText() == "1011" && question.HintText() == "1011", "二进制答案的写法");
    question.answerBase = 8;
    Check(question.AnswerText() == "13", "八进制答案的写法");
    question.answerBase = 0;
    question.answer = -12.0;
    question.exact = true;
    Check(question.AnswerText() == u8"−12", "负答案的写法");
    question.answer = 1.5;
    question.exact = false;
    Check(question.AnswerText() == "1.5" && question.HintText() == "1.50", "小数答案的写法");
    double value = 0.0;
    Check(smm::ParseInBase("1011", 2, value) && value == 11.0, "二进制读回");
    Check(smm::ParseInBase("157", 8, value) && value == 111.0, "八进制读回");
    Check(!smm::ParseInBase("12", 2, value) && !smm::ParseInBase("", 2, value) && !smm::ParseInBase("1.1", 2, value),
        "进制读回应拒绝不合法输入");
    Check(smm::DigitsInBase(255, 16) == "FF" && smm::DigitsInBase(0, 2) == "0", "进制写法");
}

void TestTimingAndXp() {
    smm::Question easy;
    easy.topic = smm::kOpAddition;
    easy.difficulty = 1;
    easy.terms = 2;
    smm::Question hard;
    hard.topic = smm::kOpRadix;
    hard.difficulty = 10;
    hard.terms = 4;
    Check(smm::FastLimit(easy) < smm::FastLimit(hard), "难题的快答时限应更长");
    Check(smm::FastLimit(easy) < smm::SteadyLimit(easy) && smm::FastLimit(hard) < smm::SteadyLimit(hard),
        "稳定时限应长于快答时限");
    Check(smm::XpForAnswer(easy, true, false, 1) == 4, "难度 1 的加法首次答对得 4");
    Check(smm::XpForAnswer(easy, true, true, 1) == 7, "快答加 3");
    Check(smm::XpForAnswer(easy, true, false, 3) == 6, "三连击加 2");
    Check(smm::XpForAnswer(easy, true, false, 30) == 14, "连击加成封顶 10");
    Check(smm::XpForAnswer(easy, false, true, 5) == 2, "重试答对减半");
    Check(smm::XpForAnswer(hard, true, false, 1) == 24, "难度 10 的进制题首次答对得 24");
    Check(smm::XpForAnswer(hard, false, false, 1) == 12, "重试答对减半");
}

// ---------------------------------------------------------------- Sessions ----

smm::TrainingSettings SettingsFor(int mask, int level) {
    smm::TrainingSettings settings;
    settings.operationMask = mask;
    settings.difficulty = level;
    settings.mode = smm::TrainingMode::Fixed;
    return settings;
}

void TestSession() {
    smm::TrainingSession session;
    session.Seed(11);
    session.Start(SettingsFor(1 << 2, 3)); // multiplication only
    Check(session.active() && !session.finished(), "会话应已开始");
    int expectedXp = 0;
    for (int round = 0; round < 40; ++round) {
        Check(session.currentQuestion().topic == smm::kOpMultiplication, "只练乘法时应只出乘法");
        const smm::AnswerResult result = session.SubmitAnswer(session.currentQuestion().answer, 1.0);
        Check(result.correct, "正确答案应判对");
        expectedXp += result.xpGained;
        session.Advance();
    }
    Check(session.answered() == 40 && session.correct() == 40 && session.streak() == 40, "计数");
    Check(session.xpEarned() == expectedXp && expectedXp > 0, "经验应按公式累计");
    Check(session.bestStreak() == 40, "最佳连击");

    // A wrong answer is a retry, not the end of the question.
    session.Seed(12);
    session.Start(SettingsFor(0, 4));
    const smm::Question first = session.currentQuestion();
    const smm::AnswerResult wrong = session.SubmitAnswer(first.answer + 1.0, 2.0);
    Check(!wrong.correct && wrong.xpGained == 0 && session.retries() == 1 && session.streak() == 0, "答错");
    session.Advance();
    Check(session.currentQuestion().Expression() == first.Expression(), "答错后题目应留在屏幕上");
    const smm::AnswerResult retry = session.SubmitAnswer(first.answer, 2.0);
    Check(retry.correct && retry.xpGained >= 2, "重试答对应有经验");
    session.Advance();
    Check(session.currentQuestion().Expression() != first.Expression(), "答对后应换题");
    Check(session.lastAttempt().firstTry == false && session.lastAttempt().retryCount == 1, "重试记录");
}

void TestSmartDifficulty() {
    smm::TrainingSession session;
    session.Seed(21);
    smm::TrainingSettings settings = SettingsFor(0, 1);
    settings.mode = smm::TrainingMode::Continuous;
    session.Start(settings);
    Check(session.Skill(smm::kOpAddition) == 1.0 && session.Skill(smm::kOpSquareRoot) == 4.0,
        "每种运算从自己的起始难度开始");
    // Fast, right answers raise it, and the questions follow.
    settings.operationMask = 1 << 0;
    session.Start(settings);
    const double before = session.Skill(smm::kOpAddition);
    for (int round = 0; round < 20; ++round) {
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer, 0.5);
        session.Advance();
    }
    const double after = session.Skill(smm::kOpAddition);
    Check(after > before + 1.0, "连续快答应提升能力值");
    Check(session.Skill(smm::kOpLogarithm) >= 6.0, "能力值不应低于起始难度");
    Check(std::abs(session.currentQuestion().difficulty - std::lround(after)) <= 1,
        "智能难度下题目难度应跟随能力值");
    // A wrong answer lowers it.
    settings.difficulty = 5;
    session.Start(settings);
    for (int round = 0; round < 10; ++round) {
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer + 3.0, 1.0);
        session.Advance();
        session.SubmitAnswer(question.answer, 1.0);
        session.Advance();
    }
    Check(session.Skill(smm::kOpAddition) < 4.5, "答错应降低能力值");
    // A fixed level leaves it alone.
    session.Seed(22);
    session.Start(SettingsFor(0, 6));
    for (int round = 0; round < 10; ++round) {
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer, 0.5);
        session.Advance();
    }
    Check(session.Skill(smm::kOpAddition) == 6.0, "固定难度下能力值不变");
    Check(session.currentQuestion().difficulty == 6, "固定难度下题目难度不变");
    // Skills are kept in range and follow the level.
    session.SetSkill(smm::kOpRadix, 3.0);
    Check(session.Skill(smm::kOpRadix) == 8.0, "能力值不应低于该运算的起始难度");
    session.SetSkill(smm::kOpAddition, 99.0);
    Check(session.Skill(smm::kOpAddition) == smm::kMaxDifficulty, "能力值封顶 10");
}

void TestReplayAndSkip() {
    smm::TrainingSession session;
    session.Seed(31);
    session.Start(SettingsFor(0, 5));
    const smm::Question missed = session.currentQuestion();
    session.SubmitAnswer(missed.answer + 2.0, 1.0);
    session.Advance();
    session.SubmitAnswer(missed.answer, 1.0);
    session.Advance();
    bool cameBack = false;
    for (int round = 0; round < 200 && !cameBack; ++round) {
        cameBack = session.IsReplay() && session.currentQuestion().Expression() == missed.Expression();
        if (cameBack) break;
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer, 1.0);
        session.Advance();
    }
    Check(cameBack, "答错的题应自己回来");
    // A question that was passed over is neither right nor wrong.
    session.Seed(32);
    session.Start(SettingsFor(0, 5));
    const std::string before = session.currentQuestion().Expression();
    const int answered = session.answered();
    Check(session.Skip() && session.skipped() == 1 && session.answered() == answered, "跳过不计分");
    Check(session.currentQuestion().Expression() != before, "跳过后应换题");
    // A change of what is practised brings a new question at once.
    session.SetOperationMask(1 << 5);
    session.Replace();
    Check(session.currentQuestion().topic == smm::kOpLogarithm, "只练对数时应只出对数");
    // Replay only brings back what is being practised.
    session.Seed(33);
    session.Start(SettingsFor(0, 5));
    smm::Question other;
    other.topic = smm::kOpRadix;
    other.prompt = "101₂";
    other.answer = 5.0;
    other.exact = true;
    other.answerBase = 2;
    session.OfferReplay(other);
    session.SetOperationMask(1 << 0);
    bool foreign = false;
    for (int round = 0; round < 200 && !foreign; ++round) {
        foreign = session.IsReplay();
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer, 1.0);
        session.Advance();
    }
    Check(!foreign, "不练的运算的错题不应回来");
}

void TestSummary() {
    smm::TrainingSession session;
    session.Seed(41);
    session.Start(SettingsFor(1 << 0, 2));
    for (int round = 0; round < 5; ++round) {
        const smm::Question question = session.currentQuestion();
        session.SubmitAnswer(question.answer, 1.0);
        session.Advance();
    }
    const smm::SessionSummary summary = session.Summary(12.5);
    Check(summary.answered == 5 && summary.correct == 5 && summary.bestStreak == 5, "小结计数");
    Check(summary.attempts.size() == 5 && summary.durationSeconds == 12.5, "小结明细");
    Check(summary.settings.operationMask == 1, "小结应带着设置");
}

// ---------------------------------------------------------------- Progress ----

void TestProgression() {
    Check(smm::XpForLevel(1) == 0, "一级从 0 经验开始");
    for (int level = 1; level < 200; ++level) {
        Check(smm::XpForLevel(level + 1) > smm::XpForLevel(level), "每级都应比上一级高");
        const smm::LevelInfo info = smm::GetLevelInfo(smm::XpForLevel(level + 1));
        Check(info.level == level + 1 && info.levelStartXp == smm::XpForLevel(level + 1), "等级换算");
        Check(info.Fraction() >= 0.0f && info.Fraction() <= 1.0f, "进度条比例");
    }
    Check(smm::GetLevelInfo(0).level == 1 && smm::GetLevelInfo(99).level == 1, "起步");
    Check(smm::GetLevelInfo(smm::XpForLevel(75)).level == 75, "高等级换算");
    // Titles change at every milestone and never run out.
    Check(smm::TitleStep(1) == 0 && smm::TitleStep(3) == 1, "称号阶梯");
    for (int level : { 1, 2, 5, 50, 999, 1000, 1100, 5000 }) {
        Check(!smm::EvolutionName(level).empty(), "每个等级都应有称号");
        Check(smm::NextTitleLevel(level) > level, "总有下一个称号");
    }
    Check(smm::TitleLevel(0) == 1 && smm::TitleCount() > 20, "称号表");
}

void TestHonors() {
    smm::HonorProgress progress;
    Check(!smm::HonorEarned(10, progress), "什么都没练时不应拿到全科生");
    progress.operationsSeen = (1 << smm::kOperationCount) - 1;
    Check(smm::HonorEarned(10, progress), "七种运算都练过应拿到全科生");
    progress.operationsSeen = (1 << smm::kOperationCount) - 2;
    Check(!smm::HonorEarned(10, progress), "差一种运算不应拿到全科生");
}

// ----------------------------------------------------------------- Database ----

void TestDatabase() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "simplemath_core_tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const std::string path = (root / "simplemath.db").string();

    smm::Database database;
    Check(database.Open(path, "测试者"), "数据库应能打开: " + database.LastError());
    smm::TrainingSettings settings = SettingsFor(1 << 6, 9);
    Check(database.BeginSession(settings), "会话应能开始");

    std::mt19937 random(5);
    smm::Question radix;
    smm::GenerateQuestion(smm::kOpRadix, 0, 9, 0, 0, 0, random, radix);
    smm::Attempt attempt;
    attempt.question = radix;
    attempt.givenAnswer = radix.answer;
    attempt.correct = true;
    attempt.firstTry = true;
    attempt.elapsedSeconds = 3.0;
    attempt.xpEarned = 20;
    attempt.eventId = 1;
    Check(database.SaveAttempt(attempt, 20, 1), "答案应能保存");

    smm::Question plain;
    smm::GenerateQuestion(smm::kOpAddition, 0, 3, 0, 0, 0, random, plain);
    attempt.question = plain;
    attempt.givenAnswer = plain.answer + 1.0;
    attempt.correct = false;
    attempt.firstTry = true;
    attempt.xpEarned = 0;
    attempt.eventId = 2;
    Check(database.SaveAttempt(attempt, 0, 0), "错题应能保存");

    const std::vector<smm::AttemptRecord> recent = database.LoadRecentAttempts(10);
    Check(recent.size() == 2, "应读回两条答案");
    if (recent.size() == 2) {
        const smm::AttemptRecord& latest = recent.front();
        Check(latest.question.topic == smm::kOpAddition && latest.question.prompt == plain.prompt,
            "最近一条应是刚保存的加法题");
        const smm::AttemptRecord& older = recent.back();
        Check(older.question.topic == smm::kOpRadix && older.question.answerBase == radix.answerBase,
            "进制题的作答进制应被保存");
        Check(older.question.terms == radix.terms, "题目的项数应被保存");
        Check(older.correct && older.question.answer == radix.answer, "进制题的答案应被保存");
    }
    const std::vector<smm::Question> review = database.LoadReviewQuestions(10);
    Check(review.size() == 1 && review.front().topic == smm::kOpAddition, "错题应能被读回重练");
    const smm::Statistics statistics = database.LoadStatistics();
    Check(statistics.totalAnswered == 2 && statistics.totalCorrect == 1, "统计");
    Check(!statistics.topics.empty(), "应有专项统计");
    Check(database.SetProfileSetting("ops", 1 << 4) && database.GetProfileSetting("ops", -1) == (1 << 4),
        "设置应按账号保存");
    database.Close();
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

// Prints a few questions of every operation: a quick look at what the trainer
// asks, without opening the window.
void DumpQuestions() {
    std::mt19937 random(12345);
    for (int index = 0; index < smm::kOperationCount; ++index) {
        const int id = smm::OperationAt(index).id;
        std::cout << smm::TopicKey(id) << std::endl;
        for (int level : { 1, 4, 7, 10 }) {
            for (int round = 0; round < 2; ++round) {
                smm::Question question;
                smm::GenerateQuestion(id, 0, level, 0, 0, 0, random, question);
                std::cout << "    L" << level << "  d" << question.difficulty << "  "
                    << question.Expression() << "  =  " << question.AnswerText() << std::endl;
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    smm::SetLanguage(smm::Language::Chinese);
    if (argc > 1 && std::string(argv[1]) == "dump") {
        DumpQuestions();
        return 0;
    }
    std::cerr << "-- TestOperations" << std::endl;
    TestOperations();
    std::cerr << "-- TestCourse" << std::endl;
    TestCourse();
    std::cerr << "-- TestQuestions" << std::endl;
    TestQuestions();
    std::cerr << "-- TestKnobs" << std::endl;
    TestKnobs();
    std::cerr << "-- TestAnswers" << std::endl;
    TestAnswers();
    std::cerr << "-- TestTimingAndXp" << std::endl;
    TestTimingAndXp();
    std::cerr << "-- TestSession" << std::endl;
    TestSession();
    std::cerr << "-- TestSmartDifficulty" << std::endl;
    TestSmartDifficulty();
    std::cerr << "-- TestReplayAndSkip" << std::endl;
    TestReplayAndSkip();
    std::cerr << "-- TestSummary" << std::endl;
    TestSummary();
    std::cerr << "-- TestProgression" << std::endl;
    TestProgression();
    std::cerr << "-- TestHonors" << std::endl;
    TestHonors();
    std::cerr << "-- TestDatabase" << std::endl;
    TestDatabase();
    std::cerr << "-- TestGlyphCoverage" << std::endl;
    TestGlyphCoverage();
    if (failures != 0) {
        std::cerr << failures << " 项核心测试失败\n";
        return 1;
    }
    std::cout << "全部核心测试通过：七种运算、三个旋钮、十级课程、经验与能力值、错题重练、统计与数据库。\n";
    return 0;
}
