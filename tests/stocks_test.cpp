#include "portfolio/portfolio.hpp"

#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
using namespace portfolio;

EquityModel single_stock(Currency currency = Currency::usd) {
    EquityModel model;
    model.stocks.push_back({{"TEST", currency}, 100.0, 0.001, 0.02});
    model.correlations = {{1.0}};
    return model;
}

MarketHistory trend(double change) {
    MarketHistory history{{{"TEST", Currency::usd}}, {}};
    double price = 100.0;
    for (int i = 0; i <= 40; ++i) {
        const std::string date = i < 31 ? "2024-01-" + std::string(i < 9 ? "0" : "") +
            std::to_string(i + 1) : "2024-02-" + std::string(i < 40 ? "0" : "") +
            std::to_string(i - 30);
        history.rows.push_back({date, {}, {price}});
        price *= 1 + change + (i % 2 == 0 ? -0.001 : 0.001);
    }
    return history;
}

TEST(Stocks, ValuesLocalCurrencyPricesAndRejectsBadPositions) {
    const std::vector<StockSpec> specs{{"R", Currency::rub}, {"D", Currency::usd}, {"E", Currency::eur}};
    EXPECT_DOUBLE_EQ(value_with_stocks({1000, 100, 10}, {2, 3, 4}, {0.01, 1.1},
                                      specs, {100, 20, 30}), 315.0);
    EXPECT_THROW(value_with_stocks({}, {1}, {}, specs, {100, 20, 30}), std::invalid_argument);
    EXPECT_THROW(value_with_stocks({}, {-1, 0, 0}, {}, specs, {100, 20, 30}), std::invalid_argument);
    EXPECT_THROW(value_with_stocks({}, {1, 0, 0}, {}, specs,
        {std::numeric_limits<double>::quiet_NaN(), 20, 30}), std::invalid_argument);
    EXPECT_THROW(value_with_stocks({}, {0, std::numeric_limits<double>::max(), 0},
        {}, specs, {100, 20, 30}), std::overflow_error);
}

TEST(StocksCsv, ReadsMultipleCurrenciesAndLegacyCashCsv) {
    std::istringstream input("date,RUB_USD,USD_USD,EUR_USD,SBER_RUB,ABC_USD\n"
        "2024-01-01,0.01,1,1.1,100,20\n2024-01-02,0.011,1,1.2,101,21\n"
        "2024-01-03,0.012,1,1.3,102,22\n");
    const auto history = read_market_csv(input);
    ASSERT_EQ(history.stocks.size(), 2U);
    EXPECT_EQ(history.stocks[0].currency, Currency::rub);
    EXPECT_EQ(history.stocks[1].currency, Currency::usd);
    EXPECT_DOUBLE_EQ(history.rows.back().stock_prices[1], 22.0);
    std::istringstream cash("date,RUB_USD,USD_USD,EUR_USD\n"
        "2024-01-01,0.01,1,1.1\n2024-01-02,0.011,1,1.2\n2024-01-03,0.012,1,1.3\n");
    EXPECT_TRUE(read_market_csv(cash).stocks.empty());
}

TEST(StocksCsv, RejectsInvalidSymbolsCurrenciesPricesAndColumns) {
    for (const auto& column : {"TEST_GBP", "test_USD", "TEST", "_RUB", "TEST_USD,TEST_EUR"}) {
        std::istringstream input(std::string("date,RUB_USD,USD_USD,EUR_USD,") + column +
            "\n2024-01-01,0.01,1,1.1,100,101\n");
        EXPECT_THROW(read_market_csv(input), std::invalid_argument);
    }
    for (const auto& value : {"-1", "0", "nan", "1junk", "100,", ""}) {
        std::istringstream input(std::string("date,RUB_USD,USD_USD,EUR_USD,TEST_USD\n") +
            "2024-01-01,0.01,1,1.1," + value + "\n2024-01-02,0.01,1,1.1,100\n"
            "2024-01-03,0.01,1,1.1,100\n");
        EXPECT_THROW(read_market_csv(input), std::invalid_argument);
    }
    std::istringstream duplicate("date,RUB_USD,USD_USD,EUR_USD,TEST_USD,TEST_EUR\n"
        "2024-01-01,0.01,1,1.1,100,101\n2024-01-02,0.01,1,1.1,100,101\n"
        "2024-01-03,0.01,1,1.1,100,101\n");
    EXPECT_THROW(read_market_csv(duplicate), std::invalid_argument);
}

TEST(StockCalibration, RecoversLocalLogReturns) {
    const MarketHistory history{{{"TEST", Currency::usd}}, {
        {"2024-01-01", {}, {100}}, {"2024-01-02", {}, {100 * std::exp(0.01)}},
        {"2024-01-03", {}, {100 * std::exp(0.04)}}}};
    const auto model = fit_equity_model(history);
    EXPECT_NEAR(model.stocks[0].log_mean, 0.02, 1e-12);
    EXPECT_NEAR(model.stocks[0].log_stddev, std::sqrt(0.0002), 1e-12);
    EXPECT_DOUBLE_EQ(model.stocks[0].spot, history.rows.back().stock_prices[0]);
}

TEST(StockForecast, FxOnlyEqualsAnEquivalentCashPosition) {
    auto model = single_stock(Currency::rub);
    model.fx = fit_model(generate_history());
    const auto stocks = forecast_with_stocks({10000, 100, 200}, {5}, model, StockMode::fx_only, 1000, 42);
    const auto cash = forecast({10500, 100, 200}, model.fx, 1000, 42);
    EXPECT_DOUBLE_EQ(stocks.mean_usd, cash.mean_usd);
    EXPECT_DOUBLE_EQ(stocks.loss_probability, cash.loss_probability);
    EXPECT_DOUBLE_EQ(stocks.lower_usd, cash.lower_usd);
}

TEST(StockForecast, DefaultAddsOwnRiskAndMatchesAnalyticalLognormal) {
    const auto model = single_stock();
    const auto independent = forecast_with_stocks({}, {1}, model);
    const auto explicit_mode = forecast_with_stocks({}, {1}, model, StockMode::independent);
    EXPECT_DOUBLE_EQ(independent.mean_usd, explicit_mode.mean_usd);
    const auto fixed = forecast_with_stocks({}, {1}, model, StockMode::fx_only);
    EXPECT_DOUBLE_EQ(fixed.mean_usd, 100.0);
    EXPECT_DOUBLE_EQ(fixed.loss_probability, 0.0);
    EXPECT_LT(independent.lower_usd, independent.upper_usd);
    const auto precise = forecast_with_stocks({}, {1}, model, StockMode::independent, 50000, 123);
    EXPECT_NEAR(precise.mean_usd, 100 * std::exp(0.001 + 0.02 * 0.02 / 2), 0.07);
    EXPECT_NEAR(precise.loss_probability, 0.5 * std::erfc(0.001 / (0.02 * std::sqrt(2.0))), 0.015);
}

TEST(StockForecast, IndependentStockTimesFxHasSumOfLogVariances) {
    auto model = single_stock(Currency::rub);
    model.stocks[0].spot = 1000;
    model.stocks[0].log_mean = 0.002;
    model.fx.rub_log_mean = 0.001;
    model.fx.rub_log_stddev = 0.01;
    const auto result = forecast_with_stocks({}, {1}, model, StockMode::independent, 50000, 123);
    const double variance = 0.02 * 0.02 + 0.01 * 0.01;
    EXPECT_NEAR(result.mean_usd, 10 * std::exp(0.003 + variance / 2), 0.012);
    EXPECT_NEAR(result.lower_usd, 10 * std::exp(0.003 - 1.959964 * std::sqrt(variance)), 0.03);
    EXPECT_NEAR(result.upper_usd, 10 * std::exp(0.003 + 1.959964 * std::sqrt(variance)), 0.03);
}

TEST(StockForecast, PreservesCorrelationWithinStockBlock) {
    auto model = single_stock();
    model.stocks.push_back({{"SECOND", Currency::usd}, 100, 0.001, 0.02});
    model.correlations = {{1, 0.9}, {0.9, 1}};
    const auto positive = forecast_with_stocks({}, {1, 1}, model);
    model.correlations = {{1, -0.9}, {-0.9, 1}};
    const auto negative = forecast_with_stocks({}, {1, 1}, model);
    EXPECT_GT(positive.upper_usd - positive.lower_usd, 2 * (negative.upper_usd - negative.lower_usd));
}

TEST(StockForecast, ZeroSharesPreserveCashAndInvalidParametersFail) {
    auto model = single_stock();
    model.fx = fit_model(generate_history());
    const auto stocks = forecast_with_stocks({0, 1000, 0}, {0}, model);
    EXPECT_DOUBLE_EQ(stocks.mean_usd, 1000.0);
    EXPECT_DOUBLE_EQ(stocks.loss_probability, 0.0);
    EXPECT_THROW(forecast_with_stocks({}, {0}, model), std::invalid_argument);
    EXPECT_THROW(forecast_with_stocks({}, {1}, model, StockMode::independent, 0), std::invalid_argument);
    EXPECT_THROW(forecast_with_stocks({}, {1}, model, StockMode::independent, 100, 0), std::invalid_argument);
    model.correlations = {{2}};
    EXPECT_THROW(forecast_with_stocks({}, {1}, model), std::invalid_argument);
}

TEST(StockHypothesis, IncludesOwnReturnsOnlyInSecondScenario) {
    const auto falling = trend(-0.005);
    const auto first = test_stock_decline({}, {10}, falling, StockMode::fx_only, 2000, 17);
    const auto second = test_stock_decline({}, {10}, falling, StockMode::independent, 2000, 17);
    EXPECT_DOUBLE_EQ(first.mean_daily_return, 0.0);
    EXPECT_DOUBLE_EQ(first.p_value, 1.0);
    EXPECT_NEAR(second.mean_daily_return, -0.005, 1e-12);
    EXPECT_TRUE(second.reject_null);
    EXPECT_FALSE(test_stock_decline({}, {10}, trend(0.005), StockMode::independent, 2000, 17).reject_null);
    EXPECT_THROW(test_stock_decline({}, {10}, falling, StockMode::independent, 100, 17, 0),
                 std::invalid_argument);
}

TEST(StockBacktest, BothModesUseRealFutureStockPrice) {
    const MarketHistory data{{{"TEST", Currency::usd}}, {
        {"2024-12-27", {}, {100}}, {"2024-12-28", {}, {100}},
        {"2024-12-30", {}, {100}}, {"2025-01-03", {}, {90}}}};
    for (auto mode : {StockMode::fx_only, StockMode::independent}) {
        const auto result = backtest_with_stocks({0, 100, 0}, {2}, data, "2024-12-31", mode, 100, 42);
        ASSERT_EQ(result.rows.size(), 1U);
        EXPECT_DOUBLE_EQ(result.rows[0].actual_usd, 280.0);
        EXPECT_NEAR(result.rows[0].prediction.mean_usd, 300.0, 1e-10);
        EXPECT_NEAR(result.mae_usd, 20.0, 1e-10);
        EXPECT_DOUBLE_EQ(result.baseline_mae_usd, 20.0);
        EXPECT_DOUBLE_EQ(result.brier_score, 1.0);
        std::ostringstream csv;
        write_backtest_csv(result, csv);
        EXPECT_NE(csv.str().find("predicted_TEST_USD,actual_TEST_USD"), std::string::npos);
        EXPECT_NE(csv.str().find(",100,90\n"), std::string::npos);
    }
}

TEST(StockBacktest, ChangingFutureCannotChangeEarlierForecasts) {
    MarketHistory data{{{"TEST", Currency::usd}}, {
        {"2024-12-27", {}, {100}}, {"2024-12-28", {}, {101}},
        {"2024-12-30", {}, {99}}, {"2025-01-03", {}, {90}},
        {"2025-01-06", {}, {80}}}};
    for (auto mode : {StockMode::fx_only, StockMode::independent}) {
        const auto original = backtest_with_stocks({}, {2}, data, "2024-12-31", mode, 100, 42);
        auto changed = data;
        changed.rows.back().stock_prices[0] = 1000;
        const auto last = backtest_with_stocks({}, {2}, changed, "2024-12-31", mode, 100, 42);
        EXPECT_DOUBLE_EQ(original.rows[0].prediction.mean_usd, last.rows[0].prediction.mean_usd);
        EXPECT_DOUBLE_EQ(original.rows[1].prediction.mean_usd, last.rows[1].prediction.mean_usd);
        changed.rows[3].stock_prices[0] = 200;
        const auto first = backtest_with_stocks({}, {2}, changed, "2024-12-31", mode, 100, 42);
        EXPECT_DOUBLE_EQ(original.rows[0].prediction.mean_usd, first.rows[0].prediction.mean_usd);
        EXPECT_NE(original.rows[1].prediction.mean_usd, first.rows[1].prediction.mean_usd);
    }
    EXPECT_THROW(backtest_with_stocks({}, {2}, data, "2025-12-31"), std::invalid_argument);
}

} // namespace
