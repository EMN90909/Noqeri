#include "noqeri/websocket_server.hpp"
#include <cassert>
#include <map>
int main(){const std::map<std::string,std::string> headers{{"upgrade","websocket"},{"connection","keep-alive, Upgrade"},{"sec-websocket-version","13"},{"sec-websocket-key","dGhlIHNhbXBsZSBub25jZQ=="},{"authorization","Bearer test"}};auto result=noqeri_websocket::server_handshake(headers,[](const auto& token){return token=="Bearer test";});assert(result.accepted&&result.status==101);assert(result.response.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=")!=std::string::npos);auto rejected=noqeri_websocket::server_handshake(headers,[](const auto&){return false;});assert(!rejected.accepted&&rejected.status==401);}
