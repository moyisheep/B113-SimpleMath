#include "Topics.h"

#include "Training.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace smm {
namespace {

constexpr double kPi = 3.14159265358979323846;

const std::string kTimes = u8" × ";
const std::string kDivide = u8" ÷ ";
const std::string kMinus = u8" − ";
const std::string kPlus = " + ";

int Int(std::mt19937& random, int low, int high) {
    return std::uniform_int_distribution<int>(low, high)(random);
}

bool Chance(std::mt19937& random, double probability) {
    return std::uniform_real_distribution<double>(0.0, 1.0)(random) < probability;
}

// A multiple of `step` between `low` and `high`.
double Step(std::mt19937& random, double low, double high, double step) {
    const int first = static_cast<int>(std::ceil(low / step - 1e-9));
    const int last = static_cast<int>(std::floor(high / step + 1e-9));
    return (first + Int(random, 0, std::max(0, last - first))) * step;
}

template <std::size_t N>
double Pick(std::mt19937& random, const double (&values)[N]) {
    return values[Int(random, 0, static_cast<int>(N) - 1)];
}

// Shortest plain text for a value: 12, 3.5, 0.25.
std::string Num(double value) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f", value);
    std::string result = text;
    while (result.size() > 1 && result.back() == '0') result.pop_back();
    if (!result.empty() && result.back() == '.') result.pop_back();
    return result;
}

std::string Whole(int value) {
    return std::to_string(value);
}

std::string Join(const std::vector<std::string>& parts, const std::string& separator) {
    std::string result;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        if (index > 0) result += separator;
        result += parts[index];
    }
    return result;
}

// Three sizes of numbers: small for the first levels, large for the last.
int Tier(int difficulty) {
    return difficulty <= 3 ? 1 : (difficulty <= 7 ? 2 : 3);
}

struct Maker {
    std::mt19937& random;
    Question& q;

    Maker(std::mt19937& generator, Question& question) : random(generator), q(question) {}

    void Prompt(std::string text) { q.prompt = std::move(text); }
    void Done(double answer) {
        q.answer = answer;
        q.exact = std::floor(answer) == answer;
    }
};

using Generator = void (*)(Maker&);

// ---------------------------------------------------------------- Units ----

void GenTimeHMin(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double hours = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 1, 12, 0.5) : Step(m.random, 1, 24, 0.25);
    m.Prompt(Num(hours) + kTimes + "60");
    m.Done(hours * 60);
}

void GenTimeMinH(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int minutes = tier == 1 ? Int(m.random, 1, 10) * 60
        : tier == 2 ? Int(m.random, 10, 120) * 6 : Int(m.random, 10, 300) * 3;
    m.Prompt(Whole(minutes) + kDivide + "60");
    m.Done(minutes / 60.0);
}

void GenTimeHS(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double hours = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 1, 12, 0.5) : Step(m.random, 1, 24, 0.25);
    m.Prompt(Num(hours) + kTimes + "3600");
    m.Done(hours * 3600);
}

void GenKmM(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double km = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 1, 20, 0.5) : Step(m.random, 1, 100, 0.1);
    m.Prompt(Num(km) + kTimes + "1000");
    m.Done(km * 1000);
}

void GenCmM(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int cm = tier == 1 ? Int(m.random, 1, 100) * 10
        : tier == 2 ? Int(m.random, 1, 400) * 5 : Int(m.random, 1, 5000);
    m.Prompt(Whole(cm) + kDivide + "100");
    m.Done(cm / 100.0);
}

void GenInchCm(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double inch = tier == 1 ? Int(m.random, 1, 12)
        : tier == 2 ? Step(m.random, 1, 24, 0.5) : Step(m.random, 1, 40, 0.25);
    m.Prompt(Num(inch) + kTimes + "2.54");
    m.Done(inch * 2.54);
}

void GenKgG(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double kg = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 1, 30, 0.5) : Step(m.random, 1, 200, 0.1);
    m.Prompt(Num(kg) + kTimes + "1000");
    m.Done(kg * 1000);
}

void GenLMl(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double litres = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 0.5, 10, 0.5) : Step(m.random, 0.1, 20, 0.05);
    m.Prompt(Num(litres) + kTimes + "1000");
    m.Done(litres * 1000);
}

void GenCelsiusFahrenheit(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int celsius = tier == 1 ? Int(m.random, 0, 8) * 5
        : tier == 2 ? Int(m.random, 0, 20) * 5 : Int(m.random, 0, 100);
    m.Prompt(Whole(celsius) + kTimes + "1.8" + kPlus + "32");
    m.Done(celsius * 1.8 + 32);
}

void GenFahrenheitCelsius(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    int fahrenheit = 32;
    if (tier == 1) fahrenheit = 32 + Int(m.random, 1, 8) * 9;
    else if (tier == 2) fahrenheit = 32 + Int(m.random, 1, 20) * 9;
    else fahrenheit = Int(m.random, 17, 90) * 2; // never at or below freezing, so answers stay positive
    m.Prompt("(" + Whole(fahrenheit) + kMinus + "32)" + kDivide + "1.8");
    m.Done((fahrenheit - 32) / 1.8);
}

void GenKmhMs(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double speed = tier == 1 ? Int(m.random, 1, 10) * 18
        : tier == 2 ? Step(m.random, 3.6, 180, 3.6) : Step(m.random, 1.8, 216, 1.8);
    m.Prompt(Num(speed) + kDivide + "3.6");
    m.Done(speed / 3.6);
}

void GenMsKmh(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double speed = tier == 1 ? Int(m.random, 1, 30)
        : tier == 2 ? Step(m.random, 1, 50, 0.5) : Step(m.random, 0.5, 100, 0.1);
    m.Prompt(Num(speed) + kTimes + "3.6");
    m.Done(speed * 3.6);
}

// ------------------------------------------------------------- Geometry ----

void GenRectArea(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int a = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 11, 30) : Int(m.random, 12, 99);
    const int b = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 9) : Int(m.random, 11, 40);
    m.Prompt(Whole(a) + kTimes + Whole(b));
    m.Done(static_cast<double>(a) * b);
}

void GenTriangleArea(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int a = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 6, 30) : Int(m.random, 11, 60);
    int b = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 7, 40);
    if (a % 2 != 0 && b % 2 != 0) ++b; // keep the halving exact
    m.Prompt(Whole(a) + kTimes + Whole(b) + kDivide + "2");
    m.Done(a * b / 2.0);
}

void GenCircleArea(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int r = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 5, 30);
    m.Prompt(u8"π × " + Whole(r) + u8"²");
    m.Done(kPi * r * r);
}

void GenCircumference(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int d = tier == 1 ? Int(m.random, 2, 12) : tier == 2 ? Int(m.random, 5, 40) : Int(m.random, 11, 150);
    m.Prompt(u8"π × " + Whole(d));
    m.Done(kPi * d);
}

void GenBoxVolume(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int a = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 3, 20);
    const int b = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 9) : Int(m.random, 3, 15);
    const int c = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 9) : Int(m.random, 2, 12);
    m.Prompt(Whole(a) + kTimes + Whole(b) + kTimes + Whole(c));
    m.Done(static_cast<double>(a) * b * c);
}

void GenCylinderVolume(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int r = tier == 1 ? Int(m.random, 1, 4) : tier == 2 ? Int(m.random, 2, 8) : Int(m.random, 3, 15);
    const int h = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 15) : Int(m.random, 3, 30);
    m.Prompt(u8"π × " + Whole(r) + u8"² × " + Whole(h));
    m.Done(kPi * r * r * h);
}

void GenPythagoras(Maker& m) {
    static const int triples[][3] = {
        { 3, 4, 5 }, { 6, 8, 10 }, { 5, 12, 13 }, { 8, 15, 17 }, { 9, 12, 15 },
        { 12, 16, 20 }, { 7, 24, 25 }, { 10, 24, 26 }, { 15, 20, 25 }, { 20, 21, 29 }
    };
    const int tier = Tier(m.q.difficulty);
    const int count = tier == 1 ? 2 : (tier == 2 ? 5 : 10);
    const int* triple = triples[Int(m.random, 0, count - 1)];
    const int scale = tier == 3 ? Int(m.random, 1, 3) : 1;
    const int a = triple[0] * scale;
    const int b = triple[1] * scale;
    m.Prompt(u8"√(" + Whole(a) + u8"² + " + Whole(b) + u8"²)");
    m.Done(triple[2] * scale);
}

void GenPerimeter(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int a = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 5, 40) : Int(m.random, 11, 150);
    const int b = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 5, 40) : Int(m.random, 11, 150);
    m.Prompt("2 × (" + Whole(a) + kPlus + Whole(b) + ")");
    m.Done(2.0 * (a + b));
}

// -------------------------------------------------------------- Physics ----

void GenSciNotation(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const std::string ten = u8"10";
    if (tier == 1) {
        const int a = Int(m.random, 2, 9);
        const int b = Int(m.random, 2, 9);
        const int n = Int(m.random, 2, 3);
        m.Prompt(Whole(a) + kTimes + ten + Superscript(n) + kTimes + Whole(b));
        m.Done(static_cast<double>(a) * b * std::pow(10.0, n));
        return;
    }
    const bool divide = Chance(m.random, 0.5);
    if (tier == 2) {
        const int n = Int(m.random, 3, 6);
        if (!divide) {
            const int a = Int(m.random, 2, 9);
            const int b = Int(m.random, 2, 9);
            m.Prompt(Whole(a) + kTimes + ten + Superscript(n) + kTimes + Whole(b));
            m.Done(static_cast<double>(a) * b * std::pow(10.0, n));
            return;
        }
        // a = b x c, so the quotient is c x 10^(n-k).
        const int b = Int(m.random, 2, 9);
        const int c = Int(m.random, 1, 9);
        const int k = Int(m.random, 1, n - 1);
        m.Prompt(Whole(b * c) + kTimes + ten + Superscript(n) + kDivide + "(" + Whole(b) + kTimes + ten
            + Superscript(k) + ")");
        m.Done(c * std::pow(10.0, n - k));
        return;
    }
    if (!divide) {
        const double a = Step(m.random, 1.1, 9.9, 0.1);
        const int b = Int(m.random, 2, 9);
        const int n = Int(m.random, 2, 6);
        m.Prompt(Num(a) + kTimes + ten + Superscript(n) + kTimes + Whole(b));
        m.Done(a * b * std::pow(10.0, n));
        return;
    }
    // Negative exponents: (b x c) x 10^-n / (b x 10^-k) = c x 10^(k-n).
    const int b = Int(m.random, 2, 9);
    const double c = Step(m.random, 0.1, 9.9, 0.1);
    const int n = Int(m.random, 1, 4);
    const int k = n + Int(m.random, 1, 3);
    m.Prompt(Num(b * c) + kTimes + ten + Superscript(-n) + kDivide + "(" + Whole(b) + kTimes + ten
        + Superscript(-k) + ")");
    m.Done(c * std::pow(10.0, k - n));
}

void GenKinetic(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double mass = tier == 1 ? Int(m.random, 1, 5) * 2
        : tier == 2 ? Int(m.random, 2, 20) : Step(m.random, 1.5, 50, 0.5);
    const int v = tier == 1 ? Int(m.random, 2, 6) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 2, 20);
    m.Prompt("0.5 × " + Num(mass) + kTimes + Whole(v) + u8"²");
    m.Done(0.5 * mass * v * v);
}

void GenDensity(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int volume = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 20) : Int(m.random, 2, 50);
    const double density = tier == 1 ? Int(m.random, 2, 9)
        : tier == 2 ? Int(m.random, 5, 30) : Step(m.random, 1.5, 25, 0.5);
    m.Prompt(Num(density * volume) + kDivide + Whole(volume));
    m.Done(density);
}

void GenSpeed(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int time = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 15) : Int(m.random, 3, 40);
    const int v = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 5, 30) : Int(m.random, 12, 120);
    m.Prompt(Whole(time * v) + kDivide + Whole(time));
    m.Done(v);
}

void GenDistance(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int v = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 5, 30) : Int(m.random, 12, 120);
    const int time = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 15) : Int(m.random, 3, 60);
    m.Prompt(Whole(v) + kTimes + Whole(time));
    m.Done(static_cast<double>(v) * time);
}

void GenPower(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int time = tier == 1 ? Int(m.random, 2, 10) : tier == 2 ? Int(m.random, 5, 60) : Int(m.random, 10, 600);
    const int watts = tier == 1 ? Int(m.random, 2, 20) : tier == 2 ? Int(m.random, 10, 200) : Int(m.random, 50, 5000);
    m.Prompt(Whole(time * watts) + kDivide + Whole(time));
    m.Done(watts);
}

void GenPressure(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5 };
    const double area = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Step(m.random, 0.005, 2, 0.005) : Step(m.random, 0.01, 5, 0.01);
    const int pressure = tier == 1 ? Int(m.random, 10, 200) * 10
        : tier == 2 ? Int(m.random, 10, 1000) * 10 : Int(m.random, 100, 50000);
    m.Prompt(Num(pressure * area) + kDivide + Num(area));
    m.Done(pressure);
}

void GenGravity(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    if (Chance(m.random, 0.5)) {
        const double mass = tier == 1 ? Int(m.random, 1, 20)
            : tier == 2 ? Int(m.random, 5, 100) : Step(m.random, 0.5, 200, 0.5);
        m.Prompt("9.8 × " + Num(mass));
        m.Done(9.8 * mass);
    } else {
        const int time = tier == 1 ? Int(m.random, 1, 6) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 3, 20);
        m.Prompt("0.5 × 9.8 × " + Whole(time) + u8"²");
        m.Done(4.9 * time * time);
    }
}

void GenFrequency(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 0.01, 0.02, 0.04, 0.05, 0.1, 0.2, 0.25, 0.5 };
    const double period = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Step(m.random, 0.005, 0.5, 0.005) : Step(m.random, 0.001, 0.5, 0.001);
    m.Prompt("1" + kDivide + Num(period));
    m.Done(1.0 / period);
}

// ------------------------------------------------------------- Circuits ----

void GenOhmCurrent(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double standard[] = { 2, 4, 5, 8, 10, 20, 25, 40, 50, 100 };
    const double resistance = tier == 1 ? Int(m.random, 2, 9)
        : tier == 2 ? Pick(m.random, standard) : Int(m.random, 2, 200);
    const double current = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 0.5, 10, 0.5) : Step(m.random, 0.1, 5, 0.1);
    m.Prompt(Num(current * resistance) + kDivide + Num(resistance));
    m.Done(current);
}

void GenOhmVoltage(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double current = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 0.1, 5, 0.1) : Step(m.random, 0.05, 10, 0.05);
    const double resistance = tier == 1 ? Int(m.random, 2, 9)
        : tier == 2 ? Int(m.random, 10, 200) : Int(m.random, 5, 1000);
    m.Prompt(Num(current) + kTimes + Num(resistance));
    m.Done(current * resistance);
}

void GenElectricPower(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double voltage = tier == 1 ? Int(m.random, 2, 12)
        : tier == 2 ? Int(m.random, 5, 220) : Step(m.random, 1.5, 400, 0.5);
    const double current = tier == 1 ? Int(m.random, 1, 9)
        : tier == 2 ? Step(m.random, 0.1, 5, 0.1) : Step(m.random, 0.05, 20, 0.05);
    m.Prompt(Num(voltage) + kTimes + Num(current));
    m.Done(voltage * current);
}

void GenPowerI2R(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double current = tier == 1 ? Int(m.random, 1, 5)
        : tier == 2 ? Int(m.random, 2, 12) : Step(m.random, 0.5, 20, 0.5);
    const double resistance = tier == 1 ? Int(m.random, 2, 20)
        : tier == 2 ? Int(m.random, 2, 100) : Step(m.random, 1.5, 200, 0.5);
    m.Prompt(Num(current) + u8"² × " + Num(resistance));
    m.Done(current * current * resistance);
}

void GenSeries(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double common[] = { 10, 22, 33, 47, 68, 100 };
    static const double precise[] = { 1, 1.2, 1.5, 1.8, 2.2, 2.7, 3.3, 3.9, 4.7, 5.6, 6.8, 8.2 };
    static const double decades[] = { 1, 10, 100 };
    const int count = tier == 1 ? 2 : (tier == 2 ? 3 : 4);
    std::vector<std::string> parts;
    double total = 0.0;
    for (int index = 0; index < count; ++index) {
        const double value = tier == 3 ? Pick(m.random, precise) * Pick(m.random, decades)
            : Pick(m.random, common);
        parts.push_back(Num(value));
        total += value;
    }
    m.Prompt(Join(parts, kPlus));
    m.Done(total);
}

void GenParallel(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[][2] = {
        { 6, 3 }, { 12, 6 }, { 4, 4 }, { 10, 10 }, { 20, 5 }, { 12, 4 }, { 15, 10 }, { 6, 2 },
        { 8, 8 }, { 3, 6 }, { 24, 8 }, { 30, 20 }, { 40, 60 }, { 12, 3 }
    };
    double a = 0.0;
    double b = 0.0;
    if (tier == 1) {
        const double* pair = easy[Int(m.random, 0, 13)];
        a = pair[0];
        b = pair[1];
    } else if (tier == 2) {
        a = Int(m.random, 2, 20);
        b = Int(m.random, 2, 20);
    } else {
        a = Int(m.random, 5, 200);
        b = Int(m.random, 5, 200);
    }
    m.Prompt(Num(a) + kTimes + Num(b) + kDivide + "(" + Num(a) + kPlus + Num(b) + ")");
    m.Done(a * b / (a + b));
}

void GenDivider(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double supply[] = { 5, 9, 10, 12, 15, 18, 24, 30, 36, 48, 60, 100, 110, 120, 220 };
    if (tier == 3) {
        const double r1 = Int(m.random, 10, 200);
        const double r2 = Int(m.random, 10, 200);
        const double voltage = Pick(m.random, supply);
        m.Prompt(Num(voltage) + kTimes + Num(r2) + kDivide + "(" + Num(r1) + kPlus + Num(r2) + ")");
        m.Done(voltage * r2 / (r1 + r2));
        return;
    }
    static const double base[] = { 10, 20, 50, 100 };
    const int ratio = tier == 1 ? Int(m.random, 1, 4) : Int(m.random, 1, 9);
    const double r2 = Pick(m.random, base);
    const double r1 = r2 * ratio;
    const int part = Int(m.random, 1, 20);
    const double voltage = (ratio + 1) * part;
    m.Prompt(Num(voltage) + kTimes + Num(r2) + kDivide + "(" + Num(r1) + kPlus + Num(r2) + ")");
    m.Done(part);
}

void GenEnergy(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    if (tier == 1) {
        const int watts = Int(m.random, 1, 10) * 10;
        const int seconds = Int(m.random, 5, 60);
        m.Prompt(Whole(watts) + kTimes + Whole(seconds));
        m.Done(static_cast<double>(watts) * seconds);
        return;
    }
    const int voltage = tier == 2 ? Int(m.random, 6, 220) : Int(m.random, 1, 24);
    const double current = tier == 2 ? Step(m.random, 0.1, 2, 0.1) : Step(m.random, 0.5, 5, 0.5);
    const int seconds = tier == 2 ? Int(m.random, 1, 12) * 10 : Int(m.random, 1, 10) * 360;
    m.Prompt(Whole(voltage) + kTimes + Num(current) + kTimes + Whole(seconds));
    m.Done(voltage * current * seconds);
}

// ------------------------------------------------------------ Chemistry ----

struct Compound {
    const char* prompt; // the atomic masses to add up
    double mass;
    int tier;
};

const Compound kCompounds[] = {
    { u8"1 × 2 + 16", 18, 1 },
    { u8"12 + 16 × 2", 44, 1 },
    { u8"23 + 35.5", 58.5, 1 },
    { u8"1 + 35.5", 36.5, 1 },
    { u8"14 + 1 × 3", 17, 1 },
    { u8"12 + 1 × 4", 16, 1 },
    { u8"40 + 12 + 16 × 3", 100, 1 },
    { u8"23 + 16 + 1", 40, 1 },
    { u8"1 × 2 + 32 + 16 × 4", 98, 2 },
    { u8"12 × 2 + 1 × 6 + 16", 46, 2 },
    { u8"40 + 17 × 2", 74, 2 },
    { u8"1 + 14 + 16 × 3", 63, 2 },
    { u8"39 + 35.5", 74.5, 2 },
    { u8"24 + 16", 40, 2 },
    { u8"32 + 16 × 2", 64, 2 },
    { u8"1 × 2 + 32", 34, 2 },
    { u8"39 + 16 + 1", 56, 2 },
    { u8"56 × 2 + 16 × 3", 160, 3 },
    { u8"23 × 2 + 12 + 16 × 3", 106, 3 },
    { u8"14 + 1 × 4 + 14 + 16 × 3", 80, 3 },
    { u8"12 × 6 + 1 × 12 + 16 × 6", 180, 3 },
    { u8"27 × 2 + 16 × 3", 102, 3 }
};

template <std::size_t N>
const Compound& PickCompound(std::mt19937& random, const Compound (&values)[N], int tier) {
    int eligible = 0;
    for (const Compound& value : values) {
        if (value.tier <= tier) ++eligible;
    }
    int chosen = Int(random, 0, eligible - 1);
    for (const Compound& value : values) {
        if (value.tier <= tier && chosen-- == 0) return value;
    }
    return values[0];
}

void GenMolarMass(Maker& m) {
    const Compound& compound = PickCompound(m.random, kCompounds, Tier(m.q.difficulty));
    m.Prompt(compound.prompt);
    m.Done(compound.mass);
}

void GenMole(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 0.5, 1, 2, 3 };
    static const double medium[] = { 0.1, 0.2, 0.25, 0.5, 1.5, 2.5 };
    const Compound& compound = PickCompound(m.random, kCompounds, tier);
    const double moles = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Pick(m.random, medium) : Step(m.random, 0.05, 5, 0.05);
    m.Prompt(Num(moles * compound.mass) + kDivide + Num(compound.mass));
    m.Done(moles);
}

void GenMassFraction(Maker& m) {
    struct Part {
        const char* prompt;
        double partMass;
        double mass;
        int tier;
    };
    static const Part parts[] = {
        { u8"16 × 2", 32, 44, 1 }, { u8"16", 16, 18, 1 }, { u8"12", 12, 16, 1 }, { u8"14", 14, 17, 1 },
        { u8"40", 40, 100, 1 }, { u8"16", 16, 40, 1 }, { u8"32", 32, 98, 2 }, { u8"16 × 4", 64, 98, 2 },
        { u8"16", 16, 46, 2 }, { u8"12 × 2", 24, 46, 2 }, { u8"56 × 2", 112, 160, 3 },
        { u8"16 × 3", 48, 160, 3 }, { u8"12 × 6", 72, 180, 3 }, { u8"16 × 6", 96, 180, 3 }
    };
    const int tier = Tier(m.q.difficulty);
    int eligible = 0;
    for (const Part& part : parts) {
        if (part.tier <= tier) ++eligible;
    }
    int chosen = Int(m.random, 0, eligible - 1);
    const Part* part = &parts[0];
    for (const Part& candidate : parts) {
        if (candidate.tier <= tier && chosen-- == 0) {
            part = &candidate;
            break;
        }
    }
    m.Prompt(std::string(part->prompt) + kDivide + Num(part->mass) + kTimes + "100");
    m.Done(part->partMass / part->mass * 100);
}

void GenDilution(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double targets[] = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1, 2 };
    static const double easy[] = { 0.05, 0.1, 0.2, 0.25, 0.5, 1 };
    // The answer is chosen first, so it always comes out as a round number.
    const double c2 = tier == 1 ? Pick(m.random, easy) : Pick(m.random, targets);
    const double factor = tier == 1 ? Int(m.random, 2, 5)
        : tier == 2 ? Int(m.random, 2, 10) : Step(m.random, 1.5, 20, 0.5);
    const int v1 = tier == 1 ? Int(m.random, 1, 5) * 50
        : tier == 2 ? Int(m.random, 1, 50) * 10 : Int(m.random, 2, 20) * 10;
    const int v2 = static_cast<int>(std::lround(v1 * factor));
    m.Prompt(Num(c2 * factor) + kTimes + Whole(v1) + kDivide + Whole(v2));
    m.Done(c2);
}

void GenConcentration(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double volume = tier == 1 ? Step(m.random, 0.5, 5, 0.5)
        : tier == 2 ? Step(m.random, 0.5, 10, 0.5) : Step(m.random, 0.2, 20, 0.2);
    const double concentration = tier == 1 ? Step(m.random, 0.1, 2, 0.1) : Step(m.random, 0.05, 10, 0.05);
    m.Prompt(Num(concentration * volume) + kDivide + Num(volume));
    m.Done(concentration);
}

void GenYield(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 50, 60, 70, 75, 80, 85, 90, 95 };
    const double percent = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Int(m.random, 10, 48) * 2 : Step(m.random, 20, 99.5, 0.5);
    const int theoretical = tier == 1 ? Int(m.random, 1, 5) * 20
        : tier == 2 ? Int(m.random, 1, 25) * 20 : Int(m.random, 1, 50) * 20;
    m.Prompt(Num(percent * theoretical / 100) + kDivide + Whole(theoretical) + kTimes + "100");
    m.Done(percent);
}

void GenGasVolume(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double moles = tier == 1 ? Step(m.random, 0.5, 5, 0.5)
        : tier == 2 ? Step(m.random, 0.1, 10, 0.1) : Step(m.random, 0.05, 20, 0.05);
    m.Prompt(Num(moles) + kTimes + "22.4");
    m.Done(moles * 22.4);
}

// -------------------------------------------------------------- Biology ----

void GenDilutionFactor(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 10, 100, 1000 };
    static const double medium[] = { 2, 5, 10, 20, 50, 100, 200, 500 };
    const int dilution = static_cast<int>(tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Pick(m.random, medium) : Int(m.random, 2, 1000));
    const double amount = tier == 3 ? Step(m.random, 0.5, 10, 0.5) : Int(m.random, 1, 10);
    m.Prompt("1" + kDivide + Whole(dilution) + kTimes + Num(dilution * amount));
    m.Done(amount);
}

void GenCellCount(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 10, 100 };
    static const double medium[] = { 10, 20, 50, 100 };
    const int average = tier == 1 ? Int(m.random, 10, 99) : tier == 2 ? Int(m.random, 10, 200) : Int(m.random, 20, 500);
    const double dilution = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Pick(m.random, medium) : Int(m.random, 2, 200);
    const double volume = tier == 1 ? Int(m.random, 1, 4)
        : tier == 2 ? Int(m.random, 1, 10) : Step(m.random, 0.5, 10, 0.5);
    m.Prompt(Whole(average) + kTimes + Num(dilution) + kTimes + Num(volume));
    m.Done(average * dilution * volume);
}

void GenProportion(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int percent = tier == 1 ? Int(m.random, 1, 9) * 10
        : tier == 2 ? Int(m.random, 1, 19) * 5 : Int(m.random, 1, 99);
    const int total = tier == 1 ? Int(m.random, 1, 10) * 10
        : tier == 2 ? Int(m.random, 1, 25) * 20 : Int(m.random, 1, 50) * 100;
    m.Prompt(Whole(total * percent / 100) + kDivide + Whole(total) + kTimes + "100");
    m.Done(percent);
}

void GenDoubling(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int start = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 1, 20) : Int(m.random, 1, 100);
    const int generations = tier == 1 ? Int(m.random, 1, 5)
        : tier == 2 ? Int(m.random, 3, 10) : Int(m.random, 5, 16);
    m.Prompt(Whole(start) + kTimes + "2" + Superscript(generations));
    m.Done(start * std::pow(2.0, generations));
}

void GenBioConcentration(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const double reading = tier == 1 ? Step(m.random, 0.1, 1, 0.1)
        : tier == 2 ? Step(m.random, 0.05, 2, 0.05) : Step(m.random, 0.01, 2.5, 0.01);
    const int factor = tier == 1 ? Int(m.random, 1, 10) * 10
        : tier == 2 ? Int(m.random, 1, 40) * 5 : Int(m.random, 2, 500);
    m.Prompt(Num(reading) + kTimes + Whole(factor));
    m.Done(reading * factor);
}

void GenBmi(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 1.5, 1.6, 1.7, 1.8, 1.9, 2.0 };
    const double height = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Step(m.random, 1.4, 2.1, 0.01) : Step(m.random, 1.3, 2.2, 0.01);
    const int mass = tier == 1 ? Int(m.random, 40, 120) : tier == 2 ? Int(m.random, 35, 150) : Int(m.random, 30, 200);
    m.Prompt(Whole(mass) + kDivide + Num(height) + u8"²");
    m.Done(mass / (height * height));
}

// -------------------------------------------------------------- Finance ----

void GenDiscount(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 0.9, 0.8, 0.7, 0.6, 0.5 };
    const double price = tier == 1 ? Int(m.random, 1, 20) * 10
        : tier == 2 ? Int(m.random, 2, 200) * 5 : Step(m.random, 1, 5000, 0.5);
    const double rate = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Step(m.random, 0.5, 0.95, 0.05) : Step(m.random, 0.5, 0.99, 0.01);
    m.Prompt(Num(price) + kTimes + Num(rate));
    m.Done(price * rate);
}

void GenTax(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double rates[] = { 1.03, 1.05, 1.06, 1.08, 1.1, 1.13, 1.16, 1.17, 1.2 };
    const double price = tier == 1 ? Int(m.random, 1, 30) * 100
        : tier == 2 ? Int(m.random, 1, 300) * 10 : Step(m.random, 1, 2000, 0.5);
    const double rate = Pick(m.random, rates);
    m.Prompt(Num(price) + kTimes + Num(rate));
    m.Done(price * rate);
}

void GenInterest(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 0.01, 0.02, 0.03, 0.04, 0.05 };
    const double principal = tier == 1 ? Int(m.random, 1, 50) * 100
        : tier == 2 ? Int(m.random, 1, 100) * 50 : Int(m.random, 1, 500) * 100;
    const double rate = tier == 1 ? Pick(m.random, easy)
        : tier == 2 ? Step(m.random, 0.005, 0.1, 0.005) : Step(m.random, 0.001, 0.15, 0.001);
    const double years = tier == 1 ? Int(m.random, 1, 5)
        : tier == 2 ? Step(m.random, 0.5, 10, 0.5) : Int(m.random, 1, 30);
    m.Prompt(Num(principal) + kTimes + Num(rate) + kTimes + Num(years));
    m.Done(principal * rate * years);
}

void GenExchange(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const double easy[] = { 6.5, 7, 7.2, 7.25, 7.3, 7.8, 0.9, 0.14, 0.15, 1.1, 1.2, 150, 155 };
    const double amount = tier == 1 ? Int(m.random, 1, 10) * 100
        : tier == 2 ? Int(m.random, 1, 100) * 10 : Int(m.random, 1, 1000);
    const double rate = tier == 1 ? Pick(m.random, easy) : Step(m.random, 0.5, 160, 0.01);
    m.Prompt(Num(amount) + kTimes + Num(rate));
    m.Done(amount * rate);
}

void GenChangeRate(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int before = tier == 1 ? Int(m.random, 1, 10) * 10
        : tier == 2 ? Int(m.random, 1, 25) * 20 : Int(m.random, 1, 50) * 100;
    const int percent = tier == 1 ? Int(m.random, 1, 9) * 10
        : tier == 2 ? Int(m.random, 1, 19) * 5 : Int(m.random, 1, 99);
    const bool rise = Chance(m.random, 0.5);
    const int after = before * (rise ? 100 + percent : 100 - percent) / 100;
    m.Prompt("(" + Whole(rise ? after : before) + kMinus + Whole(rise ? before : after) + ")" + kDivide
        + Whole(before) + kTimes + "100");
    m.Done(percent);
}

void GenUnitPrice(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int count = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 2, 20) : Int(m.random, 3, 50);
    const double price = tier == 3 ? Step(m.random, 0.5, 100, 0.5)
        : (tier == 1 ? Int(m.random, 2, 9) : Int(m.random, 5, 50));
    m.Prompt(Num(price * count) + kDivide + Whole(count));
    m.Done(price);
}

// ------------------------------------------------------------ Computing ----

std::string BinaryText(int value, int bits) {
    std::string text;
    for (int index = bits - 1; index >= 0; --index) {
        text += ((value >> index) & 1) != 0 ? '1' : '0';
    }
    return text;
}

int RandomBits(std::mt19937& random, int bits) {
    int value = 1 << (bits - 1);
    for (int index = 0; index < bits - 1; ++index) {
        if (Chance(random, 0.5)) value |= 1 << index;
    }
    return value;
}

void GenBinary(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int bits = tier == 1 ? Int(m.random, 3, 4) : tier == 2 ? Int(m.random, 5, 7) : Int(m.random, 8, 12);
    const int value = RandomBits(m.random, bits);
    m.Prompt(BinaryText(value, bits) + Subscript(2));
    m.Done(value);
}

void GenHex(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int digits = tier == 1 ? 1 : (tier == 2 ? 2 : Int(m.random, 3, 4));
    int value = Int(m.random, 1, 15);
    for (int index = 1; index < digits; ++index) value = value * 16 + Int(m.random, 0, 15);
    char text[16];
    std::snprintf(text, sizeof(text), "%X", value);
    m.Prompt(std::string(text) + Subscript(16));
    m.Done(value);
}

void GenPowerOfTwo(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const std::string two = "2";
    if (tier == 1 || (tier == 2 && Chance(m.random, 0.5))) {
        const int exponent = tier == 1 ? Int(m.random, 1, 10) : Int(m.random, 4, 16);
        m.Prompt(two + Superscript(exponent));
        m.Done(std::pow(2.0, exponent));
        return;
    }
    if (Chance(m.random, 0.5)) {
        const int a = Int(m.random, 1, 10);
        const int b = Int(m.random, 1, 10);
        m.Prompt(two + Superscript(a) + kTimes + two + Superscript(b));
        m.Done(std::pow(2.0, a + b));
        return;
    }
    const int a = Int(m.random, 5, 20);
    const int b = Int(m.random, 1, a - 1);
    m.Prompt(two + Superscript(a) + kDivide + two + Superscript(b));
    m.Done(std::pow(2.0, a - b));
}

void GenStorage(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    if (Chance(m.random, 0.5)) {
        const double units = tier == 1 ? Int(m.random, 1, 16)
            : tier == 2 ? Step(m.random, 0.5, 64, 0.5) : Step(m.random, 0.25, 100, 0.25);
        m.Prompt(Num(units) + kTimes + "1024");
        m.Done(units * 1024);
    } else {
        // Quarter units, so the answer never sits halfway between two hundredths.
        const int amount = tier == 1 ? Int(m.random, 1, 4) * 256
            : tier == 2 ? Int(m.random, 1, 16) * 256 : Int(m.random, 1, 64) * 256;
        m.Prompt(Whole(amount) + kDivide + "1024");
        m.Done(amount / 1024.0);
    }
}

void GenBitwise(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int bits = tier == 1 ? 4 : (tier == 2 ? 6 : 8);
    const int a = RandomBits(m.random, bits);
    const int b = RandomBits(m.random, bits);
    m.Prompt(BinaryText(a, bits) + Subscript(2) + " AND " + BinaryText(b, bits) + Subscript(2));
    m.Done(a & b);
}

void GenBandwidth(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    if (Chance(m.random, 0.5)) {
        const double size = tier == 1 ? Int(m.random, 1, 125)
            : tier == 2 ? Step(m.random, 0.5, 500, 0.5) : Step(m.random, 0.1, 2000, 0.1);
        m.Prompt(Num(size) + kTimes + "8");
        m.Done(size * 8);
    } else {
        const double speed = tier == 1 ? Int(m.random, 1, 20)
            : tier == 2 ? Step(m.random, 0.5, 100, 0.5) : Step(m.random, 1.5, 1000, 0.5);
        const int seconds = tier == 1 ? Int(m.random, 2, 60)
            : tier == 2 ? Int(m.random, 5, 600) : Int(m.random, 10, 3600);
        m.Prompt(Num(speed) + kTimes + Whole(seconds));
        m.Done(speed * seconds);
    }
}

// ----------------------------------------------------------------- Table ----

// ------------------------------------------- More topics, by subject ----
// Every answer is a whole number or has at most two decimals, and a result
// that is whole is worked out in whole numbers, so it is typed as it is shown.

// amount ÷ 1000, the factor the small units share.
void Thousandths(Maker& m, int amount) {
    m.Prompt(Whole(amount) + kDivide + "1000");
    m.Done(amount / 1000.0);
}

void GenMinS(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // Quarter minutes, so the seconds are always whole.
    const int quarters = tier == 1 ? Int(m.random, 4, 36) : tier == 2 ? Int(m.random, 4, 48) : Int(m.random, 4, 120);
    m.Prompt(Num(quarters / 4.0) + kTimes + "60");
    m.Done(quarters * 15.0);
}

void GenGKg(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    Thousandths(m, tier == 1 ? Int(m.random, 1, 9) * 100 : tier == 2 ? Int(m.random, 1, 60) * 50
        : Int(m.random, 1, 500) * 10);
}

void GenM2Cm2(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int tenths = tier == 1 ? Int(m.random, 10, 50) : tier == 2 ? Int(m.random, 5, 100) : Int(m.random, 1, 250);
    m.Prompt(Num(tenths / 10.0) + kTimes + "10000");
    m.Done(tenths * 1000.0);
}

void GenCm3L(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    Thousandths(m, tier == 1 ? Int(m.random, 1, 9) * 100 : tier == 2 ? Int(m.random, 1, 80) * 50
        : Int(m.random, 1, 500) * 10);
}

void GenCubeSurface(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int side = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 20) : Int(m.random, 5, 40);
    m.Prompt("6" + kTimes + Whole(side) + u8"²");
    m.Done(6.0 * side * side);
}

void GenTrapezoidArea(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int top = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 3, 30) : Int(m.random, 10, 99);
    const int bottom = tier == 1 ? Int(m.random, 2, 9) : tier == 2 ? Int(m.random, 3, 30) : Int(m.random, 10, 99);
    // An even height keeps the half exact.
    const int height = 2 * (tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 3, 25));
    m.Prompt("(" + Whole(top) + kPlus + Whole(bottom) + ")" + kTimes + Whole(height) + kDivide + "2");
    m.Done((top + bottom) * height / 2.0);
}

void GenPolygonAngles(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int sides = tier == 1 ? Int(m.random, 3, 8) : tier == 2 ? Int(m.random, 5, 20) : Int(m.random, 10, 60);
    m.Prompt("(" + Whole(sides) + kMinus + "2)" + kTimes + "180");
    m.Done((sides - 2) * 180.0);
}

void GenSphereSurface(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int radius = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 5, 30);
    m.Prompt("4" + kTimes + "3.14" + kTimes + Whole(radius) + u8"²");
    // 4 × 3.14 × r² in hundredths, so a whole result stays whole.
    m.Done(4 * 314 * radius * radius / 100.0);
}

void GenWork(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int force = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 2, 50) : Int(m.random, 5, 200) * 2;
    const int distance = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 30) : Int(m.random, 5, 100) * 2;
    m.Prompt(Whole(force) + kTimes + Whole(distance));
    m.Done(force * distance * 1.0);
}

void GenMomentum(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int mass = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 30) : Int(m.random, 2, 50);
    const int speed = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 25) : Int(m.random, 1, 40) * 2;
    m.Prompt(Whole(mass) + kTimes + Whole(speed));
    m.Done(mass * speed * 1.0);
}

void GenWaveSpeed(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int frequency = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 2, 50) * 10 : Int(m.random, 10, 500);
    // The wavelength in hundredths of a metre keeps the product in hundredths.
    const int wavelength = tier == 1 ? Int(m.random, 50, 500) : tier == 2 ? Int(m.random, 20, 1000) : Int(m.random, 5, 2000);
    m.Prompt(Whole(frequency) + kTimes + Num(wavelength / 100.0));
    m.Done(frequency * wavelength / 100.0);
}

void GenCharge(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int current = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 40) : Int(m.random, 1, 100);
    const int seconds = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 60) : Int(m.random, 10, 600);
    m.Prompt(Whole(current) + kTimes + Whole(seconds));
    m.Done(current * seconds * 1.0);
}

void GenTransformer(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const int small[] = { 2, 3, 4, 5 };
    static const int medium[] = { 2, 3, 4, 5, 6, 8, 10 };
    static const int large[] = { 3, 4, 5, 6, 8, 10, 12, 15, 20 };
    const int primary = tier == 1 ? small[Int(m.random, 0, 3)]
        : tier == 2 ? medium[Int(m.random, 0, 6)] : large[Int(m.random, 0, 8)];
    const int secondary = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 20) : Int(m.random, 2, 50);
    const int turns = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 30) : Int(m.random, 5, 100);
    // A voltage that is a whole multiple of the primary turns keeps the ratio exact.
    const int voltage = primary * turns;
    m.Prompt(Whole(voltage) + kTimes + Whole(secondary) + kDivide + Whole(primary));
    m.Done(turns * secondary * 1.0);
}

void GenCapacitorEnergy(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // An even voltage keeps the half exact.
    const int voltage = 2 * (tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 3, 15) : Int(m.random, 5, 30));
    const int capacitance = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 30) : Int(m.random, 1, 20) * 2;
    m.Prompt(Whole(capacitance) + kTimes + Whole(voltage) + u8"²" + kDivide + "2");
    m.Done(capacitance * voltage * voltage / 2.0);
}

void GenTitration(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const int small[] = { 2, 5, 10 };
    static const int medium[] = { 5, 10, 20, 25 };
    static const int large[] = { 10, 20, 25, 50 };
    const int standard = tier == 1 ? small[Int(m.random, 0, 2)]
        : tier == 2 ? medium[Int(m.random, 0, 3)] : large[Int(m.random, 0, 3)];
    const int factor = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 1, 9) : Int(m.random, 2, 12);
    // The concentration in hundredths, so a whole multiple of it stays in hundredths.
    const int hundredths = tier == 1 ? Int(m.random, 1, 10) : tier == 2 ? Int(m.random, 1, 40) : Int(m.random, 1, 500);
    m.Prompt(Num(hundredths / 100.0) + kTimes + Whole(standard * factor) + kDivide + Whole(standard));
    m.Done(hundredths * factor / 100.0);
}

void GenHalfLife(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int halvings = tier == 1 ? Int(m.random, 1, 4) : tier == 2 ? Int(m.random, 2, 8) : Int(m.random, 3, 12);
    const int left = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 30) : Int(m.random, 5, 200);
    m.Prompt(Whole(left << halvings) + kDivide + "2" + Superscript(halvings));
    m.Done(left * 1.0);
}

void GenGenotypeCount(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // A population in hundreds and a frequency in tenths: the product is whole.
    const int population = tier == 1 ? Int(m.random, 1, 9) * 100 : tier == 2 ? Int(m.random, 1, 20) * 100
        : Int(m.random, 1, 100) * 100;
    const int tenths = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 9) : Int(m.random, 2, 9);
    m.Prompt(Whole(population) + kTimes + Num(tenths / 10.0) + u8"²");
    m.Done(population * tenths * tenths / 100.0);
}

void GenGrowthRate(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int hundreds = tier == 1 ? Int(m.random, 2, 10) : tier == 2 ? Int(m.random, 5, 40) : Int(m.random, 10, 200);
    const int perMille = 10 * (tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 1, 12) : Int(m.random, 1, 30));
    const int population = hundreds * 100;
    const int deaths = Int(m.random, 1, population / 2);
    // The difference is a whole part of the population, so the rate per thousand is whole.
    const int births = deaths + hundreds * perMille / 10;
    m.Prompt("(" + Whole(births) + kMinus + Whole(deaths) + ")" + kDivide + Whole(population) + kTimes + "1000");
    m.Done(perMille * 1.0);
}

void GenCardiacOutput(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int rate = tier == 1 ? Int(m.random, 5, 9) * 10 : tier == 2 ? Int(m.random, 40, 180) : Int(m.random, 40, 200);
    const int stroke = tier == 1 ? Int(m.random, 5, 9) * 10 : tier == 2 ? Int(m.random, 8, 24) * 5 : Int(m.random, 1, 150) * 2;
    m.Prompt(Whole(rate) + kTimes + Whole(stroke));
    m.Done(rate * stroke * 1.0);
}

void GenProfitMargin(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int hundreds = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 40) : Int(m.random, 5, 200);
    const int percent = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 1, 19) * 5 : Int(m.random, 1, 99);
    // A price in whole hundreds and a cost that is a whole part of it.
    const int price = hundreds * 100;
    const int cost = hundreds * (100 - percent);
    m.Prompt("(" + Whole(price) + kMinus + Whole(cost) + ")" + kDivide + Whole(price) + kTimes + "100");
    m.Done(percent * 1.0);
}

void GenMarkup(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // A cost that shares the hundred with the percentage keeps the result whole.
    const int cost = tier == 1 ? Int(m.random, 1, 20) * 100 : tier == 2 ? Int(m.random, 1, 100) * 20 : Int(m.random, 1, 1000) * 20;
    const int percent = tier == 1 ? Int(m.random, 1, 6) * 10 : tier == 2 ? Int(m.random, 1, 19) * 5 : Int(m.random, 1, 60) * 5;
    m.Prompt(Whole(cost) + kTimes + "(100" + kPlus + Whole(percent) + ")" + kDivide + "100");
    m.Done(cost * (100 + percent) / 100 * 1.0);
}

void GenInstallment(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int months = tier == 1 ? Int(m.random, 2, 6) : tier == 2 ? Int(m.random, 3, 24) : Int(m.random, 6, 60);
    const int each = tier == 1 ? Int(m.random, 10, 99) : tier == 2 ? Int(m.random, 20, 500) : Int(m.random, 5, 2000) * 2;
    m.Prompt(Whole(months * each) + kDivide + Whole(months));
    m.Done(each * 1.0);
}

void GenTip(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int bill = tier == 1 ? Int(m.random, 1, 20) * 100 : tier == 2 ? Int(m.random, 1, 200) * 100 : Int(m.random, 1, 500) * 10;
    const int percent = tier == 1 ? Int(m.random, 1, 4) * 5 : tier == 2 ? Int(m.random, 1, 12) * 5 : Int(m.random, 1, 30) * 10;
    m.Prompt(Whole(bill) + kTimes + Whole(percent) + kDivide + "100");
    m.Done(bill * percent / 100 * 1.0);
}

std::string OctalText(int value, int digits) {
    std::string text;
    for (int index = digits - 1; index >= 0; --index) {
        text += static_cast<char>('0' + ((value >> (3 * index)) & 7));
    }
    return text;
}

void GenOctal(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int digits = tier == 1 ? Int(m.random, 2, 3) : tier == 2 ? Int(m.random, 3, 5) : Int(m.random, 4, 7);
    int value = Int(m.random, 1, 7);
    for (int index = 1; index < digits; ++index) value = value * 8 + Int(m.random, 0, 7);
    m.Prompt(OctalText(value, digits) + Subscript(8));
    m.Done(value * 1.0);
}

void GenSubnetHosts(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int bits = tier == 1 ? Int(m.random, 2, 8) : tier == 2 ? Int(m.random, 3, 16) : Int(m.random, 8, 24);
    m.Prompt("2" + Superscript(bits) + kMinus + "2");
    m.Done(std::pow(2.0, bits) - 2.0);
}

void GenTransferTime(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const int small[] = { 1, 2, 4, 5 };
    static const int medium[] = { 1, 2, 4, 5, 8, 10 };
    static const int large[] = { 2, 4, 5, 8, 10, 25, 50 };
    // A speed that is a whole multiple of 8 makes the megabits a whole number.
    const int speed = 8 * (tier == 1 ? small[Int(m.random, 0, 3)]
        : tier == 2 ? medium[Int(m.random, 0, 5)] : large[Int(m.random, 0, 6)]);
    const int seconds = tier == 1 ? Int(m.random, 2, 20) : tier == 2 ? Int(m.random, 5, 120) : Int(m.random, 10, 600);
    m.Prompt(Whole(speed / 8 * seconds) + kTimes + "8" + kDivide + Whole(speed));
    m.Done(seconds * 1.0);
}

// ------------------------------------------- A third round of topics ----
// Same rule as before: whole numbers or at most two decimals, and a whole
// result is worked out in whole numbers.

void GenHectareM2(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int tenths = tier == 1 ? Int(m.random, 5, 40) : tier == 2 ? Int(m.random, 1, 120) : Int(m.random, 1, 1000);
    m.Prompt(Num(tenths / 10.0) + kTimes + "10000");
    m.Done(tenths * 1000.0);
}

void GenJinG(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int jin = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 40) : Int(m.random, 1, 300);
    m.Prompt(Whole(jin) + kTimes + "500");
    m.Done(jin * 500.0);
}

void GenConeVolume(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int radius = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 3, 30);
    // A height that is a multiple of three keeps the third exact.
    const int third = tier == 1 ? Int(m.random, 1, 4) : tier == 2 ? Int(m.random, 1, 10) : Int(m.random, 2, 30);
    m.Prompt("3.14" + kTimes + Whole(radius) + u8"²" + kTimes + Whole(third * 3) + kDivide + "3");
    // 3.14 r² h ÷ 3 in hundredths, so a whole result stays whole.
    m.Done(314 * radius * radius * third / 100.0);
}

void GenSphereVolume(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // A radius that is a multiple of three keeps the third exact.
    const int third = tier == 1 ? Int(m.random, 1, 3) : tier == 2 ? Int(m.random, 1, 6) : Int(m.random, 2, 10);
    const int radius = third * 3;
    m.Prompt("4" + kTimes + "3.14" + kTimes + Whole(radius) + u8"³" + kDivide + "3");
    m.Done(4 * 314 * radius * radius * third / 100.0);
}

void GenPeriod(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    static const int small[] = { 1, 2, 4, 5, 8, 10 };
    static const int medium[] = { 1, 2, 4, 5, 8, 10, 20, 25, 40, 50 };
    static const int large[] = { 2, 4, 5, 8, 10, 20, 25, 40, 50, 80, 100, 125, 200, 250 };
    // Frequencies that divide 1000, so the period in milliseconds is whole.
    const int hertz = tier == 1 ? small[Int(m.random, 0, 5)]
        : tier == 2 ? medium[Int(m.random, 0, 9)] : large[Int(m.random, 0, 13)];
    m.Prompt("1000" + kDivide + Whole(hertz));
    m.Done(1000.0 / hertz);
}

void GenBattery(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // 3.6 coulombs per milliampere-hour, whole when the capacity is a multiple of five.
    const int capacity = 5 * (tier == 1 ? Int(m.random, 1, 40) : tier == 2 ? Int(m.random, 10, 400)
        : Int(m.random, 50, 2000));
    m.Prompt(Whole(capacity) + kTimes + "3.6");
    m.Done(capacity * 36 / 10.0);
}

void GenHeat(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int mass = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 50) : Int(m.random, 5, 500);
    const int rise = tier == 1 ? Int(m.random, 1, 9) * 5 : tier == 2 ? Int(m.random, 1, 40) : Int(m.random, 2, 200);
    m.Prompt(Whole(mass) + kTimes + "4.2" + kTimes + Whole(rise));
    // mass × 4.2 × rise in tenths, so a whole result stays whole.
    m.Done(mass * 42 * rise / 10.0);
}

void GenMendel(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // Three quarters of the offspring: a count in fours keeps it whole.
    const int quarter = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 60) : Int(m.random, 5, 400);
    m.Prompt("3" + kDivide + "4" + kTimes + Whole(quarter * 4));
    m.Done(quarter * 3.0);
}

void GenCompound(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // A principal in whole thousands, so ten percent a year stays whole for three years.
    const int thousands = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 50) : Int(m.random, 5, 500);
    const int years = tier == 1 ? 1 : tier == 2 ? Int(m.random, 1, 2) : Int(m.random, 2, 3);
    m.Prompt(Whole(thousands * 1000) + kTimes + "1.1" + Superscript(years));
    // 1.1^n is 11^n over 10^n.
    int power = 1;
    for (int index = 0; index < years; ++index) power *= 11;
    m.Done(thousands * 1000.0 * power / std::pow(10.0, years));
}

void GenImageSize(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int width = tier == 1 ? Int(m.random, 2, 9) * 10 : tier == 2 ? Int(m.random, 2, 40) * 10
        : Int(m.random, 5, 200) * 10;
    const int height = tier == 1 ? Int(m.random, 2, 9) * 10 : tier == 2 ? Int(m.random, 2, 30) * 10
        : Int(m.random, 5, 150) * 10;
    const int bits = tier == 1 ? 8 : tier == 2 ? Int(m.random, 1, 3) * 8 : Int(m.random, 1, 6) * 4;
    m.Prompt(Whole(width) + kTimes + Whole(height) + kTimes + Whole(bits) + kDivide + "8");
    m.Done(width * height * bits / 8.0);
}

// Statistics: a list of numbers, and what it says.

void GenMean(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int top = tier == 1 ? 9 : tier == 2 ? 60 : 400;
    const int low = tier == 1 ? 1 : tier == 2 ? 5 : 10;
    const int first = Int(m.random, low, top);
    const int second = Int(m.random, low, top);
    // The third number makes the sum a multiple of three.
    const int third = Int(m.random, low, top) + (3 - (first + second) % 3) % 3;
    m.Prompt("(" + Whole(first) + kPlus + Whole(second) + kPlus + Whole(third) + ")" + kDivide + "3");
    m.Done((first + second + third) / 3.0);
}

void GenMedian(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    int values[3];
    for (int& value : values) {
        value = tier == 1 ? Int(m.random, 1, 20) : tier == 2 ? Int(m.random, 1, 99) : Int(m.random, 10, 999);
    }
    // Shown in the order they were drawn, so the middle one has to be found.
    for (int index = 2; index > 0; --index) std::swap(values[index], values[Int(m.random, 0, index)]);
    const int middle = std::max(std::min(values[0], values[1]),
        std::min(std::max(values[0], values[1]), values[2]));
    m.Prompt(Whole(values[0]) + ", " + Whole(values[1]) + ", " + Whole(values[2]));
    m.Done(middle * 1.0);
}

void GenRange(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int low = tier == 1 ? Int(m.random, 1, 20) : tier == 2 ? Int(m.random, 1, 99) : Int(m.random, 10, 999);
    const int high = low + (tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 60) : Int(m.random, 1, 600));
    int values[3] = { low, low + Int(m.random, 0, high - low), high };
    for (int index = 2; index > 0; --index) std::swap(values[index], values[Int(m.random, 0, index)]);
    m.Prompt(Whole(values[0]) + ", " + Whole(values[1]) + ", " + Whole(values[2]));
    m.Done((high - low) * 1.0);
}

void GenMode(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int mode = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 50) : Int(m.random, 10, 200);
    // Five numbers in which one value comes up twice and no other does.
    const int above = mode + Int(m.random, 1, 9);
    const int higher = above + Int(m.random, 1, 9);
    const int below = mode - Int(m.random, 1, 9);
    int values[5] = { mode, mode, above, higher, below >= 1 ? below : higher + Int(m.random, 1, 9) };
    for (int index = 4; index > 0; --index) std::swap(values[index], values[Int(m.random, 0, index)]);
    m.Prompt(Whole(values[0]) + ", " + Whole(values[1]) + ", " + Whole(values[2]) + ", " + Whole(values[3])
        + ", " + Whole(values[4]));
    m.Done(mode * 1.0);
}

void GenProbability(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // A whole percentage of a whole number of outcomes.
    int total = 0;
    int percent = 0;
    if (tier == 1) {
        total = 100 * Int(m.random, 1, 9);
        percent = Int(m.random, 1, 99);
    } else if (tier == 2) {
        total = 20 * Int(m.random, 1, 20);
        percent = 5 * Int(m.random, 1, 19);
    } else {
        total = 4 * Int(m.random, 1, 50);
        percent = 25 * Int(m.random, 1, 3);
    }
    m.Prompt(Whole(percent * total / 100) + kDivide + Whole(total) + kTimes + "100");
    m.Done(percent * 1.0);
}

void GenPermutation(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int n = tier == 1 ? Int(m.random, 3, 5) : tier == 2 ? Int(m.random, 4, 8) : Int(m.random, 6, 12);
    const int taken = tier == 1 ? 2 : tier == 2 ? Int(m.random, 2, 3) : Int(m.random, 3, 4);
    std::string prompt;
    int product = 1;
    for (int index = 0; index < taken; ++index) {
        if (index > 0) prompt += kTimes;
        prompt += Whole(n - index);
        product *= n - index;
    }
    m.Prompt(prompt);
    m.Done(product * 1.0);
}

void GenCombination(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // Choosing two or three: the products always divide by 2 and by 6.
    const int n = tier == 1 ? Int(m.random, 3, 9) : tier == 2 ? Int(m.random, 5, 16) : Int(m.random, 8, 30);
    const bool three = tier == 3 || (tier == 2 && Int(m.random, 0, 1) == 1);
    if (three) {
        m.Prompt(Whole(n) + kTimes + Whole(n - 1) + kTimes + Whole(n - 2) + kDivide + "6");
        m.Done(n * (n - 1) * (n - 2) / 6.0);
    } else {
        m.Prompt(Whole(n) + kTimes + Whole(n - 1) + kDivide + "2");
        m.Done(n * (n - 1) / 2.0);
    }
}

void GenWeightedMean(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int top = tier == 1 ? 3 : tier == 2 ? 6 : 12;
    const int low = tier == 1 ? 1 : 2;
    const int firstWeight = Int(m.random, low, top);
    const int secondWeight = Int(m.random, low, top);
    const int sum = firstWeight + secondWeight;
    // Values in whole multiples of the sum of the weights keep the mean whole.
    const int first = sum * (tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 30) : Int(m.random, 5, 99));
    const int second = sum * (tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 30) : Int(m.random, 5, 99));
    m.Prompt("(" + Whole(first) + kTimes + Whole(firstWeight) + kPlus + Whole(second) + kTimes
        + Whole(secondWeight) + ")" + kDivide + Whole(sum));
    m.Done((first / sum) * firstWeight + (second / sum) * secondWeight * 1.0);
}

void GenExpectedValue(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    // Two outcomes whose chances add up to a hundred.
    const int firstChance = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 1, 19) * 5
        : Int(m.random, 1, 99);
    const int secondChance = 100 - firstChance;
    const int first = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 1, 40) : Int(m.random, 1, 200);
    const int second = tier == 1 ? Int(m.random, 1, 9) * 10 : tier == 2 ? Int(m.random, 1, 40) : Int(m.random, 1, 200);
    m.Prompt(Whole(first) + kTimes + Whole(firstChance) + kDivide + "100" + kPlus + Whole(second) + kTimes
        + Whole(secondChance) + kDivide + "100");
    // In hundredths, so a whole result stays whole.
    m.Done((first * firstChance + second * secondChance) / 100.0);
}

void GenRuleOfThree(Maker& m) {
    const int tier = Tier(m.q.difficulty);
    const int first = tier == 1 ? Int(m.random, 1, 5) : tier == 2 ? Int(m.random, 2, 12) : Int(m.random, 3, 25);
    const int second = tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 2, 40) : Int(m.random, 5, 200);
    // The third number is a whole multiple of the first, so the fourth is whole.
    const int third = first * (tier == 1 ? Int(m.random, 1, 9) : tier == 2 ? Int(m.random, 1, 12) : Int(m.random, 2, 40));
    m.Prompt(Whole(second) + kTimes + Whole(third) + kDivide + Whole(first));
    m.Done(second * (third / first) * 1.0);
}

struct Entry {
    TopicInfo info;
    Generator generate;
};

const Entry kTopics[] = {
    { { 100, Subject::Units, "time_h_min", T_TopicTimeHMin, 1, 0.0 }, GenTimeHMin },
    { { 101, Subject::Units, "time_min_h", T_TopicTimeMinH, 1, 0.0 }, GenTimeMinH },
    { { 102, Subject::Units, "time_h_s", T_TopicTimeHS, 2, 0.0 }, GenTimeHS },
    { { 103, Subject::Units, "km_m", T_TopicKmM, 1, 0.0 }, GenKmM },
    { { 104, Subject::Units, "cm_m", T_TopicCmM, 1, 0.0 }, GenCmM },
    { { 105, Subject::Units, "inch_cm", T_TopicInchCm, 2, 0.0 }, GenInchCm },
    { { 106, Subject::Units, "kg_g", T_TopicKgG, 1, 0.0 }, GenKgG },
    { { 107, Subject::Units, "l_ml", T_TopicLMl, 1, 0.0 }, GenLMl },
    { { 108, Subject::Units, "c_f", T_TopicCelsiusFahrenheit, 2, 0.8 }, GenCelsiusFahrenheit },
    { { 109, Subject::Units, "f_c", T_TopicFahrenheitCelsius, 3, 0.8 }, GenFahrenheitCelsius },
    { { 110, Subject::Units, "kmh_ms", T_TopicKmhMs, 2, 0.0 }, GenKmhMs },
    { { 111, Subject::Units, "ms_kmh", T_TopicMsKmh, 2, 0.0 }, GenMsKmh },
    { { 112, Subject::Units, "min_s", T_TopicMinS, 1, 0.0 }, GenMinS },
    { { 113, Subject::Units, "g_kg", T_TopicGKg, 1, 0.0 }, GenGKg },
    { { 114, Subject::Units, "m2_cm2", T_TopicM2Cm2, 1, 0.0 }, GenM2Cm2 },
    { { 115, Subject::Units, "cm3_l", T_TopicCm3L, 1, 0.0 }, GenCm3L },
    { { 116, Subject::Units, "hectare_m2", T_TopicHectareM2, 1, 0.0 }, GenHectareM2 },
    { { 117, Subject::Units, "jin_g", T_TopicJinG, 1, 0.0 }, GenJinG },

    { { 120, Subject::Geometry, "rect_area", T_TopicRectArea, 1, 0.0 }, GenRectArea },
    { { 121, Subject::Geometry, "triangle_area", T_TopicTriangleArea, 1, 0.8 }, GenTriangleArea },
    { { 122, Subject::Geometry, "circle_area", T_TopicCircleArea, 2, 0.8 }, GenCircleArea },
    { { 123, Subject::Geometry, "circumference", T_TopicCircumference, 2, 0.0 }, GenCircumference },
    { { 124, Subject::Geometry, "box_volume", T_TopicBoxVolume, 1, 0.8 }, GenBoxVolume },
    { { 125, Subject::Geometry, "cylinder_volume", T_TopicCylinderVolume, 3, 1.5 }, GenCylinderVolume },
    { { 126, Subject::Geometry, "pythagoras", T_TopicPythagoras, 3, 1.5 }, GenPythagoras },
    { { 127, Subject::Geometry, "perimeter", T_TopicPerimeter, 1, 0.8 }, GenPerimeter },
    { { 128, Subject::Geometry, "cube_surface", T_TopicCubeSurface, 1, 0.0 }, GenCubeSurface },
    { { 129, Subject::Geometry, "trapezoid_area", T_TopicTrapezoidArea, 2, 0.8 }, GenTrapezoidArea },
    { { 130, Subject::Geometry, "polygon_angles", T_TopicPolygonAngles, 1, 0.0 }, GenPolygonAngles },
    { { 131, Subject::Geometry, "sphere_surface", T_TopicSphereSurface, 3, 1.5 }, GenSphereSurface },
    { { 132, Subject::Geometry, "cone_volume", T_TopicConeVolume, 3, 1.5 }, GenConeVolume },
    { { 133, Subject::Geometry, "sphere_volume", T_TopicSphereVolume, 3, 1.5 }, GenSphereVolume },

    { { 140, Subject::Physics, "sci_notation", T_TopicSciNotation, 3, 1.5 }, GenSciNotation },
    { { 141, Subject::Physics, "kinetic", T_TopicKinetic, 3, 1.5 }, GenKinetic },
    { { 142, Subject::Physics, "density", T_TopicDensity, 2, 0.0 }, GenDensity },
    { { 143, Subject::Physics, "speed", T_TopicSpeed, 1, 0.0 }, GenSpeed },
    { { 144, Subject::Physics, "distance", T_TopicDistance, 1, 0.0 }, GenDistance },
    { { 145, Subject::Physics, "power", T_TopicPower, 2, 0.0 }, GenPower },
    { { 146, Subject::Physics, "pressure", T_TopicPressure, 3, 0.0 }, GenPressure },
    { { 147, Subject::Physics, "gravity", T_TopicGravity, 3, 0.8 }, GenGravity },
    { { 148, Subject::Physics, "frequency", T_TopicFrequency, 4, 0.0 }, GenFrequency },
    { { 149, Subject::Physics, "work", T_TopicWork, 1, 0.0 }, GenWork },
    { { 150, Subject::Physics, "momentum", T_TopicMomentum, 1, 0.0 }, GenMomentum },
    { { 151, Subject::Physics, "wave_speed", T_TopicWaveSpeed, 2, 0.8 }, GenWaveSpeed },
    { { 152, Subject::Physics, "period", T_TopicPeriod, 2, 0.8 }, GenPeriod },

    { { 160, Subject::Circuits, "ohm_current", T_TopicOhmCurrent, 2, 0.0 }, GenOhmCurrent },
    { { 161, Subject::Circuits, "ohm_voltage", T_TopicOhmVoltage, 2, 0.0 }, GenOhmVoltage },
    { { 162, Subject::Circuits, "electric_power", T_TopicElectricPower, 2, 0.0 }, GenElectricPower },
    { { 163, Subject::Circuits, "power_i2r", T_TopicPowerI2R, 3, 0.8 }, GenPowerI2R },
    { { 164, Subject::Circuits, "series", T_TopicSeries, 1, 0.8 }, GenSeries },
    { { 165, Subject::Circuits, "parallel", T_TopicParallel, 3, 1.5 }, GenParallel },
    { { 166, Subject::Circuits, "divider", T_TopicDivider, 3, 1.5 }, GenDivider },
    { { 167, Subject::Circuits, "energy", T_TopicEnergy, 3, 1.5 }, GenEnergy },
    { { 168, Subject::Circuits, "charge", T_TopicCharge, 1, 0.0 }, GenCharge },
    { { 169, Subject::Circuits, "transformer", T_TopicTransformer, 2, 1.5 }, GenTransformer },
    { { 170, Subject::Circuits, "capacitor_energy", T_TopicCapacitorEnergy, 3, 1.5 }, GenCapacitorEnergy },
    { { 171, Subject::Circuits, "battery", T_TopicBattery, 2, 0.8 }, GenBattery },

    { { 180, Subject::Chemistry, "molar_mass", T_TopicMolarMass, 2, 1.5 }, GenMolarMass },
    { { 181, Subject::Chemistry, "mole", T_TopicMole, 2, 0.0 }, GenMole },
    { { 182, Subject::Chemistry, "mass_fraction", T_TopicMassFraction, 3, 1.5 }, GenMassFraction },
    { { 183, Subject::Chemistry, "dilution", T_TopicDilution, 3, 1.5 }, GenDilution },
    { { 184, Subject::Chemistry, "concentration", T_TopicConcentration, 3, 0.0 }, GenConcentration },
    { { 185, Subject::Chemistry, "yield", T_TopicYield, 3, 1.5 }, GenYield },
    { { 186, Subject::Chemistry, "gas_volume", T_TopicGasVolume, 3, 0.0 }, GenGasVolume },
    { { 187, Subject::Chemistry, "titration", T_TopicTitration, 3, 1.5 }, GenTitration },
    { { 188, Subject::Chemistry, "half_life", T_TopicHalfLife, 2, 1.5 }, GenHalfLife },
    { { 189, Subject::Chemistry, "heat", T_TopicHeat, 2, 1.5 }, GenHeat },

    { { 200, Subject::Biology, "dilution_factor", T_TopicDilutionFactor, 2, 1.5 }, GenDilutionFactor },
    { { 201, Subject::Biology, "cell_count", T_TopicCellCount, 2, 1.5 }, GenCellCount },
    { { 202, Subject::Biology, "proportion", T_TopicProportion, 2, 1.5 }, GenProportion },
    { { 203, Subject::Biology, "doubling", T_TopicDoubling, 2, 0.8 }, GenDoubling },
    { { 204, Subject::Biology, "bio_concentration", T_TopicBioConcentration, 3, 0.0 }, GenBioConcentration },
    { { 205, Subject::Biology, "bmi", T_TopicBmi, 3, 0.8 }, GenBmi },
    { { 206, Subject::Biology, "genotype_count", T_TopicGenotypeCount, 2, 0.8 }, GenGenotypeCount },
    { { 207, Subject::Biology, "growth_rate", T_TopicGrowthRate, 3, 1.5 }, GenGrowthRate },
    { { 208, Subject::Biology, "cardiac_output", T_TopicCardiacOutput, 1, 0.0 }, GenCardiacOutput },
    { { 209, Subject::Biology, "mendel", T_TopicMendel, 2, 0.8 }, GenMendel },

    { { 220, Subject::Finance, "discount", T_TopicDiscount, 1, 0.0 }, GenDiscount },
    { { 221, Subject::Finance, "tax", T_TopicTax, 2, 0.0 }, GenTax },
    { { 222, Subject::Finance, "interest", T_TopicInterest, 3, 1.5 }, GenInterest },
    { { 223, Subject::Finance, "exchange", T_TopicExchange, 2, 0.0 }, GenExchange },
    { { 224, Subject::Finance, "change_rate", T_TopicChangeRate, 3, 1.5 }, GenChangeRate },
    { { 225, Subject::Finance, "unit_price", T_TopicUnitPrice, 1, 0.0 }, GenUnitPrice },
    { { 226, Subject::Finance, "profit_margin", T_TopicProfitMargin, 3, 1.5 }, GenProfitMargin },
    { { 227, Subject::Finance, "markup", T_TopicMarkup, 2, 1.5 }, GenMarkup },
    { { 228, Subject::Finance, "installment", T_TopicInstallment, 1, 0.0 }, GenInstallment },
    { { 229, Subject::Finance, "tip", T_TopicTip, 1, 0.0 }, GenTip },
    { { 230, Subject::Finance, "compound", T_TopicCompound, 3, 1.5 }, GenCompound },

    { { 240, Subject::Computing, "binary", T_TopicBinary, 2, 0.8 }, GenBinary },
    { { 241, Subject::Computing, "hex", T_TopicHex, 3, 0.8 }, GenHex },
    { { 242, Subject::Computing, "power_of_two", T_TopicPowerOfTwo, 2, 0.8 }, GenPowerOfTwo },
    { { 243, Subject::Computing, "storage", T_TopicStorage, 2, 0.0 }, GenStorage },
    { { 244, Subject::Computing, "bitwise", T_TopicBitwise, 3, 1.5 }, GenBitwise },
    { { 245, Subject::Computing, "bandwidth", T_TopicBandwidth, 2, 0.0 }, GenBandwidth },
    { { 246, Subject::Computing, "octal", T_TopicOctal, 2, 0.8 }, GenOctal },
    { { 247, Subject::Computing, "subnet_hosts", T_TopicSubnetHosts, 2, 0.8 }, GenSubnetHosts },
    { { 248, Subject::Computing, "transfer_time", T_TopicTransferTime, 2, 1.5 }, GenTransferTime },
    { { 249, Subject::Computing, "image_size", T_TopicImageSize, 2, 1.5 }, GenImageSize },
    { { 260, Subject::Statistics, "mean", T_TopicMean, 1, 0.8 }, GenMean },
    { { 261, Subject::Statistics, "median", T_TopicMedian, 1, 0.8 }, GenMedian },
    { { 262, Subject::Statistics, "range", T_TopicRange, 1, 0.0 }, GenRange },
    { { 263, Subject::Statistics, "mode", T_TopicMode, 1, 0.8 }, GenMode },
    { { 264, Subject::Statistics, "probability", T_TopicProbability, 2, 1.5 }, GenProbability },
    { { 265, Subject::Statistics, "permutation", T_TopicPermutation, 2, 1.5 }, GenPermutation },
    { { 266, Subject::Statistics, "combination", T_TopicCombination, 3, 1.5 }, GenCombination },
    { { 267, Subject::Statistics, "weighted_mean", T_TopicWeightedMean, 3, 1.5 }, GenWeightedMean },
    { { 268, Subject::Statistics, "expected_value", T_TopicExpectedValue, 3, 1.5 }, GenExpectedValue },
    { { 269, Subject::Statistics, "rule_of_three", T_TopicRuleOfThree, 2, 1.5 }, GenRuleOfThree }
};

constexpr int kTopicTotal = static_cast<int>(sizeof(kTopics) / sizeof(kTopics[0]));

const TextId kSubjectNames[] = {
    T_SubjectMixed, T_SubjectArithmetic, T_SubjectUnits, T_SubjectGeometry, T_SubjectPhysics,
    T_SubjectCircuits, T_SubjectChemistry, T_SubjectBiology, T_SubjectFinance, T_SubjectComputing,
    T_SubjectStatistics
};

const char* const kSubjectKeys[] = {
    "mixed", "arithmetic", "units", "geometry", "physics", "circuits", "chemistry", "biology",
    "finance", "computing", "statistics"
};

// Arithmetic keeps the weight it always had; the other subjects share the rest.
const int kSubjectWeight[] = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1 };

} // namespace

std::string Superscript(int value) {
    static const char* const digits[] = {
        u8"⁰", u8"¹", u8"²", u8"³", u8"⁴", u8"⁵", u8"⁶", u8"⁷", u8"⁸", u8"⁹"
    };
    std::string text;
    if (value < 0) {
        text = u8"⁻";
        value = -value;
    }
    if (value >= 10) text += digits[value / 10 % 10];
    text += digits[value % 10];
    return text;
}

std::string Subscript(int value) {
    static const char* const digits[] = {
        u8"₀", u8"₁", u8"₂", u8"₃", u8"₄", u8"₅", u8"₆", u8"₇", u8"₈", u8"₉"
    };
    std::string text;
    if (value >= 10) text += digits[value / 10 % 10];
    text += digits[value % 10];
    return text;
}

const char* SubjectName(Subject subject) {
    const int index = std::clamp(static_cast<int>(subject), 0, kSubjectCount);
    return Text(kSubjectNames[index]);
}

const char* SubjectKey(Subject subject) {
    return kSubjectKeys[std::clamp(static_cast<int>(subject), 0, kSubjectCount)];
}

int TopicCount() {
    return kTopicTotal;
}

const TopicInfo& Topic(int index) {
    return kTopics[std::clamp(index, 0, kTopicTotal - 1)].info;
}

int FirstTopicOf(Subject subject) {
    for (int index = 0; index < kTopicTotal; ++index) {
        if (kTopics[index].info.subject == subject) return index;
    }
    return -1;
}

int TopicsInSubject(Subject subject) {
    int count = 0;
    for (int index = 0; index < kTopicTotal; ++index) {
        if (kTopics[index].info.subject == subject) ++count;
    }
    return count;
}

int LowestDifficulty(Subject subject) {
    int lowest = kMaxDifficulty;
    for (int index = 0; index < kTopicTotal; ++index) {
        if (kTopics[index].info.subject == subject) lowest = std::min(lowest, kTopics[index].info.minDifficulty);
    }
    return lowest == kMaxDifficulty ? 1 : lowest;
}

const TopicInfo* FindTopic(int id) {
    for (int index = 0; index < kTopicTotal; ++index) {
        if (kTopics[index].info.id == id) return &kTopics[index].info;
    }
    return nullptr;
}

const char* TopicTitle(int id) {
    if (id >= 1 && id <= kOperationCount) return OperationName(static_cast<Operation>(id));
    const TopicInfo* info = FindTopic(id);
    return info ? Text(info->title) : Text(T_UnknownOperation);
}

const char* TopicKey(int id) {
    if (id >= 1 && id <= kOperationCount) return OperationKey(static_cast<Operation>(id));
    const TopicInfo* info = FindTopic(id);
    return info ? info->key : "unknown";
}

Subject TopicSubject(int id) {
    if (id >= 1 && id <= kOperationCount) return Subject::Arithmetic;
    const TopicInfo* info = FindTopic(id);
    return info ? info->subject : Subject::Arithmetic;
}

Subject PickSubject(Subject subject, std::mt19937& random, int mask) {
    if (subject != Subject::Mixed) return subject;
    int total = 0;
    for (int index = 1; index <= kSubjectCount; ++index) {
        if (mask != 0 && (mask & (1 << index)) == 0) continue;
        total += kSubjectWeight[index];
    }
    if (total <= 0) return Subject::Arithmetic;
    int ticket = Int(random, 1, total);
    for (int index = 1; index <= kSubjectCount; ++index) {
        if (mask != 0 && (mask & (1 << index)) == 0) continue;
        ticket -= kSubjectWeight[index];
        if (ticket <= 0) return static_cast<Subject>(index);
    }
    return Subject::Arithmetic;
}

Subject SubjectOfMask(int mask) {
    int only = 0;
    int count = 0;
    for (int index = 1; index <= kSubjectCount; ++index) {
        if ((mask & (1 << index)) == 0) continue;
        only = index;
        ++count;
    }
    return count == 1 ? static_cast<Subject>(only) : Subject::Mixed;
}

void GenerateTopic(Subject subject, int topic, int difficulty, std::mt19937& random, Question& question) {
    question = Question();
    int chosen = -1;
    if (FindTopic(topic) != nullptr) {
        for (int index = 0; index < kTopicTotal; ++index) {
            if (kTopics[index].info.id == topic) chosen = index;
        }
    } else {
        // Any topic of the subject that fits the difficulty; when the level is
        // still too low for all of them, the easiest one is asked anyway.
        int eligible = 0;
        for (int index = 0; index < kTopicTotal; ++index) {
            if (kTopics[index].info.subject == subject && kTopics[index].info.minDifficulty <= difficulty) {
                ++eligible;
            }
        }
        int ticket = Int(random, 0, std::max(0, eligible - 1));
        int fallback = -1;
        for (int index = 0; index < kTopicTotal; ++index) {
            const TopicInfo& info = kTopics[index].info;
            if (info.subject != subject) continue;
            if (fallback < 0 || info.minDifficulty < kTopics[fallback].info.minDifficulty) fallback = index;
            if (info.minDifficulty <= difficulty && ticket-- == 0) {
                chosen = index;
                break;
            }
        }
        if (chosen < 0) chosen = fallback;
    }
    if (chosen < 0) chosen = 0;

    const Entry& entry = kTopics[chosen];
    question.subject = entry.info.subject;
    question.topic = entry.info.id;
    question.difficulty = std::max(difficulty, entry.info.minDifficulty);
    Maker maker(random, question);
    entry.generate(maker);
}

} // namespace smm
