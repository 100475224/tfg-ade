#include "simulator.hpp"

#include <cmath>
#include <stdexcept>
#include <string>

namespace tfg {

SimResult simulate(const MarketData& data, const Schedule& schedule, const Plan& plan,
                   std::size_t first_decision, int last_day) {
  const std::size_t n_assets = data.n_assets();
  if (plan.size() != schedule.decisions.size()) {
    throw std::invalid_argument("simulate: el plan tiene " + std::to_string(plan.size()) +
                                " entradas y el calendario " +
                                std::to_string(schedule.decisions.size()) + " decisiones");
  }
  if (first_decision >= schedule.decisions.size()) {
    throw std::invalid_argument("simulate: la decisión inicial no existe");
  }
  if (!plan[first_decision]) {
    throw std::invalid_argument("simulate: la decisión inicial no tiene pesos, la cartera no sabría qué comprar");
  }
  const int first_day = schedule.decisions[first_decision].execution_day;
  if (last_day < first_day || last_day >= static_cast<int>(data.n_days())) {
    throw std::invalid_argument("simulate: el último día " + std::to_string(last_day) +
                                " debe estar entre la primera ejecución (" + std::to_string(first_day) +
                                ") y el final de los datos");
  }

  const std::size_t n = static_cast<std::size_t>(last_day - first_day) + 1;
  SimResult result;
  result.first_day = first_day;
  result.last_day = last_day;
  result.gross_return.assign(n, 0.0);
  result.turnover.assign(n, 0.0);
  result.cash_weight.assign(n, 0.0);

  // La cartera nace en liquidez. `weight` y `cash` son los pesos con los que se llega a cada día.
  std::vector<double> weight(n_assets, 0.0);
  double cash = 1.0;
  std::size_t next = first_decision;   // próxima decisión pendiente de ejecutar

  for (int day = first_day; day <= last_day; ++day) {
    const std::size_t k = static_cast<std::size_t>(day - first_day);
    result.cash_weight[k] = cash;

    if (day > first_day) {
      const double rf = data.rf_daily[static_cast<std::size_t>(day)];
      if (std::isnan(rf)) {
        throw DataError("simulate: falta el tipo libre de riesgo del día " + std::to_string(data.date[static_cast<std::size_t>(day)]));
      }
      double gross = cash * rf;
      for (std::size_t a = 0; a < n_assets; ++a) {
        if (weight[a] <= 0.0) continue;
        const double r = data.ret[a][static_cast<std::size_t>(day)];
        if (std::isnan(r)) {
          throw DataError("simulate: " + data.ticker[a] + " tiene peso pero no rentabilidad el " +
                          std::to_string(data.date[static_cast<std::size_t>(day)]));
        }
        gross += weight[a] * r;
      }
      if (!(1.0 + gross > 0.0)) {
        throw DataError("simulate: la cartera pierde todo su valor el " + std::to_string(data.date[static_cast<std::size_t>(day)]));
      }
      result.gross_return[k] = gross;

      // Los pesos derivan: cada parte crece con su activo y se reescala por lo que creció el total.
      const double growth = 1.0 + gross;
      for (std::size_t a = 0; a < n_assets; ++a) {
        if (weight[a] > 0.0) weight[a] *= (1.0 + data.ret[a][static_cast<std::size_t>(day)]) / growth;
      }
      cash *= (1.0 + rf) / growth;
    }

    // Ejecución al cierre: turnover contra los pesos derivados y paso a los pesos objetivo.
    if (next < schedule.decisions.size() && schedule.decisions[next].execution_day == day) {
      if (plan[next]) {
        const Weights& target = *plan[next];
        if (target.asset.size() != n_assets) {
          throw std::invalid_argument("simulate: los pesos de la decisión " + std::to_string(next) +
                                      " no tienen un valor por activo");
        }
        check_weights(target);
        double turnover = 0.0;
        for (std::size_t a = 0; a < n_assets; ++a) turnover += std::fabs(target.asset[a] - weight[a]);
        result.turnover[k] = turnover;
        weight = target.asset;
        cash = target.cash;
      }
      ++next;
    }
  }

  result.final_asset_weights = weight;
  result.final_cash_weight = cash;
  return result;
}

std::vector<double> net_returns(const SimResult& result, double cost_bp) {
  if (!(cost_bp >= 0.0)) throw std::invalid_argument("net_returns: el coste no puede ser negativo");
  const double c = cost_bp / 10000.0;
  std::vector<double> net(result.n_days());
  for (std::size_t k = 0; k < net.size(); ++k) {
    net[k] = (1.0 + result.gross_return[k]) * (1.0 - c * result.turnover[k]) - 1.0;
  }
  return net;
}

}  // namespace tfg
