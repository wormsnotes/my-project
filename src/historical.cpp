#include "portfolio/portfolio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <istream>
#include <locale>
#include <ostream>
#include <sstream>
#include <stdexcept>

namespace portfolio {

bool valid_date(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return false;
    }
    for (std::size_t i = 0; i < date.size(); ++i) {
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) {
            return false;
        }
    }
    const int year = std::stoi(date.substr(0, 4));
    const int month = std::stoi(date.substr(5, 2));
    const int day = std::stoi(date.substr(8, 2));
    if (year < 1 || month < 1 || month > 12 || day < 1) {
        return false;
    }
    std::array<int, 12> days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) {
        days[1] = 29;
    }
    return day <= days[static_cast<std::size_t>(month - 1)];
}

namespace {

double price(const std::string& text) {
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double value = 0.0;
    if (!(input >> value) || !std::isfinite(value) || value <= 0.0) {
        throw std::invalid_argument("CSV price must be finite and positive");
    }
    input >> std::ws;
    if (!input.eof()) {
        throw std::invalid_argument("Unexpected characters in CSV price");
    }
    return value;
}

void validate(const DatedHistory& history) {
    if (history.size() < 3) {
        throw std::invalid_argument("CSV requires at least three observations");
    }
    std::string previous;
    for (const auto& observation : history) {
        if (!valid_date(observation.date) || observation.date <= previous) {
            throw std::invalid_argument("CSV dates must be valid, unique and increasing");
        }
        value_usd({}, observation.rates);
        previous = observation.date;
    }
}

} // namespace

DatedHistory read_history_csv(std::istream& input) {
    std::string line;
    if (!std::getline(input, line)) {
        throw std::invalid_argument("Empty history CSV");
    }
    if (line.compare(0, 3, "\xef\xbb\xbf") == 0) {
        line.erase(0, 3);
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line != "date,RUB_USD,USD_USD,EUR_USD") {
        throw std::invalid_argument("CSV header must be date,RUB_USD,USD_USD,EUR_USD");
    }
    DatedHistory history;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        std::istringstream row(line);
        std::array<std::string, 4> fields;
        for (auto& field : fields) {
            if (!std::getline(row, field, ',')) {
                throw std::invalid_argument("CSV row requires four fields");
            }
        }
        if (!row.eof() || price(fields[2]) != 1.0) {
            throw std::invalid_argument("CSV requires four fields and USD_USD = 1");
        }
        history.push_back({fields[0], {price(fields[1]), price(fields[3])}, {}});
    }
    if (input.bad()) {
        throw std::runtime_error("Could not read history CSV");
    }
    validate(history);
    return history;
}

BacktestResult backtest(const Holdings& holdings, const DatedHistory& history,
                        const std::string& training_end, std::size_t samples,
                        std::uint32_t seed) {
    validate(history);
    if (!valid_date(training_end)) {
        throw std::invalid_argument("Invalid training end date");
    }
    const auto boundary = std::upper_bound(history.begin(), history.end(), training_end,
        [](const std::string& date, const Observation& row) { return date < row.date; });
    const auto count = static_cast<std::size_t>(boundary - history.begin());
    if (count < 3 || count == history.size()) {
        throw std::invalid_argument("Need >= 3 training prices and >= 1 holdout price");
    }
    History training;
    for (std::size_t i = 0; i < count; ++i) {
        training.push_back(history[i].rates);
    }
    BacktestResult result;
    result.training_observations = count;
    result.model = fit_model(training);
    long double absolute_error = 0.0L, squared_error = 0.0L;
    long double baseline_absolute = 0.0L, baseline_squared = 0.0L;
    long double brier = 0.0L;
    std::size_t covered = 0;
    for (std::size_t i = count; i < history.size(); ++i) {
        auto model = result.model;
        model.spot = history[i - 1].rates;
        BacktestRow row;
        row.origin_date = history[i - 1].date;
        row.target_date = history[i].date;
        row.prediction = forecast(holdings, model, samples, seed);
        row.predicted_rates = {
            model.spot.rub_usd * std::exp(model.rub_log_mean +
                                         model.rub_log_stddev * model.rub_log_stddev / 2.0),
            model.spot.eur_usd * std::exp(model.eur_log_mean +
                                         model.eur_log_stddev * model.eur_log_stddev / 2.0)};
        row.actual_rates = history[i].rates;
        row.actual_usd = value_usd(holdings, row.actual_rates);
        const double error = row.prediction.mean_usd - row.actual_usd;
        const double baseline_error = row.prediction.current_usd - row.actual_usd;
        const double observed_loss = row.actual_usd < row.prediction.current_usd -
                                      row.prediction.current_usd * 1e-12 ? 1.0 : 0.0;
        absolute_error += std::abs(error);
        squared_error += static_cast<long double>(error) * error;
        baseline_absolute += std::abs(baseline_error);
        baseline_squared += static_cast<long double>(baseline_error) * baseline_error;
        const double probability_error = row.prediction.loss_probability - observed_loss;
        brier += probability_error * probability_error;
        covered += row.actual_usd >= row.prediction.lower_usd &&
                   row.actual_usd <= row.prediction.upper_usd;
        result.rows.push_back(row);
    }
    const auto size = static_cast<long double>(result.rows.size());
    result.mae_usd = static_cast<double>(absolute_error / size);
    result.rmse_usd = std::sqrt(static_cast<double>(squared_error / size));
    result.baseline_mae_usd = static_cast<double>(baseline_absolute / size);
    result.baseline_rmse_usd = std::sqrt(static_cast<double>(baseline_squared / size));
    result.interval_coverage = static_cast<double>(covered) / result.rows.size();
    result.brier_score = static_cast<double>(brier / size);
    return result;
}

void write_backtest_csv(const BacktestResult& result, std::ostream& output) {
    output << "origin_date,target_date,current_usd,predicted_mean_usd,actual_usd,"
              "error_usd,lower_usd,upper_usd,loss_probability,actual_loss,covered,"
              "predicted_RUB_USD,actual_RUB_USD,predicted_EUR_USD,actual_EUR_USD";
    for (const auto& symbol : result.stock_symbols) {
        output << ",predicted_" << symbol << "_USD,actual_" << symbol << "_USD";
    }
    output << '\n' << std::setprecision(17);
    for (const auto& row : result.rows) {
        const auto& p = row.prediction;
        output << row.origin_date << ',' << row.target_date << ',' << p.current_usd << ','
               << p.mean_usd << ',' << row.actual_usd << ',' << p.mean_usd - row.actual_usd
               << ',' << p.lower_usd << ',' << p.upper_usd << ',' << p.loss_probability
               << ',' << (row.actual_usd < p.current_usd - p.current_usd * 1e-12)
               << ',' << (row.actual_usd >= p.lower_usd && row.actual_usd <= p.upper_usd)
               << ',' << row.predicted_rates.rub_usd << ',' << row.actual_rates.rub_usd
               << ',' << row.predicted_rates.eur_usd << ',' << row.actual_rates.eur_usd;
        if (row.predicted_stock_usd.size() != result.stock_symbols.size() ||
            row.actual_stock_usd.size() != result.stock_symbols.size()) {
            throw std::invalid_argument("Backtest stock output dimensions do not match");
        }
        for (std::size_t j = 0; j < result.stock_symbols.size(); ++j) {
            output << ',' << row.predicted_stock_usd[j] << ',' << row.actual_stock_usd[j];
        }
        output << '\n';
    }
    if (!output) {
        throw std::runtime_error("Could not write backtest CSV");
    }
}

} // namespace portfolio
