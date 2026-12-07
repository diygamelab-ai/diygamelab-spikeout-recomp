// Faults: what must never happen in a run, counted, so tests can judge them (2026-12-04). A run's stderr held them
// ("rollback: frame N guessed wrong, too far back to go", "board N failed ... the game stops") and no test read it: a
// machine stopped at frame 4103 of 9000 passed as "0 hash checks differed". Each is still said where it happens; gamerun
// prints "Faults: N" at its end (tools/gamerun.cpp), and every test suite fails a machine with any.
#pragma once

#include <atomic>
#include <mutex>
#include <string>

namespace tools::faults {

inline std::atomic<unsigned> g_count{0};
inline std::mutex g_lock;
inline std::string g_first;

// One fault: `what` (the first kept, to say).
inline void note(const std::string& what) {
    if (g_count.fetch_add(1) == 0) {
        std::lock_guard guard(g_lock);
        g_first = what;
    }
}
inline unsigned count() { return g_count.load(); }
inline std::string first() {
    std::lock_guard guard(g_lock);
    return g_first;
}

} // namespace tools::faults
