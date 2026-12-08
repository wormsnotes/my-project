cmake_minimum_required(VERSION 3.20)
project(PortfolioRisk VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(QUANTLIB REQUIRED IMPORTED_TARGET quantlib)

add_library(portfolio_core src/portfolio.cpp src/historical.cpp src/stocks.cpp)
target_include_directories(portfolio_core PUBLIC include)
target_link_libraries(portfolio_core PRIVATE PkgConfig::QUANTLIB)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(portfolio_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(portfolio-risk src/main.cpp)
target_link_libraries(portfolio-risk PRIVATE portfolio_core)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(portfolio_tests tests/portfolio_test.cpp tests/historical_test.cpp tests/stocks_test.cpp)
    target_link_libraries(portfolio_tests PRIVATE portfolio_core GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(portfolio_tests)
    add_test(NAME cli_usd_only COMMAND portfolio-risk --usd 1000 --samples 100)
    set_tests_properties(cli_usd_only PROPERTIES
        PASS_REGULAR_EXPRESSION "Вероятность убытка по модели: 0[.]00%")
    add_test(NAME cli_rejects_negative COMMAND portfolio-risk --rub -1)
    add_test(NAME cli_rejects_nan COMMAND portfolio-risk --usd nan)
    add_test(NAME cli_rejects_bad_samples COMMAND portfolio-risk --usd 1 --samples -1)
    set_tests_properties(cli_rejects_negative cli_rejects_nan cli_rejects_bad_samples
                         PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_historical_holdout COMMAND portfolio-risk --usd 1000 --samples 100
        --history-in "${CMAKE_CURRENT_SOURCE_DIR}/data/cbr_fx_2023_2025.csv"
        --train-end 2024-12-31)
    set_tests_properties(cli_historical_holdout PROPERTIES
        PASS_REGULAR_EXPRESSION "MAE прогноза: 0[.]00 USD")
    add_test(NAME cli_rejects_split_without_history COMMAND portfolio-risk --usd 1000
        --train-end 2024-12-31)
    add_test(NAME cli_rejects_invalid_date COMMAND portfolio-risk --usd 1000
        --history-in "${CMAKE_CURRENT_SOURCE_DIR}/data/cbr_fx_2023_2025.csv"
        --train-end 2024-02-30)
    set_tests_properties(cli_rejects_split_without_history cli_rejects_invalid_date
        PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_stocks_default_independent COMMAND portfolio-risk --stock SBER=100
        --history-in "${CMAKE_CURRENT_SOURCE_DIR}/data/moex_stocks_fx_2023_2025.csv"
        --train-end 2024-12-31 --samples 100)
    set_tests_properties(cli_stocks_default_independent PROPERTIES
        PASS_REGULAR_EXPRESSION "Режим акций: independent")
    add_test(NAME cli_stocks_fx_only COMMAND portfolio-risk --stock SBER=100
        --history-in "${CMAKE_CURRENT_SOURCE_DIR}/data/moex_stocks_fx_2023_2025.csv"
        --train-end 2024-12-31 --samples 100 --stock-mode fx-only)
    set_tests_properties(cli_stocks_fx_only PROPERTIES PASS_REGULAR_EXPRESSION "Режим акций: fx-only")
    add_test(NAME cli_stocks_unknown_symbol COMMAND portfolio-risk --stock UNKNOWN=100
        --history-in "${CMAKE_CURRENT_SOURCE_DIR}/data/moex_stocks_fx_2023_2025.csv")
    add_test(NAME cli_stocks_invalid_mode COMMAND portfolio-risk --usd 100 --stock-mode unknown)
    add_test(NAME cli_stocks_negative_quantity COMMAND portfolio-risk --usd 100 --stock SBER=-1)
    set_tests_properties(cli_stocks_unknown_symbol cli_stocks_invalid_mode cli_stocks_negative_quantity
        PROPERTIES WILL_FAIL TRUE)
endif()

option(BUILD_BENCHMARKS "Build Google Benchmark performance measurements" ON)
if(BUILD_BENCHMARKS)
    find_package(benchmark REQUIRED)
    add_executable(portfolio_benchmark benchmarks/portfolio_benchmark.cpp)
    target_link_libraries(portfolio_benchmark PRIVATE portfolio_core benchmark::benchmark_main)
endif()

option(BUILD_DOCUMENTATION "Enable Doxygen documentation target" ON)
if(BUILD_DOCUMENTATION)
    find_package(Doxygen REQUIRED)
    configure_file(docs/Doxyfile.in Doxyfile @ONLY)
    add_custom_target(docs
        COMMAND Doxygen::doxygen "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Generate Doxygen HTML documentation"
        VERBATIM)
endif()
