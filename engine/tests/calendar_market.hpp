#pragma once
// Mercado sintético con calendario real de lunes a viernes, para probar el walk-forward.
// Las rentabilidades son una función pura de (semilla, activo, día): el mismo mercado se
// reproduce exactamente y se pueden cambiar solo los días posteriores a uno dado.
//
// Cada activo tiene una tendencia que cambia de signo según el año, de modo que la combinación
// ganadora cambia de unos años a otros. SPY sigue el factor de mercado y el tipo libre de riesgo
// es constante.

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "data.hpp"

struct CalendarMarketSpec {
  int first_year = 2005;
  int last_year = 2012;
  std::size_t n_assets = 36;
  std::uint64_t seed = 1;
  double market_drift = 0.0;   // tendencia diaria común, negativa para un mercado bajista
};

namespace calendar_market_detail {

inline std::uint64_t splitmix(std::uint64_t x) {
  x += 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31);
}

// Uniforme en (0, 1) determinista a partir de cuatro números.
inline double uniform(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d) {
  const std::uint64_t h = splitmix(splitmix(splitmix(splitmix(a) ^ b) ^ c) ^ d);
  return (static_cast<double>(h >> 11) + 0.5) / 9007199254740992.0;
}

// Aproximación a una normal estándar: suma de cuatro uniformes centrada y escalada.
inline double normal(std::uint64_t a, std::uint64_t b, std::uint64_t c) {
  double s = 0.0;
  for (std::uint64_t k = 0; k < 4; ++k) s += uniform(a, b, c, k);
  return (s - 2.0) / std::sqrt(4.0 / 12.0);
}

inline bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline int days_in_month(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && leap(y) ? 29 : d[m - 1];
}

}  // namespace calendar_market_detail

inline tfg::MarketData make_calendar_market(const CalendarMarketSpec& spec) {
  using namespace calendar_market_detail;
  tfg::MarketData md;
  // El 3 de enero de 2005 fue lunes.
  int y = spec.first_year, m = 1, day = 3, weekday = 0;
  if (spec.first_year != 2005) throw std::invalid_argument("make_calendar_market: solo empieza en 2005");
  while (y <= spec.last_year) {
    if (weekday < 5) md.date.push_back(y * 10000 + m * 100 + day);
    weekday = (weekday + 1) % 7;
    if (++day > days_in_month(y, m)) {
      day = 1;
      if (++m > 12) {
        m = 1;
        ++y;
      }
    }
  }
  const std::size_t n_days = md.date.size();
  const std::size_t n = spec.n_assets;
  for (std::size_t a = 0; a < n; ++a) {
    std::string name = std::to_string(a);
    md.ticker.push_back("T" + std::string(3 - name.size(), '0') + name);
  }
  md.price.assign(n, std::vector<double>(n_days, tfg::kNaN));
  md.ret = md.price;
  md.first_valid.assign(n, 0);
  md.last_valid.assign(n, static_cast<int>(n_days) - 1);

  std::vector<double> market(n_days, 0.0);
  for (std::size_t d = 1; d < n_days; ++d) market[d] = spec.market_drift + 0.008 * normal(spec.seed, 7777, d);

  for (std::size_t a = 0; a < n; ++a) {
    md.price[a][0] = 100.0;
    for (std::size_t d = 1; d < n_days; ++d) {
      const int year = md.date[d] / 10000;
      // tendencia del activo en ese año: de -0,0006 a +0,0006 al día
      const double drift = 0.0012 * (uniform(spec.seed, 31, a, static_cast<std::uint64_t>(year)) - 0.5);
      const double r = market[d] + drift + 0.012 * normal(spec.seed, a + 1, d);
      md.price[a][d] = md.price[a][d - 1] * (1.0 + r);
      md.ret[a][d] = md.price[a][d] / md.price[a][d - 1] - 1.0;
    }
  }
  md.spy_price.assign(n_days, 100.0);
  md.spy_ret.assign(n_days, tfg::kNaN);
  for (std::size_t d = 1; d < n_days; ++d) {
    md.spy_ret[d] = market[d] + 0.001 * normal(spec.seed, 4242, d);
    md.spy_price[d] = md.spy_price[d - 1] * (1.0 + md.spy_ret[d]);
  }
  md.rf_daily.assign(n_days, 0.00008);
  md.rf_daily[0] = tfg::kNaN;
  return md;
}

// Sustituye los precios posteriores a `cut_day` por otros distintos (cada precio multiplicado
// por un factor aleatorio de hasta ±10 %) y recalcula las rentabilidades. Lo anterior no cambia.
inline void scramble_after(tfg::MarketData& md, int cut_day, std::uint64_t seed) {
  using namespace calendar_market_detail;
  const std::size_t n_days = md.n_days();
  auto scramble = [&](std::vector<double>& p, std::uint64_t id) {
    for (std::size_t d = static_cast<std::size_t>(cut_day) + 1; d < n_days; ++d) {
      if (!std::isnan(p[d])) p[d] *= 1.0 + 0.2 * (uniform(seed, id, d, 99) - 0.5);
    }
  };
  for (std::size_t a = 0; a < md.n_assets(); ++a) {
    scramble(md.price[a], a + 1);
    for (std::size_t d = static_cast<std::size_t>(cut_day) + 1; d < n_days; ++d) {
      md.ret[a][d] = (!std::isnan(md.price[a][d]) && !std::isnan(md.price[a][d - 1]))
                         ? md.price[a][d] / md.price[a][d - 1] - 1.0
                         : tfg::kNaN;
    }
  }
  scramble(md.spy_price, 0);
  for (std::size_t d = static_cast<std::size_t>(cut_day) + 1; d < n_days; ++d) {
    md.spy_ret[d] = md.spy_price[d] / md.spy_price[d - 1] - 1.0;
  }
}
