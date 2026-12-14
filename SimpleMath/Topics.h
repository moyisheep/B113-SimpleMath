#pragma once

#include "Strings.h"

#include <random>
#include <string>

namespace smm {

struct Question;

// What an answer was about, as stored with every attempt. Only arithmetic is
// still asked; the others stay so that older answers keep their name.
enum class Subject : int {
    Mixed = 0,
    Arithmetic = 1,
    Units = 2,
    Geometry = 3,
    Physics = 4,
    Circuits = 5,
    Chemistry = 6,
    Biology = 7,
    Finance = 8,
    Computing = 9,
    Statistics = 10
};

constexpr int kSubjectCount = 10;

// The seven operations. The ids are the ones earlier versions stored, so
// history keeps reading. Ids 5, 7, 8, 9 and 10 were retired and are only ever
// shown again in history.
constexpr int kOpAddition = 1;
constexpr int kOpSubtraction = 2;
constexpr int kOpMultiplication = 3;
constexpr int kOpDivision = 4;
constexpr int kOpSquareRoot = 6;
constexpr int kOpLogarithm = 11;
constexpr int kOpRadix = 12;

constexpr int kOperationCount = 7;
constexpr int kMaxDifficulty = 10;
constexpr int kMaxDigits = 6;
constexpr int kMaxTerms = 6;
constexpr int kMaxDomain = 5;

struct OperationInfo {
    int id = 0;
    const char* key = "";
    TextId title = T_Count;
    int firstLevel = 1;        // the lowest level the operation is asked at
    int xpBonus = 0;           // added to the experience of a right answer
    double extraSeconds = 0.0; // added to the time a fast answer is allowed
};

// The operation at `index` (0..kOperationCount-1), in the order they are shown.
const OperationInfo& OperationAt(int index);
const OperationInfo* FindOperation(int id);
bool IsOperation(int id);
// 0..kOperationCount-1, or -1 for anything else.
int OperationIndex(int id);

// The name and the key of any topic id: the seven operations, the retired
// ones, and the topics of the subjects that were dropped.
const char* TopicTitle(int id);
const char* TopicKey(int id);
Subject TopicSubject(int id);
const char* SubjectName(Subject subject);
const char* SubjectKey(Subject subject);

// One step of the ten-level course: how many digits the leading operand has,
// how far the number field may reach, how often a carry or borrow is forced,
// and how many operands a question has when nothing else is asked for.
struct Course {
    int digits = 1;
    int domain = 1;
    double carryBias = 0.0;
    int terms = 2;
};

const Course& CourseAt(int level);
double CarryBias(int difficulty);
// The level a question is really asked at: the level itself while every knob
// follows the course, otherwise what the knobs add up to.
int EffectiveDifficulty(int level, int digits, int terms, int domain);
// The name of a number field layer, 1 to kMaxDomain.
TextId DomainTitle(int layer);

// One of the operations in `mask` (bit i is operation i, 0 means all seven).
int PickOperation(int mask, std::mt19937& random);

// Writes one question of `operationId`. `level` is the step of the course;
// digits, terms and domain are the knobs, 0 leaving each to the course.
// `mask` is what else is being practised: it decides whether a chain mixes
// operations and whether its operands are wrapped in roots, logs or bases.
void GenerateQuestion(int operationId, int mask, int level, int digits, int terms, int domain,
    std::mt19937& random, Question& question);

// The digits of `value` in `base`, without a leading zero: "1011", "13".
std::string DigitsInBase(long long value, int base);
// The value of digits written in `base`. False when the text is not such a
// string of digits.
bool ParseInBase(const char* text, int base, double& value);

// Exposed for the tests: text helpers used to build prompts.
std::string Superscript(int value);
std::string Subscript(int value);

} // namespace smm
