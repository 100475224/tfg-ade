#include "strategies.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include "eligibility.hpp"

namespace tfg {

namespace {

// Media simple de los `window` precios que terminan en `day`, sumados del más antiguo al más
// reciente. Siempre en ese orden, para que el resultado sea idéntico en cada ejecución.
double simple_average(const PriceHistory& history, std::size_t asset, int day, int window) {
  const int start = day - window + 1;
  if (start < 0) {
    throw DataError("strategies: " + history.ticker(asset) + " no tiene " + std::to_string(window) +
                    " sesiones de histórico en el día " + std::to_string(day));
  }
  double sum = 0.0;
  for (int d = start; d <= day; ++d) {
    const double p = history.price(asset, d);
    if (std::isnan(p)) {
      throw DataError("strategies: " + history.ticker(asset) + " no tiene precio en el día " +
                      std::to_string(d) + ", dentro de la ventana de " + std::to_string(window));
    }
    sum += p;
  }
  return sum / static_cast<double>(window);
}

Weights all_cash(const PriceHistory& history) {
  Weights w;
  w.asset.assign(history.n_assets(), 0.0);
  w.cash = 1.0;
  return w;
}

// Reparte el mismo peso entre `chosen`, y el resto de la cartera es liquidez.
Weights equal_weights(const PriceHistory& history, const std::vector<std::size_t>& chosen,
                      std::size_t shares) {
  Weights w;
  w.asset.assign(history.n_assets(), 0.0);
  const double share = 1.0 / static_cast<double>(shares);
  for (std::size_t a : chosen) w.asset[a] = share;
  w.cash = static_cast<double>(shares - chosen.size()) * share;
  return w;
}

}  // namespace

void check_weights(const Weights& weights) {
  double sum = weights.cash;
  if (!(weights.cash >= 0.0)) throw std::logic_error("pesos: la liquidez es negativa o NaN");
  for (std::size_t a = 0; a < weights.asset.size(); ++a) {
    const double w = weights.asset[a];
    if (!(w >= 0.0)) {
      throw std::logic_error("pesos: el activo " + std::to_string(a) + " tiene un peso negativo o NaN");
    }
    sum += w;
  }
  if (std::fabs(sum - 1.0) > kWeightTolerance) {
    throw std::logic_error("pesos: suman " + std::to_string(sum) + " y deberían sumar 1");
  }
}

Weights crossover_weights(const PriceHistory& history, const std::vector<std::size_t>& eligible,
                          int fast, int slow) {
  if (fast <= 0 || slow <= fast) {
    throw std::invalid_argument("crossover: hace falta 0 < rápida < lenta, y llegó " +
                                std::to_string(fast) + " y " + std::to_string(slow));
  }
  if (eligible.empty()) return all_cash(history);

  const int t = history.last_day();
  std::vector<std::size_t> invested;
  for (std::size_t a : eligible) {
    const double fast_avg = simple_average(history, a, t, fast);
    const double slow_avg = simple_average(history, a, t, slow);
    if (fast_avg > slow_avg) invested.push_back(a);
  }
  // Cada elegible tiene reservada una parte 1/N. Los que no tienen señal la dejan en liquidez.
  return equal_weights(history, invested, eligible.size());
}

Weights momentum_weights(const PriceHistory& history, const Decision& decision,
                         const std::vector<std::size_t>& eligible, int lookback, bool skip_month) {
  const int skip = skip_month ? 1 : 0;
  if (lookback <= 0 || lookback + skip > kMaxMonthsBack) {
    throw std::invalid_argument("momentum: la formación de " + std::to_string(lookback) +
                                " meses no cabe en la tabla del calendario");
  }
  const int end_day = decision.month_end_back[static_cast<std::size_t>(skip)];
  const int start_day = decision.month_end_back[static_cast<std::size_t>(lookback + skip)];

  struct Candidate {
    std::size_t asset;
    double score;
  };
  std::vector<Candidate> candidates;
  candidates.reserve(eligible.size());
  for (std::size_t a : eligible) {
    // Sin salto todos los elegibles tienen precio en el inicio. Con salto y 12 meses de
    // formación el inicio queda 13 meses atrás y puede faltar: ese activo no puntúa.
    if (!history.has_price(a, start_day)) continue;
    const double end_price = history.price(a, end_day);
    if (std::isnan(end_price)) {
      // Un NaN en la ordenación rompería el orden total. Con datos limpios no ocurre.
      throw DataError("strategies: " + history.ticker(a) + " no tiene precio en el día " +
                      std::to_string(end_day) + ", fin de la formación");
    }
    const double score = end_price / history.price(a, start_day) - 1.0;
    candidates.push_back({a, score});
  }

  const std::size_t n = candidates.size();
  const std::size_t top = n / 3;   // ⌊n/3⌋
  if (top == 0) return all_cash(history);

  // `candidates` está en orden creciente de posición, que es el orden alfabético. La
  // ordenación estable mantiene ese orden entre empates exactos, y es el desempate de la frontera.
  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const Candidate& x, const Candidate& y) { return x.score > y.score; });

  std::vector<std::size_t> chosen;
  chosen.reserve(top);
  for (std::size_t i = 0; i < top; ++i) chosen.push_back(candidates[i].asset);
  return equal_weights(history, chosen, top);
}

Weights control_weights(const PriceHistory& history, const std::vector<std::size_t>& eligible) {
  if (eligible.empty()) return all_cash(history);
  return equal_weights(history, eligible, eligible.size());
}

bool is_rebalance_decision(const Params& params, const Decision& decision) {
  if (params.family == Family::Crossover) return true;
  if (params.hold == 1) return true;
  if (params.hold == 3) return decision.month % 3 == 0;
  throw std::invalid_argument("momentum: la tenencia debe ser de 1 o 3 meses y llegó " +
                              std::to_string(params.hold));
}

Weights target_weights(const Params& params, const PriceHistory& history, const Decision& decision) {
  const std::vector<std::size_t> eligible = eligible_assets(history, decision);
  Weights w = params.family == Family::Crossover
                  ? crossover_weights(history, eligible, params.fast, params.slow)
                  : momentum_weights(history, decision, eligible, params.lookback, params.skip_month);
  check_weights(w);
  return w;
}

Weights control_target_weights(const PriceHistory& history, const Decision& decision) {
  Weights w = control_weights(history, eligible_assets(history, decision));
  check_weights(w);
  return w;
}

Plan make_plan(const MarketData& data, const Schedule& schedule, const Params& params) {
  Plan plan(schedule.decisions.size());
  for (std::size_t i = 0; i < schedule.decisions.size(); ++i) {
    const Decision& decision = schedule.decisions[i];
    if (!is_rebalance_decision(params, decision)) continue;
    plan[i] = target_weights(params, PriceHistory(data, decision.decision_day), decision);
  }
  return plan;
}

Plan make_control_plan(const MarketData& data, const Schedule& schedule) {
  Plan plan(schedule.decisions.size());
  for (std::size_t i = 0; i < schedule.decisions.size(); ++i) {
    const Decision& decision = schedule.decisions[i];
    plan[i] = control_target_weights(PriceHistory(data, decision.decision_day), decision);
  }
  return plan;
}

}  // namespace tfg
