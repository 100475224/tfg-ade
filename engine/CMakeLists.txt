cmake_minimum_required(VERSION 3.20)
project(tfg_engine CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Decisiones de compilación (documento de arquitectura, 29 oct 2026):
# -O2, advertencias como errores, sin -ffast-math para que el redondeo sea
# reproducible. Una sola hebra. Se fija aquí y no con CMAKE_BUILD_TYPE para que
# nadie cambie la optimización sin querer.
add_compile_options(-O2 -Wall -Wextra -Wpedantic -Werror)

add_library(engine STATIC
  src/data.cpp
  src/calendar.cpp
  src/price_history.cpp
  src/eligibility.cpp
  src/strategies.cpp
  src/simulator.cpp
  src/metrics.cpp
  src/risk.cpp src/walkforward.cpp
  src/report.cpp
  src/experiment.cpp
)
target_include_directories(engine PUBLIC src)

add_executable(tfg src/main.cpp)
target_link_libraries(tfg PRIVATE engine)

add_executable(tests
  tests/test_main.cpp
  tests/test_config.cpp
  tests/test_data.cpp
  tests/test_calendar.cpp
  tests/test_price_history.cpp
  tests/test_eligibility.cpp
  tests/test_strategies.cpp
  tests/test_simulator.cpp
  tests/test_metrics.cpp
  tests/test_risk.cpp tests/test_walkforward.cpp tests/test_report.cpp tests/test_experiment.cpp
)
target_link_libraries(tests PRIVATE engine)
# doctest como cabecera de sistema: sus avisos no cuentan como errores nuestros.
target_include_directories(tests SYSTEM PRIVATE tests)

enable_testing()
add_test(NAME unit COMMAND tests)
