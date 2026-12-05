# Portable native host bridge

Integration branch only. The portable backend can bind nq_swarm_dispatch(begin,end,grain,context) to a single named Noqeri callback nq_swarm_worker(begin: usize,end: usize,context: *u8): void. Calls join before returning. Callers own context and disjoint work ranges; no structural mutation or unsynchronized shared state. The existing Compute worker pool may run nested/contended submissions serially. This is an explicit unsafe host boundary, not automatic Leash proof of disjointness. nq_swarm_thread_token allows tests to observe participating native threads.

nq_host_read_bytes reads a bounded file and rejects excess bytes; nq_host_replace_bytes writes a caller-named exclusive staging file and renames it after successful close. Staging must be in the same trusted directory. POSIX rename replacement is atomic but not fsync-durable; Windows replacement behavior is not qualified. File arguments are trusted paths, not sandboxed user input.
