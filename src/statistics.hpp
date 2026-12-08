#pragma once

#include "portfolio/portfolio.hpp"
#include <ql/math/randomnumbers/mt19937uniformrng.hpp>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace portfolio::detail {

inline HypothesisTest bootstrap_mean(std::vector<double> returns, std::size_t samples,
                                     std::uint32_t seed, double alpha) {
    if (returns.empty() || samples == 0 || samples > 1000000 || seed == 0 ||
        !std::isfinite(alpha) || alpha <= 0 || alpha >= 1) {
        throw std::invalid_argument("Invalid bootstrap parameters");
    }
    HypothesisTest result;
    result.alpha = alpha;
    for (double value : returns) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("Return must be finite");
        }
    }
    result.mean_daily_return = static_cast<double>(
        std::accumulate(returns.begin(), returns.end(), 0.0L) / returns.size());
    for (auto& value : returns) {
        value -= result.mean_daily_return;
    }
    QuantLib::MersenneTwisterUniformRng random(seed);
    std::size_t lower_tail = 0;
    for (std::size_t trial = 0; trial < samples; ++trial) {
        long double sum = 0.0;
        for (std::size_t i = 0; i < returns.size(); ++i) {
            const auto index = static_cast<std::size_t>(random.next().value * returns.size());
            sum += returns[index];
        }
        lower_tail += static_cast<double>(sum / returns.size()) <= result.mean_daily_return;
    }
    result.p_value = static_cast<double>(lower_tail + 1) / static_cast<double>(samples + 1);
    result.reject_null = result.p_value < alpha;
    return result;
}

} // namespace portfolio::detail
