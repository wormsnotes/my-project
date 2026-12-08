#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

/** @file portfolio.hpp
 *  @brief Денежный портфель, синтетическая история и однодневная оценка риска.
 */

/// Расчёты денежного портфеля в долларах США.
namespace portfolio {

/// Количество денежных единиц каждой валюты; заёмные позиции не поддерживаются.
struct Holdings {
    double rub = 0.0; ///< Количество рублей.
    double usd = 0.0; ///< Количество долларов.
    double eur = 0.0; ///< Количество евро.
};

/// Цена одной единицы валюты в долларах; цена USD всегда равна 1.
struct FxRates {
    double rub_usd = 0.01; ///< USD за 1 RUB.
    double eur_usd = 1.10; ///< USD за 1 EUR.
};

/// Последовательные наблюдения: начальная цена и цены в конце торговых дней.
using History = std::vector<FxRates>;

/// Параметры совместного нормального распределения дневных логарифмов доходности.
struct FxModel {
    FxRates spot; ///< Последнее наблюдение истории.
    double rub_log_mean = 0.0; ///< Средний log(RUB_USD[t] / RUB_USD[t-1]).
    double eur_log_mean = 0.0; ///< Средний log(EUR_USD[t] / EUR_USD[t-1]).
    double rub_log_stddev = 0.0; ///< Стандартное отклонение дневной доходности RUB.
    double eur_log_stddev = 0.0; ///< Стандартное отклонение дневной доходности EUR.
    double correlation = 0.0; ///< Корреляция дневных логарифмов доходности.
};

/// Оценки по независимым сценариям следующего шага (день или дата котировки).
struct Forecast {
    double current_usd = 0.0; ///< Стоимость портфеля сейчас.
    double mean_usd = 0.0; ///< Средняя стоимость в сценариях.
    double median_usd = 0.0; ///< Медиана стоимости.
    double lower_usd = 0.0; ///< Квантиль 2.5%: нижняя граница модельного интервала.
    double upper_usd = 0.0; ///< Квантиль 97.5%: верхняя граница модельного интервала.
    double loss_probability = 0.0; ///< Доля сценариев со снижением стоимости.
};

/// Результат односторонней bootstrap-проверки среднего дневного изменения.
struct HypothesisTest {
    double mean_daily_return = 0.0; ///< Средняя историческая доходность при текущих весах.
    double p_value = 1.0; ///< Оценка вероятности статистики не выше наблюдаемой при H0.
    double alpha = 0.05; ///< Уровень значимости.
    bool reject_null = false; ///< Есть ли основания отвергнуть H0 в пользу снижения.
};

/** Стоимость RUB + USD + EUR в долларах.
 *  @throws std::invalid_argument При отрицательных суммах или некорректных ценах.
 *  @throws std::overflow_error Если результат не помещается в double.
 */
double value_usd(const Holdings& holdings, const FxRates& rates);

/** Создаёт правдоподобные учебные цены: 252 торговых дня и начальное наблюдение.
 *  Используется готовый генератор коррелированных траекторий QuantLib.
 *  @param days Число торговых дней, не менее двух.
 *  @param seed Фиксированное зерно генератора; нулевое зерно запрещено.
 */
History generate_history(std::size_t days = 252, std::uint32_t seed = 2026);

/** Оценивает средние, стандартные отклонения и корреляцию по истории.
 *  @throws std::invalid_argument Если наблюдений меньше трёх или цены некорректны.
 */
FxModel fit_model(const History& history);

/** Моделирует стоимость на следующий шаг, не меняя количества валют.
 *  @param holdings Количество валют; общая стоимость должна быть положительной.
 *  @param model Оценённая модель дневных логарифмов доходности.
 *  @param samples Количество сценариев от 1 до 1000000.
 *  @param seed Ненулевое зерно генератора QuantLib.
 */
Forecast forecast(const Holdings& holdings, const FxModel& model,
                  std::size_t samples = 10000, std::uint32_t seed = 42);

/** Проверяет H0: средняя дневная доходность равна 0 против H1: она меньше 0.
 *  Выборка — исторические дневные доходности с сегодняшними весами валют.
 *  Bootstrap-выборки строятся из центрированной истории, то есть под H0.
 *  Предполагается независимость и одинаковое распределение дневных доходностей.
 *  @param holdings Количество валют в оцениваемом портфеле.
 *  @param history Исторические цены, минимум три наблюдения.
 *  @param samples Количество повторных выборок от 1 до 1000000.
 *  @param seed Ненулевое зерно отдельного генератора.
 *  @param alpha Уровень значимости строго между 0 и 1.
 */
HypothesisTest test_decline(const Holdings& holdings, const History& history,
                           std::size_t samples = 10000, std::uint32_t seed = 43,
                           double alpha = 0.05);

/// Записывает историю в CSV: day,RUB_USD,USD_USD,EUR_USD.
void write_history_csv(const History& history, std::ostream& output);

/// Официальная цена на дату действия курса; даты строго возрастают.
struct Observation {
    std::string date; ///< Календарная дата YYYY-MM-DD.
    FxRates rates; ///< Цены в USD.
    std::vector<double> stock_prices; ///< Цены акций в валюте инструмента, если заданы.
};

/// История с явными датами наблюдений.
using DatedHistory = std::vector<Observation>;

/// Проверяет существование календарной даты в формате YYYY-MM-DD.
bool valid_date(const std::string& date);

/// Читает строгий CSV date,RUB_USD,USD_USD,EUR_USD; USD обязан равняться 1.
DatedHistory read_history_csv(std::istream& input);

/// Один прогноз следующего наблюдения и известный впоследствии результат.
struct BacktestRow {
    std::string origin_date; ///< Последняя известная дата перед прогнозом.
    std::string target_date; ///< Дата проверяемого наблюдения.
    Forecast prediction; ///< Прогноз из предыдущей точки без доступа к target.
    FxRates predicted_rates; ///< Аналитические средние курсов той же модели.
    FxRates actual_rates; ///< Реализованные курсы.
    double actual_usd = 0.0; ///< Реализованная стоимость портфеля.
    std::vector<double> predicted_stock_usd; ///< Средние цены одной акции в USD.
    std::vector<double> actual_stock_usd; ///< Фактические цены одной акции в USD.
};

/// Параметры, оценённые только по обучающему периоду, и ошибки на holdout.
struct BacktestResult {
    std::size_t training_observations = 0; ///< Число цен до границы включительно.
    FxModel model; ///< Зафиксированные параметры обучающего периода.
    std::vector<BacktestRow> rows; ///< Проверки последующих наблюдений.
    std::vector<std::string> stock_symbols; ///< Тикеры дополнительных столбцов CSV.
    double mae_usd = 0.0; ///< Средняя абсолютная ошибка среднего прогноза.
    double rmse_usd = 0.0; ///< Корень средней квадратичной ошибки прогноза.
    double baseline_mae_usd = 0.0; ///< MAE прогноза «стоимость не меняется».
    double baseline_rmse_usd = 0.0; ///< RMSE того же базового прогноза.
    double interval_coverage = 0.0; ///< Доля фактов внутри модельного интервала.
    double brier_score = 0.0; ///< Средний квадрат ошибки вероятности убытка.
};

/** Обучает модель по датам <= training_end и проверяет каждую следующую цену.
 *  Средние, разброс и корреляция заморожены; начальная цена — предыдущее
 *  известное наблюдение. Шаг — следующая котировка, не календарные сутки.
 */
BacktestResult backtest(const Holdings& holdings, const DatedHistory& history,
                        const std::string& training_end, std::size_t samples = 10000,
                        std::uint32_t seed = 42);

/// Записывает прогнозы, факты, ошибки и интервалы для всех контрольных дат.
void write_backtest_csv(const BacktestResult& result, std::ostream& output);

/// Валюта цены одной акции.
enum class Currency { rub, usd, eur };

/// Способ моделирования локальной цены акции.
enum class StockMode { independent, fx_only };

/// Описание столбца акций в CSV; количество акций задаётся отдельно.
struct StockSpec {
    std::string symbol; ///< Тикер, например SBER.
    Currency currency = Currency::rub; ///< Валюта котировки.
};

/// Согласованные по датам курсы и локальные цены акций.
struct MarketHistory {
    std::vector<StockSpec> stocks; ///< Порядок акций в каждой строке.
    DatedHistory rows; ///< Строки с одинаковым набором цен.
};

/// Параметры локальной логнормальной модели одной акции.
struct StockModel {
    StockSpec spec; ///< Тикер и валюта.
    double spot = 0.0; ///< Последняя известная локальная цена.
    double log_mean = 0.0; ///< Среднее изменения логарифма цены за шаг.
    double log_stddev = 0.0; ///< Выборочное стандартное отклонение.
};

/// Корреляция внутри блока акций сохраняется; связь акций с FX принята нулевой.
struct EquityModel {
    FxModel fx; ///< Параметры валютной части.
    std::vector<StockModel> stocks; ///< Параметры каждой акции.
    std::vector<std::vector<double>> correlations; ///< Матрица корреляций акций.
};

/// Читает FX-CSV с дополнительными столбцами TICKER_RUB, TICKER_USD, TICKER_EUR.
MarketHistory read_market_csv(std::istream& input);

/// Оценивает модель только по переданной обучающей истории.
EquityModel fit_equity_model(const MarketHistory& history);

/// Стоимость денежных средств и акций; quantities соответствует порядку stocks.
double value_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                         const FxRates& fx, const std::vector<StockSpec>& stocks,
                         const std::vector<double>& prices);

/// Прогноз; стандартный режим моделирует локальные цены независимо от FX.
Forecast forecast_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                              const EquityModel& model,
                              StockMode mode = StockMode::independent,
                              std::size_t samples = 10000, std::uint32_t seed = 42);

/** Bootstrap среднего: fx_only игнорирует локальные изменения, independent
 *  использует фактические совместные доходности акций и FX. Тест среднего
 *  не является тестом независимости акций и валют.
 */
HypothesisTest test_stock_decline(const Holdings& cash, const std::vector<double>& quantities,
                                  const MarketHistory& history,
                                  StockMode mode = StockMode::independent,
                                  std::size_t samples = 10000, std::uint32_t seed = 43,
                                  double alpha = 0.05);

/// Проверяет обе составляющие на фактических будущих ценах, параметры заморожены.
BacktestResult backtest_with_stocks(const Holdings& cash, const std::vector<double>& quantities,
                                   const MarketHistory& history, const std::string& training_end,
                                   StockMode mode = StockMode::independent,
                                   std::size_t samples = 10000, std::uint32_t seed = 42);

} // namespace portfolio
