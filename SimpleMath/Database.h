#pragma once

#include "Training.h"

#include <string>
#include <vector>

struct sqlite3;

namespace smm {

struct Profile {
    int totalXp = 0;
    int bestStreak = 0;
};

struct ProfileInfo {
    long long id = 0;
    std::string name;
    int totalXp = 0;
    int bestStreak = 0;
    int answered = 0;        // questions ever submitted under this account
    std::string lastSeen;    // when it was last used: "YYYY-MM-DD HH:MM:SS"
};

struct DailyStat {
    std::string day;              // MM-DD
    int answered = 0;             // submissions
    int firstTry = 0;             // first submissions
    int firstTryCorrect = 0;      // first submissions that were correct
    int xp = 0;
    double medianSeconds = 0.0;   // median of first-try correct answers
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

struct AttemptRecord {
    std::string createdAt;
    std::string displayTime;       // prepared by the application for the history table
    std::string displayExpression;
    Question question;
    std::string storedExpression;  // expression text as saved with the attempt
    double givenAnswer = 0.0;
    bool correct = false;
    bool firstTry = false;
    bool skipped = false;          // passed over: neither right nor wrong
    int retryCount = 0;
    double elapsedSeconds = 0.0;
    int xpEarned = 0;
};

struct TopicStat {
    Subject subject = Subject::Arithmetic;
    int topic = 0;
    int difficulty = 0;
    int answered = 0;
    int firstTry = 0;             // first submissions
    int firstTryCorrect = 0;
    int samples = 0;              // first-try correct answers behind the medians
    int recentSamples = 0;
    double medianSeconds = 0.0;   // history
    double recentMedianSeconds = 0.0; // most recent 20
    double speedChange = 0.0;     // (recent - history) / history; negative is faster
};

struct Statistics {
    int totalSessions = 0;
    int totalAnswered = 0;
    int totalCorrect = 0;
    int firstSubmissions = 0;
    int firstTryCorrect = 0;
    int bestStreak = 0;
    int todayAnswered = 0;
    int todayCorrect = 0;
    int totalDays = 0;          // days with at least one answer, ever
    int longestStreak = 0;      // longest run of consecutive days
    int totalSkipped = 0;       // questions passed over, ever
    int todaySkipped = 0;       // questions passed over today
    double averageSeconds = 0.0;  // median of the most recent first-try correct answers
    int medianSamples = 0;        // how many answers that median is based on
    std::vector<DailyStat> week;
    std::vector<SessionRecord> recentSessions;
    std::vector<TopicStat> topics;
};

class Database {
public:
    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // `defaultProfileName` names the first account when the database is new.
    bool Open(const std::string& path, const std::string& defaultProfileName = "");
    void Close();
    bool IsOpen() const { return database_ != nullptr; }
    const std::string& LastError() const { return lastError_; }

    Profile LoadProfile();
    Statistics LoadStatistics();
    std::vector<AttemptRecord> LoadRecentAttempts(int limit, int days = 0);
    bool SaveSession(const SessionSummary& summary, int newTotalXp);
    bool BeginSession(const TrainingSettings& settings);
    bool SaveAttempt(const Attempt& attempt, int xpDelta, int streak);
    bool FinishSession(const SessionSummary& summary);
    std::vector<Question> LoadReviewQuestions(int limit = 20);
    // Writes every answer of the account in use to a CSV file, oldest first.
    // False when the file cannot be written.
    bool ExportAttempts(const std::string& path, int& count);

    int GetSetting(const std::string& key, int fallback);
    bool SetSetting(const std::string& key, int value);
    // Settings that belong to the account in use. A value saved by an older
    // version, before accounts existed, is used until the account saves its own.
    int GetProfileSetting(const std::string& key, int fallback);
    bool SetProfileSetting(const std::string& key, int value);

    // Accounts. Everything that is practised, earned or remembered belongs to
    // the active one; an account is nothing more than a name that tells apart
    // the people sharing this computer.
    long long ActiveProfile() const { return activeProfileId_; }
    const std::string& ActiveProfileName() const { return activeProfileName_; }
    // Switches to the account with this name and creates it when it is new.
    // Returns its id, or 0 when the name is empty.
    long long SwitchProfile(const std::string& name);
    bool SwitchProfile(long long id);
    // The id of the account with this name, or 0 when there is none.
    long long FindProfile(const std::string& name);
    // Adds an account. Returns its id, or 0 when the name is empty or taken.
    long long CreateProfile(const std::string& name);
    // Gives an account a new name. False when the name is empty or taken by
    // another account.
    bool RenameProfile(long long id, const std::string& name);
    // Removes an account with everything it owns: answers, sessions, settings.
    // False when it is the only account left.
    bool DeleteProfile(long long id);
    std::vector<ProfileInfo> ListProfiles(int limit = 50);
    // Number of accounts, for a const view of the database.
    int ProfileCount() const { return profileCount_; }

private:
    bool Execute(const char* sql);
    bool ExecuteIgnoreDuplicate(const char* sql);
    bool CreateSchema();
    void RepairSessions();
    // Median of elapsed_seconds over the rows matching `filter`, optionally
    // limited to the most recent `recentLimit` rows. Computed inside SQLite.
    bool MedianSeconds(const std::string& filter, int recentLimit, double& median, int& samples);

    sqlite3* database_ = nullptr;
    long long activeSessionId_ = 0;
    long long activeProfileId_ = 0;
    std::string activeProfileName_;
    int profileCount_ = 0;
    std::string lastError_;
};

// Returns the database file to use inside `preferenceDirectory` (the folder
// SDL_GetPrefPath returns). A database left by the previous project name is
// moved there on first use, so experience and history are kept. If it cannot
// be moved, the old location is returned.
std::string ResolveDatabasePath(const std::string& preferenceDirectory);

} // namespace smm
