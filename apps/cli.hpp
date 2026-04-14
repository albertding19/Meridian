#pragma once

// Tiny command-line helper shared by Meridian CLI tools.
// Single-header, header-only. Uses only standard library.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace meridian::cli {

inline const char* opt(int argc, char** argv, const char* name) noexcept {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return nullptr;
}

inline bool flag(int argc, char** argv, const char* name) noexcept {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return true;
    }
    return false;
}

inline std::string require(int argc, char** argv, const char* name, const char* usage) {
    const char* v = opt(argc, argv, name);
    if (!v) {
        std::fprintf(stderr, "error: missing required option %s\n\n%s", name, usage);
        std::exit(2);
    }
    return std::string(v);
}

inline double require_double(int argc, char** argv, const char* name, const char* usage) {
    return std::atof(require(argc, argv, name, usage).c_str());
}

inline double opt_double(int argc, char** argv, const char* name, double fallback) noexcept {
    const char* v = opt(argc, argv, name);
    return v ? std::atof(v) : fallback;
}

inline long long opt_int(int argc, char** argv, const char* name, long long fallback) noexcept {
    const char* v = opt(argc, argv, name);
    return v ? std::strtoll(v, nullptr, 10) : fallback;
}

inline std::string opt_str(int argc, char** argv, const char* name, const std::string& fallback) {
    const char* v = opt(argc, argv, name);
    return v ? std::string(v) : fallback;
}

} // namespace meridian::cli
