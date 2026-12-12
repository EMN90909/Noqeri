#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace noqeri_websocket {

struct HandshakeResult { bool accepted=false; unsigned status=400; std::string response; std::string error; };
using WebSocketAuthorizer = std::function<bool(const std::string& authorization)>;

// RFC 6455 HTTP upgrade boundary. The socket loop remains transport-owned,
// while this helper enforces the upgrade headers and authenticates before any
// WebSocket bytes are accepted.
HandshakeResult server_handshake(const std::map<std::string,std::string>& headers,
                                 WebSocketAuthorizer authorizer={});

} // namespace noqeri_websocket
