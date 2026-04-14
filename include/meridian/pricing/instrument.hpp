#pragma once

namespace meridian::pricing {

enum class OptionType {
    Call,
    Put,
};

enum class Exercise {
    European,
    American,
};

struct OptionSpec {
    OptionType type;
    double strike;     // K
    double maturity;   // T in years
};

struct MarketInputs {
    double spot;       // S
    double rate;       // r (risk-free, continuous)
    double dividend;   // q (continuous)
    double vol;        // sigma
};

} // namespace meridian::pricing
