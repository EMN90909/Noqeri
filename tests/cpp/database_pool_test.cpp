#include "noqeri/database_pool.hpp"
#include <iostream>
#include <string>
static bool check(bool value,const char* message){if(!value)std::cerr<<message<<'\n';return value;}
int main(){
  auto document=noe::db::documentPool([](const std::string& op,const std::string& payload,std::string*){noe::db::Result result;result.affected=op=="query"&&payload=="find"?1:0;return std::optional<noe::db::Result>(result);},2);
  if(!check(static_cast<bool>(document),"document pool construction failed"))return 1;
  std::string error; auto result=document->query("find",nullptr,std::chrono::milliseconds(100),&error);
  if(!check(result&&result->affected==1,"document pool query failed"))return 1;
  auto sqlite=noe::db::sqlitePool(":memory:",1);
  if(sqlite){std::string sqliteError;auto created=sqlite->query("CREATE TABLE t(v TEXT)",nullptr,std::chrono::milliseconds(100),&sqliteError);if(!check(static_cast<bool>(created),"SQLite create failed"))return 1;auto inserted=sqlite->query("INSERT INTO t VALUES ('ok')",nullptr,std::chrono::milliseconds(100),&sqliteError);if(!check(static_cast<bool>(inserted),"SQLite insert failed"))return 1;auto selected=sqlite->query("SELECT v FROM t",nullptr,std::chrono::milliseconds(100),&sqliteError);if(!check(selected&&selected->rows.size()==1&&selected->rows[0].cells[0].value=="ok","SQLite select failed"))return 1;}
  return 0;
}
