#include "portfolio/portfolio.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>

namespace {

struct Options {
    portfolio::Holdings holdings;
    std::size_t samples = 10000;
    std::uint32_t seed = 42;
    double alpha = 0.05;
    std::string history_output;
    std::string history_input;
    std::string training_end;
    std::string backtest_output;
    std::map<std::string, double> stock_quantities;
    portfolio::StockMode stock_mode = portfolio::StockMode::independent;
};

double number(const std::string& text) {
    std::size_t consumed = 0;
    const double result = std::stod(text, &consumed);
    if (consumed != text.size() || !std::isfinite(result)) {
        throw std::invalid_argument("Expected a finite number: " + text);
    }
    return result;
}

std::uint64_t integer(const std::string& text) {
    if (text.empty() || !std::all_of(text.begin(), text.end(), [](unsigned char c) {
            return std::isdigit(c) != 0;
        })) {
        throw std::invalid_argument("Expected an unsigned integer: " + text);
    }
    return std::stoull(text);
}

void help() {
    std::cout << "Использование:\n"
              << "  ./build/portfolio-risk --rub 100000 --usd 1000 --eur 500\n"
              << "  ./build/portfolio-risk  (ввод сумм с клавиатуры)\n\n"
              << "Параметры:\n"
              << "  --rub, --usd, --eur  Количество денег; пропущенные валюты равны 0\n"
              << "  --samples N         Число сценариев и bootstrap-повторов (1..1000000)\n"
              << "  --seed N            Seed прогноза (1..4294967294), по умолчанию 42\n"
              << "  --alpha X           Уровень значимости, по умолчанию 0.05\n"
              << "  --history-out FILE  Сохранить сгенерированную историю в CSV\n"
              << "  --history-in FILE   Загрузить историю date,RUB_USD,USD_USD,EUR_USD\n"
              << "  --train-end DATE    Обучение до YYYY-MM-DD включительно; остальные даты — проверка\n"
              << "  --backtest-out FILE Сохранить прогнозы и факты проверочного периода\n"
              << "  --stock TICKER=N    Количество акций; можно повторять для разных тикеров\n"
              << "  --stock-mode MODE   independent (по умолчанию) или fx-only\n"
              << "  --help              Показать справку\n\n"
              << "Дробные числа вводятся с точкой. История синтетическая, её seed = 2026.\n";
}

Options parse_options(int argc, char* argv[]) {
    Options options;
    if (argc == 1) {
        std::cout << "Введите количество рублей, долларов и евро через пробел: "
                  << std::flush;
        std::string rub;
        std::string usd;
        std::string eur;
        if (!(std::cin >> rub >> usd >> eur)) {
            throw std::invalid_argument("Three currency amounts are required");
        }
        options.holdings = {number(rub), number(usd), number(eur)};
        return options;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i + 1 == argc) {
            throw std::invalid_argument("Missing value for " + flag);
        }
        const std::string value = argv[++i];
        if (flag == "--rub") {
            options.holdings.rub = number(value);
        } else if (flag == "--usd") {
            options.holdings.usd = number(value);
        } else if (flag == "--eur") {
            options.holdings.eur = number(value);
        } else if (flag == "--samples") {
            const auto samples = integer(value);
            if (samples == 0 || samples > 1000000) {
                throw std::invalid_argument("Samples must be between 1 and 1000000");
            }
            options.samples = static_cast<std::size_t>(samples);
        } else if (flag == "--seed") {
            const auto seed = integer(value);
            if (seed == 0 || seed >= std::numeric_limits<std::uint32_t>::max()) {
                throw std::invalid_argument("Seed must be between 1 and 4294967294");
            }
            options.seed = static_cast<std::uint32_t>(seed);
        } else if (flag == "--alpha") {
            options.alpha = number(value);
        } else if (flag == "--history-out") {
            options.history_output = value;
        } else if (flag == "--history-in") {
            options.history_input = value;
        } else if (flag == "--train-end") {
            options.training_end = value;
        } else if (flag == "--backtest-out") {
            options.backtest_output = value;
        } else if (flag == "--stock") {
            const auto separator = value.find('=');
            if (separator == std::string::npos || separator == 0) {
                throw std::invalid_argument("Expected --stock TICKER=quantity");
            }
            const auto symbol = value.substr(0, separator);
            const double quantity = number(value.substr(separator + 1));
            if (quantity < 0 || !options.stock_quantities.emplace(symbol, quantity).second) {
                throw std::invalid_argument("Stock quantities must be nonnegative and tickers unique");
            }
        } else if (flag == "--stock-mode") {
            if (value != "independent" && value != "fx-only") {
                throw std::invalid_argument("Stock mode must be independent or fx-only");
            }
            options.stock_mode = value == "independent" ? portfolio::StockMode::independent :
                                                        portfolio::StockMode::fx_only;
        } else {
            throw std::invalid_argument("Unknown option: " + flag);
        }
    }
    if ((!options.training_end.empty() && options.history_input.empty()) ||
        (!options.stock_quantities.empty() && options.history_input.empty()) ||
        (!options.backtest_output.empty() && options.training_end.empty()) ||
        (!options.history_input.empty() && !options.history_output.empty())) {
        throw std::invalid_argument("Use --train-end with --history-in; --backtest-out requires --train-end; --history-out is synthetic only");
    }
    return options;
}

void print_backtest(const portfolio::BacktestResult& result) {
    const auto& first = result.rows.front();
    std::cout << "\nПРОВЕРКА НА ОТЛОЖЕННЫХ ДАННЫХ\n"
              << "Обучающих цен: " << result.training_observations
              << "; проверочных прогнозов: " << result.rows.size() << '\n'
              << "Параметры модели заморожены. Начало каждого прогноза — предыдущая известная цена.\n"
              << "Первый прогноз: " << first.origin_date << " -> " << first.target_date << '\n'
              << std::fixed << std::setprecision(2)
              << "Прогноз среднего: " << first.prediction.mean_usd
              << " USD; факт: " << first.actual_usd << " USD; ошибка: "
              << first.prediction.mean_usd - first.actual_usd << " USD\n"
              << "MAE прогноза: " << result.mae_usd << " USD\n"
              << "MAE базового прогноза без изменения курса: " << result.baseline_mae_usd << " USD\n"
              << "RMSE прогноза: " << result.rmse_usd << " USD\n"
              << "RMSE базового прогноза: " << result.baseline_rmse_usd << " USD\n"
              << "Доля фактов внутри 95% интервала: " << result.interval_coverage * 100.0 << "%\n"
              << std::setprecision(6) << "Brier score вероятности убытка: " << result.brier_score << '\n';
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        for (int i = 1; i < argc; ++i) {
            if (std::string(argv[i]) == "--help") {
                help();
                return 0;
            }
        }
        const Options options = parse_options(argc, argv);
        // Проверяем суммы до запуска моделирования.
        if (portfolio::value_usd(options.holdings, {}) <= 0.0 && options.stock_quantities.empty()) {
            throw std::invalid_argument("At least one amount must be positive");
        }
        portfolio::History history;
        portfolio::DatedHistory dated;
        portfolio::MarketHistory market;
        portfolio::MarketHistory training_market;
        std::vector<double> quantities;
        if (options.history_input.empty()) {
            history = portfolio::generate_history();
        } else {
            std::ifstream input(options.history_input);
            if (!input) {
                throw std::runtime_error("Cannot open history: " + options.history_input);
            }
            market = portfolio::read_market_csv(input);
            dated = market.rows;
            quantities.assign(market.stocks.size(), 0.0);
            for (const auto& [symbol, quantity] : options.stock_quantities) {
                bool found = false;
                for (std::size_t j = 0; j < market.stocks.size(); ++j) {
                    if (market.stocks[j].symbol == symbol) {
                        quantities[j] = quantity;
                        found = true;
                    }
                }
                if (!found) {
                    throw std::invalid_argument("Stock not found in CSV: " + symbol);
                }
            }
            training_market.stocks = market.stocks;
            if (!options.training_end.empty() && !portfolio::valid_date(options.training_end)) {
                throw std::invalid_argument("Invalid --train-end date");
            }
            for (const auto& row : dated) {
                if (options.training_end.empty() || row.date <= options.training_end) {
                    history.push_back(row.rates);
                    training_market.rows.push_back(row);
                }
            }
        }
        const auto model = portfolio::fit_model(history);
        const bool has_stocks = !options.stock_quantities.empty();
        portfolio::EquityModel equity_model;
        if (has_stocks) {
            equity_model = portfolio::fit_equity_model(training_market);
        }
        const auto result = has_stocks ? portfolio::forecast_with_stocks(options.holdings,
            quantities, equity_model, options.stock_mode, options.samples, options.seed) :
            portfolio::forecast(options.holdings, model, options.samples, options.seed);
        const auto test = has_stocks ? portfolio::test_stock_decline(options.holdings,
            quantities, training_market, options.stock_mode, options.samples, options.seed + 1,
            options.alpha) : portfolio::test_decline(options.holdings, history,
            options.samples, options.seed + 1, options.alpha);
        if (!options.history_output.empty()) {
            std::ofstream output(options.history_output);
            if (!output) {
                throw std::runtime_error("Cannot open history output: " + options.history_output);
            }
            portfolio::write_history_csv(history, output);
            output.close();
            if (!output) {
                throw std::runtime_error("Cannot save history output: " + options.history_output);
            }
        }

        if (dated.empty()) {
            std::cout << "СИНТЕТИЧЕСКИЕ данные: 252 торговых дня, seed истории = 2026.\n";
        } else {
            std::cout << "ИСТОРИЧЕСКИЕ данные: " << history.size() << " цен; "
                      << dated.front().date << " -> " << dated[history.size() - 1].date << ".\n"
                      << "Шаг прогноза — следующая дата котировки, не обязательно календарное завтра.\n";
        }
        const std::string horizon = dated.empty() ? "завтра" : "на следующую дату котировки";
        if (has_stocks) {
            std::cout << "Режим акций: " << (options.stock_mode == portfolio::StockMode::independent ?
                "independent (собственная динамика, независимость от FX)" :
                "fx-only (фиксированная локальная цена)") << '\n';
            for (const auto& [symbol, quantity] : options.stock_quantities) {
                std::cout << symbol << ": " << quantity << " акций\n";
            }
        }
        std::cout << "Сценариев: " << options.samples << "; seed прогноза = "
                  << options.seed << ".\n"
                  << std::fixed << std::setprecision(6)
                  << "Сегодня 1 RUB = " << model.spot.rub_usd
                  << " USD; 1 EUR = " << model.spot.eur_usd << " USD; 1 USD = 1 USD.\n\n"
                  << std::setprecision(2)
                  << "Стоимость сейчас: " << result.current_usd << " USD\n"
                  << "Средняя стоимость " << horizon << " по модели: " << result.mean_usd << " USD\n"
                  << "Среднее изменение: " << result.mean_usd - result.current_usd << " USD\n"
                  << "Медиана стоимости " << horizon << ": " << result.median_usd << " USD\n"
                  << "95% модельный интервал стоимости " << horizon << ": [" << result.lower_usd
                  << "; " << result.upper_usd << "] USD\n"
                  << "Вероятность убытка по модели: " << result.loss_probability * 100.0
                  << "%\n\n"
                  << "H0: ожидаемая стоимость за один шаг не меняется; H1: снижается.\n"
                  << std::setprecision(6)
                  << "p-value = " << test.p_value << "; alpha = " << test.alpha << '\n';
        if (test.reject_null) {
            std::cout << "H0 отвергается: история даёт основания для вывода о снижении среднего.\n";
        } else {
            std::cout << "H0 не отвергается: оснований для вывода о снижении среднего недостаточно.\n";
        }
        if (!options.training_end.empty()) {
            const auto evaluation = has_stocks ? portfolio::backtest_with_stocks(options.holdings,
                quantities, market, options.training_end, options.stock_mode, options.samples,
                options.seed) : portfolio::backtest(options.holdings, dated,
                options.training_end, options.samples, options.seed);
            print_backtest(evaluation);
            if (!options.backtest_output.empty()) {
                std::ofstream output(options.backtest_output);
                if (!output) {
                    throw std::runtime_error("Cannot open backtest output");
                }
                portfolio::write_backtest_csv(evaluation, output);
                output.close();
                if (!output) {
                    throw std::runtime_error("Cannot save backtest output");
                }
            }
        }
        std::cout << "Результат относится к учебной модели и не определяет фактический завтрашний курс.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << "\nДля справки: --help\n";
        return 1;
    }
}
