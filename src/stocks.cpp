#include "portfolio/portfolio.hpp"
#include "simulation.hpp"
#include "statistics.hpp"

#include <algorithm>
#include <cmath>
#include <istream>
#include <limits>
#include <locale>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace portfolio {
namespace {

double exchange(const FxRates& fx, Currency currency) {
    switch (currency) {
    case Currency::rub: return fx.rub_usd;
    case Currency::usd: return 1.0;
    case Currency::eur: return fx.eur_usd;
    }
    throw std::invalid_argument("Unknown stock currency");
}

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> result;
    std::istringstream input(line);
    std::string field;
    while (std::getline(input, field, ',')) {
        result.push_back(field);
    }
    if (!line.empty() && line.back() == ',') {
        result.emplace_back();
    }
    return result;
}

void validate(const MarketHistory& history) {
    if (history.rows.size() < 3 || history.stocks.size() > 16) {
        throw std::invalid_argument("Need >= 3 prices and at most 16 stock columns");
    }
    std::set<std::string> names;
    for (const auto& stock : history.stocks) {
        if (stock.symbol.empty() || !names.insert(stock.symbol).second) {
            throw std::invalid_argument("Stock symbols must be nonempty and unique");
        }
        exchange({}, stock.currency);
    }
    std::string previous;
    const std::vector<double> zeros(history.stocks.size());
    for (const auto& row : history.rows) {
        if (!valid_date(row.date) || row.date <= previous) {
            throw std::invalid_argument("Market dates must be valid and increasing");
        }
        value_with_stocks({}, zeros, row.rates, history.stocks, row.stock_prices);
        previous = row.date;
    }
}

Holdings effective_cash(Holdings cash, const std::vector<double>& quantities,
                         const EquityModel& model) {
    for (std::size_t j = 0; j < quantities.size(); ++j) {
        const double amount = quantities[j] * model.stocks[j].spot;
        switch (model.stocks[j].spec.currency) {
        case Currency::rub: cash.rub += amount; break;
        case Currency::usd: cash.usd += amount; break;
        case Currency::eur: cash.eur += amount; break;
        }
    }
    return cash;
}

void quotes(const EquityModel& model, std::vector<StockSpec>& specs,
             std::vector<double>& prices) {
    for (const auto& stock : model.stocks) {
        specs.push_back(stock.spec);
        prices.push_back(stock.spot);
    }
}

bool valid_mode(StockMode mode) {
    return mode == StockMode::independent || mode == StockMode::fx_only;
}

double average(const std::vector<double>& values) {
    return static_cast<double>(std::accumulate(values.begin(), values.end(), 0.0L) / values.size());
}

Forecast summarize(double current, std::vector<double> values) {
    Forecast result;
    result.current_usd = current;
    result.mean_usd = average(values);
    result.loss_probability = static_cast<double>(std::count_if(values.begin(), values.end(),
        [current](double value) { return value < current - current * 1e-12; })) / values.size();
    std::sort(values.begin(), values.end());
    const auto quantile = [&](double probability) {
        const double index = probability * static_cast<double>(values.size() - 1);
        const auto lo = static_cast<std::size_t>(index);
        const auto hi = std::min(lo + 1, values.size() - 1);
        return values[lo] + (values[hi] - values[lo]) * (index - lo);
    };
    result.median_usd = quantile(0.5);
    result.lower_usd = quantile(0.025);
    result.upper_usd = quantile(0.975);
    return result;
}

} // namespace

double value_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                         const FxRates& fx, const std::vector<StockSpec>& stocks,
                         const std::vector<double>& prices) {
    if (stocks.size() != prices.size() || stocks.size() != quantities.size()) {
        throw std::invalid_argument("Stock quantities and prices must match stock columns");
    }
    long double value = value_usd(cash, fx);
    for (std::size_t j = 0; j < stocks.size(); ++j) {
        if (!std::isfinite(quantities[j]) || quantities[j] < 0 ||
            !std::isfinite(prices[j]) || prices[j] <= 0) {
            throw std::invalid_argument("Stock quantities must be nonnegative and prices positive finite");
        }
        value += static_cast<long double>(quantities[j]) * prices[j] * exchange(fx, stocks[j].currency);
    }
    const double result = static_cast<double>(value);
    if (!std::isfinite(result)) {
        throw std::overflow_error("Portfolio value is too large");
    }
    return result;
}

MarketHistory read_market_csv(std::istream& input) {
    std::string line;
    if (!std::getline(input, line)) {
        throw std::invalid_argument("Empty market CSV");
    }
    if (line.compare(0, 3, "\xef\xbb\xbf") == 0) {
        line.erase(0, 3);
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    const auto header = split(line);
    if (header.size() < 4 || header.size() > 20 || header[0] != "date" ||
        header[1] != "RUB_USD" || header[2] != "USD_USD" || header[3] != "EUR_USD") {
        throw std::invalid_argument("Expected FX columns followed by TICKER_CURRENCY columns");
    }
    MarketHistory result;
    for (std::size_t j = 4; j < header.size(); ++j) {
        const auto separator = header[j].rfind('_');
        if (separator == std::string::npos || separator == 0) {
            throw std::invalid_argument("Stock column must be TICKER_RUB, TICKER_USD or TICKER_EUR");
        }
        const auto currency = header[j].substr(separator + 1);
        const auto symbol = header[j].substr(0, separator);
        for (char c : symbol) {
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) {
                throw std::invalid_argument("Stock ticker must use uppercase letters, digits, dot or dash");
            }
        }
        if (currency != "RUB" && currency != "USD" && currency != "EUR") {
            throw std::invalid_argument("Unknown stock currency in CSV");
        }
        result.stocks.push_back({symbol, currency == "RUB" ? Currency::rub :
                                         currency == "EUR" ? Currency::eur : Currency::usd});
    }
    std::ostringstream fx_csv;
    fx_csv << "date,RUB_USD,USD_USD,EUR_USD\n";
    std::vector<std::vector<double>> prices;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const auto fields = split(line);
        if (fields.size() != header.size()) {
            throw std::invalid_argument("Market CSV row has incorrect column count");
        }
        fx_csv << fields[0] << ',' << fields[1] << ',' << fields[2] << ',' << fields[3] << '\n';
        std::vector<double> row;
        for (std::size_t j = 4; j < fields.size(); ++j) {
            std::istringstream number(fields[j]);
            number.imbue(std::locale::classic());
            double price = 0;
            if (!(number >> price) || !std::isfinite(price) || price <= 0) {
                throw std::invalid_argument("Invalid stock price in CSV");
            }
            number >> std::ws;
            if (!number.eof()) {
                throw std::invalid_argument("Unexpected stock price characters");
            }
            row.push_back(price);
        }
        prices.push_back(row);
    }
    if (input.bad()) {
        throw std::runtime_error("Could not read market CSV");
    }
    std::istringstream fx_input(fx_csv.str());
    result.rows = read_history_csv(fx_input);
    for (std::size_t i = 0; i < result.rows.size(); ++i) {
        result.rows[i].stock_prices = std::move(prices[i]);
    }
    validate(result);
    return result;
}

EquityModel fit_equity_model(const MarketHistory& history) {
    validate(history);
    EquityModel model;
    History fx;
    for (const auto& row : history.rows) {
        fx.push_back(row.rates);
    }
    model.fx = fit_model(fx);
    std::vector<std::vector<double>> returns(history.stocks.size());
    std::vector<double> sums(history.stocks.size());
    for (std::size_t j = 0; j < history.stocks.size(); ++j) {
        for (std::size_t i = 1; i < history.rows.size(); ++i) {
            returns[j].push_back(std::log(history.rows[i].stock_prices[j]) -
                                 std::log(history.rows[i - 1].stock_prices[j]));
        }
        const double mean = average(returns[j]);
        for (double value : returns[j]) {
            sums[j] += (value - mean) * (value - mean);
        }
        model.stocks.push_back({history.stocks[j], history.rows.back().stock_prices[j], mean,
            std::sqrt(sums[j] / static_cast<double>(returns[j].size() - 1))});
    }
    model.correlations.assign(model.stocks.size(), std::vector<double>(model.stocks.size()));
    for (std::size_t j = 0; j < model.stocks.size(); ++j) {
        model.correlations[j][j] = 1.0;
        for (std::size_t k = 0; k < j; ++k) {
            double covariance = 0.0;
            for (std::size_t i = 0; i < returns[j].size(); ++i) {
                covariance += (returns[j][i] - model.stocks[j].log_mean) *
                              (returns[k][i] - model.stocks[k].log_mean);
            }
            const double correlation = sums[j] > 0 && sums[k] > 0 ?
                std::clamp(covariance / std::sqrt(sums[j] * sums[k]), -1.0, 1.0) : 0.0;
            model.correlations[j][k] = model.correlations[k][j] = correlation;
        }
    }
    return model;
}

Forecast forecast_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                              const EquityModel& model, StockMode mode,
                              std::size_t samples, std::uint32_t seed) {
    std::vector<StockSpec> specs;
    std::vector<double> prices;
    quotes(model, specs, prices);
    const double current = value_with_stocks(cash, quantities, model.fx.spot, specs, prices);
    if (current <= 0 || !valid_mode(mode) || samples == 0 || samples > 1000000 || seed == 0) {
        throw std::invalid_argument("Invalid stock forecast parameters or empty portfolio");
    }
    if (mode == StockMode::fx_only ||
        std::all_of(quantities.begin(), quantities.end(), [](double q) { return q == 0; })) {
        return forecast(effective_cash(cash, quantities, model), model.fx, samples, seed);
    }
    const auto count = model.stocks.size();
    if (model.correlations.size() != count || !std::isfinite(model.fx.correlation) ||
        std::abs(model.fx.correlation) > 1) {
        throw std::invalid_argument("Invalid correlation matrix");
    }
    QuantLib::Matrix correlation(count + 2, count + 2, 0.0);
    correlation[0][0] = correlation[1][1] = 1.0;
    correlation[0][1] = correlation[1][0] = model.fx.correlation;
    std::vector<detail::LogProcess> parameters{
        {model.fx.spot.rub_usd, model.fx.rub_log_mean, model.fx.rub_log_stddev},
        {model.fx.spot.eur_usd, model.fx.eur_log_mean, model.fx.eur_log_stddev}};
    for (std::size_t j = 0; j < count; ++j) {
        if (model.correlations[j].size() != count) {
            throw std::invalid_argument("Invalid stock correlation dimensions");
        }
    }
    for (std::size_t j = 0; j < count; ++j) {
        parameters.push_back({model.stocks[j].spot, model.stocks[j].log_mean,
                              model.stocks[j].log_stddev});
        for (std::size_t k = 0; k < count; ++k) {
            const double c = model.correlations[j][k];
            if (!std::isfinite(c) || std::abs(c) > 1 ||
                std::abs(c - model.correlations[k][j]) > 1e-12 || (j == k && c != 1)) {
                throw std::invalid_argument("Invalid stock correlation entries");
            }
            correlation[j + 2][k + 2] = c;
        }
    }
    auto generator = detail::make_generator(parameters, correlation, 1, seed);
    std::vector<double> values;
    values.reserve(samples);
    for (std::size_t scenario = 0; scenario < samples; ++scenario) {
        const auto& path = generator.next().value;
        for (std::size_t j = 0; j < count; ++j) {
            prices[j] = path[j + 2][1];
        }
        values.push_back(value_with_stocks(cash, quantities, {path[0][1], path[1][1]}, specs, prices));
    }
    return summarize(current, std::move(values));
}

HypothesisTest test_stock_decline(const Holdings& cash, const std::vector<double>& quantities,
                                  const MarketHistory& history, StockMode mode,
                                  std::size_t samples, std::uint32_t seed, double alpha) {
    validate(history);
    const auto model = fit_equity_model(history);
    const auto& spot = history.rows.back();
    const double current = value_with_stocks(cash, quantities, spot.rates,
                                            history.stocks, spot.stock_prices);
    if (current <= 0 || !valid_mode(mode)) {
        throw std::invalid_argument("Invalid stock test mode or empty portfolio");
    }
    if (mode == StockMode::fx_only) {
        History fx;
        for (const auto& row : history.rows) {
            fx.push_back(row.rates);
        }
        return test_decline(effective_cash(cash, quantities, model), fx, samples, seed, alpha);
    }
    const double wr = cash.rub * spot.rates.rub_usd / current;
    const double we = cash.eur * spot.rates.eur_usd / current;
    std::vector<double> weights;
    for (std::size_t j = 0; j < quantities.size(); ++j) {
        weights.push_back(quantities[j] * spot.stock_prices[j] *
                          exchange(spot.rates, history.stocks[j].currency) / current);
    }
    std::vector<double> returns;
    for (std::size_t i = 1; i < history.rows.size(); ++i) {
        const auto& a = history.rows[i - 1];
        const auto& b = history.rows[i];
        double value = wr * (b.rates.rub_usd / a.rates.rub_usd - 1) +
                       we * (b.rates.eur_usd / a.rates.eur_usd - 1);
        for (std::size_t j = 0; j < quantities.size(); ++j) {
            value += weights[j] * ((b.stock_prices[j] / a.stock_prices[j]) *
                (exchange(b.rates, history.stocks[j].currency) /
                 exchange(a.rates, history.stocks[j].currency)) - 1);
        }
        returns.push_back(value);
    }
    return detail::bootstrap_mean(std::move(returns), samples, seed, alpha);
}

BacktestResult backtest_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                                   const MarketHistory& history, const std::string& training_end,
                                   StockMode mode, std::size_t samples, std::uint32_t seed) {
    validate(history);
    if (!valid_date(training_end)) {
        throw std::invalid_argument("Invalid training end date");
    }
    MarketHistory training{history.stocks, {}};
    for (const auto& row : history.rows) {
        if (row.date <= training_end) {
            training.rows.push_back(row);
        }
    }
    if (training.rows.size() < 3 || training.rows.size() == history.rows.size()) {
        throw std::invalid_argument("Need >= 3 training prices and >= 1 holdout price");
    }
    const auto fixed = fit_equity_model(training);
    BacktestResult result;
    result.model = fixed.fx;
    result.training_observations = training.rows.size();
    for (const auto& stock : history.stocks) {
        result.stock_symbols.push_back(stock.symbol);
    }
    long double ae = 0, se = 0, base_ae = 0, base_se = 0, brier = 0;
    std::size_t covered = 0;
    for (std::size_t i = training.rows.size(); i < history.rows.size(); ++i) {
        auto model = fixed;
        model.fx.spot = history.rows[i - 1].rates;
        for (std::size_t j = 0; j < model.stocks.size(); ++j) {
            model.stocks[j].spot = history.rows[i - 1].stock_prices[j];
        }
        BacktestRow row;
        row.origin_date = history.rows[i - 1].date;
        row.target_date = history.rows[i].date;
        row.prediction = forecast_with_stocks(cash, quantities, model, mode, samples, seed);
        row.actual_rates = history.rows[i].rates;
        row.predicted_rates = {
            model.fx.spot.rub_usd * std::exp(model.fx.rub_log_mean +
                model.fx.rub_log_stddev * model.fx.rub_log_stddev / 2),
            model.fx.spot.eur_usd * std::exp(model.fx.eur_log_mean +
                model.fx.eur_log_stddev * model.fx.eur_log_stddev / 2)};
        row.actual_usd = value_with_stocks(cash, quantities, row.actual_rates,
                                          history.stocks, history.rows[i].stock_prices);
        for (std::size_t j = 0; j < model.stocks.size(); ++j) {
            const auto& stock = model.stocks[j];
            const double growth = mode == StockMode::fx_only ? 1 :
                std::exp(stock.log_mean + stock.log_stddev * stock.log_stddev / 2);
            row.predicted_stock_usd.push_back(stock.spot * growth *
                                              exchange(row.predicted_rates, stock.spec.currency));
            row.actual_stock_usd.push_back(history.rows[i].stock_prices[j] *
                                           exchange(row.actual_rates, stock.spec.currency));
        }
        const double error = row.prediction.mean_usd - row.actual_usd;
        const double baseline = row.prediction.current_usd - row.actual_usd;
        ae += std::abs(error); se += static_cast<long double>(error) * error;
        base_ae += std::abs(baseline); base_se += static_cast<long double>(baseline) * baseline;
        const bool loss = row.actual_usd < row.prediction.current_usd - row.prediction.current_usd * 1e-12;
        const double delta = row.prediction.loss_probability - static_cast<double>(loss);
        brier += delta * delta;
        covered += row.actual_usd >= row.prediction.lower_usd && row.actual_usd <= row.prediction.upper_usd;
        result.rows.push_back(std::move(row));
    }
    const auto n = static_cast<long double>(result.rows.size());
    result.mae_usd = static_cast<double>(ae / n);
    result.rmse_usd = std::sqrt(static_cast<double>(se / n));
    result.baseline_mae_usd = static_cast<double>(base_ae / n);
    result.baseline_rmse_usd = std::sqrt(static_cast<double>(base_se / n));
    result.interval_coverage = static_cast<double>(covered) / result.rows.size();
    result.brier_score = static_cast<double>(brier / n);
    return result;
}

} // namespace portfolio
