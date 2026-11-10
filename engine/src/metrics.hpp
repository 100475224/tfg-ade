#pragma once
// Medidas de rentabilidad y riesgo sobre series diarias (documento de diseño, Decisión 1).
//
// Todas las funciones trabajan sobre un rango [begin, end) de posiciones de series alineadas,
// de modo que la misma función sirve para el tramo in-sample, el out-of-sample y cualquier
// subperiodo. No hay dos formas de calcular el Sharpe. Las rentabilidades son diarias y se
// anualizan con kTradingDaysPerYear (252): la media y el alfa por 252, la desviación por √252.
//
// Las métricas solo miden. Fuera de muestra ninguna decide nada, y la única que decide, el
// Sharpe in-sample, lo hace dentro del walk-forward.
//
// Las desviaciones típicas son muestrales (divisor n - 1). Cuando una razón tiene el
// denominador exactamente cero (una cartera siempre en liquidez, por ejemplo) el resultado es
// NaN y quien lo use decide qué hacer.

#include <cstddef>
#include <vector>

#include "data.hpp"
#include "simulator.hpp"

namespace tfg {

// Retardos de Newey-West por la regla de Newey y West (1994): ⌊4 (T/100)^(2/9)⌋.
// Con unas 4.280 observaciones son 9.
int newey_west_lags(std::size_t n_observations);

// --------------------------------------------------------------------- pérdida máxima

// Mayor caída de una curva de valor desde un máximo hasta el mínimo posterior. Los índices son
// posiciones de la curva que se pasó: para una curva de curve_from_returns, la posición j es el
// cierre anterior al primer rendimiento si j = 0, y el cierre del rendimiento j - 1 si j > 0.
struct Drawdown {
  double depth = 0.0;   // negativa o cero, p. ej. -0,55 es una caída del 55 %
  int peak = 0;         // posición del máximo previo
  int trough = 0;       // posición del mínimo
  int recovery = -1;    // primera posición posterior al mínimo con valor >= al máximo, -1 si nunca
};

// Curva de valor acumulado de las rentabilidades [begin, end). Tiene end - begin + 1 puntos y el
// primero es `start`.
std::vector<double> curve_from_returns(const std::vector<double>& returns, std::size_t begin,
                                       std::size_t end, double start = 1.0);

// Caída de cada punto respecto al máximo anterior (cero o negativa). Acepta cualquier curva de
// valores positivos, como los precios ajustados de SPY.
std::vector<double> drawdown_series(const std::vector<double>& curve);

Drawdown max_drawdown(const std::vector<double>& curve);

// ------------------------------------------------------------------------ medidas

// Media aritmética diaria. Es el criterio de selección cuando todos los Sharpe son negativos.
double mean_return(const std::vector<double>& returns, std::size_t begin, std::size_t end);

// Ratio de Sharpe anualizado: media del exceso diario (rentabilidad menos tipo libre de riesgo)
// dividida por su desviación típica, por √252. Es el criterio de selección in-sample.
double sharpe_ratio(const std::vector<double>& returns, const std::vector<double>& risk_free,
                    std::size_t begin, std::size_t end);

// Regresión CAPM de los excesos de la cartera sobre los del benchmark, por mínimos cuadrados,
// con errores estándar de Newey-West (núcleo de Bartlett, sin corrección de muestra pequeña).
struct Regression {
  double alpha = 0.0;     // alfa de Jensen anualizado (alfa diario por 252)
  double alpha_t = 0.0;   // estadístico t de Newey-West. No depende de la anualización
  double beta = 0.0;
  double beta_t = 0.0;
  double r2 = 0.0;
  int lags = 0;           // retardos usados
};

Regression capm_regression(const std::vector<double>& returns, const std::vector<double>& benchmark,
                           const std::vector<double>& risk_free, std::size_t begin, std::size_t end);

// Desviación típica anualizada de la diferencia entre cartera y benchmark.
double tracking_error(const std::vector<double>& returns, const std::vector<double>& benchmark,
                      std::size_t begin, std::size_t end);

// Media anualizada de la diferencia entre cartera y benchmark dividida por el tracking error.
double information_ratio(const std::vector<double>& returns, const std::vector<double>& benchmark,
                         std::size_t begin, std::size_t end);

struct Metrics {
  std::size_t n = 0;               // observaciones
  double cagr = 0.0;               // (valor final)^(252 / n) - 1
  double volatility = 0.0;         // desviación típica de la rentabilidad, anualizada
  double sharpe = 0.0;
  Regression capm;
  double tracking_error = 0.0;
  double information_ratio = 0.0;
  Drawdown drawdown;               // sobre curve_from_returns del mismo rango
};

// Todas las medidas de un rango. `returns`, `benchmark` y `risk_free` están alineadas.
Metrics compute_metrics(const std::vector<double>& returns, const std::vector<double>& benchmark,
                        const std::vector<double>& risk_free, std::size_t begin, std::size_t end);

// ------------------------------------------------------------ alineación con la simulación

// Benchmark y tipo libre de riesgo con las mismas posiciones que una simulación. El primer día
// de la serie los dos valen 0: la cartera nace al cierre de ese día y no tuvo ni el rendimiento
// de SPY ni el del tipo libre de riesgo. SPY entra en ese mismo cierre, así que todas las
// comparaciones son de las mismas fechas.
struct Benchmarks {
  std::vector<double> spy;
  std::vector<double> risk_free;
};

Benchmarks benchmarks_for(const MarketData& data, const SimResult& result);

inline Metrics compute_metrics(const std::vector<double>& returns, const Benchmarks& benchmarks,
                               std::size_t begin, std::size_t end) {
  return compute_metrics(returns, benchmarks.spy, benchmarks.risk_free, begin, end);
}

}  // namespace tfg
