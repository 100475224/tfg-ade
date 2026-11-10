#pragma once
// Mercado de juguete para las pruebas: pocos activos y pocos días, escritos a mano.
// Las fechas son ficticias (solo importa que crezcan) porque PriceHistory y la elegibilidad
// trabajan con posiciones, no con fechas.

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "calendar.hpp"
#include "data.hpp"

// El activo i cotiza desde el día first[i] y su precio es 100 + 10 * i + día, un valor
// distinto por activo y por día para que una lectura equivocada se note.
inline tfg::MarketData make_market(int n_days, const std::vector<std::string>& tickers,
                                   const std::vector<int>& first) {
  tfg::MarketData md;
  const std::size_t n = tickers.size();
  md.ticker = tickers;
  md.date.resize(static_cast<std::size_t>(n_days));
  std::iota(md.date.begin(), md.date.end(), 20200101);
  md.price.assign(n, std::vector<double>(static_cast<std::size_t>(n_days), tfg::kNaN));
  md.ret = md.price;
  md.first_valid.assign(n, 0);
  md.last_valid.assign(n, n_days - 1);
  for (std::size_t a = 0; a < n; ++a) {
    md.first_valid[a] = first[a];
    for (int d = first[a]; d < n_days; ++d) {
      md.price[a][static_cast<std::size_t>(d)] = 100.0 + 10.0 * static_cast<double>(a) + d;
      if (d > first[a]) {
        md.ret[a][static_cast<std::size_t>(d)] =
            md.price[a][static_cast<std::size_t>(d)] / md.price[a][static_cast<std::size_t>(d) - 1] - 1.0;
      }
    }
  }
  md.spy_price.assign(static_cast<std::size_t>(n_days), 100.0);
  md.spy_ret.assign(static_cast<std::size_t>(n_days), 0.0);
  md.spy_ret[0] = tfg::kNaN;
  md.rf_daily.assign(static_cast<std::size_t>(n_days), 0.0);
  md.rf_daily[0] = tfg::kNaN;
  return md;
}

// Texto del mensaje de una excepción de tipo E, o "" si no se lanza ninguna.
template <class E>
std::string message_of(const std::function<void()>& f) {
  try {
    f();
  } catch (const E& e) {
    return e.what();
  }
  return "";
}

inline bool contains_text(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// Sustituye la serie de un activo: vale `base` cada día con precio y `overrides` fija días
// concretos. Recalcula las rentabilidades. Respeta first_valid (antes de él, NaN).
inline void set_prices(tfg::MarketData& md, std::size_t asset, double base,
                       const std::vector<std::pair<int, double>>& overrides = {}) {
  const int n_days = static_cast<int>(md.n_days());
  for (int d = 0; d < n_days; ++d) {
    const std::size_t i = static_cast<std::size_t>(d);
    md.price[asset][i] = d >= md.first_valid[asset] ? base : tfg::kNaN;
  }
  for (const auto& [day, value] : overrides) md.price[asset][static_cast<std::size_t>(day)] = value;
  for (int d = 0; d < n_days; ++d) {
    const std::size_t i = static_cast<std::size_t>(d);
    md.ret[asset][i] = (d > 0 && !std::isnan(md.price[asset][i]) && !std::isnan(md.price[asset][i - 1]))
                           ? md.price[asset][i] / md.price[asset][i - 1] - 1.0
                           : tfg::kNaN;
  }
}

// Decisión inventada con meses de 21 sesiones: month_end_back[m] = t - 21 m (mínimo 0).
inline tfg::Decision make_monthly_decision(int t, int month = 12) {
  tfg::Decision d;
  d.decision_day = t;
  d.execution_day = t + 1;
  d.month = month;
  for (int m = 0; m <= tfg::kMaxMonthsBack; ++m) {
    d.month_end_back[static_cast<std::size_t>(m)] = std::max(0, t - 21 * m);
  }
  d.base_day = d.month_end_back[tfg::kEligibilityMonths];
  return d;
}
