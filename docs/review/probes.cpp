#include "portfolio/portfolio.hpp"
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace portfolio;
template<class F> void probe(const char* label, F f) {
    std::cout << label << ": ";
    try { f(); } catch (const std::exception& e) { std::cout << "exception: " << e.what(); }
    std::cout << '\n';
}
int main() {
    std::cout << std::setprecision(17);
    probe("bootstrap_exact_left_tail", [] {
        const auto h=History{{1,1},{.98,1},{.9898,1}};
        const auto t=test_decline({1,0,0},h,100000,43);
        std::cout << "n=2; exact p=0.25; simulated p=" << t.p_value << " observed_mean=" << t.mean_daily_return;
    });
    probe("finite_RMSE", [] {
        DatedHistory h{{"2024-01-01",{1,1}}, {"2024-01-02",{1,1}},
                       {"2024-01-03",{1,1}}, {"2024-01-04",{2,1}}};
        const auto b=backtest({1e200,0,0},h,"2024-01-03",10,42);
        const auto s=backtest_with_stocks({1e200,0,0},{},MarketHistory{{},h},"2024-01-03",StockMode::independent,10,42);
        std::cout << "mae=" << b.mae_usd << " rmse=" << b.rmse_usd << " baseline_rmse=" << b.baseline_rmse_usd << " stock_api_rmse=" << s.rmse_usd;
    });
    probe("non_PSD", [] {
        EquityModel m;
        for (auto s : {"A", "B", "C"}) m.stocks.push_back({{s, Currency::usd}, 100, 0, 0.02});
        m.correlations = {{1,.9,.9},{.9,1,-.9},{.9,-.9,1}};
        auto p = forecast_with_stocks({}, {1,1,1}, m, StockMode::independent, 1000, 42);
        std::cout << "accepted; mean=" << p.mean_usd << " interval=" << p.lower_usd << ',' << p.upper_usd;
    });
    EquityModel big;
    big.fx.spot = {1e-200,1};
    big.stocks = {{{"BIG",Currency::rub},1e200,0,0}};
    big.correlations = {{1}};
    probe("large_value", [&] { std::cout << value_with_stocks({}, {1e200}, big.fx.spot, {{"BIG",Currency::rub}}, {1e200}); });
    probe("large_independent", [&] { std::cout << forecast_with_stocks({}, {1e200}, big, StockMode::independent, 10).mean_usd; });
    probe("large_fx_only", [&] { std::cout << forecast_with_stocks({}, {1e200}, big, StockMode::fx_only, 10).mean_usd; });
    MarketHistory h{{{"BIG",Currency::rub}},{{"2024-01-01",big.fx.spot,{1e200}}, {"2024-01-02",big.fx.spot,{1e200}}, {"2024-01-03",big.fx.spot,{1e200}}}};
    probe("large_bootstrap", [&] { std::cout << test_stock_decline({}, {1e200}, h, StockMode::independent, 10).p_value; });
    probe("flat_fx_only_coverage", [] {
        bool found=false;
        for (double price : {0.1, 0.3, 10.1, 100.1, 125.43, 230.17}) {
            for (double qty : {0.1,1.,3.,100.}) {
                for (auto cash : {Holdings{100000,1000,500}, Holdings{}, Holdings{1.1,2.2,3.3}}) {
                    MarketHistory h{{{"A",Currency::rub}}, {}};
                    for(auto date : {"2024-01-01","2024-01-02","2024-01-03","2024-01-04"})
                        h.rows.push_back({date,{0.012345,1.12345},{price}});
                    auto b=backtest_with_stocks(cash,{qty},h,"2024-01-03",StockMode::fx_only,100,42);
                    if(b.interval_coverage!=1) {
                        auto r=b.rows[0];
                        std::cout << "price=" << price << " qty=" << qty << " cash=" << cash.rub << ',' << cash.usd << ',' << cash.eur << " current=" << r.prediction.current_usd << " actual=" << r.actual_usd << " lower=" << r.prediction.lower_usd << " upper=" << r.prediction.upper_usd << " coverage=" << b.interval_coverage << " mae=" << b.mae_usd;
                        found=true; break;
                    }
                }
                if(found) break;
            }
            if(found) break;
        }
        if(!found) std::cout << "all checked examples covered";
    });
}
