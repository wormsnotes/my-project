#include "portfolio/portfolio.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>

namespace {
using namespace portfolio;

TEST(HistoricalCsv, ReadsDatedDollarPricesAndCrLf) {
    std::istringstream input("\xef\xbb\xbf" "date,RUB_USD,USD_USD,EUR_USD\r\n"
        "2024-02-28,0.01,1,1.1\r\n2024-02-29,0.011,1,1.2\r\n"
        "2024-03-01,0.012,1,1.3\r\n");
    const auto rows = read_history_csv(input);
    ASSERT_EQ(rows.size(), 3U);
    EXPECT_EQ(rows[1].date, "2024-02-29");
    EXPECT_DOUBLE_EQ(value_usd({10000, 100, 200}, rows[0].rates), 420.0);
}

TEST(HistoricalCsv, RejectsMalformedPricesDatesColumnsAndOrdering) {
    const std::string header = "date,RUB_USD,USD_USD,EUR_USD\n";
    for (const auto& first : {"2023-02-29,0.01,1,1.1", "2024-01-01,0.01,2,1.1",
            "2024-01-01,-0.01,1,1.1", "2024-01-01,nan,1,1.1",
            "2024-01-01,0.01,1,1.1,extra", "2024-01-01,0.01,1,1.1,",
            "2024-01-01,0.01,1,", "2024-01-01,0.01oops,1,1.1"}) {
        std::istringstream input(header + first + "\n2024-01-02,0.01,1,1.1\n"
                                 "2024-01-03,0.01,1,1.1\n");
        EXPECT_THROW(read_history_csv(input), std::invalid_argument) << first;
    }
    for (const auto& date : {"2024-01-02", "2024-01-04"}) {
        std::istringstream input(header + "2024-01-01,0.01,1,1.1\n" +
            date + ",0.01,1,1.1\n2024-01-02,0.01,1,1.1\n");
        EXPECT_THROW(read_history_csv(input), std::invalid_argument);
    }
    std::istringstream empty(""), wrong("day,RUB_USD,USD_USD,EUR_USD\n"),
        short_history(header + "2024-01-01,0.01,1,1.1\n");
    EXPECT_THROW(read_history_csv(empty), std::invalid_argument);
    EXPECT_THROW(read_history_csv(wrong), std::invalid_argument);
    EXPECT_THROW(read_history_csv(short_history), std::invalid_argument);
}

TEST(HistoricalBacktest, ChecksHoldoutAgainstKnownConstantTrainingAndBaseline) {
    const DatedHistory data{{"2024-12-27", {0.01, 1.1}}, {"2024-12-28", {0.01, 1.1}},
        {"2024-12-31", {0.01, 1.1}}, {"2025-01-10", {0.009, 1.0}}};
    const auto result = backtest({10000, 100, 200}, data, "2024-12-31", 100, 42);
    ASSERT_EQ(result.rows.size(), 1U);
    EXPECT_EQ(result.training_observations, 3U);
    EXPECT_EQ(result.rows[0].origin_date, "2024-12-31");
    EXPECT_EQ(result.rows[0].target_date, "2025-01-10");
    EXPECT_NEAR(result.rows[0].prediction.mean_usd, 420.0, 1e-10);
    EXPECT_DOUBLE_EQ(result.rows[0].actual_usd, 390.0);
    EXPECT_NEAR(result.mae_usd, 30.0, 1e-10);
    EXPECT_NEAR(result.rmse_usd, 30.0, 1e-10);
    EXPECT_DOUBLE_EQ(result.baseline_mae_usd, 30.0);
    EXPECT_DOUBLE_EQ(result.interval_coverage, 0.0);
    EXPECT_DOUBLE_EQ(result.brier_score, 1.0);
}

TEST(HistoricalBacktest, FuturePricesCannotChangeTrainingOrEarlierPredictions) {
    DatedHistory data{{"2024-12-27", {0.01, 1.1}}, {"2024-12-28", {0.011, 1.12}},
        {"2024-12-31", {0.0105, 1.11}}, {"2025-01-10", {0.009, 1.0}},
        {"2025-01-11", {0.02, 2.0}}};
    const auto first = backtest({10000, 100, 200}, data, "2024-12-31", 100, 42);
    data.back().rates = {0.005, 0.5};
    const auto changed_last = backtest({10000, 100, 200}, data, "2024-12-31", 100, 42);
    EXPECT_DOUBLE_EQ(first.model.rub_log_mean, changed_last.model.rub_log_mean);
    EXPECT_DOUBLE_EQ(first.rows[0].prediction.mean_usd,
                     changed_last.rows[0].prediction.mean_usd);
    EXPECT_DOUBLE_EQ(first.rows[1].prediction.mean_usd,
                     changed_last.rows[1].prediction.mean_usd);
    data[3].rates = {0.03, 3.0};
    const auto changed_first = backtest({10000, 100, 200}, data, "2024-12-31", 100, 42);
    EXPECT_DOUBLE_EQ(first.model.rub_log_mean, changed_first.model.rub_log_mean);
    EXPECT_DOUBLE_EQ(first.rows[0].prediction.mean_usd,
                     changed_first.rows[0].prediction.mean_usd);
    EXPECT_NE(first.rows[1].prediction.mean_usd, changed_first.rows[1].prediction.mean_usd);
}

TEST(HistoricalBacktest, DollarOnlyIsExactAndOutputHasOneRowPerForecast) {
    const DatedHistory data{{"2024-12-27", {0.01, 1.1}}, {"2024-12-28", {0.011, 1.12}},
        {"2024-12-31", {0.0105, 1.11}}, {"2025-01-10", {0.009, 1.0}}};
    const auto result = backtest({0, 1000, 0}, data, "2024-12-31", 100, 42);
    EXPECT_DOUBLE_EQ(result.mae_usd, 0.0);
    EXPECT_DOUBLE_EQ(result.rmse_usd, 0.0);
    EXPECT_DOUBLE_EQ(result.interval_coverage, 1.0);
    EXPECT_DOUBLE_EQ(result.brier_score, 0.0);
    std::ostringstream csv;
    write_backtest_csv(result, csv);
    EXPECT_NE(csv.str().find("2024-12-31,2025-01-10,1000,1000,1000,0,"), std::string::npos);
}

TEST(HistoricalBacktest, RequiresValidSplitAndSampling) {
    const DatedHistory data{{"2024-12-27", {}}, {"2024-12-28", {}},
        {"2024-12-31", {}}, {"2025-01-10", {}}};
    for (const auto& end : {"2024-12-28", "2025-01-10", "2024-02-30"}) {
        EXPECT_THROW(backtest({0, 1, 0}, data, end, 100, 42), std::invalid_argument);
    }
    EXPECT_THROW(backtest({0, 1, 0}, data, "2024-12-31", 0, 42), std::invalid_argument);
    EXPECT_THROW(backtest({0, 1, 0}, data, "2024-12-31", 100, 0), std::invalid_argument);
}

} // namespace
