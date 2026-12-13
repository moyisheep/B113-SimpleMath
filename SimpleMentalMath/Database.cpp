#include "Database.h"

#include <sqlite3.h>

#include <algorithm>
#include <map>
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
    if (key == "square") return Operation::Square;
    if (key == "square_root") return Operation::SquareRoot;
    if (key == "percentage") return Operation::Percentage;
    return Operation::Mixed;
}

TrainingMode ParseMode(const char* value) {
    const std::string key = value ? value : "";
    if (key == "sprint") return TrainingMode::Sprint;
    if (key == "survival") return TrainingMode::Survival;
    if (key == "adaptive") return TrainingMode::Adaptive;
    if (key == "review") return TrainingMode::Review;
    if (key == "continuous") return TrainingMode::Continuous;
    if (key == "fixed") return TrainingMode::Fixed;
    return TrainingMode::Practice;
}

const char* ColumnText(sqlite3_stmt* statement, int column) {
    return reinterpret_cast<const char*>(sqlite3_column_text(statement, column));
}

int QueryInt(sqlite3* database, const char* sql) {
    Statement statement(database, sql);
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) return 0;
    return sqlite3_column_int(statement.get(), 0);
}

double Median(std::vector<double>& samples) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end());
    const std::size_t middle = samples.size() / 2;
    return samples.size() % 2 == 1 ? samples[middle]
        : (samples[middle - 1] + samples[middle]) / 2.0;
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

bool Database::ExecuteIgnoreDuplicate(const char* sql) {
    char* message = nullptr;
    if (sqlite3_exec(database_, sql, nullptr, nullptr, &message) != SQLITE_OK) {
        const std::string error = message ? message : sqlite3_errmsg(database_);
        sqlite3_free(message);
        if (error.find("duplicate column") == std::string::npos) {
            lastError_ = error;
            return false;
        }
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
    if (!CreateSchema()) return false;
    RepairSessions();
    activeSessionId_ = QueryInt(database_, "SELECT COALESCE(MAX(id),0) FROM sessions;");
    return true;
}

bool Database::CreateSchema() {
    if (!Execute("PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;")) {
        return false;
    }
    const char* schema =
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
        "CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value INTEGER NOT NULL);";
    if (!Execute(schema)) return false;
    // Columns added after the first release; existing databases keep their rows.
    if (!ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN first_try INTEGER NOT NULL DEFAULT 1;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN retry_count INTEGER NOT NULL DEFAULT 0;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN event_id INTEGER NOT NULL DEFAULT 0;")) {
        return false;
    }
    return Execute("UPDATE attempts SET event_id=id WHERE event_id=0;"
        "CREATE INDEX IF NOT EXISTS idx_attempts_skill ON attempts(operation,difficulty,is_correct,id);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_first ON attempts(first_try,is_correct,id);"
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_attempts_event ON attempts(event_id);");
}

void Database::RepairSessions() {
    // A session interrupted by a crash keeps its zeroed summary: rebuild it
    // from the attempts that were saved one by one.
    Execute("UPDATE sessions SET "
        "answered=(SELECT COUNT(*) FROM attempts a WHERE a.session_id=sessions.id),"
        "correct=(SELECT COALESCE(SUM(a.is_correct),0) FROM attempts a WHERE a.session_id=sessions.id),"
        "xp_earned=(SELECT COALESCE(SUM(a.xp_earned),0) FROM attempts a WHERE a.session_id=sessions.id),"
        "duration_seconds=MAX(0,(SELECT (julianday(MAX(a.created_at))-julianday(MIN(a.created_at)))*86400 "
        "FROM attempts a WHERE a.session_id=sessions.id)) "
        "WHERE answered=0 AND EXISTS(SELECT 1 FROM attempts a WHERE a.session_id=sessions.id);");
    // Sessions that never received an answer and are not from today are noise.
    Execute("DELETE FROM sessions WHERE answered=0 "
        "AND NOT EXISTS(SELECT 1 FROM attempts a WHERE a.session_id=sessions.id) "
        "AND started_at<datetime('now','localtime','-1 day');");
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

bool Database::BeginSession(const TrainingSettings& settings) {
    if (!database_) return false;
    Statement session(database_,
        "INSERT INTO sessions(mode,operation,difficulty,duration_seconds,answered,correct,best_streak,xp_earned) "
        "VALUES(?,?,?,0,0,0,0,0);");
    if (!session.Valid()) return false;
    sqlite3_bind_text(session.get(), 1, ModeKey(settings.mode), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(session.get(), 2, OperationKey(settings.operation), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(session.get(), 3, settings.difficulty);
    if (sqlite3_step(session.get()) != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(database_);
        return false;
    }
    activeSessionId_ = sqlite3_last_insert_rowid(database_);
    return true;
}

bool Database::SaveAttempt(const Attempt& attempt, int xpDelta, int streak) {
    if (!database_ || activeSessionId_ <= 0) return false;
    if (!Execute("BEGIN IMMEDIATE;")) return false;
    bool success = false;
    do {
        Statement item(database_,
            "INSERT INTO attempts(session_id,left_operand,right_operand,expression,operation,difficulty,"
            "given_answer,correct_answer,is_correct,elapsed_seconds,xp_earned,first_try,retry_count,event_id) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
        if (!item.Valid()) break;
        const std::string expression = attempt.question.Expression();
        sqlite3_bind_int64(item.get(), 1, activeSessionId_);
        sqlite3_bind_int(item.get(), 2, attempt.question.left);
        sqlite3_bind_int(item.get(), 3, attempt.question.right);
        sqlite3_bind_text(item.get(), 4, expression.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(item.get(), 5, OperationKey(attempt.question.operation), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(item.get(), 6, attempt.question.difficulty);
        sqlite3_bind_int(item.get(), 7, attempt.givenAnswer);
        sqlite3_bind_int(item.get(), 8, attempt.question.answer);
        sqlite3_bind_int(item.get(), 9, attempt.correct ? 1 : 0);
        sqlite3_bind_double(item.get(), 10, attempt.elapsedSeconds);
        sqlite3_bind_int(item.get(), 11, xpDelta);
        sqlite3_bind_int(item.get(), 12, attempt.firstTry ? 1 : 0);
        sqlite3_bind_int(item.get(), 13, attempt.retryCount);
        sqlite3_bind_int64(item.get(), 14, attempt.eventId);
        if (sqlite3_step(item.get()) != SQLITE_DONE) break;

        Statement profile(database_,
            "UPDATE profile SET total_xp=MAX(0,total_xp+?),best_streak=MAX(best_streak,?) WHERE id=1;");
        if (!profile.Valid()) break;
        sqlite3_bind_int(profile.get(), 1, xpDelta);
        sqlite3_bind_int(profile.get(), 2, std::max(0, streak));
        if (sqlite3_step(profile.get()) != SQLITE_DONE) break;
        success = Execute("COMMIT;");
    } while (false);
    if (!success) {
        lastError_ = sqlite3_errmsg(database_);
        Execute("ROLLBACK;");
    }
    return success;
}

bool Database::FinishSession(const SessionSummary& summary) {
    if (!database_ || activeSessionId_ <= 0) return false;
    Statement session(database_,
        "UPDATE sessions SET duration_seconds=?,answered=?,correct=?,best_streak=?,xp_earned=? WHERE id=?;");
    if (!session.Valid()) return false;
    sqlite3_bind_double(session.get(), 1, std::max(0.0, summary.durationSeconds));
    sqlite3_bind_int(session.get(), 2, summary.answered);
    sqlite3_bind_int(session.get(), 3, summary.correct);
    sqlite3_bind_int(session.get(), 4, summary.bestStreak);
    sqlite3_bind_int(session.get(), 5, summary.xpDelta);
    sqlite3_bind_int64(session.get(), 6, activeSessionId_);
    const bool success = sqlite3_step(session.get()) == SQLITE_DONE;
    if (!success) lastError_ = sqlite3_errmsg(database_);
    return success;
}

bool Database::SaveSession(const SessionSummary& summary, int newTotalXp) {
    if (!database_ || summary.answered <= 0 || !BeginSession(summary.settings)) return false;
    for (const Attempt& attempt : summary.attempts) {
        if (!SaveAttempt(attempt, attempt.xpDelta, summary.bestStreak)) return false;
    }
    if (!FinishSession(summary)) return false;
    Statement profile(database_, "UPDATE profile SET total_xp=? WHERE id=1;");
    if (!profile.Valid()) return false;
    sqlite3_bind_int(profile.get(), 1, std::max(0, newTotalXp));
    return sqlite3_step(profile.get()) == SQLITE_DONE;
}

std::vector<AttemptRecord> Database::LoadRecentAttempts(int limit, int days) {
    std::vector<AttemptRecord> records;
    if (!database_) return records;
    Statement statement(database_,
        "SELECT created_at,left_operand,right_operand,correct_answer,operation,difficulty,given_answer,"
        "is_correct,first_try,retry_count,elapsed_seconds,xp_earned FROM attempts "
        "WHERE (?=0 OR date(created_at)>=date('now','localtime',?)) ORDER BY id DESC LIMIT ?;");
    if (!statement.Valid()) return records;
    sqlite3_bind_int(statement.get(), 1, days);
    const std::string since = "-" + std::to_string(std::max(0, days)) + " day";
    sqlite3_bind_text(statement.get(), 2, since.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement.get(), 3, std::max(1, std::min(1000, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        AttemptRecord record;
        record.createdAt = ColumnText(statement.get(), 0);
        record.question.left = sqlite3_column_int(statement.get(), 1);
        record.question.right = sqlite3_column_int(statement.get(), 2);
        record.question.answer = sqlite3_column_int(statement.get(), 3);
        record.question.operation = ParseOperation(ColumnText(statement.get(), 4));
        record.question.difficulty = sqlite3_column_int(statement.get(), 5);
        record.givenAnswer = sqlite3_column_int(statement.get(), 6);
        record.correct = sqlite3_column_int(statement.get(), 7) != 0;
        record.firstTry = sqlite3_column_int(statement.get(), 8) != 0;
        record.retryCount = sqlite3_column_int(statement.get(), 9);
        record.elapsedSeconds = sqlite3_column_double(statement.get(), 10);
        record.xpEarned = sqlite3_column_int(statement.get(), 11);
        records.push_back(std::move(record));
    }
    return records;
}

Statistics Database::LoadStatistics() {
    Statistics statistics;
    if (!database_) return statistics;

    {
        Statement totals(database_,
            "SELECT COUNT(*),COALESCE(SUM(is_correct),0),COALESCE(SUM(first_try),0),"
            "COALESCE(SUM(CASE WHEN first_try=1 AND is_correct=1 THEN 1 ELSE 0 END),0) FROM attempts;");
        if (totals.Valid() && sqlite3_step(totals.get()) == SQLITE_ROW) {
            statistics.totalAnswered = sqlite3_column_int(totals.get(), 0);
            statistics.totalCorrect = sqlite3_column_int(totals.get(), 1);
            statistics.firstSubmissions = sqlite3_column_int(totals.get(), 2);
            statistics.firstTryCorrect = sqlite3_column_int(totals.get(), 3);
        }
    }
    statistics.totalSessions = QueryInt(database_, "SELECT COUNT(*) FROM sessions;");
    statistics.bestStreak = QueryInt(database_, "SELECT best_streak FROM profile WHERE id=1;");
    statistics.todayAnswered = QueryInt(database_,
        "SELECT COUNT(*) FROM attempts WHERE date(created_at)=date('now','localtime');");
    statistics.todayCorrect = QueryInt(database_,
        "SELECT COALESCE(SUM(is_correct),0) FROM attempts WHERE date(created_at)=date('now','localtime');");
    statistics.dailyStreak = QueryInt(database_,
        "WITH RECURSIVE dates(day) AS ("
        "SELECT CASE WHEN EXISTS(SELECT 1 FROM attempts WHERE date(created_at)=date('now','localtime')) "
        "THEN date('now','localtime') ELSE date('now','localtime','-1 day') END "
        "WHERE EXISTS(SELECT 1 FROM attempts) "
        "UNION ALL SELECT date(day,'-1 day') FROM dates "
        "WHERE EXISTS(SELECT 1 FROM attempts WHERE date(created_at)=date(day,'-1 day'))"
        ") SELECT COUNT(*) FROM dates;");

    // Answer times behind every speed figure: first submissions that were
    // correct, newest first. Retries and wrong answers are never counted.
    std::vector<double> allTimes;
    std::map<std::pair<int, int>, std::vector<double>> timesBySkill;
    std::map<std::string, std::vector<double>> timesByDay;
    {
        Statement times(database_,
            "SELECT operation,difficulty,date(created_at),elapsed_seconds FROM attempts "
            "WHERE first_try=1 AND is_correct=1 ORDER BY id DESC;");
        while (times.Valid() && sqlite3_step(times.get()) == SQLITE_ROW) {
            const double seconds = sqlite3_column_double(times.get(), 3);
            allTimes.push_back(seconds);
            timesBySkill[{static_cast<int>(ParseOperation(ColumnText(times.get(), 0))),
                sqlite3_column_int(times.get(), 1)}].push_back(seconds);
            timesByDay[ColumnText(times.get(), 2)].push_back(seconds);
        }
    }
    statistics.averageSeconds = Median(allTimes);

    {
        Statement week(database_,
            "WITH RECURSIVE days(day) AS ("
            "SELECT date('now','localtime','-6 day') UNION ALL "
            "SELECT date(day,'+1 day') FROM days WHERE day<date('now','localtime')) "
            "SELECT day,strftime('%m-%d',day),"
            "(SELECT COUNT(*) FROM attempts a WHERE date(a.created_at)=day),"
            "(SELECT COALESCE(SUM(a.first_try),0) FROM attempts a WHERE date(a.created_at)=day),"
            "(SELECT COALESCE(SUM(CASE WHEN a.first_try=1 AND a.is_correct=1 THEN 1 ELSE 0 END),0) "
            "FROM attempts a WHERE date(a.created_at)=day),"
            "(SELECT COALESCE(SUM(a.xp_earned),0) FROM attempts a WHERE date(a.created_at)=day) "
            "FROM days;");
        while (week.Valid() && sqlite3_step(week.get()) == SQLITE_ROW) {
            DailyStat day;
            const std::string key = ColumnText(week.get(), 0);
            day.day = ColumnText(week.get(), 1);
            day.answered = sqlite3_column_int(week.get(), 2);
            day.firstTry = sqlite3_column_int(week.get(), 3);
            day.firstTryCorrect = sqlite3_column_int(week.get(), 4);
            day.xp = sqlite3_column_int(week.get(), 5);
            const auto found = timesByDay.find(key);
            if (found != timesByDay.end()) {
                std::vector<double> samples = found->second;
                day.medianSeconds = Median(samples);
            }
            statistics.week.push_back(std::move(day));
        }
    }

    {
        Statement recent(database_,
            "SELECT id,started_at,mode,answered,correct,xp_earned,duration_seconds "
            "FROM sessions WHERE answered>0 ORDER BY id DESC LIMIT 12;");
        while (recent.Valid() && sqlite3_step(recent.get()) == SQLITE_ROW) {
            SessionRecord record;
            record.id = sqlite3_column_int64(recent.get(), 0);
            record.startedAt = ColumnText(recent.get(), 1);
            record.mode = ParseMode(ColumnText(recent.get(), 2));
            record.answered = sqlite3_column_int(recent.get(), 3);
            record.correct = sqlite3_column_int(recent.get(), 4);
            record.xpEarned = sqlite3_column_int(recent.get(), 5);
            record.durationSeconds = sqlite3_column_double(recent.get(), 6);
            statistics.recentSessions.push_back(std::move(record));
        }
    }

    {
        Statement operations(database_,
            "SELECT operation,difficulty,COUNT(*),COALESCE(SUM(first_try),0),"
            "COALESCE(SUM(CASE WHEN first_try=1 AND is_correct=1 THEN 1 ELSE 0 END),0) "
            "FROM attempts GROUP BY operation,difficulty;");
        while (operations.Valid() && sqlite3_step(operations.get()) == SQLITE_ROW) {
            OperationStat stat;
            stat.operation = ParseOperation(ColumnText(operations.get(), 0));
            stat.difficulty = sqlite3_column_int(operations.get(), 1);
            stat.answered = sqlite3_column_int(operations.get(), 2);
            stat.firstTry = sqlite3_column_int(operations.get(), 3);
            stat.firstTryCorrect = sqlite3_column_int(operations.get(), 4);
            std::vector<double> samples = timesBySkill[{static_cast<int>(stat.operation), stat.difficulty}];
            stat.samples = static_cast<int>(samples.size());
            stat.recentSamples = std::min(20, stat.samples);
            stat.medianSeconds = Median(samples);
            samples.resize(static_cast<std::size_t>(stat.recentSamples));
            stat.recentMedianSeconds = Median(samples);
            stat.speedChange = stat.recentMedianSeconds > 0.0 && stat.medianSeconds > 0.0
                ? (stat.recentMedianSeconds - stat.medianSeconds) / stat.medianSeconds : 0.0;
            statistics.operations.push_back(std::move(stat));
        }
    }
    std::sort(statistics.operations.begin(), statistics.operations.end(),
        [](const OperationStat& left, const OperationStat& right) {
            if (left.operation != right.operation) return left.operation < right.operation;
            return left.difficulty < right.difficulty;
        });
    return statistics;
}

std::vector<Question> Database::LoadReviewQuestions(int limit) {
    std::vector<Question> questions;
    if (!database_) return questions;
    Statement statement(database_,
        "SELECT left_operand,right_operand,operation,difficulty,correct_answer FROM attempts "
        "WHERE is_correct=0 GROUP BY left_operand,right_operand,operation ORDER BY MAX(id) DESC LIMIT ?;");
    if (!statement.Valid()) return questions;
    sqlite3_bind_int(statement.get(), 1, std::max(1, std::min(100, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        Question question;
        question.left = sqlite3_column_int(statement.get(), 0);
        question.right = sqlite3_column_int(statement.get(), 1);
        question.operation = ParseOperation(ColumnText(statement.get(), 2));
        question.difficulty = sqlite3_column_int(statement.get(), 3);
        question.answer = sqlite3_column_int(statement.get(), 4);
        questions.push_back(question);
    }
    return questions;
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
