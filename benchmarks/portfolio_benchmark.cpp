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
    constexpr int repetitions = 5;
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

    RecordProperty("samples", GetParam());
    RecordProperty("repetitions", repetitions);
    RecordProperty("mean_ms", std::to_string(mean_ms));
    RecordProperty("min_ms", std::to_string(min_ms));
    RecordProperty("max_ms", std::to_string(max_ms));
    RecordProperty("scenarios_per_second", std::to_string(scenarios_per_second));
    std::cout << "[ BENCHMARK ] samples=" << samples
              << " repetitions=" << repetitions
              << " mean_ms=" << mean_ms << " min_ms=" << min_ms << " max_ms=" << max_ms
              << " scenarios_per_second=" << scenarios_per_second << '\n';
}

INSTANTIATE_TEST_SUITE_P(ScenarioCounts, ForecastBenchmark,
                        testing::Values(1000, 10000, 100000));

} // namespace
