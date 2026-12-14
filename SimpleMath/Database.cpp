#include "Database.h"

#include "Strings.h"

#include <sqlite3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <system_error>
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
    if (key == "sequence") return Operation::Sequence;
    if (key == "circle") return Operation::Circle;
    if (key == "cube") return Operation::Cube;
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

std::string QueryText(sqlite3* database, const char* sql) {
    Statement statement(database, sql);
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) return std::string();
    const char* text = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0));
    return text ? text : "";
}

// Days since 1970-01-01 for a "YYYY-MM-DD" date; -1 when the text is not a date.
int DayNumber(const std::string& date) {
    if (date.size() < 10 || date[4] != '-' || date[7] != '-') return -1;
    const auto number = [&](std::size_t offset, std::size_t length) {
        int value = 0;
        for (std::size_t index = 0; index < length; ++index) {
            const char character = date[offset + index];
            if (character < '0' || character > '9') return -1;
            value = value * 10 + (character - '0');
        }
        return value;
    };
    int year = number(0, 4);
    const int month = number(5, 2);
    const int day = number(8, 2);
    if (year < 0 || month < 1 || month > 12 || day < 1 || day > 31) return -1;
    year -= month <= 2 ? 1 : 0;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const int yearOfEra = year - era * 400;
    const int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + dayOfEra - 719468;
}

long long QueryInt64(sqlite3* database, const char* sql) {
    Statement statement(database, sql);
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) return 0;
    return sqlite3_column_int64(statement.get(), 0);
}

std::string Trim(const std::string& value) {
    std::size_t first = 0;
    std::size_t last = value.size();
    while (first < last && (value[first] == ' ' || value[first] == '\t')) ++first;
    while (last > first && (value[last - 1] == ' ' || value[last - 1] == '\t')) --last;
    return value.substr(first, last - first);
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

// One field of a CSV line: quoted, with quotes doubled.
std::string CsvField(const std::string& value) {
    std::string text = "\"";
    for (char character : value) {
        if (character == '"') text += '"';
        text += character;
    }
    text += '"';
    return text;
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

bool Database::Open(const std::string& path, const std::string& defaultProfileName) {
    Close();
    if (sqlite3_open(path.c_str(), &database_) != SQLITE_OK) {
        lastError_ = database_ ? sqlite3_errmsg(database_) : Text(T_ErrorDatabase);
        Close();
        return false;
    }
    sqlite3_busy_timeout(database_, 3000);
    if (!CreateSchema()) return false;

    // The account of earlier versions gets a proper name on first run.
    {
        const std::string name = Trim(defaultProfileName);
        if (!name.empty()) {
            Statement rename(database_,
                "UPDATE profiles SET name=? WHERE id=1 AND name='Player 1' "
                "AND NOT EXISTS(SELECT 1 FROM profiles WHERE name=? COLLATE NOCASE);");
            if (rename.Valid()) {
                sqlite3_bind_text(rename.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(rename.get(), 2, name.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(rename.get());
            }
        }
    }

    // The account in use is the one from last time; failing that, the one
    // that was practised most recently; failing that, a new one.
    long long id = GetSetting("profile", 0);
    if (id <= 0 || QueryInt64(database_,
        ("SELECT COUNT(*) FROM profiles WHERE id=" + std::to_string(id) + ";").c_str()) == 0) {
        id = QueryInt64(database_, "SELECT profile_id FROM attempts ORDER BY id DESC LIMIT 1;");
    }
    if (id <= 0) id = QueryInt64(database_, "SELECT id FROM profiles ORDER BY id LIMIT 1;");
    if (id <= 0) {
        std::string name = Trim(defaultProfileName);
        if (name.empty()) name = "Player 1";
        Statement create(database_, "INSERT INTO profiles(name) VALUES(?);");
        if (!create.Valid()) return false;
        sqlite3_bind_text(create.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(create.get()) != SQLITE_DONE) return false;
        id = sqlite3_last_insert_rowid(database_);
    }
    if (!SwitchProfile(id)) return false;
    profileCount_ = static_cast<int>(QueryInt(database_, "SELECT COUNT(*) FROM profiles;"));
    RepairSessions();
    activeSessionId_ = QueryInt(database_, "SELECT COALESCE(MAX(id),0) FROM sessions;");
    return true;
}

bool Database::SwitchProfile(long long id) {
    if (!database_ || id <= 0) return false;
    Statement statement(database_, "SELECT name FROM profiles WHERE id=?;");
    if (!statement.Valid()) return false;
    sqlite3_bind_int64(statement.get(), 1, id);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return false;
    const char* name = ColumnText(statement.get(), 0);
    activeProfileId_ = id;
    activeProfileName_ = name ? name : "";
    profileCount_ = static_cast<int>(QueryInt(database_, "SELECT COUNT(*) FROM profiles;"));
    SetSetting("profile", static_cast<int>(id));
    return true;
}

long long Database::CreateProfile(const std::string& rawName) {
    if (!database_) return 0;
    const std::string name = Trim(rawName);
    if (name.empty()) return 0;
    Statement find(database_, "SELECT id FROM profiles WHERE name=? COLLATE NOCASE;");
    if (!find.Valid()) return 0;
    sqlite3_bind_text(find.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(find.get()) == SQLITE_ROW) return 0; // the name is taken
    Statement create(database_, "INSERT INTO profiles(name) VALUES(?);");
    if (!create.Valid()) return 0;
    sqlite3_bind_text(create.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(create.get()) != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(database_);
        return 0;
    }
    profileCount_ = static_cast<int>(QueryInt(database_, "SELECT COUNT(*) FROM profiles;"));
    return sqlite3_last_insert_rowid(database_);
}

long long Database::FindProfile(const std::string& rawName) {
    if (!database_) return 0;
    const std::string name = Trim(rawName);
    if (name.empty()) return 0;
    Statement find(database_, "SELECT id FROM profiles WHERE name=? COLLATE NOCASE;");
    if (!find.Valid()) return 0;
    sqlite3_bind_text(find.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
    return sqlite3_step(find.get()) == SQLITE_ROW ? sqlite3_column_int64(find.get(), 0) : 0;
}

long long Database::SwitchProfile(const std::string& rawName) {
    if (!database_) return 0;
    const std::string name = Trim(rawName);
    if (name.empty()) return 0;
    long long id = FindProfile(name);
    if (id <= 0) id = CreateProfile(name);
    return SwitchProfile(id) ? id : 0;
}

bool Database::RenameProfile(long long id, const std::string& rawName) {
    if (!database_ || id <= 0) return false;
    const std::string name = Trim(rawName);
    if (name.empty()) return false;
    Statement update(database_,
        "UPDATE profiles SET name=? WHERE id=? AND NOT EXISTS("
        "SELECT 1 FROM profiles WHERE name=? COLLATE NOCASE AND id<>?);");
    if (!update.Valid()) return false;
    sqlite3_bind_text(update.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(update.get(), 2, id);
    sqlite3_bind_text(update.get(), 3, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(update.get(), 4, id);
    if (sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(database_) != 1) {
        lastError_ = "the name is taken";
        return false;
    }
    if (id == activeProfileId_) activeProfileName_ = name;
    return true;
}

bool Database::DeleteProfile(long long id) {
    if (!database_ || id <= 0) return false;
    if (QueryInt(database_, "SELECT COUNT(*) FROM profiles;") <= 1) return false; // the last one stays
    if (!Execute("BEGIN IMMEDIATE;")) return false;
    bool success = false;
    do {
        const std::string mine = std::to_string(id);
        // GLOB has no single-character wildcard, so 'p1.*' cannot match 'p12.x'.
        if (!Execute(("DELETE FROM attempts WHERE profile_id=" + mine + ";").c_str())) break;
        if (!Execute(("DELETE FROM sessions WHERE profile_id=" + mine + ";").c_str())) break;
        if (!Execute(("DELETE FROM settings WHERE key GLOB 'p" + mine + ".*';").c_str())) break;
        if (!Execute(("DELETE FROM profiles WHERE id=" + mine + ";").c_str())) break;
        success = Execute("COMMIT;");
    } while (false);
    if (!success) {
        lastError_ = sqlite3_errmsg(database_);
        Execute("ROLLBACK;");
        return false;
    }
    if (id == activeProfileId_) {
        // Move to the account that was practised most recently.
        const long long next = QueryInt64(database_,
            "SELECT id FROM profiles ORDER BY COALESCE((SELECT MAX(a.id) FROM attempts a "
            "WHERE a.profile_id=profiles.id),0) DESC,id DESC LIMIT 1;");
        if (next <= 0 || !SwitchProfile(next)) return false;
        activeSessionId_ = QueryInt(database_, "SELECT COALESCE(MAX(id),0) FROM sessions;");
    }
    profileCount_ = static_cast<int>(QueryInt(database_, "SELECT COUNT(*) FROM profiles;"));
    return true;
}

std::vector<ProfileInfo> Database::ListProfiles(int limit) {
    std::vector<ProfileInfo> profiles;
    if (!database_) return profiles;
    // Most recently practised first.
    Statement statement(database_,
        "SELECT p.id,p.name,p.total_xp,p.best_streak,"
        "(SELECT COUNT(*) FROM attempts a WHERE a.profile_id=p.id AND a.skipped=0),"
        "COALESCE((SELECT MAX(a.created_at) FROM attempts a WHERE a.profile_id=p.id),p.created_at) "
        "FROM profiles p ORDER BY "
        "COALESCE((SELECT MAX(a.id) FROM attempts a WHERE a.profile_id=p.id),0) DESC,p.id DESC LIMIT ?;");
    if (!statement.Valid()) return profiles;
    sqlite3_bind_int(statement.get(), 1, std::max(1, std::min(50, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        ProfileInfo info;
        info.id = sqlite3_column_int64(statement.get(), 0);
        info.name = ColumnText(statement.get(), 1);
        info.totalXp = sqlite3_column_int(statement.get(), 2);
        info.bestStreak = sqlite3_column_int(statement.get(), 3);
        info.answered = sqlite3_column_int(statement.get(), 4);
        info.lastSeen = ColumnText(statement.get(), 5);
        profiles.push_back(std::move(info));
    }
    return profiles;
}

int Database::GetProfileSetting(const std::string& key, int fallback) {
    const std::string scoped = "p" + std::to_string(activeProfileId_) + "." + key;
    const int missing = std::numeric_limits<int>::min();
    const int stored = GetSetting(scoped, missing);
    if (stored != missing) return stored;
    return GetSetting(key, fallback);
}

bool Database::SetProfileSetting(const std::string& key, int value) {
    return SetSetting("p" + std::to_string(activeProfileId_) + "." + key, value);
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
        "CREATE TABLE IF NOT EXISTS profiles("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT NOT NULL UNIQUE COLLATE NOCASE,"
        "total_xp INTEGER NOT NULL DEFAULT 0,"
        "best_streak INTEGER NOT NULL DEFAULT 0,"
        "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));"
        // The single account of earlier versions becomes account number one.
        "INSERT OR IGNORE INTO profiles(id,name,total_xp,best_streak,created_at) "
        "SELECT id,'Player '||id,total_xp,best_streak,created_at FROM profile;"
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
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN event_id INTEGER NOT NULL DEFAULT 0;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN digits INTEGER NOT NULL DEFAULT 0;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN subject INTEGER NOT NULL DEFAULT 1;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN topic INTEGER NOT NULL DEFAULT 0;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN profile_id INTEGER NOT NULL DEFAULT 1;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE attempts ADD COLUMN skipped INTEGER NOT NULL DEFAULT 0;")
        || !ExecuteIgnoreDuplicate("ALTER TABLE sessions ADD COLUMN profile_id INTEGER NOT NULL DEFAULT 1;")) {
        return false;
    }
    // Rows written before topics existed get theirs from the operation key.
    const bool backfilled = Execute("UPDATE attempts SET topic=CASE operation"
        " WHEN 'addition' THEN 1 WHEN 'subtraction' THEN 2 WHEN 'multiplication' THEN 3"
        " WHEN 'division' THEN 4 WHEN 'square' THEN 5 WHEN 'square_root' THEN 6"
        " WHEN 'percentage' THEN 7 WHEN 'sequence' THEN 8 WHEN 'circle' THEN 9 ELSE 0 END"
        " WHERE topic=0;");
    if (!backfilled) return false;
    return Execute("UPDATE attempts SET event_id=id WHERE event_id=0;"
        "CREATE INDEX IF NOT EXISTS idx_attempts_skill ON attempts(operation,difficulty,is_correct,id);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_first ON attempts(first_try,is_correct,id);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_digits "
        "ON attempts(operation,difficulty,digits,first_try,is_correct,id);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_topic "
        "ON attempts(subject,topic,difficulty,first_try,is_correct,id);"
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_attempts_event ON attempts(event_id);"
        "CREATE INDEX IF NOT EXISTS idx_attempts_profile ON attempts(profile_id,id);"
        "CREATE INDEX IF NOT EXISTS idx_sessions_profile ON sessions(profile_id,id);");
}

void Database::RepairSessions() {
    // A session interrupted by a crash keeps its zeroed summary: rebuild it
    // from the attempts that were saved one by one. A question that was passed
    // over was never submitted, so it is not part of the summary.
    Execute("UPDATE sessions SET "
        "answered=(SELECT COUNT(*) FROM attempts a WHERE a.session_id=sessions.id AND a.skipped=0),"
        "correct=(SELECT COALESCE(SUM(a.is_correct),0) FROM attempts a WHERE a.session_id=sessions.id AND a.skipped=0),"
        "xp_earned=(SELECT COALESCE(SUM(a.xp_earned),0) FROM attempts a WHERE a.session_id=sessions.id AND a.skipped=0),"
        "duration_seconds=MAX(0,(SELECT (julianday(MAX(a.created_at))-julianday(MIN(a.created_at)))*86400 "
        "FROM attempts a WHERE a.session_id=sessions.id)) "
        "WHERE answered=0 AND EXISTS(SELECT 1 FROM attempts a WHERE a.session_id=sessions.id AND a.skipped=0);");
    // Sessions that never received an answer and are not from today are noise.
    Execute("DELETE FROM sessions WHERE answered=0 "
        "AND NOT EXISTS(SELECT 1 FROM attempts a WHERE a.session_id=sessions.id AND a.skipped=0) "
        "AND started_at<datetime('now','localtime','-1 day');");
}

Profile Database::LoadProfile() {
    Profile profile;
    Statement statement(database_, "SELECT total_xp,best_streak FROM profiles WHERE id=?;");
    if (statement.Valid()) sqlite3_bind_int64(statement.get(), 1, activeProfileId_);
    if (statement.Valid() && sqlite3_step(statement.get()) == SQLITE_ROW) {
        profile.totalXp = sqlite3_column_int(statement.get(), 0);
        profile.bestStreak = sqlite3_column_int(statement.get(), 1);
    }
    return profile;
}

bool Database::BeginSession(const TrainingSettings& settings) {
    if (!database_) return false;
    Statement session(database_,
        "INSERT INTO sessions(profile_id,mode,operation,difficulty,duration_seconds,answered,correct,"
        "best_streak,xp_earned) VALUES(?,?,?,?,0,0,0,0,0);");
    if (!session.Valid()) return false;
    sqlite3_bind_int64(session.get(), 1, activeProfileId_);
    sqlite3_bind_text(session.get(), 2, ModeKey(settings.mode), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(session.get(), 3, settings.topics.size() == 1 ? TopicKey(settings.topics.front())
        : SubjectKey(settings.subject), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(session.get(), 4, settings.difficulty);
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
            "INSERT INTO attempts(session_id,left_operand,right_operand,expression,operation,difficulty,digits,"
            "given_answer,correct_answer,is_correct,elapsed_seconds,xp_earned,first_try,retry_count,event_id,"
            "subject,topic,profile_id,skipped) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
        if (!item.Valid()) break;
        const std::string expression = attempt.question.Expression();
        sqlite3_bind_int64(item.get(), 1, activeSessionId_);
        sqlite3_bind_int(item.get(), 2, attempt.question.left);
        sqlite3_bind_int(item.get(), 3, attempt.question.right);
        sqlite3_bind_text(item.get(), 4, expression.c_str(), -1, SQLITE_TRANSIENT);
        const bool arithmetic = attempt.question.topic >= 1 && attempt.question.topic <= kOperationCount;
        sqlite3_bind_text(item.get(), 5, arithmetic ? OperationKey(attempt.question.operation) : "topic",
            -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(item.get(), 6, attempt.question.difficulty);
        sqlite3_bind_int(item.get(), 7, attempt.question.digits);
        sqlite3_bind_double(item.get(), 8, attempt.givenAnswer);
        sqlite3_bind_double(item.get(), 9, attempt.question.answer);
        sqlite3_bind_int(item.get(), 10, attempt.correct ? 1 : 0);
        sqlite3_bind_double(item.get(), 11, attempt.elapsedSeconds);
        sqlite3_bind_int(item.get(), 12, xpDelta);
        sqlite3_bind_int(item.get(), 13, attempt.firstTry ? 1 : 0);
        sqlite3_bind_int(item.get(), 14, attempt.retryCount);
        sqlite3_bind_int64(item.get(), 15, attempt.eventId);
        sqlite3_bind_int(item.get(), 16, static_cast<int>(attempt.question.subject));
        sqlite3_bind_int(item.get(), 17, attempt.question.topic);
        sqlite3_bind_int64(item.get(), 18, activeProfileId_);
        sqlite3_bind_int(item.get(), 19, attempt.skipped ? 1 : 0);
        if (sqlite3_step(item.get()) != SQLITE_DONE) break;

        // A question that was passed over changes nothing about the account.
        if (attempt.skipped) {
            success = Execute("COMMIT;");
            break;
        }

        Statement profile(database_,
            "UPDATE profiles SET total_xp=MAX(0,total_xp+?),best_streak=MAX(best_streak,?) WHERE id=?;");
        if (!profile.Valid()) break;
        sqlite3_bind_int(profile.get(), 1, xpDelta);
        sqlite3_bind_int(profile.get(), 2, std::max(0, streak));
        sqlite3_bind_int64(profile.get(), 3, activeProfileId_);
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
    Statement profile(database_, "UPDATE profiles SET total_xp=? WHERE id=?;");
    if (!profile.Valid()) return false;
    sqlite3_bind_int(profile.get(), 1, std::max(0, newTotalXp));
    sqlite3_bind_int64(profile.get(), 2, activeProfileId_);
    return sqlite3_step(profile.get()) == SQLITE_DONE;
}

std::vector<AttemptRecord> Database::LoadRecentAttempts(int limit, int days) {
    std::vector<AttemptRecord> records;
    if (!database_) return records;
    Statement statement(database_,
        "SELECT created_at,left_operand,right_operand,correct_answer,operation,difficulty,digits,given_answer,"
        "is_correct,first_try,retry_count,elapsed_seconds,xp_earned,expression,subject,topic,skipped FROM attempts "
        "WHERE profile_id=? AND (?=0 OR date(created_at)>=date('now','localtime',?)) ORDER BY id DESC LIMIT ?;");
    if (!statement.Valid()) return records;
    sqlite3_bind_int64(statement.get(), 1, activeProfileId_);
    sqlite3_bind_int(statement.get(), 2, days);
    const std::string since = "-" + std::to_string(std::max(0, days)) + " day";
    sqlite3_bind_text(statement.get(), 3, since.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement.get(), 4, std::max(1, std::min(1000, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        AttemptRecord record;
        record.createdAt = ColumnText(statement.get(), 0);
        record.question.left = sqlite3_column_int(statement.get(), 1);
        record.question.right = sqlite3_column_int(statement.get(), 2);
        record.question.answer = sqlite3_column_double(statement.get(), 3);
        record.question.exact = std::floor(record.question.answer) == record.question.answer;
        record.question.operation = ParseOperation(ColumnText(statement.get(), 4));
        record.question.difficulty = sqlite3_column_int(statement.get(), 5);
        record.question.digits = sqlite3_column_int(statement.get(), 6);
        record.givenAnswer = sqlite3_column_double(statement.get(), 7);
        record.correct = sqlite3_column_int(statement.get(), 8) != 0;
        record.firstTry = sqlite3_column_int(statement.get(), 9) != 0;
        record.retryCount = sqlite3_column_int(statement.get(), 10);
        record.elapsedSeconds = sqlite3_column_double(statement.get(), 11);
        record.xpEarned = sqlite3_column_int(statement.get(), 12);
        record.storedExpression = ColumnText(statement.get(), 13);
        record.question.subject = static_cast<Subject>(sqlite3_column_int(statement.get(), 14));
        record.question.topic = sqlite3_column_int(statement.get(), 15);
        record.skipped = sqlite3_column_int(statement.get(), 16) != 0;
        // History shows the text that was saved with the attempt.
        record.question.prompt = record.storedExpression;
        records.push_back(std::move(record));
    }
    return records;
}

bool Database::MedianSeconds(const std::string& filter, int recentLimit, double& median, int& samples) {
    median = 0.0;
    samples = 0;
    if (!database_) return false;
    std::ostringstream sql;
    sql << "WITH samples AS (SELECT elapsed_seconds AS x FROM attempts WHERE profile_id="
        << activeProfileId_ << " AND " << filter;
    if (recentLimit > 0) sql << " ORDER BY id DESC LIMIT " << recentLimit;
    sql << ") SELECT (SELECT COUNT(*) FROM samples),"
        << "(SELECT AVG(x) FROM (SELECT x FROM samples ORDER BY x"
        << " LIMIT 2 - (SELECT COUNT(*) % 2 FROM samples)"
        << " OFFSET (SELECT (COUNT(*) - 1) / 2 FROM samples)));";
    Statement statement(database_, sql.str().c_str());
    if (!statement.Valid() || sqlite3_step(statement.get()) != SQLITE_ROW) return false;
    samples = sqlite3_column_int(statement.get(), 0);
    median = sqlite3_column_double(statement.get(), 1);
    return true;
}

Statistics Database::LoadStatistics() {
    Statistics statistics;
    if (!database_) return statistics;

    {
        // A question that was passed over was never submitted: it counts in
        // neither the totals nor the accuracy.
        Statement totals(database_,
            "SELECT COALESCE(SUM(CASE WHEN skipped=0 THEN 1 ELSE 0 END),0),"
            "COALESCE(SUM(CASE WHEN skipped=0 THEN is_correct ELSE 0 END),0),"
            "COALESCE(SUM(CASE WHEN skipped=0 THEN first_try ELSE 0 END),0),"
            "COALESCE(SUM(CASE WHEN skipped=0 AND first_try=1 AND is_correct=1 THEN 1 ELSE 0 END),0),"
            "COALESCE(SUM(skipped),0) "
            "FROM attempts WHERE profile_id=?;");
        if (totals.Valid()) sqlite3_bind_int64(totals.get(), 1, activeProfileId_);
        if (totals.Valid() && sqlite3_step(totals.get()) == SQLITE_ROW) {
            statistics.totalAnswered = sqlite3_column_int(totals.get(), 0);
            statistics.totalCorrect = sqlite3_column_int(totals.get(), 1);
            statistics.firstSubmissions = sqlite3_column_int(totals.get(), 2);
            statistics.firstTryCorrect = sqlite3_column_int(totals.get(), 3);
            statistics.totalSkipped = sqlite3_column_int(totals.get(), 4);
        }
    }
    const std::string mine = "profile_id=" + std::to_string(activeProfileId_);
    statistics.totalSessions = QueryInt(database_, ("SELECT COUNT(*) FROM sessions WHERE " + mine + ";").c_str());
    statistics.bestStreak = QueryInt(database_,
        ("SELECT best_streak FROM profiles WHERE id=" + std::to_string(activeProfileId_) + ";").c_str());
    statistics.todayAnswered = QueryInt(database_,
        ("SELECT COUNT(*) FROM attempts WHERE " + mine + " AND skipped=0 AND created_at>=date('now','localtime');").c_str());
    statistics.todayCorrect = QueryInt(database_,
        ("SELECT COALESCE(SUM(is_correct),0) FROM attempts WHERE " + mine
            + " AND skipped=0 AND created_at>=date('now','localtime');").c_str());
    statistics.todaySkipped = QueryInt(database_,
        ("SELECT COUNT(*) FROM attempts WHERE " + mine + " AND skipped=1 AND created_at>=date('now','localtime');").c_str());

    // Current speed: the most recent first-try correct answers. The window is
    // bounded, so opening this page costs the same after years of practice.
    MedianSeconds("first_try=1 AND is_correct=1", 2000, statistics.averageSeconds, statistics.medianSamples);

    // Days with practice, and the longest run of them. A missed day costs
    // nothing: the total only ever grows.
    {
        Statement dates(database_,
            ("SELECT DISTINCT date(created_at) FROM attempts WHERE " + mine + " ORDER BY 1;").c_str());
        int previous = 0;
        int run = 0;
        while (dates.Valid() && sqlite3_step(dates.get()) == SQLITE_ROW) {
            const int number = DayNumber(ColumnText(dates.get(), 0));
            if (number < 0) continue;
            run = (previous != 0 && number == previous + 1) ? run + 1 : 1;
            previous = number;
            ++statistics.totalDays;
            statistics.longestStreak = std::max(statistics.longestStreak, run);
        }
    }

    // Last seven days: one range scan for the counts, one bounded scan for the times.
    {
        std::vector<std::string> keys;
        Statement days(database_,
            "WITH RECURSIVE days(day) AS ("
            "SELECT date('now','localtime','-6 day') UNION ALL "
            "SELECT date(day,'+1 day') FROM days WHERE day<date('now','localtime')) "
            "SELECT day,strftime('%m-%d',day) FROM days;");
        while (days.Valid() && sqlite3_step(days.get()) == SQLITE_ROW) {
            DailyStat day;
            keys.push_back(ColumnText(days.get(), 0));
            day.day = ColumnText(days.get(), 1);
            statistics.week.push_back(std::move(day));
        }
        const std::string since = "date('now','localtime','-6 day')";
        Statement counts(database_,
            ("SELECT date(created_at),COUNT(*),COALESCE(SUM(first_try),0),"
             "COALESCE(SUM(CASE WHEN first_try=1 AND is_correct=1 THEN 1 ELSE 0 END),0),"
             "COALESCE(SUM(xp_earned),0) FROM attempts WHERE " + mine + " AND skipped=0 AND created_at>=" + since
             + " GROUP BY date(created_at);").c_str());
        while (counts.Valid() && sqlite3_step(counts.get()) == SQLITE_ROW) {
            const std::string key = ColumnText(counts.get(), 0);
            for (std::size_t index = 0; index < keys.size(); ++index) {
                if (keys[index] != key) continue;
                DailyStat& day = statistics.week[index];
                day.answered = sqlite3_column_int(counts.get(), 1);
                day.firstTry = sqlite3_column_int(counts.get(), 2);
                day.firstTryCorrect = sqlite3_column_int(counts.get(), 3);
                day.xp = sqlite3_column_int(counts.get(), 4);
            }
        }
        std::map<std::string, std::vector<double>> times;
        Statement samples(database_,
            ("SELECT date(created_at),elapsed_seconds FROM attempts WHERE " + mine + " AND created_at>=" + since
             + " AND first_try=1 AND is_correct=1 ORDER BY id DESC LIMIT 5000;").c_str());
        while (samples.Valid() && sqlite3_step(samples.get()) == SQLITE_ROW) {
            times[ColumnText(samples.get(), 0)].push_back(sqlite3_column_double(samples.get(), 1));
        }
        for (std::size_t index = 0; index < keys.size(); ++index) {
            const auto found = times.find(keys[index]);
            if (found == times.end()) continue;
            std::vector<double> values = found->second;
            statistics.week[index].medianSeconds = Median(values);
        }
    }

    {
        Statement recent(database_,
            ("SELECT id,started_at,mode,answered,correct,xp_earned,duration_seconds "
            "FROM sessions WHERE " + mine + " AND answered>0 ORDER BY id DESC LIMIT 12;").c_str());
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

    // Speed by subject, topic and difficulty. Only first submissions that were
    // correct count; retries and wrong answers never do. One bounded scan
    // reads the times, so the page costs the same after years of practice.
    {
        struct Key {
            int subject;
            int topic;
            int difficulty;
            bool operator<(const Key& other) const {
                if (subject != other.subject) return subject < other.subject;
                if (topic != other.topic) return topic < other.topic;
                return difficulty < other.difficulty;
            }
        };
        std::map<Key, TopicStat> groups;
        Statement counts(database_,
            ("SELECT subject,topic,difficulty,COUNT(*),COALESCE(SUM(first_try),0),"
            "COALESCE(SUM(CASE WHEN first_try=1 AND is_correct=1 THEN 1 ELSE 0 END),0) "
            "FROM attempts WHERE " + mine + " AND skipped=0 GROUP BY subject,topic,difficulty;").c_str());
        while (counts.Valid() && sqlite3_step(counts.get()) == SQLITE_ROW) {
            Key key{ sqlite3_column_int(counts.get(), 0), sqlite3_column_int(counts.get(), 1),
                sqlite3_column_int(counts.get(), 2) };
            TopicStat& stat = groups[key];
            stat.subject = static_cast<Subject>(key.subject);
            stat.topic = key.topic;
            stat.difficulty = key.difficulty;
            stat.answered = sqlite3_column_int(counts.get(), 3);
            stat.firstTry = sqlite3_column_int(counts.get(), 4);
            stat.firstTryCorrect = sqlite3_column_int(counts.get(), 5);
        }
        Statement times(database_,
            ("SELECT subject,topic,difficulty,elapsed_seconds FROM attempts WHERE " + mine
             + " AND first_try=1 AND is_correct=1 ORDER BY id DESC LIMIT 40000;").c_str());
        std::map<Key, std::vector<double>> history;
        std::map<Key, std::vector<double>> recent;
        while (times.Valid() && sqlite3_step(times.get()) == SQLITE_ROW) {
            Key key{ sqlite3_column_int(times.get(), 0), sqlite3_column_int(times.get(), 1),
                sqlite3_column_int(times.get(), 2) };
            if (groups.find(key) == groups.end()) continue;
            const double seconds = sqlite3_column_double(times.get(), 3);
            std::vector<double>& all = history[key];
            if (all.size() < 1000) all.push_back(seconds);
            std::vector<double>& last = recent[key];
            if (last.size() < 20) last.push_back(seconds);
        }
        for (auto& entry : groups) {
            TopicStat& stat = entry.second;
            const std::vector<double>& all = history[entry.first];
            const std::vector<double>& last = recent[entry.first];
            stat.samples = static_cast<int>(all.size());
            stat.recentSamples = static_cast<int>(last.size());
            std::vector<double> sorted = all;
            stat.medianSeconds = Median(sorted);
            std::vector<double> sortedRecent = last;
            stat.recentMedianSeconds = Median(sortedRecent);
            stat.speedChange = stat.recentMedianSeconds > 0.0 && stat.medianSeconds > 0.0
                ? (stat.recentMedianSeconds - stat.medianSeconds) / stat.medianSeconds : 0.0;
            statistics.topics.push_back(std::move(stat));
        }
    }
    return statistics;
}

std::vector<Question> Database::LoadReviewQuestions(int limit) {
    std::vector<Question> questions;
    if (!database_) return questions;
    Statement statement(database_,
        "SELECT expression,subject,topic,operation,difficulty,correct_answer,left_operand,right_operand "
        "FROM attempts WHERE profile_id=? AND is_correct=0 GROUP BY expression ORDER BY MAX(id) DESC LIMIT ?;");
    if (!statement.Valid()) return questions;
    sqlite3_bind_int64(statement.get(), 1, activeProfileId_);
    sqlite3_bind_int(statement.get(), 2, std::max(1, std::min(100, limit)));
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        Question question;
        question.subject = static_cast<Subject>(sqlite3_column_int(statement.get(), 1));
        question.topic = sqlite3_column_int(statement.get(), 2);
        question.operation = ParseOperation(ColumnText(statement.get(), 3));
        question.difficulty = sqlite3_column_int(statement.get(), 4);
        question.answer = sqlite3_column_double(statement.get(), 5);
        question.exact = std::floor(question.answer) == question.answer;
        question.left = sqlite3_column_int(statement.get(), 6);
        question.right = sqlite3_column_int(statement.get(), 7);
        const std::string expression = ColumnText(statement.get(), 0);
        // The question is shown exactly as it was asked. A multi-step
        // expression cannot be rebuilt from two operands, so the saved text
        // is what counts for every kind of question.
        question.prompt = expression;
        questions.push_back(question);
    }
    return questions;
}

bool Database::ExportAttempts(const std::string& path, int& count) {
    count = 0;
    if (!database_) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    // The byte order mark makes spreadsheets read the symbols as they are.
    out << "\xEF\xBB\xBF" << "time,question,topic,level,answer,result,first_try,seconds,xp\n";
    Statement statement(database_,
        "SELECT created_at,expression,topic,difficulty,given_answer,is_correct,first_try,skipped,"
        "elapsed_seconds,xp_earned FROM attempts WHERE profile_id=? ORDER BY id;");
    if (!statement.Valid()) return false;
    sqlite3_bind_int64(statement.get(), 1, activeProfileId_);
    char number[64];
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        const bool skipped = sqlite3_column_int(statement.get(), 7) != 0;
        const bool correct = sqlite3_column_int(statement.get(), 5) != 0;
        out << CsvField(ColumnText(statement.get(), 0)) << ','
            << CsvField(ColumnText(statement.get(), 1)) << ','
            << CsvField(TopicKey(sqlite3_column_int(statement.get(), 2))) << ','
            << sqlite3_column_int(statement.get(), 3) << ',';
        if (skipped) {
            out << ',';
        } else {
            std::snprintf(number, sizeof(number), "%.10g", sqlite3_column_double(statement.get(), 4));
            out << number << ',';
        }
        out << CsvField(skipped ? "skipped" : (correct ? "correct" : "wrong")) << ','
            << CsvField(sqlite3_column_int(statement.get(), 6) != 0 ? "yes" : "no") << ',';
        std::snprintf(number, sizeof(number), "%.2f", sqlite3_column_double(statement.get(), 8));
        out << number << ',' << sqlite3_column_int(statement.get(), 9) << '\n';
        ++count;
    }
    out.flush();
    return out.good();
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

std::string ResolveDatabasePath(const std::string& preferenceDirectory) {
    if (preferenceDirectory.empty()) return preferenceDirectory;
    const std::filesystem::path current = std::filesystem::path(preferenceDirectory) / "simplemath.db";
    // The preference path ends with a separator: drop it before walking up
    // past the organisation folder to the folder that holds both names.
    std::filesystem::path base(preferenceDirectory);
    if (!base.has_filename()) base = base.parent_path();
    const std::filesystem::path legacy = base.parent_path().parent_path()
        / "SimpleMentalMath" / "MentalMath" / "mental_math.db";
    std::error_code error;
    if (std::filesystem::exists(current, error) || !std::filesystem::exists(legacy, error)) {
        return current.string();
    }
    std::filesystem::rename(legacy, current, error);
    if (error) {
        // Could not move it: keep using the old location rather than start empty.
        return legacy.string();
    }
    for (const char* suffix : { "-wal", "-shm" }) {
        const std::filesystem::path from(legacy.string() + suffix);
        const std::filesystem::path to(current.string() + suffix);
        std::error_code sideError;
        if (!std::filesystem::exists(from, sideError)) continue;
        std::filesystem::rename(from, to, sideError);
        if (sideError) {
            std::filesystem::copy_file(from, to,
                std::filesystem::copy_options::overwrite_existing, sideError);
        }
    }
    return current.string();
}

} // namespace smm
