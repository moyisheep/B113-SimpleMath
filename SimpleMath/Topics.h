#pragma once

#include "Strings.h"

#include <random>
#include <string>

namespace smm {

struct Question;

// The fields a question can come from. Arithmetic is the plain four-rules
// training; every other subject contributes the kinds of numeric calculations
// that come up in it. Nothing but numbers and operators is ever shown.
enum class Subject : int {
    Mixed = 0, // every unlocked subject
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

constexpr int kSubjectCount = 10; // concrete subjects, Arithmetic to Statistics

struct TopicInfo {
    int id = 0;              // 1..kOperationCount for arithmetic, 100 + index otherwise
    Subject subject = Subject::Arithmetic;
    const char* key = "";    // stable key, stored with every attempt
    TextId title = T_Count;  // short label shown above the question
    int minDifficulty = 1;   // lowest difficulty at which the topic is asked
    double extraSeconds = 0.0; // added to the "fast" time limit
};

const char* SubjectName(Subject subject);
const char* SubjectKey(Subject subject);
// Every subject can be chosen at any time, and mixed practice draws from all
// of them from the first question on: levels never lock a subject or a level.

// Picks the subject for one question of mixed practice. `mask` limits the
// choice: bit i is subject i, 0 means every subject.
Subject PickSubject(Subject subject, std::mt19937& random, int mask = 0);
// The subject a mask stands for: the one it holds, or "mixed" for several.
Subject SubjectOfMask(int mask);

// Number of non-arithmetic topics.
int TopicCount();
const TopicInfo& Topic(int index);
// The first `count` topics of a subject, in table order.
int FirstTopicOf(Subject subject);
int TopicsInSubject(Subject subject);
// Lowest difficulty at which a subject has anything to ask.
int LowestDifficulty(Subject subject);

// Looks a topic up by id; returns null for an unknown one.
const TopicInfo* FindTopic(int id);
const char* TopicTitle(int id);
const char* TopicKey(int id);
Subject TopicSubject(int id);

// Picks the subject for one question of mixed practice.
Subject PickSubject(Subject subject, std::mt19937& random);

// Writes one question of `topic` (0 = any topic of the subject that fits the
// difficulty) into `question`. `difficulty` is raised to the topic's minimum.
void GenerateTopic(Subject subject, int topic, int difficulty, std::mt19937& random,
    Question& question);

// Exposed for the tests: text helpers used to build prompts.
std::string Superscript(int value);
std::string Subscript(int value);

} // namespace smm
