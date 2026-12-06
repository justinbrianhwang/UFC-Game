#pragma once
#include <string>

inline constexpr const char* kEngineVersion = "2.2.2.dev0";
inline constexpr int kNativeApiVersion = 1;
#ifndef UFC_GIT_DESCRIBE
#define UFC_GIT_DESCRIBE "unknown"
#endif
inline std::string buildId() {
#ifdef _MSC_VER
    const std::string compiler = "MSVC-" + std::to_string(_MSC_VER);
#elif defined(__clang__)
    const std::string compiler = "Clang-" __clang_version__;
#else
    const std::string compiler = "GCC-" __VERSION__;
#endif
#ifdef _WIN32
    return compiler + "/Windows/" UFC_GIT_DESCRIBE;
#elif defined(__APPLE__)
    return compiler + "/macOS/" UFC_GIT_DESCRIBE;
#else
    return compiler + "/Linux/" UFC_GIT_DESCRIBE;
#endif
}
