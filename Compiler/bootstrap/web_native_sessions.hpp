// SPDX-License-Identifier: MIT OR Apache-2.0
// Optional durable native sessions for multiple processes sharing one SQLite WAL.
// Not a multi-host distributed session service. Requires NOQERI_WEB_SQLITE.
#pragma once
#if defined(NOQERI_WEB_SQLITE) && !defined(_WIN32)
struct NativeSqliteSessions {
    sqlite3* handle=nullptr;
    explicit NativeSqliteSessions(const fs::path& file) {
        // The database, WAL and SHM contain bearer-like session credentials.
        // Require a pre-created owner-private directory; a public or
        // writable parent permits path replacement between open and SQLite.
        const int dirfd=::open(file.parent_path().c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(dirfd<0)throw std::runtime_error("SQLite sessions require an existing private directory");
        struct stat dirInfo{};
        const bool privateDir=::fstat(dirfd,&dirInfo)==0 && S_ISDIR(dirInfo.st_mode) &&
            dirInfo.st_uid==::geteuid() && (dirInfo.st_mode&0077)==0;
        if(!privateDir){::close(dirfd);throw std::runtime_error("SQLite session directory requires owner-private permissions");}
        const std::string basename=file.filename().string();
        const int fd=::openat(dirfd,basename.c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
        if(fd<0){::close(dirfd);throw std::runtime_error("cannot securely open SQLite sessions");}
        auto privateRegular=[](const struct stat& st) {
            return S_ISREG(st.st_mode)&&st.st_uid==::geteuid()&&st.st_nlink==1&&(st.st_mode&0077)==0;
        };
        struct stat info{};
        const bool safe=::fstat(fd,&info)==0 && privateRegular(info);
        ::close(fd);
        if(!safe){::close(dirfd);throw std::runtime_error("SQLite session file requires private owned regular file");}
        for(const char* suffix:{"-wal","-shm","-journal"}) {
            const auto side=basename+suffix;
            struct stat sideInfo{};
            if(::fstatat(dirfd,side.c_str(),&sideInfo,AT_SYMLINK_NOFOLLOW)==0) {
                if(!privateRegular(sideInfo)){::close(dirfd);throw std::runtime_error("unsafe SQLite session sidecar");}
            }else if(errno!=ENOENT){::close(dirfd);throw std::runtime_error("cannot inspect SQLite session sidecar");}
        }
        ::close(dirfd);
        int flags=SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX;
#ifdef SQLITE_OPEN_NOFOLLOW
        flags|=SQLITE_OPEN_NOFOLLOW;
#endif
        if(sqlite3_open_v2(file.string().c_str(),&handle,flags,nullptr)!=SQLITE_OK) {
            if(handle)sqlite3_close(handle);
            handle=nullptr;
            throw std::runtime_error("cannot open SQLite session storage");
        }
        try {
            sqlite3_busy_timeout(handle,5000);
            run("PRAGMA journal_mode=WAL;");
            run("CREATE TABLE IF NOT EXISTS nq_web_sessions("
                "sid TEXT PRIMARY KEY NOT NULL, principal TEXT NOT NULL,"
                "csrf TEXT NOT NULL, session_values TEXT NOT NULL,"
                "updated_at INTEGER NOT NULL);");
            run("CREATE INDEX IF NOT EXISTS nq_web_sessions_updated ON nq_web_sessions(updated_at,sid);");
            // Legacy preview used epoch seconds. Upgrade once under the same
            // write lock as all session mutations. Mixed old/new workers are
            // not supported; both processes need this binary.
            run("BEGIN IMMEDIATE; UPDATE nq_web_sessions SET updated_at=updated_at*1000 "
                "WHERE updated_at>0 AND updated_at<1000000000000; COMMIT;");
        }catch(...){sqlite3_close(handle);handle=nullptr;throw;}
    }
    ~NativeSqliteSessions(){if(handle)sqlite3_close(handle);}
    NativeSqliteSessions(const NativeSqliteSessions&)=delete;
    NativeSqliteSessions& operator=(const NativeSqliteSessions&)=delete;
    void run(const char* sql) {
        char* error=nullptr;
        if(sqlite3_exec(handle,sql,nullptr,nullptr,&error)!=SQLITE_OK) {
            if(error)sqlite3_free(error);
            throw std::runtime_error("SQLite session operation failed");
        }
    }
    static std::int64_t epoch() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }
    static std::string encode(const AppSession& session) {
        std::string out;
        for(const auto& [name,value]:session.values) {
            if(!validName(name)||name.size()>64||value.size()>512)
                throw std::runtime_error("invalid session value");
            out+=name+"="+hexEncode(value)+"\n";
            if(out.size()>16384)throw std::runtime_error("session exceeds 16 KiB");
        }
        return out;
    }
    static std::map<std::string,std::string> decode(const std::string& input) {
        if(input.size()>16384)throw std::runtime_error("corrupt or oversized session");
        std::map<std::string,std::string> values;
        std::istringstream lines(input);
        std::string item;
        while(std::getline(lines,item)) {
            const auto sep=item.find('=');
            if(sep==std::string::npos)throw std::runtime_error("invalid serialized session");
            const auto key=item.substr(0,sep);
            if(!validName(key)||key.size()>64||values.count(key))
                throw std::runtime_error("invalid serialized session key");
            auto value=hexDecode(item.substr(sep+1));
            if(value.size()>512)throw std::runtime_error("invalid serialized session value");
            values.emplace(key,std::move(value));
            if(values.size()>128)throw std::runtime_error("too many session values");
        }
        return values;
    }
    class Lease {
        NativeSqliteSessions& store;
        bool committed=false;
    public:
        explicit Lease(NativeSqliteSessions& sessions,bool write=true):store(sessions) {
            store.run(write?"BEGIN IMMEDIATE;":"BEGIN;");
        }
        Lease(const Lease&)=delete;
        Lease& operator=(const Lease&)=delete;
        ~Lease(){
            if(!committed) {
                // Failure-path rollback is required for cross-process replay protection.
                try{store.run("ROLLBACK;");}catch(...){}
            }
        }
        void commit(){store.run("COMMIT;");committed=true;}
    };
    bool load(const std::string& sid,AppSession& value,std::chrono::seconds ttl) {
        if(sid.empty())return false;
        sqlite3_stmt* stmt=nullptr;
        const char* sql="SELECT principal,csrf,session_values,updated_at "
            "FROM nq_web_sessions WHERE sid=?1";
        if(sqlite3_prepare_v2(handle,sql,-1,&stmt,nullptr)!=SQLITE_OK)
            throw std::runtime_error("cannot prepare SQLite session fetch");
        const auto cleanup=[&](){sqlite3_finalize(stmt);};
        sqlite3_bind_text(stmt,1,sid.c_str(),static_cast<int>(sid.size()),SQLITE_TRANSIENT);
        const int status=sqlite3_step(stmt);
        if(status==SQLITE_DONE){cleanup();return false;}
        if(status!=SQLITE_ROW){cleanup();throw std::runtime_error("SQLite session read failed");}
        const auto text=[&](int col)->std::string {
            const auto* raw=sqlite3_column_text(stmt,col);
            const auto size=sqlite3_column_bytes(stmt,col);
            if(!raw||size<0||size>16384)throw std::runtime_error("invalid SQLite session row");
            return std::string(reinterpret_cast<const char*>(raw),static_cast<std::size_t>(size));
        };
        try {
            const auto timestamp=sqlite3_column_int64(stmt,3);
            const auto now=epoch();
            if(timestamp<=0||timestamp>now||now-timestamp>=std::chrono::duration_cast<std::chrono::milliseconds>(ttl).count()){
                cleanup();return false;
            }
            value.principal=text(0);
            value.csrf=text(1);
            if(value.csrf.size()!=48)throw std::runtime_error("invalid SQLite CSRF token");
            value.values=decode(text(2));
            value.seen=std::chrono::steady_clock::now()-std::chrono::milliseconds(now-timestamp);
        }catch(...){cleanup();throw;}
        cleanup();return true;
    }
    void prune(std::chrono::seconds ttl,unsigned capacity) {
        sqlite3_stmt* stmt=nullptr;
        if(sqlite3_prepare_v2(handle,
            "DELETE FROM nq_web_sessions WHERE updated_at <= ?1",-1,&stmt,nullptr)!=SQLITE_OK)
            throw std::runtime_error("cannot prepare SQLite session expiry");
        sqlite3_bind_int64(stmt,1,epoch()-std::chrono::duration_cast<std::chrono::milliseconds>(ttl).count());
        const auto status=sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if(status!=SQLITE_DONE)throw std::runtime_error("cannot prune expired sessions");
        // Under the same BEGIN IMMEDIATE lease as new-session insertion.
        // Reserve one slot and evict oldest deterministically across workers.
        stmt=nullptr;
        if(sqlite3_prepare_v2(handle,
            "DELETE FROM nq_web_sessions WHERE sid IN (SELECT sid FROM nq_web_sessions "
            "ORDER BY updated_at DESC,sid DESC LIMIT -1 OFFSET ?1)",-1,&stmt,nullptr)!=SQLITE_OK)
            throw std::runtime_error("cannot prepare SQLite session capacity pruning");
        sqlite3_bind_int64(stmt,1,static_cast<sqlite3_int64>(capacity-1));
        const auto pruned=sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if(pruned!=SQLITE_DONE)throw std::runtime_error("cannot bound SQLite sessions");
    }
    void touch(const std::string& sid) {
        sqlite3_stmt* stmt=nullptr;
        if(sqlite3_prepare_v2(handle,"UPDATE nq_web_sessions SET updated_at=?1 WHERE sid=?2",-1,&stmt,nullptr)!=SQLITE_OK)
            throw std::runtime_error("cannot prepare SQLite session touch");
        sqlite3_bind_int64(stmt,1,epoch());
        sqlite3_bind_text(stmt,2,sid.c_str(),static_cast<int>(sid.size()),SQLITE_TRANSIENT);
        const auto status=sqlite3_step(stmt);
        const auto changed=sqlite3_changes(handle);
        sqlite3_finalize(stmt);
        if(status!=SQLITE_DONE||changed!=1)throw std::runtime_error("SQLite session touch failed");
    }
    void save(const std::string& sid,const AppSession& session) {
        const auto serialized=encode(session);
        sqlite3_stmt* stmt=nullptr;
        const char* sql="INSERT INTO nq_web_sessions(sid,principal,csrf,session_values,updated_at) "
          "VALUES(?1,?2,?3,?4,?5) ON CONFLICT(sid) DO UPDATE SET "
          "principal=excluded.principal,csrf=excluded.csrf,"
          "session_values=excluded.session_values,updated_at=excluded.updated_at";
        if(sqlite3_prepare_v2(handle,sql,-1,&stmt,nullptr)!=SQLITE_OK)
            throw std::runtime_error("cannot prepare SQLite session write");
        sqlite3_bind_text(stmt,1,sid.c_str(),static_cast<int>(sid.size()),SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt,2,session.principal.c_str(),static_cast<int>(session.principal.size()),SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt,3,session.csrf.c_str(),static_cast<int>(session.csrf.size()),SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt,4,serialized.c_str(),static_cast<int>(serialized.size()),SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt,5,epoch());
        const auto status=sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if(status!=SQLITE_DONE)throw std::runtime_error("SQLite session write failed");
    }
};
#endif
