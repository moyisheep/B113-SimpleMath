#include "Database.h"

#include <sqlite3.h>

#include <algorithm>
#include <utility>

namespace smm {
namespace {

class Statement {
public:
    Statement(sqlite3* database, const char* sql) : database_(database) {
        if (sqlite3_prepare_v2(database, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            statement_ = nullptr;
        }
    }
    ~Statement() { sqlite3_finalize(statement_); }
    bool Valid() const { return statement_ != nullptr; }
    sqlite3_stmt* get() const { return statement_; }
private:
    sqlite3* database_ = nullptr;
    sqlite3_stmt* statement_ = nullptr;
};

Operation ParseOperation(const char* value) {
    const std::string key = value ? value : "";
    if (key == "addition") return Operation::Addition;
    if (key == "subtraction") return Operation::Subtraction;
    if (key == "multiplication") return Operation::Multiplication;
    if (key == "division") return Operation::Division;
    return Operation::Mixed;
}

TrainingMode ParseMode(const char* value) {
    const std::string key = value ? value : "";
    if (key == "sprint") return TrainingMode::Sprint;
    if (key == "survival") return TrainingMode::Survival;
    if (key == "adaptive") return TrainingMode::Adaptive;
    if (key == "review") return TrainingMode::Review;
    return TrainingMode::Practice;
}

int QueryInt(sqlite3* database, const char* sql) {
    Statement statement(database, sql);
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) {
        return 0;
    }
    return sqlite3_column_int(statement.get(), 0);
}

double QueryDouble(sqlite3* database, const char* sql) {
    Statement statement(database, sql);
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) {
        return 0.0;
    }
    return sqlite3_column_double(statement.get(), 0);
}

} // namespace

Database::~Database() {
    Close();
}

void Database::Close() {
    if (database_) {
        sqlite3_close(database_);
        database_ = nullptr;
    }
}

bool Database::Execute(const char* sql) {
    char* message = nullptr;
    if (sqlite3_exec(database_, sql, nullptr, nullptr, &message) != SQLITE_OK) {
        lastError_ = message ? message : sqlite3_errmsg(database_);
        sqlite3_free(message);
        return false;
    }
    return true;
}

bool Database::Open(const std::string& path) {
    Close();
    if (sqlite3_open(path.c_str(), &database_) != SQLITE_OK) {
        lastError_ = database_ ? sqlite3_errmsg(database_) : "无法打开 SQLite 数据库";
        Close();
        return false;
    }
    sqlite3_busy_timeout(database_, 3000);
    return CreateSchema();
}

bool Database::CreateSchema() {
    if (!Execute("PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;")) {
        return false;
    }
    return Execute(
        "CREATE TABLE IF NOT EXISTS profile("
        "id INTEGER PRIMARY KEY CHECK(id=1),"
        "total_xp INTEGER NOT NULL DEFAULT 0,"
        "best_streak INTEGER NOT NULL DEFAULT 0,"
        "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));"
        "INSERT OR IGNORE INTO profile(id) VALUES(1);"
        "CREATE TABLE IF NOT EXISTS sessions("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "mode TEXT NOT NULL, operation TEXT NOT NULL, difficulty INTEGER NOT NULL,"
        "started_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
        "duration_seconds REAL NOT NULL, answered INTEGER NOT NULL, correct INTEGER NOT NULL,"
        "best_streak INTEGER NOT NULL, xp_earned INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS attempts("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, session_id INTEGER NOT NULL,"
        "left_operand INTEGER NOT NULL, right_operand INTEGER NOT NULL,"
        "expression TEXT NOT NULL, operation TEXT NOT NULL, difficulty INTEGER NOT NULL,"
        "given_answer INTEGER NOT NULL, correct_answer INTEGER NOT NULL,"
        "is_correct INTEGER NOT NULL, elapsed_seconds REAL NOT NULL, xp_earned INTEGER NOT NULL,"
        "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
        "FOREIGN KEY(session_id) REFERENCES sessions(id) ON DELETE CASCADE);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_created ON attempts(created_at);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_wrong ON attempts(is_correct,id);"
        "CREATE TABLE IF NOT EXISTS achievements("
        "id TEXT PRIMARY KEY, unlocked_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));"
        "CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value INTEGER NOT NULL);");
}

Profile Database::LoadProfile() {
    Profile profile;
    Statement statement(database_, "SELECT total_xp,best_streak FROM profile WHERE id=1;");
    if (statement.Valid() && sqlite3_step(statement.get()) == SQLITE_ROW) {
        profile.totalXp = sqlite3_column_int(statement.get(), 0);
        profile.bestStreak = sqlite3_column_int(statement.get(), 1);
    }
    return profile;
}

bool Database::SaveSession(const SessionSummary& summary, int newTotalXp) {
    if (!database_ || summary.answered <= 0) {
        return false;
    }
    if (!Execute("BEGIN IMMEDIATE;")) {
        return false;
    }

    bool success = false;
    do {
        Statement session(database_,
            "INSERT INTO sessions(mode,operation,difficulty,duration_seconds,answered,correct,best_streak,xp_earned) "
            "VALUES(?,?,?,?,?,?,?,?);");
        if (!session.Valid()) break;
        sqlite3_bind_text(session.get(), 1, ModeKey(summary.settings.mode), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(session.get(), 2, OperationKey(summary.settings.operation), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(session.get(), 3, summary.settings.difficulty);
        sqlite3_bind_double(session.get(), 4, summary.durationSeconds);
        sqlite3_bind_int(session.get(), 5, summary.answered);
        sqlite3_bind_int(session.get(), 6, summary.correct);
        sqlite3_bind_int(session.get(), 7, summary.bestStreak);
        sqlite3_bind_int(session.get(), 8, summary.xpEarned);
        if (sqlite3_step(session.get()) != SQLITE_DONE) break;
        const long long sessionId = sqlite3_last_insert_rowid(database_);

        for (const Attempt& attempt : summary.attempts) {
            Statement item(database_,
                "INSERT INTO attempts(session_id,left_operand,right_operand,expression,operation,difficulty,"
                "given_answer,correct_answer,is_correct,elapsed_seconds,xp_earned) VALUES(?,?,?,?,?,?,?,?,?,?,?);");
            if (!item.Valid()) break;
            const std::string expression = attempt.question.Expression();
            sqlite3_bind_int64(item.get(), 1, sessionId);
            sqlite3_bind_int(item.get(), 2, attempt.question.left);
            sqlite3_bind_int(item.get(), 3, attempt.question.right);
            sqlite3_bind_text(item.get(), 4, expression.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(item.get(), 5, OperationKey(attempt.question.operation), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(item.get(), 6, attempt.question.difficulty);
            sqlite3_bind_int(item.get(), 7, attempt.givenAnswer);
            sqlite3_bind_int(item.get(), 8, attempt.question.answer);
            sqlite3_bind_int(item.get(), 9, attempt.correct ? 1 : 0);
            sqlite3_bind_double(item.get(), 10, attempt.elapsedSeconds);
            sqlite3_bind_int(item.get(), 11, attempt.xpEarned);
            if (sqlite3_step(item.get()) != SQLITE_DONE) {
                lastError_ = sqlite3_errmsg(database_);
                Execute("ROLLBACK;");
                return false;
            }
        }

        Statement profile(database_, "UPDATE profile SET total_xp=?,best_streak=MAX(best_streak,?) WHERE id=1;");
        if (!profile.Valid()) break;
        sqlite3_bind_int(profile.get(), 1, std::max(0, newTotalXp));
        sqlite3_bind_int(profile.get(), 2, summary.bestStreak);
        if (sqlite3_step(profile.get()) != SQLITE_DONE) break;
        success = Execute("COMMIT;");
    } while (false);

    if (!success) {
        lastError_ = sqlite3_errmsg(database_);
        Execute("ROLLBACK;");
    }
    return success;
}

Statistics Database::LoadStatistics() {
    Statistics statistics;
    if (!database_) return statistics;
    statistics.totalSessions = QueryInt(database_, "SELECT COUNT(*) FROM sessions;");
    statistics.totalAnswered = QueryInt(database_, "SELECT COUNT(*) FROM attempts;");
    statistics.totalCorrect = QueryInt(database_, "SELECT COALESCE(SUM(is_correct),0) FROM attempts;");
    statistics.bestStreak = QueryInt(database_, "SELECT best_streak FROM profile WHERE id=1;");
    statistics.todayAnswered = QueryInt(database_,
        "SELECT COUNT(*) FROM attempts WHERE date(created_at)=date('now','localtime');");
    statistics.todayCorrect = QueryInt(database_,
        "SELECT COALESCE(SUM(is_correct),0) FROM attempts "
        "WHERE date(created_at)=date('now','localtime');");
    statistics.averageSeconds = QueryDouble(database_, "SELECT COALESCE(AVG(elapsed_seconds),0) FROM attempts;");
    statistics.dailyStreak = QueryInt(database_,
        "WITH RECURSIVE dates(day) AS ("
        "SELECT CASE WHEN EXISTS(SELECT 1 FROM attempts WHERE date(created_at)=date('now','localtime')) "
        "THEN date('now','localtime') ELSE date('now','localtime','-1 day') END "
        "WHERE EXISTS(SELECT 1 FROM attempts) "
        "UNION ALL SELECT date(day,'-1 day') FROM dates "
        "WHERE EXISTS(SELECT 1 FROM attempts WHERE date(created_at)=date(day,'-1 day'))"
        ") SELECT COUNT(*) FROM dates;");

    Statement week(database_,
        "WITH RECURSIVE days(day) AS ("
        "SELECT date('now','localtime','-6 day') UNION ALL "
        "SELECT date(day,'+1 day') FROM days WHERE day<date('now','localtime')) "
        "SELECT strftime('%m-%d',day),"
        "(SELECT COUNT(*) FROM attempts a WHERE date(a.created_at)=day),"
        "(SELECT COALESCE(SUM(a.is_correct),0) FROM attempts a WHERE date(a.created_at)=day),"
        "(SELECT COALESCE(SUM(a.xp_earned),0) FROM attempts a WHERE date(a.created_at)=day) FROM days;");
    while (week.Valid() && sqlite3_step(week.get()) == SQLITE_ROW) {
        DailyStat day;
        day.day = reinterpret_cast<const char*>(sqlite3_column_text(week.get(), 0));
        day.answered = sqlite3_column_int(week.get(), 1);
        day.correct = sqlite3_column_int(week.get(), 2);
        day.xp = sqlite3_column_int(week.get(), 3);
        statistics.week.push_back(std::move(day));
    }

    Statement recent(database_,
        "SELECT id,started_at,mode,answered,correct,xp_earned,duration_seconds FROM sessions ORDER BY id DESC LIMIT 12;");
    while (recent.Valid() && sqlite3_step(recent.get()) == SQLITE_ROW) {
        SessionRecord record;
        record.id = sqlite3_column_int64(recent.get(), 0);
        record.startedAt = reinterpret_cast<const char*>(sqlite3_column_text(recent.get(), 1));
        record.mode = ParseMode(reinterpret_cast<const char*>(sqlite3_column_text(recent.get(), 2)));
        record.answered = sqlite3_column_int(recent.get(), 3);
        record.correct = sqlite3_column_int(recent.get(), 4);
        record.xpEarned = sqlite3_column_int(recent.get(), 5);
        record.durationSeconds = sqlite3_column_double(recent.get(), 6);
        statistics.recentSessions.push_back(std::move(record));
    }

    Statement operations(database_,
        "SELECT operation,COUNT(*),SUM(is_correct),AVG(elapsed_seconds) FROM attempts GROUP BY operation ORDER BY operation;");
    while (operations.Valid() && sqlite3_step(operations.get()) == SQLITE_ROW) {
        OperationStat operation;
        operation.operation = ParseOperation(reinterpret_cast<const char*>(sqlite3_column_text(operations.get(), 0)));
        operation.answered = sqlite3_column_int(operations.get(), 1);
        operation.correct = sqlite3_column_int(operations.get(), 2);
        operation.averageSeconds = sqlite3_column_double(operations.get(), 3);
        statistics.operations.push_back(std::move(operation));
    }
    return statistics;
}

std::vector<Question> Database::LoadReviewQuestions(int limit) {
    std::vector<Question> questions;
    Statement statement(database_,
        "SELECT left_operand,right_operand,operation,difficulty,correct_answer FROM attempts "
        "WHERE is_correct=0 GROUP BY left_operand,right_operand,operation ORDER BY MAX(id) DESC LIMIT ?;");
    if (!statement.Valid()) return questions;
    sqlite3_bind_int(statement.get(), 1, std::max(1, std::min(100, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        Question question;
        question.left = sqlite3_column_int(statement.get(), 0);
        question.right = sqlite3_column_int(statement.get(), 1);
        question.operation = ParseOperation(reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 2)));
        question.difficulty = sqlite3_column_int(statement.get(), 3);
        question.answer = sqlite3_column_int(statement.get(), 4);
        questions.push_back(question);
    }
    return questions;
}

std::set<std::string> Database::LoadAchievements() {
    std::set<std::string> achievements;
    Statement statement(database_, "SELECT id FROM achievements;");
    while (statement.Valid() && sqlite3_step(statement.get()) == SQLITE_ROW) {
        achievements.insert(reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0)));
    }
    return achievements;
}

bool Database::UnlockAchievement(const std::string& id) {
    Statement statement(database_, "INSERT OR IGNORE INTO achievements(id) VALUES(?);");
    if (!statement.Valid()) return false;
    sqlite3_bind_text(statement.get(), 1, id.c_str(), -1, SQLITE_TRANSIENT);
    return sqlite3_step(statement.get()) == SQLITE_DONE && sqlite3_changes(database_) > 0;
}

int Database::GetSetting(const std::string& key, int fallback) {
    Statement statement(database_, "SELECT value FROM settings WHERE key=?;");
    if (!statement.Valid()) return fallback;
    sqlite3_bind_text(statement.get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return fallback;
    return sqlite3_column_int(statement.get(), 0);
}

bool Database::SetSetting(const std::string& key, int value) {
    Statement statement(database_, "INSERT INTO settings(key,value) VALUES(?,?) "
        "ON CONFLICT(key) DO UPDATE SET value=excluded.value;");
    if (!statement.Valid()) return false;
    sqlite3_bind_text(statement.get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement.get(), 2, value);
    return sqlite3_step(statement.get()) == SQLITE_DONE;
}

} // namespace smm
