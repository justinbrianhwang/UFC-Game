#pragma once

// Exit status of a `--replay` run (also what `ufc-watch --wait` returns).
//
//   0  Verified     every recorded step was consumed and every observation hash matched
//   2  LoadFailed   the trace could not be loaded (missing, garbled, truncated, unknown schema)
//   3  Mismatch     a recorded hash did not match; the replay stopped at that step
//   4  Interrupted  the replay was left before its last step (window closed, main menu, ...)
//
// A run without --replay keeps the game's ordinary exit code. The status always describes the most
// recent replay run: restarting or re-watching a replay starts a new run.
enum class ReplayExit : int { Verified = 0, LoadFailed = 2, Mismatch = 3, Interrupted = 4 };

// Tracks whether the requested replay actually completed. Header-only and free of raylib so the
// exit-code rules are unit-tested in logic_tests.
class ReplayCompletion {
public:
    void request() { requested_ = true; }                 // --replay was given
    void loadFailed() { requested_ = true; loadFailed_ = true; }
    void started() { started_ = true; finished_ = false; verified_ = false; }   // (re)start of a replay run
    // The replay player reached its end: either all steps were consumed or a mismatch stopped it.
    void finished(int consumedSteps, int totalSteps, bool verified) {
        finished_ = true;
        verified_ = verified && consumedSteps == totalSteps;
        mismatch_ = !verified;
    }

    bool requested() const { return requested_; }
    bool completed() const { return finished_; }

    int exitCode(int ordinaryExitCode) const {
        if (!requested_) return ordinaryExitCode;
        if (loadFailed_) return static_cast<int>(ReplayExit::LoadFailed);
        if (finished_ && mismatch_) return static_cast<int>(ReplayExit::Mismatch);
        if (finished_ && verified_) return static_cast<int>(ReplayExit::Verified);
        return static_cast<int>(ReplayExit::Interrupted);
    }

private:
    bool requested_ = false;
    bool loadFailed_ = false;
    bool started_ = false;
    bool finished_ = false;
    bool verified_ = false;
    bool mismatch_ = false;
};
