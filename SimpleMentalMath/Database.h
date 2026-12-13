#pragma once

#include "Training.h"

#include <set>
#include <string>
#include <vector>

struct sqlite3;

namespace smm {

struct Profile {
    int totalXp = 0;
    int bestStreak = 0;
};

struct DailyStat {
    std::string day;
    int answered = 0;
    int correct = 0;
    int xp = 0;
};

struct SessionRecord {
    long long id = 0;
    std::string startedAt;
    TrainingMode mode = TrainingMode::Practice;
    int answered = 0;
    int correct = 0;
    int xpEarned = 0;
    double durationSeconds = 0.0;
};

struct OperationStat {
    Operation operation = Operation::Mixed;
    int answered = 0;
    int correct = 0;
    double averageSeconds = 0.0;
};

struct Statistics {
    int totalSessions = 0;
    int totalAnswered = 0;
    int totalCorrect = 0;
    int bestStreak = 0;
    int todayAnswered = 0;
    int todayCorrect = 0;
    int dailyStreak = 0;
    double averageSeconds = 0.0;
    std::vector<DailyStat> week;
    std::vector<SessionRecord> recentSessions;
    std::vector<OperationStat> operations;
};

class Database {
public:
    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool Open(const std::string& path);
    void Close();
    bool IsOpen() const { return database_ != nullptr; }
    const std::string& LastError() const { return lastError_; }

    Profile LoadProfile();
    Statistics LoadStatistics();
    bool SaveSession(const SessionSummary& summary, int newTotalXp);
    std::vector<Question> LoadReviewQuestions(int limit = 20);

    std::set<std::string> LoadAchievements();
    bool UnlockAchievement(const std::string& id);

    int GetSetting(const std::string& key, int fallback);
    bool SetSetting(const std::string& key, int value);

private:
    bool Execute(const char* sql);
    bool CreateSchema();

    sqlite3* database_ = nullptr;
    std::string lastError_;
};

} // namespace smm
