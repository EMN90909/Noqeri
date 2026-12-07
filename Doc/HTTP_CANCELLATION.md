# Cooperative HTTP cancellation (portable C backend)

httpServerCancelled(client: usize): bool polls the accepted HTTP connection
without consuming input. A disconnected or invalid client reports true.
httpServerAbortRequest(client: usize): bool releases only that accepted
client; never use httpServerClose to abort an individual request.

The owner of a request must check cancellation at bounded checkpoints and
stop before publishing a response. A cancelled client must not be reused.
This is cooperative: blocking database calls, arbitrary code and worker
threads are not preempted. The current portable HTTP server is synchronous
and not a thread-safe shared handle registry. A peer write-half-close may
also be treated as cancellation; the API targets normal HTTP browser
connections. Reverse proxies must propagate disconnects. Other compiler
backends require their own ABI qualification.

On systems with MSG_NOSIGNAL, socket writes suppress SIGPIPE when a client
disconnects before a response is written.
