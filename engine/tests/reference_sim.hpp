#pragma once
// Simulador de referencia para las pruebas: una implementación distinta a propósito de la del
// motor. Guarda títulos y dinero en vez de pesos, usa precios en vez de rentabilidades y
// aplica el coste en dinero en cada ejecución.

#include <cmath>
#include <vector>

#include "calendar.hpp"
#include "data.hpp"
#include "strategies.hpp"

// Devuelve el valor de la cartera neta de costes al cierre de cada día.
inline std::vector<double> reference_values(const tfg::MarketData& md, const tfg::Schedule& s, const tfg::Plan& plan,
                                     std::size_t first_decision, int last_day, double cost_bp) {
  const double c = cost_bp / 10000.0;
  const std::size_t n_assets = md.n_assets();
  const int first_day = s.decisions[first_decision].execution_day;
  std::vector<double> shares(n_assets, 0.0);
  double cash = 1.0;
  std::vector<double> values;
  std::size_t next = first_decision;
  for (int day = first_day; day <= last_day; ++day) {
    const std::size_t d = static_cast<std::size_t>(day);
    if (day > first_day) cash *= 1.0 + md.rf_daily[d];
    double value = cash;
    for (std::size_t a = 0; a < n_assets; ++a) {
      if (shares[a] != 0.0) value += shares[a] * md.price[a][d];
    }
    if (next < s.decisions.size() && s.decisions[next].execution_day == day) {
      if (plan[next]) {
        const tfg::Weights& w = *plan[next];
        double traded = 0.0;
        for (std::size_t a = 0; a < n_assets; ++a) {
          const double held = shares[a] != 0.0 ? shares[a] * md.price[a][d] : 0.0;
          traded += std::fabs(value * w.asset[a] - held);
        }
        value -= c * traded;
        for (std::size_t a = 0; a < n_assets; ++a) {
          shares[a] = w.asset[a] > 0.0 ? value * w.asset[a] / md.price[a][d] : 0.0;
        }
        cash = value * w.cash;
      }
      ++next;
    }
    values.push_back(value);
  }
  return values;
}

