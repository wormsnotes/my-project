#include "portfolio/portfolio.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace {

class ForecastBenchmark : public testing::TestWithParam<int> {
protected:
    void SetUp() override {
        // Подготовка данных не входит во время прогноза.
        model = portfolio::fit_model(portfolio::generate_history());
    }

    portfolio::FxModel model;
    const portfolio::Holdings holdings{100000.0, 1000.0, 500.0};
};

TEST_P(ForecastBenchmark, MeasuresNextDayForecast) {
    using Clock = std::chrono::steady_clock;
    constexpr int repetitions = 20;
    constexpr double limit_ms = 1000.0;
    constexpr int required_percent = 80;
    constexpr int required_fast_count = (repetitions * required_percent + 99) / 100;
    const auto samples = static_cast<std::size_t>(GetParam());

    // Один прогревочный запуск также не входит в измерение.
    const auto warmup = portfolio::forecast(holdings, model, samples, 42);
    ASSERT_TRUE(std::isfinite(warmup.mean_usd));

    std::vector<double> durations_ms;
    durations_ms.reserve(repetitions);
    for (int repeat = 0; repeat < repetitions; ++repeat) {
        const auto start = Clock::now();
        const auto result = portfolio::forecast(holdings, model, samples, 42);
        const auto finish = Clock::now();
        durations_ms.push_back(std::chrono::duration<double, std::milli>(finish - start).count());

        // Проверки и вывод выполняются после остановки таймера.
        ASSERT_TRUE(std::isfinite(result.mean_usd));
        ASSERT_TRUE(std::isfinite(result.lower_usd));
        ASSERT_TRUE(std::isfinite(result.upper_usd));
        ASSERT_GT(result.current_usd, 0.0);
        ASSERT_LE(result.lower_usd, result.median_usd);
        ASSERT_LE(result.median_usd, result.upper_usd);
        ASSERT_GE(result.loss_probability, 0.0);
        ASSERT_LE(result.loss_probability, 1.0);
    }

    const double mean_ms = std::accumulate(durations_ms.begin(), durations_ms.end(), 0.0) /
                           repetitions;
    ASSERT_GT(mean_ms, 0.0);
    const double min_ms = *std::min_element(durations_ms.begin(), durations_ms.end());
    const double max_ms = *std::max_element(durations_ms.begin(), durations_ms.end());
    const double scenarios_per_second = static_cast<double>(samples) * 1000.0 / mean_ms;
    const int fast_count = static_cast<int>(std::count_if(
        durations_ms.begin(), durations_ms.end(),
        [limit_ms](double duration_ms) { return duration_ms < limit_ms; }));
    const double observed_percent = 100.0 * fast_count / repetitions;
    const bool threshold_passed = fast_count >= required_fast_count;

    RecordProperty("samples", GetParam());
    RecordProperty("repetitions", repetitions);
    RecordProperty("mean_ms", std::to_string(mean_ms));
    RecordProperty("min_ms", std::to_string(min_ms));
    RecordProperty("max_ms", std::to_string(max_ms));
    RecordProperty("scenarios_per_second", std::to_string(scenarios_per_second));
    RecordProperty("limit_ms", std::to_string(limit_ms));
    RecordProperty("required_percent", required_percent);
    RecordProperty("required_fast_count", required_fast_count);
    RecordProperty("fast_count", fast_count);
    RecordProperty("observed_percent", std::to_string(observed_percent));
    RecordProperty("threshold_passed", threshold_passed ? 1 : 0);
    std::cout << "[ BENCHMARK ] samples=" << samples
              << " repetitions=" << repetitions
              << " mean_ms=" << mean_ms << " min_ms=" << min_ms << " max_ms=" << max_ms
              << " scenarios_per_second=" << scenarios_per_second << '\n';
    std::cout << "[ LIMIT ] duration_ms < " << limit_ms
              << "; required=" << required_percent << "% (" << required_fast_count
              << '/' << repetitions << "); observed=" << observed_percent << "% ("
              << fast_count << '/' << repetitions << "); result="
              << (threshold_passed ? "PASS" : "FAIL") << '\n';

    EXPECT_GE(fast_count, required_fast_count)
        << "At least " << required_percent << "% of forecasts must be strictly faster than "
        << limit_ms << " ms";
}

INSTANTIATE_TEST_SUITE_P(ScenarioCounts, ForecastBenchmark,
                        testing::Values(1000, 10000, 100000));

} // namespace
