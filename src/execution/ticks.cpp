#include "meridian/execution/ticks.hpp"

#include <cstdio>

namespace meridian::execution {

bool parse_ticks(std::string_view s, Ticks& out) noexcept {
    if (s.empty()) return false;
    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '+' || s[0] == '-') { neg = (s[0] == '-'); ++i; }
    if (i == s.size()) return false;

    bool saw_digit = false;
    Ticks int_part = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        int_part = int_part * 10 + (s[i] - '0');
        ++i;
        saw_digit = true;
    }

    Ticks frac_part = 0;
    if (i < s.size() && s[i] == '.') {
        ++i;
        Ticks scale = kTicksPerUnit / 10;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            if (scale > 0) {
                frac_part += static_cast<Ticks>(s[i] - '0') * scale;
                scale /= 10;
            }
            ++i;
            saw_digit = true;
        }
    }
    if (!saw_digit || i != s.size()) return false;

    const Ticks result = int_part * kTicksPerUnit + frac_part;
    out = neg ? -result : result;
    return true;
}

std::string format_ticks(Ticks t) {
    const bool neg = t < 0;
    const Ticks v = neg ? -t : t;
    const Ticks int_part  = v / kTicksPerUnit;
    const Ticks frac_part = v % kTicksPerUnit;

    char buf[48];
    std::snprintf(buf, sizeof(buf), "%s%lld.%09lld",
                  neg ? "-" : "",
                  static_cast<long long>(int_part),
                  static_cast<long long>(frac_part));

    std::string s(buf);
    const auto dot = s.find('.');
    if (dot != std::string::npos) {
        std::size_t last = s.size() - 1;
        while (last > dot + 1 && s[last] == '0') --last;
        s.resize(last + 1);
    }
    return s;
}

} // namespace meridian::execution
