#pragma once
#include "FightEnv.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Recorded, externally controlled fight: the FightEnv configuration plus the two FighterCommands
// applied at every fixed control step, and a hash of the observation after each step.
//
// Re-simulating a trace with the same build reproduces the trajectory exactly; the per-step hashes
// let a viewer (the game's --replay mode) or a test prove that it shows the recorded run and not a
// different one. Rendering never feeds back into the simulation: a viewer only calls
// TracePlayer::stepOnce(), which runs the same FightEnv::step() the SDK used.
//
// File format (UTF-8 text, versioned, line based; see docs/RESEARCH.md):
//   UFCTRACE <schemaVersion>
//   key=value header lines (engine_version, build_id, fighter_a, fighter_b, rounds, native_seed,
//   control_dt, step_count, label, metadata=<single-line JSON chosen by the writer>)
//   ---
//   one line per step: 2 x 8 command fields then the state hash in hex
//   (moveDir as %.9g, fastStep, guard, slip, duck, hasAttack, attack index, special) x 2, hash
//   END <step_count>
// A file without the END line is reported as truncated.

struct TraceHeader {
    int schemaVersion = 1;
    std::string engineVersion;      // e.g. "2.2.0"
    std::string buildId;            // compiler / platform / git describe, informative only
    int fighterA = 0, fighterB = 1; // roster indices (side 0 / side 1)
    int rounds = 3;
    std::uint32_t nativeSeed = 1;   // the effective seed passed to FightEnv::reset (never 0 here)
    double controlDt = 1.0 / 60.0;
    std::string label;              // free text, single line
    std::string metadataJson;       // single-line JSON written by the SDK (policies, seeds, ...)
    Ruleset ruleset = Ruleset::Legacy;  // schema 2 only ("ruleset=advanced"); schema 1 is always Legacy
    // Custom fighters (roster index >= 8): canonical definitions per side, as a single-line JSON object
    // {"0": <definition>, "1": <definition>}; empty when both fighters are built-in. Replays re-register them.
    std::string fighterDefs;
};

struct TraceStep {
    FighterCommand a, b;            // side 0 / side 1, exactly as submitted to FightEnv::step
    std::uint64_t stateHash = 0;    // hashObservation() of the observation after the step
};

struct FightTrace {
    TraceHeader header;
    std::vector<TraceStep> steps;

    bool save(const std::string& utf8Path, std::string* error = nullptr) const;
    // Returns false (and an explanation) on a missing/garbled/truncated file or unknown schema.
    static bool load(const std::string& utf8Path, FightTrace& out, std::string* error = nullptr);
};

// FNV-1a 64-bit over the exact bit patterns of every schema-1 Observation field, in declaration order.
// Unchanged since v2.2.0; it does not cover Observation::adv.
std::uint64_t hashObservation(const Observation& o);
// Trace schema 2 (advanced ruleset): continues the v1 hash over every AdvancedObservation field and, when
// `hidden` is given, the hidden advanced state that decides future outcomes (attempt timers, held
// progress, recovery, quiet time, unanswered strikes, submission timer), so a divergence in advanced
// state is found at the step it happens. See docs/REPRODUCIBILITY.md.
std::uint64_t hashObservationV2(const Observation& o, const AdvancedState* hidden = nullptr);

// Re-simulates a trace one control step at a time (used by the game viewer and by tests).
class TracePlayer {
public:
    explicit TracePlayer(FightTrace trace);

    bool done() const;                    // all steps applied (or a mismatch stopped the replay)
    int stepIndex() const { return next_; }
    int stepCount() const { return static_cast<int>(trace_.steps.size()); }
    // Applies the next recorded step through FightEnv::step with header.controlDt. Returns false if
    // the resulting observation hash differs from the recorded one (replay stops there).
    bool stepOnce();
    bool verified() const { return mismatchAt_ < 0; }   // no mismatch so far
    int mismatchAt() const { return mismatchAt_; }      // step index of the first mismatch, -1 if none
    const std::vector<MatchEvent>& lastEvents() const { return lastEvents_; }
    const FightEnv& env() const { return *env_; }
    const Match& match() const { return env_->match(); }
    const FightTrace& trace() const { return trace_; }

private:
    FightTrace trace_;
    std::unique_ptr<FightEnv> env_;
    int next_ = 0;
    int mismatchAt_ = -1;
    std::vector<MatchEvent> lastEvents_;
};
