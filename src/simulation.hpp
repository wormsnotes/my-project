#pragma once

#include <ql/math/randomnumbers/rngtraits.hpp>
#include <ql/methods/montecarlo/multipathgenerator.hpp>
#include <ql/processes/blackscholesprocess.hpp>
#include <ql/processes/stochasticprocessarray.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/volatility/equityfx/blackconstantvol.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace portfolio::detail {

struct LogProcess { double spot, mean, stddev; };
using PathGenerator = QuantLib::MultiPathGenerator<QuantLib::PseudoRandom::rsg_type>;

inline PathGenerator make_generator(const std::vector<LogProcess>& parameters,
                                    const QuantLib::Matrix& correlation,
                                    std::size_t steps, std::uint32_t seed) {
    using namespace QuantLib;
    std::vector<ext::shared_ptr<StochasticProcess1D>> processes;
    for (const auto& p : parameters) {
        if (!std::isfinite(p.spot) || p.spot <= 0 || !std::isfinite(p.mean) ||
            !std::isfinite(p.stddev) || p.stddev < 0) {
            throw std::invalid_argument("Invalid lognormal process parameters");
        }
        const double variance = p.stddev * p.stddev * 252.0;
        const Date reference(1, January, 2025);
        const Actual365Fixed day_counter;
        const Handle<Quote> price(ext::make_shared<SimpleQuote>(p.spot));
        const Handle<YieldTermStructure> drift(ext::make_shared<FlatForward>(
            reference, p.mean * 252.0 + variance / 2.0, day_counter));
        const Handle<BlackVolTermStructure> volatility(ext::make_shared<BlackConstantVol>(
            reference, NullCalendar(), std::sqrt(variance), day_counter));
        processes.push_back(ext::make_shared<BlackScholesProcess>(price, drift, volatility));
    }
    auto joint = ext::make_shared<StochasticProcessArray>(processes, correlation);
    return PathGenerator(joint, TimeGrid(static_cast<double>(steps) / 252.0, steps),
                         PseudoRandom::make_sequence_generator(parameters.size() * steps, seed));
}

} // namespace portfolio::detail
