#include "noqeri/mail_delivery.h"
#include <sqlite3.h>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <new>
#include <memory>

struct nq_mail_queue { sqlite3* db; std::mutex lock; };
namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
constexpr size_t max_payload = 32u * 1024u * 1024u;
bool valid(const char* s) {
    if (!s) return false;
    size_t n = 0;
    for (; n <= 128 && s[n]; ++n) {
        const char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return n > 0 && n <= 128;
}
int error(int code) {
    switch (code & 255) {
    case SQLITE_BUSY: case SQLITE_LOCKED: return -EAGAIN;
    case SQLITE_NOMEM: return -ENOMEM;
    case SQLITE_FULL: return -ENOSPC;
    case SQLITE_CONSTRAINT: return -EEXIST;
    default: return -EIO;
    }
}
Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_finalize(stmt); stmt = nullptr;
    }
    return Statement(stmt, sqlite3_finalize);
}
bool bind(sqlite3_stmt* s, int i, const char* text) {
    return sqlite3_bind_text(s, i, text, -1, SQLITE_TRANSIENT) == SQLITE_OK;
}
bool number(sqlite3_stmt* s, int i, int64_t n) {
    return sqlite3_bind_int64(s, i, n) == SQLITE_OK;
}
int execute(sqlite3* db, const char* sql) {
    int rc = sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
    return rc == SQLITE_OK ? 0 : error(rc);
}
int change(sqlite3* db, sqlite3_stmt* s) {
    int rc = sqlite3_step(s);
    if (rc != SQLITE_DONE) return error(rc);
    return sqlite3_changes(db) == 1 ? 0 : -ENOENT;
}
}
extern "C" nq_mail_queue* nq_mail_queue_open(const char* path) {
    if (!path || !*path || std::strcmp(path, ":memory:") == 0 ||
        sqlite3_libversion_number() < 3035000) return nullptr;
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
        SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        sqlite3_close(db); return nullptr;
    }
    sqlite3_busy_timeout(db, 5000);
    bool wal = false;
    {
        auto s = prepare(db, "PRAGMA journal_mode=WAL");
        if (s && sqlite3_step(s.get()) == SQLITE_ROW) {
            const auto* mode = sqlite3_column_text(s.get(), 0);
            wal = mode && std::strcmp(reinterpret_cast<const char*>(mode), "wal") == 0;
        }
    }
    if (!wal || execute(db, "PRAGMA synchronous=FULL") ||
        execute(db, "CREATE TABLE IF NOT EXISTS nq_mail_delivery_v1("
        "id TEXT PRIMARY KEY NOT NULL, payload BLOB NOT NULL,"
        "due INTEGER NOT NULL CHECK(due>=0),"
        "state INTEGER NOT NULL DEFAULT 0 CHECK(state BETWEEN 0 AND 4),"
        "token TEXT UNIQUE, CHECK((state=1 AND token IS NOT NULL) OR "
        "(state<>1 AND token IS NULL)))") ||
        execute(db, "CREATE INDEX IF NOT EXISTS nq_mail_due_v1 ON nq_mail_delivery_v1(state,due,id)")) {
        sqlite3_close(db); return nullptr;
    }
    auto* q = new(std::nothrow) nq_mail_queue{db, {}};
    if (!q) sqlite3_close(db);
    return q;
}
extern "C" void nq_mail_queue_close(nq_mail_queue* q) {
    if (q) { sqlite3_close(q->db); delete q; }
}
extern "C" int nq_mail_queue_enqueue(nq_mail_queue* q, const char* id,
    const uint8_t* payload, size_t size, int64_t due) {
    if (!q || !valid(id) || !payload || !size || size > max_payload || due < 0) return -EINVAL;
    std::lock_guard<std::mutex> guard(q->lock);
    auto s = prepare(q->db, "INSERT INTO nq_mail_delivery_v1(id,payload,due) VALUES(?,?,?)");
    if (!s || !bind(s.get(),1,id) ||
        sqlite3_bind_blob(s.get(),2,payload,static_cast<int>(size),SQLITE_TRANSIENT) != SQLITE_OK ||
        !number(s.get(),3,due)) return -EIO;
    return change(q->db,s.get());
}
extern "C" int nq_mail_queue_claim(nq_mail_queue* q, const char* token,
    int64_t now, char* id, size_t capacity) {
    if (!q || !valid(token) || now < 0 || !id || capacity < 129) return -EINVAL;
    std::lock_guard<std::mutex> guard(q->lock);
    auto s = prepare(q->db, "UPDATE nq_mail_delivery_v1 SET state=1,token=? "
        "WHERE id=(SELECT id FROM nq_mail_delivery_v1 WHERE state=0 AND due<=? "
        "ORDER BY due,id LIMIT 1) AND state=0 RETURNING id");
    if (!s || !bind(s.get(),1,token) || !number(s.get(),2,now)) return -EIO;
    int rc = sqlite3_step(s.get());
    if (rc == SQLITE_DONE) return 0;
    if (rc != SQLITE_ROW) return error(rc);
    const auto* p = sqlite3_column_text(s.get(),0);
    int n = sqlite3_column_bytes(s.get(),0);
    if (!p || n < 1 || n > 128) return -EIO;
    char claimed[129]{};
    std::memcpy(claimed,p,static_cast<size_t>(n));
    rc = sqlite3_step(s.get());
    if (rc != SQLITE_DONE) return error(rc);
    std::memcpy(id,claimed,static_cast<size_t>(n)+1);
    return 1;
}
extern "C" int64_t nq_mail_queue_read(nq_mail_queue* q, const char* id,
    const char* token, uint8_t* output, size_t capacity) {
    if (!q || !valid(id) || !valid(token) || !output) return -EINVAL;
    std::lock_guard<std::mutex> guard(q->lock);
    auto s = prepare(q->db, "SELECT payload FROM nq_mail_delivery_v1 WHERE id=? AND token=? AND state=1");
    if (!s || !bind(s.get(),1,id) || !bind(s.get(),2,token)) return -EIO;
    int rc = sqlite3_step(s.get());
    if (rc == SQLITE_DONE) return -ENOENT;
    if (rc != SQLITE_ROW) return error(rc);
    int n = sqlite3_column_bytes(s.get(),0);
    const void* p = sqlite3_column_blob(s.get(),0);
    if (n <= 0 || !p) return -EIO;
    if (static_cast<size_t>(n) > capacity) return -ENOSPC;
    std::memcpy(output,p,static_cast<size_t>(n));
    return n;
}
extern "C" int nq_mail_queue_finish(nq_mail_queue* q, const char* id,
    const char* token, int outcome, int64_t due) {
    if (!q || !valid(id) || !valid(token) || outcome < 0 || outcome > 3 || due < 0) return -EINVAL;
    const int states[] = {2,0,3,4};
    std::lock_guard<std::mutex> guard(q->lock);
    auto s = prepare(q->db, "UPDATE nq_mail_delivery_v1 SET state=?,due=?,token=NULL "
        "WHERE id=? AND token=? AND state=1");
    if (!s || !number(s.get(),1,states[outcome]) || !number(s.get(),2,due) ||
        !bind(s.get(),3,id) || !bind(s.get(),4,token)) return -EIO;
    return change(q->db,s.get());
}
extern "C" int nq_mail_queue_recover(nq_mail_queue* q) {
    if (!q) return -EINVAL;
    std::lock_guard<std::mutex> guard(q->lock);
    return execute(q->db,"UPDATE nq_mail_delivery_v1 SET state=4,token=NULL WHERE state=1");
}
