// Direct C++ replay of a .ufctrace through FightEnv (no Python, no rendering).
// Prints one JSON object: verified, steps, step_count, mismatch_at, final_hash, winner, method.
// Exit code 0 = every step replayed and every recorded hash matched, 2 = load failure, 3 = mismatch.
#include "ReplayTrace.h"
#include "Version.h"
#include <cstdio>
#include <filesystem>
#include <string>

static int run(const std::string& utf8Path) {
    FightTrace trace; std::string error;
    if (!FightTrace::load(utf8Path, trace, &error)) {
        std::printf("{\"verified\":false,\"error\":\"load failed\"}\n");
        std::fprintf(stderr, "trace_verify: %s\n", error.c_str());
        return 2;
    }
    TracePlayer player(trace);
    while (!player.done()) player.stepOnce();
    const Observation o = player.env().observe();
    const bool ok = player.verified() && player.stepIndex() == player.stepCount();
    std::printf("{\"verified\":%s,\"steps\":%d,\"step_count\":%d,\"mismatch_at\":%d,\"final_hash\":\"%016llx\","
                "\"winner\":%d,\"method\":\"%s\",\"build_id\":\"%s\"}\n",
                ok ? "true" : "false", player.stepIndex(), player.stepCount(), player.mismatchAt(),
                static_cast<unsigned long long>(hashObservation(o)), o.winner, toString(o.method), buildId().c_str());
    return ok ? 0 : 3;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {   // UTF-16 arguments: non-ASCII paths work in any code page
    if (argc != 2) { std::fprintf(stderr, "usage: trace_verify TRACE\n"); return 2; }
    return run(std::filesystem::path(argv[1]).u8string());
}
#else
int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: trace_verify TRACE\n"); return 2; }
    return run(argv[1]);
}
#endif
