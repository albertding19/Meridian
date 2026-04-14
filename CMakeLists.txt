cmake_minimum_required(VERSION 3.16)
project(Meridian
    VERSION 0.1.0
    DESCRIPTION "Meridian trading engine: pricing, backtesting, and low-latency execution"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_options(
    -Wall -Wextra -Wpedantic
    -Wno-unused-parameter
    -ffast-math
)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_compile_options(-O3 -DNDEBUG)
endif()

include_directories(${CMAKE_SOURCE_DIR}/include)

# ---- Pricing library ----
add_library(meridian_pricing
    src/pricing/black_scholes.cpp
    src/pricing/binomial.cpp
    src/pricing/monte_carlo.cpp
)
target_include_directories(meridian_pricing PUBLIC include)

# ---- Backtester library ----
add_library(meridian_backtest
    src/backtest/engine.cpp
    src/backtest/portfolio.cpp
    src/backtest/metrics.cpp
)
target_include_directories(meridian_backtest PUBLIC include)
target_link_libraries(meridian_backtest PUBLIC meridian_pricing)

# ---- Execution library ----
add_library(meridian_execution
    src/execution/order_book.cpp
    src/execution/matching_engine.cpp
    src/execution/ticks.cpp
    src/execution/risk.cpp
    src/execution/journal.cpp
)
target_include_directories(meridian_execution PUBLIC include)

# ---- CLI tools ----
add_executable(meridian_price apps/price.cpp)
target_link_libraries(meridian_price PRIVATE meridian_pricing)

add_executable(meridian_bt apps/backtest.cpp)
target_link_libraries(meridian_bt PRIVATE meridian_backtest meridian_pricing)
set_target_properties(meridian_bt PROPERTIES OUTPUT_NAME meridian_backtest)

add_executable(meridian_execute apps/execute.cpp)
target_link_libraries(meridian_execute PRIVATE meridian_execution)

add_executable(meridian_server apps/server.cpp)
target_link_libraries(meridian_server PRIVATE meridian_execution)

add_executable(meridian_client apps/client.cpp)

add_executable(meridian_sample data/make_sample.cpp)
target_link_libraries(meridian_sample PRIVATE meridian_backtest)

# ---- Tests ----
enable_testing()
add_executable(test_pricing tests/test_pricing.cpp)
target_link_libraries(test_pricing PRIVATE meridian_pricing)
add_test(NAME pricing COMMAND test_pricing)

add_executable(test_backtest tests/test_backtest.cpp)
target_link_libraries(test_backtest PRIVATE meridian_backtest meridian_pricing)
add_test(NAME backtest COMMAND test_backtest)

add_executable(test_execution tests/test_execution.cpp)
target_link_libraries(test_execution PRIVATE meridian_execution)
add_test(NAME execution COMMAND test_execution)
