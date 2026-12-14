#include "Topics.h"

#include "Training.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace smm {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEuler = 2.71828182845904523536;
constexpr double kPhi = 1.61803398874989484820;
// The largest value, in hundredths, that the exact arithmetic may reach: the
// same limit the answers have, and far below what a 64-bit counter holds.
constexpr long long kLimit = 100000000000LL;

const std::string kTimes = u8" × ";
const std::string kDivide = u8" ÷ ";
const std::string kMinus = u8" − ";
const std::string kPlus = u8" + ";

int Int(std::mt19937& random, int low, int high) {
    return std::uniform_int_distribution<int>(low, high)(random);
}

long long Int64(std::mt19937& random, long long low, long long high) {
    return std::uniform_int_distribution<long long>(low, high)(random);
}

bool Chance(std::mt19937& random, double probability) {
    return std::uniform_real_distribution<double>(0.0, 1.0)(random) < probability;
}

std::string Whole(long long value) {
    return std::to_string(value);
}

// Plain text for a number of hundredths: 12, 3.5, 0.25.
std::string Num(long long hundredths) {
    char text[64];
    std::snprintf(text, sizeof(text), "%lld.%02lld", hundredths / 100, std::llabs(hundredths % 100));
    std::string result = text;
    while (result.size() > 1 && result.back() == '0') result.pop_back();
    if (!result.empty() && result.back() == '.') result.pop_back();
    return result;
}

std::string Paren(const std::string& text) {
    return "(" + text + ")";
}

// A negative operand is written in brackets, so that it can never be read as
// a subtraction: (−5) × 3.
std::string Negative(const std::string& text) {
    return u8"(−" + text + ")";
}

// ---------------------------------------------------------------- Values ----
// A value is either a whole number of hundredths, which is exact, or a real
// number that is only known approximately (a root, pi). Nothing in between:
// an answer is either exact or it is a real number that rounds cleanly.

struct Val {
    bool rational = true;
    long long h = 0; // hundredths
    double d = 0.0;
};

Val Rational(long long hundredths) {
    Val value;
    value.h = hundredths;
    value.d = hundredths / 100.0;
    return value;
}

Val Real(double number) {
    Val value;
    value.rational = false;
    value.d = number;
    return value;
}

Val Negated(const Val& value) {
    Val result = value;
    result.h = -result.h;
    result.d = -result.d;
    return result;
}

// out = a (op) b. False when the result would not be a whole number of
// hundredths, or would be too large to be worth typing.
bool Combine(const Val& a, const Val& b, char op, Val& out) {
    if (op == '+' || op == '-') {
        if (a.rational && b.rational) {
            const long long h = op == '+' ? a.h + b.h : a.h - b.h;
            if (std::llabs(h) > kLimit) return false;
            out = Rational(h);
        } else {
            out = Real(op == '+' ? a.d + b.d : a.d - b.d);
        }
        return true;
    }
    if (op == '*') {
        if (a.rational && b.rational) {
            if (std::llabs(a.h) > (100 * kLimit) / std::max(1LL, std::llabs(b.h))) return false;
            const long long product = a.h * b.h; // ten-thousandths
            if (product % 100 != 0 || std::llabs(product / 100) > kLimit) return false;
            out = Rational(product / 100);
        } else {
            out = Real(a.d * b.d);
        }
        return true;
    }
    if (b.d == 0.0) return false;
    if (a.rational && b.rational) {
        const long long scaled = a.h * 100;
        if (scaled % b.h != 0 || std::llabs(scaled / b.h) > kLimit) return false;
        out = Rational(scaled / b.h);
    } else {
        out = Real(a.d / b.d);
    }
    return true;
}

std::string ValueText(const Val& value) {
    return value.h < 0 ? Negative(Num(-value.h)) : Num(value.h);
}

// -------------------------------------------------------------- Operands ----

struct Operand {
    Val value;
    std::string text;
};

// A number with exactly `digits` digits. Each digit is drawn from the top of
// the range with probability `bias`, which makes the arithmetic harder.
long long BiasedNumber(std::mt19937& random, int digits, double bias, int lowDigit) {
    long long value = 0;
    for (int position = 0; position < digits; ++position) {
        const int low = position == 0 ? std::max(1, lowDigit) : lowDigit;
        int digit = Int(random, low, 9);
        if (bias > 0.0 && Chance(random, bias)) digit = Int(random, std::max(low, 7), 9);
        value = value * 10 + digit;
    }
    return value;
}

// Two `digits`-digit numbers whose sum carries at each position with
// probability `bias`.
void BiasedPair(std::mt19937& random, int digits, double bias, long long& first, long long& second) {
    first = 0;
    second = 0;
    int carry = 0;
    long long place = 1;
    for (int position = 0; position < digits; ++position) {
        const int low = position == digits - 1 ? 1 : 0;
        int a = Int(random, low, 9);
        int b = Int(random, low, 9);
        if (Chance(random, bias)) {
            // A zero cannot start a carry, so it is redrawn when one is wanted.
            if (10 - carry - a > 9) a = Int(random, std::max(low, 1), 9);
            const int needed = 10 - carry - a; // smallest partner that produces a carry
            if (needed <= 9) b = Int(random, std::max(needed, low), 9);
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
void BiasedDifference(std::mt19937& random, int digits, double bias, long long& first, long long& second,
    long long& result) {
    second = 0;
    result = 0;
    int carry = 0;
    long long place = 1;
    for (int position = 0; position < digits; ++position) {
        const bool top = position == digits - 1;
        int b = top ? Int(random, 1, 8) : Int(random, 0, 9);
        int r = Int(random, top ? 1 : 0, 9);
        if (!top && Chance(random, bias)) {
            // A zero cannot start a borrow, so it is redrawn when one is wanted.
            if (10 - carry - b > 9) b = Int(random, 1, 9);
            const int needed = 10 - carry - b;
            if (needed <= 9) r = Int(random, needed, 9);
        }
        carry = (b + r + carry) / 10;
        if (top && carry > 0) {
            // Keep the minuend within `digits` digits: nothing carries out of the top position.
            b = Int(random, 1, 8 - carry);
            r = Int(random, 1, 9 - b - carry);
            carry = 0;
        }
        second += b * place;
        result += r * place;
        place *= 10;
    }
    first = second + result;
}

// The number field layers, from the plain to the exotic: naturals, integers
// with their signs, decimals, fractions, and constants that are not whole
// numbers of hundredths.
int PickLayer(std::mt19937& random, int top) {
    if (top <= 1) return 1;
    const auto weight = [top](int layer) { return layer == top ? 3 : (layer == top - 1 ? 2 : 1); };
    int total = 0;
    for (int layer = 1; layer <= top; ++layer) total += weight(layer);
    int ticket = Int(random, 1, total);
    for (int layer = top; layer >= 1; --layer) {
        ticket -= weight(layer);
        if (ticket <= 0) return layer;
    }
    return 1;
}

Operand Constant(std::mt19937& random) {
    struct Entry {
        const char* text;
        bool rational;
        long long h;
        double d;
    };
    static const Entry entries[] = {
        { u8"π", false, 0, kPi }, { "e", false, 0, kEuler }, { u8"φ", false, 0, kPhi },
        { u8"√2", false, 0, std::sqrt(2.0) }, { u8"√3", false, 0, std::sqrt(3.0) },
        { u8"√5", false, 0, std::sqrt(5.0) },
        { "9.8", true, 980, 9.8 }, { "3.6", true, 360, 3.6 }, { "2.54", true, 254, 2.54 },
        { "1.8", true, 180, 1.8 }, { "4.2", true, 420, 4.2 }, { "1.1", true, 110, 1.1 }
    };
    const Entry& entry = entries[Int(random, 0, 11)];
    return { entry.rational ? Rational(entry.h) : Real(entry.d), entry.text };
}

// One operand of `digits` digits from the layers up to `top`. A fraction is
// written in brackets where a product or a quotient could swallow it.
Operand DrawOperand(std::mt19937& random, int top, int digits, double bias, int lowDigit, bool parens) {
    switch (PickLayer(random, top)) {
    case 1: {
        const long long n = BiasedNumber(random, digits, bias, lowDigit);
        return { Rational(n * 100), Whole(n) };
    }
    case 2: {
        const long long n = BiasedNumber(random, digits, bias, lowDigit);
        return Chance(random, 0.5) ? Operand{ Rational(-n * 100), Negative(Whole(n)) }
                                   : Operand{ Rational(n * 100), Whole(n) };
    }
    case 3: {
        const long long whole = BiasedNumber(random, digits, bias, lowDigit);
        const int fraction = Chance(random, 0.4) ? Int(random, 1, 99) : Int(random, 1, 9) * 10;
        const long long h = whole * 100 + fraction;
        return { Rational(h), Num(h) };
    }
    case 4: {
        // Every denominator divides a hundred, so the value is exact.
        static const int denominators[] = { 2, 4, 5, 10, 20, 25, 50, 100 };
        const int denominator = denominators[Int(random, 0, 7)];
        const long long numerator = BiasedNumber(random, digits, bias, lowDigit);
        const std::string text = Whole(numerator) + "/" + Whole(denominator);
        return { Rational(numerator * 100 / denominator), parens ? Paren(text) : text };
    }
    default:
        return Constant(random);
    }
}

// A number of `length` digits in `base`, without a leading zero.
long long RandomInBase(std::mt19937& random, int base, int length) {
    long long value = 0;
    for (int index = 0; index < length; ++index) {
        value = value * base + Int(random, index == 0 ? 1 : 0, base - 1);
    }
    return value;
}

// Operands that carry an operation of their own: a root, a logarithm, or a
// number written in another base. Their value is always a whole number, so
// they can stand in for any operand of a chain.
Operand WrappedRoot(std::mt19937& random, int digits) {
    const long long n = BiasedNumber(random, std::clamp(digits, 1, 2), 0.0, 2);
    return { Rational(n * 100), u8"√" + Whole(n * n) };
}

Operand WrappedLog(std::mt19937& random) {
    const int base = Int(random, 2, 10);
    const int power = Int(random, 1, base <= 3 ? 3 : (base <= 6 ? 2 : 1));
    long long argument = 1;
    for (int index = 0; index < power; ++index) argument *= base;
    return { Rational(power * 100LL), "log" + Subscript(base) + " " + Whole(argument) };
}

Operand WrappedRadix(std::mt19937& random, int digits, int& base) {
    base = Chance(random, 0.6) ? 2 : 8;
    const int length = base == 2 ? std::clamp(std::max(digits, 3), 3, 6)
        : std::clamp(std::max(digits - 1, 2), 2, 3);
    const long long value = RandomInBase(random, base, length);
    return { Rational(value * 100), DigitsInBase(value, base) + Subscript(base) };
}

// ----------------------------------------------------------------- Plan ----

struct Plan {
    int level = 1;
    int difficulty = 1;
    int digits = 1;
    int terms = 2;
    int cap = 1; // the highest number field layer an operand may come from
    bool manualDomain = false;
    double bias = 0.0;
};

Plan MakePlan(int level, int digits, int terms, int domain) {
    const int clamped = std::clamp(level, 1, kMaxDifficulty);
    const Course& course = CourseAt(clamped);
    Plan plan;
    plan.level = clamped;
    plan.digits = digits > 0 ? std::clamp(digits, 1, kMaxDigits) : course.digits;
    plan.terms = terms > 0 ? std::clamp(terms, 2, kMaxTerms) : course.terms;
    plan.cap = domain > 0 ? std::clamp(domain, 1, kMaxDomain) : course.domain;
    plan.manualDomain = domain > 0;
    plan.difficulty = EffectiveDifficulty(level, digits, terms, domain);
    plan.bias = CarryBias(plan.difficulty);
    return plan;
}

// ---------------------------------------------------------------- Chain ----
// An expression as it is built: operands, the signs between them, and the
// value, worked out as the chain grows. Products and quotients bind tighter
// than sums and differences, and there are never brackets.

struct Chain {
    std::vector<std::string> parts;
    std::string operators;
    Val total = Rational(0); // the terms that are finished
    Val term = Rational(0);  // the product or quotient being built
    int sign = 1;            // whether the term is added or subtracted
    TextId note = T_Count;
    int answerBase = 0;      // 0 for decimal, otherwise the base the answer is typed in

    void Start(const Operand& first) {
        parts.clear();
        operators.clear();
        parts.push_back(first.text);
        total = Rational(0);
        term = first.value;
        sign = 1;
        note = T_Count;
        answerBase = 0;
    }

    bool Next(char op, const Operand& operand) {
        Val out;
        if (op == '*' || op == '/') {
            if (!Combine(term, operand.value, op, out)) return false;
            term = out;
        } else {
            if (!Combine(total, sign > 0 ? term : Negated(term), '+', out)) return false;
            total = out;
            sign = op == '-' ? -1 : 1;
            term = operand.value;
        }
        operators.push_back(op);
        parts.push_back(operand.text);
        return true;
    }

    Val Value() const {
        Val out;
        Combine(total, sign > 0 ? term : Negated(term), '+', out);
        return out;
    }

    std::string Text() const {
        std::string text = parts.front();
        for (std::size_t index = 0; index < operators.size() && index + 1 < parts.size(); ++index) {
            const char symbol = operators[index];
            text += symbol == '*' ? kTimes : (symbol == '/' ? kDivide : (symbol == '-' ? kMinus : kPlus));
            text += parts[index + 1];
        }
        return text;
    }
};

// --------------------------------------------------------------- Shapes ----
// A shape is one kind of question an operation can ask. It starts at a level
// of the course and works with some of the number field layers.

enum class Shape {
    Add, Subtract, Multiply, Divide,
    RootSquare, RootTenth, RootFraction, RootIrrational,
    LogPower, LogNegative, LogHalf, LogNatural,
    RadixBinaryToDecimal, RadixDecimalToBinary, RadixOctalToDecimal, RadixDecimalToOctal,
    RadixHexToDecimal, RadixPair, RadixAdd
};

struct Row {
    Shape shape;
    int operation;
    int start;
    int weight;
    int domains; // bit i: the shape works with layer i+1
};

const Row kRows[] = {
    { Shape::Add, kOpAddition, 1, 1, 0x1F },
    { Shape::Subtract, kOpSubtraction, 1, 1, 0x1F },
    { Shape::Multiply, kOpMultiplication, 2, 1, 0x1F },
    { Shape::Divide, kOpDivision, 2, 1, 0x1F },
    { Shape::RootSquare, kOpSquareRoot, 4, 3, 0x01 },
    { Shape::RootTenth, kOpSquareRoot, 7, 2, 0x04 },
    { Shape::RootFraction, kOpSquareRoot, 8, 2, 0x08 },
    { Shape::RootIrrational, kOpSquareRoot, 9, 2, 0x01 },
    { Shape::LogPower, kOpLogarithm, 6, 3, 0x01 },
    { Shape::LogNegative, kOpLogarithm, 9, 2, 0x0C },
    { Shape::LogHalf, kOpLogarithm, 9, 2, 0x01 },
    { Shape::LogNatural, kOpLogarithm, 10, 2, 0x10 },
    { Shape::RadixBinaryToDecimal, kOpRadix, 8, 3, 0x01 },
    { Shape::RadixDecimalToBinary, kOpRadix, 8, 2, 0x01 },
    { Shape::RadixOctalToDecimal, kOpRadix, 8, 2, 0x01 },
    { Shape::RadixDecimalToOctal, kOpRadix, 8, 2, 0x01 },
    { Shape::RadixHexToDecimal, kOpRadix, 9, 2, 0x01 },
    { Shape::RadixPair, kOpRadix, 9, 2, 0x01 },
    { Shape::RadixAdd, kOpRadix, 9, 2, 0x01 }
};

constexpr int kRowCount = static_cast<int>(sizeof(kRows) / sizeof(kRows[0]));

// The shape to ask at this level. Content is never locked: an operation that
// has nothing new at this level asks its easiest question.
const Row& PickRow(std::mt19937& random, const Plan& plan, int operationId) {
    const OperationInfo* info = FindOperation(operationId);
    const int floor = std::max(plan.difficulty, info ? info->firstLevel : 1);
    const int allowed = (1 << plan.cap) - 1;
    int total = 0;
    int easiest = -1;
    for (int index = 0; index < kRowCount; ++index) {
        const Row& row = kRows[index];
        if (row.operation != operationId) continue;
        if (easiest < 0 || row.start < kRows[easiest].start) easiest = index;
        if ((row.domains & allowed) == 0) continue;
        // A number field that was asked for is honoured whatever the level.
        if (!plan.manualDomain && row.start > floor) continue;
        total += row.weight;
    }
    if (total <= 0) return kRows[easiest < 0 ? 0 : easiest];
    int ticket = Int(random, 1, total);
    for (int index = 0; index < kRowCount; ++index) {
        const Row& row = kRows[index];
        if (row.operation != operationId || (row.domains & allowed) == 0) continue;
        if (!plan.manualDomain && row.start > floor) continue;
        ticket -= row.weight;
        if (ticket <= 0) return row;
    }
    return kRows[easiest < 0 ? 0 : easiest];
}

bool BuildAdd(std::mt19937& random, const Plan& plan, Chain& chain) {
    if (plan.cap == 1) {
        long long a = 0;
        long long b = 0;
        BiasedPair(random, plan.digits, plan.bias, a, b);
        chain.Start({ Rational(a * 100), Whole(a) });
        return chain.Next('+', { Rational(b * 100), Whole(b) });
    }
    const Operand a = DrawOperand(random, plan.cap, plan.digits, plan.bias, 1, false);
    const Operand b = DrawOperand(random, plan.cap, plan.digits, plan.bias, 1, false);
    chain.Start(a);
    return chain.Next('+', b);
}

bool BuildSubtract(std::mt19937& random, const Plan& plan, Chain& chain) {
    if (plan.cap == 1) {
        long long a = 0;
        long long b = 0;
        long long result = 0;
        BiasedDifference(random, plan.digits, plan.bias, a, b, result);
        chain.Start({ Rational(a * 100), Whole(a) });
        return chain.Next('-', { Rational(b * 100), Whole(b) });
    }
    const Operand a = DrawOperand(random, plan.cap, plan.digits, plan.bias, 1, false);
    const Operand b = DrawOperand(random, plan.cap, plan.digits, plan.bias, 1, false);
    chain.Start(a);
    return chain.Next('-', b);
}

bool BuildMultiply(std::mt19937& random, const Plan& plan, Chain& chain) {
    const int first = std::min(plan.digits, 3);
    const int second = std::max(1, std::min(plan.digits - 1, 2));
    for (int attempt = 0; attempt < 8; ++attempt) {
        const Operand a = DrawOperand(random, plan.cap, first, plan.bias, first == 1 ? 2 : 1, true);
        const Operand b = DrawOperand(random, plan.cap, second, plan.bias, second == 1 ? 2 : 1, true);
        chain.Start(a);
        if (chain.Next('*', b)) return true;
    }
    // Whole numbers always give a whole number.
    const long long a = BiasedNumber(random, first, plan.bias, first == 1 ? 2 : 1);
    const long long b = BiasedNumber(random, second, plan.bias, second == 1 ? 2 : 1);
    chain.Start({ Rational(a * 100), Whole(a) });
    return chain.Next('*', { Rational(b * 100), Whole(b) });
}

bool BuildDivide(std::mt19937& random, const Plan& plan, Chain& chain) {
    const int second = std::max(1, std::min(plan.digits - 1, 2));
    // A dividend that is not a plain number could not be written down.
    const int top = std::min(plan.cap, 4);
    for (int attempt = 0; attempt < 8; ++attempt) {
        const Operand divisor = DrawOperand(random, top, second, plan.bias, second == 1 ? 2 : 1, true);
        const Operand quotient = DrawOperand(random, top, plan.digits, plan.bias, 1, true);
        Val dividend;
        if (!Combine(divisor.value, quotient.value, '*', dividend) || !dividend.rational) continue;
        chain.Start({ dividend, ValueText(dividend) });
        if (chain.Next('/', divisor)) return true;
    }
    const long long divisor = BiasedNumber(random, second, plan.bias, second == 1 ? 2 : 1);
    const long long quotient = BiasedNumber(random, plan.digits, plan.bias, 1);
    chain.Start({ Rational(divisor * quotient * 100), Whole(divisor * quotient) });
    return chain.Next('/', { Rational(divisor * 100), Whole(divisor) });
}

bool BuildRootSquare(std::mt19937& random, const Plan& plan, Chain& chain) {
    // A radicand of the size asked for, which is a perfect square.
    const int size = std::min(plan.digits, 5);
    const long long low = std::max(2LL,
        static_cast<long long>(std::ceil(std::sqrt(std::pow(10.0, size - 1)) - 1e-9)));
    const long long high = static_cast<long long>(std::floor(std::sqrt(std::pow(10.0, size) - 1.0) + 1e-9));
    const long long n = Int64(random, low, high);
    chain.Start({ Rational(n * 100), u8"√" + Whole(n * n) });
    return true;
}

bool BuildRootTenth(std::mt19937& random, const Plan& plan, Chain& chain) {
    // The root of a square with one decimal: √2.25 = 1.5.
    const int m = Int(random, plan.digits >= 2 ? 10 : 1, 99);
    chain.Start({ Rational(m * 10LL), u8"√" + Num(static_cast<long long>(m) * m) });
    return true;
}

bool BuildRootFraction(std::mt19937& random, const Plan&, Chain& chain) {
    // The root of a square of a fraction: √(9/16) = 3/4.
    static const int denominators[] = { 2, 4, 5, 10, 20, 25 };
    const int b = denominators[Int(random, 0, 5)];
    int a = Int(random, 1, 12);
    if (a == b) a = a < 12 ? a + 1 : a - 1;
    const long long numerator = static_cast<long long>(a) * a;
    const long long denominator = static_cast<long long>(b) * b;
    chain.Start({ Rational(static_cast<long long>(a) * 100 / b),
        u8"√(" + Whole(numerator) + "/" + Whole(denominator) + ")" });
    return true;
}

bool BuildRootIrrational(std::mt19937& random, const Plan& plan, Chain& chain) {
    const int size = std::min(plan.digits, 3);
    long long n = BiasedNumber(random, size, plan.bias, 1);
    for (int attempt = 0; attempt < 8; ++attempt) {
        const long long root = static_cast<long long>(std::sqrt(static_cast<double>(n)));
        if (root * root != n) break;
        n = BiasedNumber(random, size, plan.bias, 1);
    }
    chain.Start({ Real(std::sqrt(static_cast<double>(n))), u8"√" + Whole(n) });
    return true;
}

bool BuildLogPower(std::mt19937& random, const Plan& plan, Chain& chain) {
    // log_b(b^k) = k, with an argument of the size asked for.
    const int size = std::min(plan.digits, 4);
    long long top = 1;
    for (int index = 0; index < size; ++index) top *= 10;
    std::vector<std::pair<int, int>> powers;
    std::vector<std::pair<int, int>> higher;
    for (int base = 2; base <= 10; ++base) {
        long long argument = base;
        for (int power = 1; argument < top; ++power) {
            (power >= 2 ? higher : powers).emplace_back(base, power);
            argument *= base;
        }
    }
    const std::vector<std::pair<int, int>>& pool = higher.empty() ? powers : higher;
    if (pool.empty()) {
        chain.Start({ Rational(100), "log" + Subscript(2) + " 2" });
        return true;
    }
    const std::pair<int, int>& pick = pool[Int(random, 0, static_cast<int>(pool.size()) - 1)];
    long long argument = 1;
    for (int index = 0; index < pick.second; ++index) argument *= pick.first;
    chain.Start({ Rational(pick.second * 100LL), "log" + Subscript(pick.first) + " " + Whole(argument) });
    return true;
}

bool BuildLogNegative(std::mt19937& random, const Plan&, Chain& chain) {
    // A power with a negative exponent, as a fraction or as a decimal.
    for (int attempt = 0; attempt < 12; ++attempt) {
        const int base = Int(random, 2, 10);
        const int power = Int(random, 1, base <= 4 ? 3 : (base <= 7 ? 2 : 1));
        long long argument = 1;
        for (int index = 0; index < power; ++index) argument *= base;
        if (argument > 1000) continue;
        const bool decimal = 100 % argument == 0 && Chance(random, 0.5);
        const std::string text = decimal ? Num(100 / argument) : Paren("1/" + Whole(argument));
        chain.Start({ Rational(-power * 100LL), "log" + Subscript(base) + " " + text });
        return true;
    }
    chain.Start({ Rational(-100), "log" + Subscript(2) + " " + Paren("1/2") });
    return true;
}

bool BuildLogHalf(std::mt19937& random, const Plan& plan, Chain& chain) {
    // A half: log of b^(2m+1) to the base b², or the root of it to the base b.
    const int size = std::min(plan.digits, 4);
    long long top = 1;
    for (int index = 0; index < size; ++index) top *= 10;
    std::vector<std::pair<int, int>> pairs; // base, m
    for (int base = 2; base <= 10; ++base) {
        long long argument = base;
        for (int m = 0; argument < top; ++m) {
            pairs.emplace_back(base, m);
            argument *= static_cast<long long>(base) * base;
        }
    }
    if (pairs.empty()) {
        chain.Start({ Rational(50), "log" + Subscript(4) + " 2" });
        return true;
    }
    const std::pair<int, int>& pick = pairs[Int(random, 0, static_cast<int>(pairs.size()) - 1)];
    long long argument = 1;
    for (int index = 0; index < 2 * pick.second + 1; ++index) argument *= pick.first;
    const std::string text = Chance(random, 0.5)
        ? "log" + Subscript(pick.first * pick.first) + " " + Whole(argument)
        : "log" + Subscript(pick.first) + u8" √" + Whole(argument);
    chain.Start({ Rational(pick.second * 100LL + 50), text });
    return true;
}

bool BuildLogNatural(std::mt19937& random, const Plan&, Chain& chain) {
    const int power = Int(random, 1, 9);
    chain.Start({ Rational(power * 100LL), "ln e" + Superscript(power) });
    return true;
}

bool BuildRadixToDecimal(std::mt19937& random, const Plan& plan, Chain& chain, int base) {
    const int length = base == 2 ? std::clamp(std::max(plan.digits, 4), 4, 10)
        : std::clamp(std::max(plan.digits - 1, 2), 2, 6);
    const long long value = RandomInBase(random, base, length);
    chain.Start({ Rational(value * 100), DigitsInBase(value, base) + Subscript(base) });
    chain.note = T_NoteToDecimal;
    return true;
}

bool BuildRadixFromDecimal(std::mt19937& random, const Plan& plan, Chain& chain, int base) {
    const int length = base == 2 ? std::clamp(plan.digits, 2, 3) : std::clamp(plan.digits, 2, 4);
    const long long value = BiasedNumber(random, length, plan.bias, 1);
    chain.Start({ Rational(value * 100), Whole(value) + Subscript(10) });
    chain.answerBase = base;
    chain.note = base == 2 ? T_NoteToBinary : T_NoteToOctal;
    return true;
}

bool BuildRadixHex(std::mt19937& random, const Plan& plan, Chain& chain) {
    const int length = std::clamp(std::max(plan.digits - 1, 2), 2, 4);
    const long long value = RandomInBase(random, 16, length);
    chain.Start({ Rational(value * 100), DigitsInBase(value, 16) + Subscript(16) });
    chain.note = T_NoteToDecimal;
    return true;
}

bool BuildRadixPair(std::mt19937& random, const Plan& plan, Chain& chain) {
    if (Chance(random, 0.5)) {
        const int length = std::clamp(std::max(plan.digits, 4), 4, 9);
        const long long value = RandomInBase(random, 2, length);
        chain.Start({ Rational(value * 100), DigitsInBase(value, 2) + Subscript(2) });
        chain.answerBase = 8;
        chain.note = T_NoteToOctal;
    } else {
        const int length = std::clamp(std::max(plan.digits - 1, 2), 2, 5);
        const long long value = RandomInBase(random, 8, length);
        chain.Start({ Rational(value * 100), DigitsInBase(value, 8) + Subscript(8) });
        chain.answerBase = 2;
        chain.note = T_NoteToBinary;
    }
    return true;
}

bool BuildRadixAdd(std::mt19937& random, const Plan& plan, Chain& chain) {
    const int base = Chance(random, 0.6) ? 2 : 8;
    const int length = base == 2 ? std::clamp(std::max(plan.digits, 4), 4, 9)
        : std::clamp(std::max(plan.digits - 1, 2), 2, 5);
    const long long a = RandomInBase(random, base, length);
    const long long b = RandomInBase(random, base, length);
    chain.Start({ Rational(a * 100), DigitsInBase(a, base) + Subscript(base) });
    chain.Next('+', { Rational(b * 100), DigitsInBase(b, base) + Subscript(base) });
    chain.answerBase = base;
    chain.note = T_NoteRadixAdd;
    return true;
}

bool BuildRow(std::mt19937& random, const Plan& plan, const Row& row, Chain& chain) {
    switch (row.shape) {
    case Shape::Add: return BuildAdd(random, plan, chain);
    case Shape::Subtract: return BuildSubtract(random, plan, chain);
    case Shape::Multiply: return BuildMultiply(random, plan, chain);
    case Shape::Divide: return BuildDivide(random, plan, chain);
    case Shape::RootSquare: return BuildRootSquare(random, plan, chain);
    case Shape::RootTenth: return BuildRootTenth(random, plan, chain);
    case Shape::RootFraction: return BuildRootFraction(random, plan, chain);
    case Shape::RootIrrational: return BuildRootIrrational(random, plan, chain);
    case Shape::LogPower: return BuildLogPower(random, plan, chain);
    case Shape::LogNegative: return BuildLogNegative(random, plan, chain);
    case Shape::LogHalf: return BuildLogHalf(random, plan, chain);
    case Shape::LogNatural: return BuildLogNatural(random, plan, chain);
    case Shape::RadixBinaryToDecimal: return BuildRadixToDecimal(random, plan, chain, 2);
    case Shape::RadixDecimalToBinary: return BuildRadixFromDecimal(random, plan, chain, 2);
    case Shape::RadixOctalToDecimal: return BuildRadixToDecimal(random, plan, chain, 8);
    case Shape::RadixDecimalToOctal: return BuildRadixFromDecimal(random, plan, chain, 8);
    case Shape::RadixHexToDecimal: return BuildRadixHex(random, plan, chain);
    case Shape::RadixPair: return BuildRadixPair(random, plan, chain);
    case Shape::RadixAdd: return BuildRadixAdd(random, plan, chain);
    }
    return false;
}

// --------------------------------------------------------------- Chains ----

// The digits of operand `index` of a chain of `count` operands. `before` is
// the sign in front of it, `mainOp` the operation the chain is about.
int ChainDigits(const Plan& plan, int count, int index, char before, int mainOp) {
    const int size = plan.digits;
    const int plain = std::max(1, size - (count > 3 ? 1 : 0));
    if (index == 0) {
        // Long products are nobody's idea of mental arithmetic: the first
        // factor carries the size, the rest stay short.
        if (mainOp != kOpMultiplication) return plain;
        return count >= 6 ? std::min(size, 2) : std::min(size, 3);
    }
    if (before == '*') {
        if (count >= 6 || (count >= 4 && index >= 2)) return 1;
        return std::max(1, std::min(size - 1, 2));
    }
    return plain;
}

// A divisor that leaves a whole number of hundredths, and a whole number
// where nothing but natural numbers are used.
bool PickDivisor(std::mt19937& random, const Val& term, bool naturals, Operand& out) {
    if (!term.rational || term.h == 0) {
        const long long d = Int(random, 2, 99);
        out = { Rational(d * 100), Whole(d) };
        return true;
    }
    std::vector<int> candidates;
    for (int d = 2; d <= 99; ++d) {
        if (term.h % d != 0) continue;
        if (naturals && (term.h / d) % 100 != 0) continue;
        candidates.push_back(d);
    }
    if (candidates.empty()) return false;
    const int d = candidates[Int(random, 0, static_cast<int>(candidates.size()) - 1)];
    out = { Rational(d * 100), Whole(d) };
    return true;
}

Operand WrappedOperand(std::mt19937& random, const Plan& plan, bool root, bool log, bool radix,
    bool& radixUsed) {
    int options[3];
    int count = 0;
    if (root) options[count++] = 0;
    if (log) options[count++] = 1;
    if (radix && !radixUsed) options[count++] = 2;
    // Every wrapped form has been used up: a plain operand takes its place.
    if (count == 0) return DrawOperand(random, plan.cap, plan.digits, plan.bias, 1, true);
    const int pick = options[Int(random, 0, count - 1)];
    if (pick == 0) return WrappedRoot(random, plan.digits);
    if (pick == 1) return WrappedLog(random);
    radixUsed = true;
    int base = 2;
    return WrappedRadix(random, plan.digits, base);
}

// A chain of sums, differences, products and quotients. What else is being
// practised decides whether the signs are mixed and whether an operand is
// itself a root, a logarithm or a number in another base.
bool BuildArithmeticChain(std::mt19937& random, const Plan& plan, int mainOp, int mask, int count,
    Chain& chain) {
    int chainOps = 0; // bit 0: +, 1: -, 2: *, 3: /
    bool wrapRoot = false;
    bool wrapLog = false;
    bool wrapRadix = false;
    for (int index = 0; index < kOperationCount; ++index) {
        if (mask != 0 && (mask & (1 << index)) == 0) continue;
        switch (OperationAt(index).id) {
        case kOpAddition: chainOps |= 1; break;
        case kOpSubtraction: chainOps |= 2; break;
        case kOpMultiplication: chainOps |= 4; break;
        case kOpDivision: chainOps |= 8; break;
        case kOpSquareRoot: wrapRoot = true; break;
        case kOpLogarithm: wrapLog = true; break;
        case kOpRadix: wrapRadix = true; break;
        default: break;
        }
    }
    const char mainSymbol = mainOp == kOpSubtraction ? '-' : (mainOp == kOpMultiplication ? '*'
        : (mainOp == kOpDivision ? '/' : '+'));
    chainOps |= mainSymbol == '+' ? 1 : (mainSymbol == '-' ? 2 : (mainSymbol == '*' ? 4 : 8));
    int kinds = 0;
    for (int bit = 0; bit < 4; ++bit) kinds += (chainOps >> bit) & 1;
    const bool mixed = kinds >= 2 && Chance(random, 0.45);
    const bool naturals = plan.cap == 1;
    const bool mayWrap = wrapRoot || wrapLog || wrapRadix;
    bool radixUsed = false;

    const auto pickOperator = [&]() {
        if (!mixed) return mainSymbol;
        // Products and quotients come first; sums fill the rest.
        const bool heavy = (chainOps & 12) != 0 && ((chainOps & 3) == 0 || Chance(random, 0.6));
        if (heavy) {
            const bool both = (chainOps & 4) != 0 && (chainOps & 8) != 0;
            return (both && Chance(random, 0.5)) || (chainOps & 4) == 0 ? '/' : '*';
        }
        const bool both = (chainOps & 1) != 0 && (chainOps & 2) != 0;
        return (both && Chance(random, 0.5)) || (chainOps & 1) == 0 ? '-' : '+';
    };

    for (int index = 0; index < count; ++index) {
        const char op = index == 0 ? mainSymbol : pickOperator();
        const int digits = ChainDigits(plan, count, index, op, mainOp);
        const bool scale = op == '*' || op == '/';
        const int lowDigit = scale && digits == 1 ? 2 : 1;
        bool placed = false;
        for (int attempt = 0; attempt < 6 && !placed; ++attempt) {
            Operand operand;
            if (index > 0 && op == '/') {
                if (!PickDivisor(random, chain.term, naturals, operand)) break;
            } else if (index > 0 && mayWrap && Chance(random, 0.25)) {
                operand = WrappedOperand(random, plan, wrapRoot, wrapLog, wrapRadix, radixUsed);
            } else {
                operand = DrawOperand(random, plan.cap, digits, plan.bias, lowDigit, true);
            }
            if (index == 0) {
                chain.Start(operand);
                placed = true;
            } else {
                placed = chain.Next(op, operand);
            }
        }
        if (placed) continue;
        if (index == 0) return false;
        // No operand keeps this sign exact: a sum or a difference always does.
        const Operand operand = DrawOperand(random, plan.cap, digits, plan.bias, 1, true);
        if (!chain.Next(mainSymbol == '-' ? '-' : '+', operand)) return false;
    }
    return true;
}

// A chain whose every operand is itself a root, a logarithm or a number in
// another base.
bool BuildWrappedChain(std::mt19937& random, const Plan& plan, int mainOp, int count, Chain& chain) {
    if (mainOp == kOpRadix) {
        if (plan.difficulty >= 9) {
            // One base throughout, and the answer is written in it.
            const int base = Chance(random, 0.6) ? 2 : 8;
            const int length = base == 2 ? std::clamp(std::max(plan.digits, 3), 3, 8)
                : std::clamp(std::max(plan.digits - 1, 2), 2, 4);
            for (int index = 0; index < count; ++index) {
                const long long value = RandomInBase(random, base, length);
                const Operand operand{ Rational(value * 100), DigitsInBase(value, base) + Subscript(base) };
                if (index == 0) {
                    chain.Start(operand);
                } else if (!chain.Next('+', operand)) {
                    return false;
                }
            }
            chain.answerBase = base;
            chain.note = T_NoteRadixAdd;
            return true;
        }
        // A number in another base, then plain numbers; the answer is decimal.
        int base = 2;
        chain.Start(WrappedRadix(random, plan.digits, base));
        chain.note = T_NoteToDecimal;
        for (int index = 1; index < count; ++index) {
            const Operand operand = DrawOperand(random, 1, std::max(1, plan.digits - 1), plan.bias, 1, true);
            if (!chain.Next('+', operand)) return false;
        }
        return true;
    }
    for (int index = 0; index < count; ++index) {
        const bool root = mainOp == kOpSquareRoot ? !Chance(random, 0.3) : Chance(random, 0.3);
        const Operand operand = root ? WrappedRoot(random, plan.digits) : WrappedLog(random);
        if (index == 0) {
            chain.Start(operand);
        } else if (!chain.Next(Chance(random, 0.2) ? '*' : '+', operand)) {
            return false;
        }
    }
    return true;
}

// Turns the value of a chain into the answer of the question. False when
// the answer would be one nobody can type: not a whole number of hundredths
// and not close to one either.
bool Finish(Question& question, const Val& value, bool naturals) {
    if (!std::isfinite(value.d) || std::fabs(value.d) >= 1e9) return false;
    if (value.rational) {
        if (std::llabs(value.h) > kLimit) return false;
        if (naturals && value.h < 0) return false;
        question.answer = value.h / 100.0;
        question.exact = value.h % 100 == 0;
        return true;
    }
    const double whole = std::round(value.d);
    if (std::fabs(value.d - whole) < 1e-9) {
        question.answer = whole;
        question.exact = true;
        return true;
    }
    // A real answer is typed with two decimals: only a value that is close
    // to one is asked, so that exactly one of them is right.
    const double two = std::round(value.d * 100.0) / 100.0;
    if (std::fabs(value.d - two) > 0.0045) return false;
    question.answer = value.d;
    question.exact = false;
    return true;
}

// A question that cannot fail, for the rare case that forty tries were not
// enough.
void BuildFallback(std::mt19937& random, const Plan& plan, int operationId, Chain& chain) {
    if (operationId == kOpSquareRoot) {
        const long long n = Int64(random, 2, 9);
        chain.Start({ Rational(n * 100), u8"√" + Whole(n * n) });
    } else if (operationId == kOpLogarithm) {
        chain.Start({ Rational(200), "log" + Subscript(2) + " 4" });
    } else if (operationId == kOpRadix) {
        const long long value = RandomInBase(random, 2, 4);
        chain.Start({ Rational(value * 100), DigitsInBase(value, 2) + Subscript(2) });
        chain.note = T_NoteToDecimal;
    } else {
        const long long a = BiasedNumber(random, plan.digits, 0.0, 1);
        const long long b = BiasedNumber(random, plan.digits, 0.0, 1);
        chain.Start({ Rational(a * 100), Whole(a) });
        chain.Next('+', { Rational(b * 100), Whole(b) });
    }
}

// --------------------------------------------------------------- Tables ----

const OperationInfo kOperations[kOperationCount] = {
    { kOpAddition, "addition", T_Addition, 1, 0, 0.0 },
    { kOpSubtraction, "subtraction", T_Subtraction, 1, 0, 0.0 },
    { kOpMultiplication, "multiplication", T_Multiplication, 2, 1, 0.5 },
    { kOpDivision, "division", T_Division, 2, 1, 0.5 },
    { kOpSquareRoot, "square_root", T_SquareRoot, 4, 2, 0.5 },
    { kOpLogarithm, "logarithm", T_Logarithm, 6, 2, 1.0 },
    { kOpRadix, "radix", T_Radix, 8, 2, 1.5 }
};

const Course kCourse[kMaxDifficulty + 1] = {
    { 1, 1, 0.0, 2 }, // 0 is never asked at; it keeps the index the level
    { 1, 1, 0.0, 2 },
    { 2, 1, 0.0, 2 },
    { 2, 1, 0.35, 2 },
    { 3, 1, 0.35, 2 },
    { 3, 2, 0.5, 2 },
    { 4, 2, 0.5, 2 },
    { 3, 3, 0.6, 3 },
    { 3, 4, 0.7, 3 },
    { 5, 4, 0.85, 3 },
    { 6, 5, 1.0, 4 }
};

// The topics of the subjects that were dropped. They are never asked again;
// they are here so that history can still name them.
struct LegacyTopic {
    int id;
    Subject subject;
    const char* key;
    TextId title;
};

const LegacyTopic kLegacy[] = {
    { 100, Subject::Units, "time_h_min", T_TopicTimeHMin },
    { 101, Subject::Units, "time_min_h", T_TopicTimeMinH },
    { 102, Subject::Units, "time_h_s", T_TopicTimeHS },
    { 103, Subject::Units, "km_m", T_TopicKmM },
    { 104, Subject::Units, "cm_m", T_TopicCmM },
    { 105, Subject::Units, "inch_cm", T_TopicInchCm },
    { 106, Subject::Units, "kg_g", T_TopicKgG },
    { 107, Subject::Units, "l_ml", T_TopicLMl },
    { 108, Subject::Units, "c_f", T_TopicCelsiusFahrenheit },
    { 109, Subject::Units, "f_c", T_TopicFahrenheitCelsius },
    { 110, Subject::Units, "kmh_ms", T_TopicKmhMs },
    { 111, Subject::Units, "ms_kmh", T_TopicMsKmh },
    { 112, Subject::Units, "min_s", T_TopicMinS },
    { 113, Subject::Units, "g_kg", T_TopicGKg },
    { 114, Subject::Units, "m2_cm2", T_TopicM2Cm2 },
    { 115, Subject::Units, "cm3_l", T_TopicCm3L },
    { 116, Subject::Units, "hectare_m2", T_TopicHectareM2 },
    { 117, Subject::Units, "jin_g", T_TopicJinG },
    { 120, Subject::Geometry, "rect_area", T_TopicRectArea },
    { 121, Subject::Geometry, "triangle_area", T_TopicTriangleArea },
    { 122, Subject::Geometry, "circle_area", T_TopicCircleArea },
    { 123, Subject::Geometry, "circumference", T_TopicCircumference },
    { 124, Subject::Geometry, "box_volume", T_TopicBoxVolume },
    { 125, Subject::Geometry, "cylinder_volume", T_TopicCylinderVolume },
    { 126, Subject::Geometry, "pythagoras", T_TopicPythagoras },
    { 127, Subject::Geometry, "perimeter", T_TopicPerimeter },
    { 128, Subject::Geometry, "cube_surface", T_TopicCubeSurface },
    { 129, Subject::Geometry, "trapezoid_area", T_TopicTrapezoidArea },
    { 130, Subject::Geometry, "polygon_angles", T_TopicPolygonAngles },
    { 131, Subject::Geometry, "sphere_surface", T_TopicSphereSurface },
    { 132, Subject::Geometry, "cone_volume", T_TopicConeVolume },
    { 133, Subject::Geometry, "sphere_volume", T_TopicSphereVolume },
    { 140, Subject::Physics, "sci_notation", T_TopicSciNotation },
    { 141, Subject::Physics, "kinetic", T_TopicKinetic },
    { 142, Subject::Physics, "density", T_TopicDensity },
    { 143, Subject::Physics, "speed", T_TopicSpeed },
    { 144, Subject::Physics, "distance", T_TopicDistance },
    { 145, Subject::Physics, "power", T_TopicPower },
    { 146, Subject::Physics, "pressure", T_TopicPressure },
    { 147, Subject::Physics, "gravity", T_TopicGravity },
    { 148, Subject::Physics, "frequency", T_TopicFrequency },
    { 149, Subject::Physics, "work", T_TopicWork },
    { 150, Subject::Physics, "momentum", T_TopicMomentum },
    { 151, Subject::Physics, "wave_speed", T_TopicWaveSpeed },
    { 152, Subject::Physics, "period", T_TopicPeriod },
    { 160, Subject::Circuits, "ohm_current", T_TopicOhmCurrent },
    { 161, Subject::Circuits, "ohm_voltage", T_TopicOhmVoltage },
    { 162, Subject::Circuits, "electric_power", T_TopicElectricPower },
    { 163, Subject::Circuits, "power_i2r", T_TopicPowerI2R },
    { 164, Subject::Circuits, "series", T_TopicSeries },
    { 165, Subject::Circuits, "parallel", T_TopicParallel },
    { 166, Subject::Circuits, "divider", T_TopicDivider },
    { 167, Subject::Circuits, "energy", T_TopicEnergy },
    { 168, Subject::Circuits, "charge", T_TopicCharge },
    { 169, Subject::Circuits, "transformer", T_TopicTransformer },
    { 170, Subject::Circuits, "capacitor_energy", T_TopicCapacitorEnergy },
    { 171, Subject::Circuits, "battery", T_TopicBattery },
    { 180, Subject::Chemistry, "molar_mass", T_TopicMolarMass },
    { 181, Subject::Chemistry, "mole", T_TopicMole },
    { 182, Subject::Chemistry, "mass_fraction", T_TopicMassFraction },
    { 183, Subject::Chemistry, "dilution", T_TopicDilution },
    { 184, Subject::Chemistry, "concentration", T_TopicConcentration },
    { 185, Subject::Chemistry, "yield", T_TopicYield },
    { 186, Subject::Chemistry, "gas_volume", T_TopicGasVolume },
    { 187, Subject::Chemistry, "titration", T_TopicTitration },
    { 188, Subject::Chemistry, "half_life", T_TopicHalfLife },
    { 189, Subject::Chemistry, "heat", T_TopicHeat },
    { 200, Subject::Biology, "dilution_factor", T_TopicDilutionFactor },
    { 201, Subject::Biology, "cell_count", T_TopicCellCount },
    { 202, Subject::Biology, "proportion", T_TopicProportion },
    { 203, Subject::Biology, "doubling", T_TopicDoubling },
    { 204, Subject::Biology, "bio_concentration", T_TopicBioConcentration },
    { 205, Subject::Biology, "bmi", T_TopicBmi },
    { 206, Subject::Biology, "genotype_count", T_TopicGenotypeCount },
    { 207, Subject::Biology, "growth_rate", T_TopicGrowthRate },
    { 208, Subject::Biology, "cardiac_output", T_TopicCardiacOutput },
    { 209, Subject::Biology, "mendel", T_TopicMendel },
    { 220, Subject::Finance, "discount", T_TopicDiscount },
    { 221, Subject::Finance, "tax", T_TopicTax },
    { 222, Subject::Finance, "interest", T_TopicInterest },
    { 223, Subject::Finance, "exchange", T_TopicExchange },
    { 224, Subject::Finance, "change_rate", T_TopicChangeRate },
    { 225, Subject::Finance, "unit_price", T_TopicUnitPrice },
    { 226, Subject::Finance, "profit_margin", T_TopicProfitMargin },
    { 227, Subject::Finance, "markup", T_TopicMarkup },
    { 228, Subject::Finance, "installment", T_TopicInstallment },
    { 229, Subject::Finance, "tip", T_TopicTip },
    { 230, Subject::Finance, "compound", T_TopicCompound },
    { 240, Subject::Computing, "binary", T_TopicBinary },
    { 241, Subject::Computing, "hex", T_TopicHex },
    { 242, Subject::Computing, "power_of_two", T_TopicPowerOfTwo },
    { 243, Subject::Computing, "storage", T_TopicStorage },
    { 244, Subject::Computing, "bitwise", T_TopicBitwise },
    { 245, Subject::Computing, "bandwidth", T_TopicBandwidth },
    { 246, Subject::Computing, "octal", T_TopicOctal },
    { 247, Subject::Computing, "subnet_hosts", T_TopicSubnetHosts },
    { 248, Subject::Computing, "transfer_time", T_TopicTransferTime },
    { 249, Subject::Computing, "image_size", T_TopicImageSize },
    { 260, Subject::Statistics, "mean", T_TopicMean },
    { 261, Subject::Statistics, "median", T_TopicMedian },
    { 262, Subject::Statistics, "range", T_TopicRange },
    { 263, Subject::Statistics, "mode", T_TopicMode },
    { 264, Subject::Statistics, "probability", T_TopicProbability },
    { 265, Subject::Statistics, "permutation", T_TopicPermutation },
    { 266, Subject::Statistics, "combination", T_TopicCombination },
    { 267, Subject::Statistics, "weighted_mean", T_TopicWeightedMean },
    { 268, Subject::Statistics, "expected_value", T_TopicExpectedValue },
    { 269, Subject::Statistics, "rule_of_three", T_TopicRuleOfThree },
};

constexpr int kLegacyCount = static_cast<int>(sizeof(kLegacy) / sizeof(kLegacy[0]));

const TextId kSubjectNames[] = {
    T_SubjectMixed, T_SubjectArithmetic, T_SubjectUnits, T_SubjectGeometry, T_SubjectPhysics,
    T_SubjectCircuits, T_SubjectChemistry, T_SubjectBiology, T_SubjectFinance, T_SubjectComputing,
    T_SubjectStatistics
};

const char* const kSubjectKeys[] = {
    "mixed", "arithmetic", "units", "geometry", "physics", "circuits", "chemistry", "biology",
    "finance", "computing", "statistics"
};

const LegacyTopic* FindLegacy(int id) {
    for (int index = 0; index < kLegacyCount; ++index) {
        if (kLegacy[index].id == id) return &kLegacy[index];
    }
    return nullptr;
}

// The operations that were retired: their name and key, for history.
const char* RetiredTitle(int id) {
    switch (id) {
    case 5: return Text(T_Square);
    case 7: return Text(T_Percentage);
    case 8: return Text(T_Sequence);
    case 9: return Text(T_Circle);
    case 10: return Text(T_Cube);
    default: return nullptr;
    }
}

const char* RetiredKey(int id) {
    switch (id) {
    case 5: return "square";
    case 7: return "percentage";
    case 8: return "sequence";
    case 9: return "circle";
    case 10: return "cube";
    default: return nullptr;
    }
}

} // namespace

std::string DigitsInBase(long long value, int base) {
    if (value <= 0) return "0";
    std::string digits;
    while (value > 0) {
        const int digit = static_cast<int>(value % base);
        digits.insert(digits.begin(), static_cast<char>(digit < 10 ? '0' + digit : 'A' + digit - 10));
        value /= base;
    }
    return digits;
}

bool ParseInBase(const char* text, int base, double& value) {
    if (text == nullptr || *text == '\0') return false;
    long long result = 0;
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        int digit = *cursor - '0';
        if (digit > 9) {
            // Letters stand for the digits above nine, as in hexadecimal.
            digit = (*cursor >= 'A' && *cursor <= 'F') ? *cursor - 'A' + 10
                : ((*cursor >= 'a' && *cursor <= 'f') ? *cursor - 'a' + 10 : -1);
        }
        if (digit < 0 || digit >= base) return false;
        result = result * base + digit;
        if (result > kLimit) return false;
    }
    value = static_cast<double>(result);
    return true;
}

std::string Superscript(int value) {
    static const char* const digits[] = {
        u8"⁰", u8"¹", u8"²", u8"³", u8"⁴", u8"⁵", u8"⁶", u8"⁷", u8"⁸", u8"⁹"
    };
    std::string text;
    if (value < 0) {
        text = u8"⁻";
        value = -value;
    }
    for (char character : std::to_string(value)) text += digits[character - '0'];
    return text;
}

std::string Subscript(int value) {
    static const char* const digits[] = {
        u8"₀", u8"₁", u8"₂", u8"₃", u8"₄", u8"₅", u8"₆", u8"₇", u8"₈", u8"₉"
    };
    std::string text;
    if (value < 0) value = -value;
    for (char character : std::to_string(value)) text += digits[character - '0'];
    return text;
}

const OperationInfo& OperationAt(int index) {
    return kOperations[std::clamp(index, 0, kOperationCount - 1)];
}

const OperationInfo* FindOperation(int id) {
    for (const OperationInfo& info : kOperations) {
        if (info.id == id) return &info;
    }
    return nullptr;
}

bool IsOperation(int id) {
    return FindOperation(id) != nullptr;
}

int OperationIndex(int id) {
    for (int index = 0; index < kOperationCount; ++index) {
        if (kOperations[index].id == id) return index;
    }
    return -1;
}

const char* SubjectName(Subject subject) {
    return Text(kSubjectNames[std::clamp(static_cast<int>(subject), 0, kSubjectCount)]);
}

const char* SubjectKey(Subject subject) {
    return kSubjectKeys[std::clamp(static_cast<int>(subject), 0, kSubjectCount)];
}

const char* TopicTitle(int id) {
    if (const OperationInfo* info = FindOperation(id)) return Text(info->title);
    if (const char* title = RetiredTitle(id)) return title;
    if (const LegacyTopic* topic = FindLegacy(id)) return Text(topic->title);
    return Text(T_UnknownOperation);
}

const char* TopicKey(int id) {
    if (const OperationInfo* info = FindOperation(id)) return info->key;
    if (const char* key = RetiredKey(id)) return key;
    if (const LegacyTopic* topic = FindLegacy(id)) return topic->key;
    return "unknown";
}

Subject TopicSubject(int id) {
    if (const LegacyTopic* topic = FindLegacy(id)) return topic->subject;
    return Subject::Arithmetic;
}

const Course& CourseAt(int level) {
    return kCourse[std::clamp(level, 1, kMaxDifficulty)];
}

double CarryBias(int difficulty) {
    return CourseAt(difficulty).carryBias;
}

int EffectiveDifficulty(int level, int digits, int terms, int domain) {
    const int clamped = std::clamp(level, 1, kMaxDifficulty);
    if (digits <= 0 && terms <= 0 && domain <= 0) return clamped;
    const Course& course = CourseAt(clamped);
    const int size = digits > 0 ? std::clamp(digits, 1, kMaxDigits) : course.digits;
    const int count = terms > 0 ? std::clamp(terms, 2, kMaxTerms) : course.terms;
    const int layer = domain > 0 ? std::clamp(domain, 1, kMaxDomain) : course.domain;
    const double value = 1.0 + 1.2 * (size - 1) + 0.8 * (count - 2) + 1.2 * (layer - 1);
    return std::clamp(static_cast<int>(std::lround(value)), 1, kMaxDifficulty);
}

TextId DomainTitle(int layer) {
    switch (layer) {
    case 1: return T_DomainNatural;
    case 2: return T_DomainInteger;
    case 3: return T_DomainDecimal;
    case 4: return T_DomainFraction;
    default: return T_DomainConstant;
    }
}

int PickOperation(int mask, std::mt19937& random) {
    int count = 0;
    for (int index = 0; index < kOperationCount; ++index) {
        if (mask == 0 || (mask & (1 << index)) != 0) ++count;
    }
    int ticket = Int(random, 0, std::max(0, count - 1));
    for (int index = 0; index < kOperationCount; ++index) {
        if (mask != 0 && (mask & (1 << index)) == 0) continue;
        if (ticket-- == 0) return kOperations[index].id;
    }
    return kOpAddition;
}

void GenerateQuestion(int operationId, int mask, int level, int digits, int terms, int domain,
    std::mt19937& random, Question& question) {
    if (!IsOperation(operationId)) operationId = kOpAddition;
    const Plan plan = MakePlan(level, digits, terms, domain);
    question = Question();
    question.topic = operationId;
    question.difficulty = plan.difficulty;
    question.digits = plan.digits;
    question.domain = plan.cap;
    for (int attempt = 0; attempt < 40; ++attempt) {
        Chain chain;
        const bool built = plan.terms >= 3
            ? (operationId <= kOpDivision
                ? BuildArithmeticChain(random, plan, operationId, mask, plan.terms, chain)
                : BuildWrappedChain(random, plan, operationId, plan.terms, chain))
            : BuildRow(random, plan, PickRow(random, plan, operationId), chain);
        if (!built || !Finish(question, chain.Value(), plan.cap == 1)) continue;
        question.prompt = chain.Text();
        question.terms = std::max(2, static_cast<int>(chain.parts.size()));
        question.note = chain.note;
        question.answerBase = chain.answerBase;
        return;
    }
    Chain chain;
    BuildFallback(random, plan, operationId, chain);
    Finish(question, chain.Value(), false);
    question.prompt = chain.Text();
    question.terms = std::max(2, static_cast<int>(chain.parts.size()));
    question.note = chain.note;
    question.answerBase = chain.answerBase;
}

} // namespace smm
