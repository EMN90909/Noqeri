#include "noqeri/database_pool.hpp"
#include <chrono>
#include <stdexcept>
#if defined(NOQERI_HAS_SQLITE3)
#include <sqlite3.h>
#endif
#if defined(NOQERI_HAS_POSTGRES)
#include <libpq-fe.h>
#endif

namespace noe::db {
Pool::Pool(std::size_t capacity,Factory factory):factory_(std::move(factory)),capacity_(capacity) { if(!capacity_||!factory_)throw std::invalid_argument("database pool requires capacity and factory"); for(std::size_t i=0;i<capacity_;++i){auto connection=factory_();if(!connection)throw std::runtime_error("database connection factory failed");idle_.push_back(std::move(connection));} }
Pool::~Pool(){close();}
std::shared_ptr<Connection> Pool::acquire(web::Cancellation* cancellation,std::chrono::milliseconds timeout) { std::unique_lock<std::mutex> lock(mutex_); const auto deadline=std::chrono::steady_clock::now()+timeout; while(!closed_&&idle_.empty()){if(cancellation&&cancellation->requested())return {};if(cv_.wait_until(lock,deadline)==std::cv_status::timeout)return {};} if(closed_||idle_.empty())return {};auto result=idle_.back();idle_.pop_back();++inUse_;return result; }
void Pool::release(std::shared_ptr<Connection> connection){if(!connection)return;std::lock_guard<std::mutex> lock(mutex_);if(inUse_)--inUse_;if(!closed_)idle_.push_back(std::move(connection));cv_.notify_one();}
std::optional<Result> Pool::query(const std::string& sql,web::Cancellation* cancellation,std::chrono::milliseconds timeout,std::string* error){auto connection=acquire(cancellation,timeout);if(!connection){if(error)*error="database pool acquire timed out or was cancelled";return std::nullopt;}auto result=connection->query(sql,error);release(std::move(connection));return result;}
void Pool::close(){std::lock_guard<std::mutex> lock(mutex_);closed_=true;idle_.clear();cv_.notify_all();}

#if defined(NOQERI_HAS_SQLITE3)
class SqliteConnection final:public Connection { public: explicit SqliteConnection(sqlite3* handle):handle_(handle){} ~SqliteConnection()override{if(handle_)sqlite3_close(handle_);} std::optional<Result> query(const std::string& sql,std::string* error)override{sqlite3_stmt* statement=nullptr;if(sqlite3_prepare_v2(handle_,sql.c_str(),-1,&statement,nullptr)!=SQLITE_OK){if(error)*error=sqlite3_errmsg(handle_);return std::nullopt;}Result result;const int columns=sqlite3_column_count(statement);for(int status=sqlite3_step(statement);status==SQLITE_ROW;status=sqlite3_step(statement)){Row row;for(int i=0;i<columns;++i){if(sqlite3_column_type(statement,i)==SQLITE_NULL)row.cells.push_back({{},true});else row.cells.push_back({reinterpret_cast<const char*>(sqlite3_column_text(statement,i)),false});}result.rows.push_back(std::move(row));}if(sqlite3_errcode(handle_)!=SQLITE_OK&&sqlite3_errcode(handle_)!=SQLITE_DONE){if(error)*error=sqlite3_errmsg(handle_);sqlite3_finalize(statement);return std::nullopt;}result.affected=static_cast<std::uint64_t>(sqlite3_changes(handle_));sqlite3_finalize(statement);return result;} private:sqlite3* handle_{};};
std::unique_ptr<Pool> sqlitePool(const std::string& filename,std::size_t capacity,std::uint32_t busyTimeoutMs){return std::make_unique<Pool>(capacity,[filename,busyTimeoutMs](){sqlite3* handle=nullptr;if(sqlite3_open_v2(filename.c_str(),&handle,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr)!=SQLITE_OK){if(handle)sqlite3_close(handle);return std::shared_ptr<Connection>{};}sqlite3_busy_timeout(handle,static_cast<int>(busyTimeoutMs));char* error=nullptr;sqlite3_exec(handle,"PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON;",nullptr,nullptr,&error);sqlite3_free(error);return std::shared_ptr<Connection>(new SqliteConnection(handle));});}
#else
std::unique_ptr<Pool> sqlitePool(const std::string&,std::size_t,std::uint32_t){return {};}
#endif

#if defined(NOQERI_HAS_POSTGRES)
class PostgresConnection final:public Connection { public: explicit PostgresConnection(PGconn* handle):handle_(handle){} ~PostgresConnection()override{if(handle_)PQfinish(handle_);} std::optional<Result> query(const std::string& sql,std::string* error)override{PGresult* result=PQexec(handle_,sql.c_str());if(!result||PQresultStatus(result)!=PGRES_TUPLES_OK&&PQresultStatus(result)!=PGRES_COMMAND_OK){if(error)*error=PQerrorMessage(handle_);if(result)PQclear(result);return std::nullopt;}Result output;const int rows=PQntuples(result),columns=PQnfields(result);for(int row=0;row<rows;++row){Row target;for(int column=0;column<columns;++column)target.cells.push_back(PQgetisnull(result,row,column)?Cell{{},true}:Cell{PQgetvalue(result,row,column),false});output.rows.push_back(std::move(target));}output.affected=static_cast<std::uint64_t>(rows);PQclear(result);return output;}private:PGconn* handle_{};};
std::unique_ptr<Pool> postgresPool(const std::string& connectionString,std::size_t capacity){return std::make_unique<Pool>(capacity,[connectionString](){auto* handle=PQconnectdb(connectionString.c_str());if(!handle||PQstatus(handle)!=CONNECTION_OK){if(handle)PQfinish(handle);return std::shared_ptr<Connection>{};}return std::shared_ptr<Connection>(new PostgresConnection(handle));});}
#else
std::unique_ptr<Pool> postgresPool(const std::string&,std::size_t){return {};}
#endif

class DocumentConnection final:public Connection { public: explicit DocumentConnection(DocumentTransport transport):transport_(std::move(transport)){} std::optional<Result> query(const std::string& sql,std::string* error)override{return transport_("query",sql,error);} private:DocumentTransport transport_;};
std::unique_ptr<Pool> documentPool(DocumentTransport transport,std::size_t capacity){if(!transport)return {};return std::make_unique<Pool>(capacity,[transport](){return std::make_shared<DocumentConnection>(transport);});}
std::unique_ptr<Pool> noeqlxPool(DocumentTransport transport,std::size_t capacity){return documentPool(std::move(transport),capacity);}
}
