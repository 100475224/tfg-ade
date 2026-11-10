#include "walkforward.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "metrics.hpp"

namespace tfg {

namespace {

int year_of(const MarketData& data, int day) { return data.date[static_cast<std::size_t>(day)] / 10000; }

// Primera sesión del año `year`: la siguiente a la última del anterior.
int first_session_of(const Schedule& schedule, int year) {
  const int prev_end = schedule.year_end_day(year - 1);
  if (prev_end < 0) {
    throw std::invalid_argument("walkforward: el año " + std::to_string(year - 1) + " no está en los datos");
  }
  return prev_end + 1;
}

}  // namespace

Selection select_best(const std::vector<Candidate>& candidates) {
  if (candidates.empty()) throw std::invalid_argument("select_best: no hay candidatas");
  bool any_sharpe = false;
  double best_sharpe = -std::numeric_limits<double>::infinity();
  for (const Candidate& c : candidates) {
    if (!std::isfinite(c.mean_return) || !std::isfinite(c.turnover)) {
      throw std::invalid_argument("select_best: una candidata tiene media o turnover no finitos");
    }
    if (std::isinf(c.sharpe)) throw std::invalid_argument("select_best: un Sharpe infinito");
    if (std::isnan(c.sharpe)) continue;
    any_sharpe = true;
    if (c.sharpe > best_sharpe) best_sharpe = c.sharpe;
  }
  // Con pérdidas el Sharpe premia la volatilidad, así que si el mejor es negativo manda la media.
  const bool by_mean = !any_sharpe || best_sharpe < 0.0;

  std::size_t best = candidates.size();
  double best_key = 0.0;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const Candidate& c = candidates[i];
    if (!by_mean && std::isnan(c.sharpe)) continue;
    const double key = by_mean ? c.mean_return : c.sharpe;
    const bool better = best == candidates.size() || key > best_key ||
                        (key == best_key && c.turnover < candidates[best].turnover);
    if (better) {
      best = i;
      best_key = key;
    }
  }
  return Selection{best, by_mean};
}

std::vector<GridRun> simulate_grid(const MarketData& data, const Schedule& schedule,
                                   const std::vector<Params>& grid) {
  if (grid.empty()) throw std::invalid_argument("simulate_grid: la rejilla está vacía");
  const int last_day = static_cast<int>(data.n_days()) - 1;
  std::vector<GridRun> runs;
  runs.reserve(grid.size());
  for (const Params& params : grid) {
    GridRun run;
    run.params = params;
    run.plan = make_plan(data, schedule, params);
    run.sim = simulate(data, schedule, run.plan, 0, last_day);
    runs.push_back(std::move(run));
  }
  return runs;
}

std::size_t first_decision_of_year(const Schedule& schedule, int year) {
  const int prev_end = schedule.year_end_day(year - 1);
  if (prev_end < 0) {
    throw std::invalid_argument("walkforward: el año " + std::to_string(year - 1) + " no está en los datos");
  }
  for (std::size_t i = 0; i < schedule.decisions.size(); ++i) {
    if (schedule.decisions[i].decision_day == prev_end) return i;
  }
  throw std::invalid_argument("walkforward: no hay una decisión el último día de " + std::to_string(year - 1));
}

WalkForwardResult walk_forward(const MarketData& data, const Schedule& schedule,
                               const std::vector<GridRun>& runs, const WalkForwardOptions& options) {
  if (runs.empty()) throw std::invalid_argument("walk_forward: no hay combinaciones simuladas");
  if (!(options.cost_bp >= 0.0)) throw std::invalid_argument("walk_forward: el coste no puede ser negativo");
  const int first_year = options.first_oos_year;
  const int last_year = options.last_oos_year;
  const int window = options.window_years;
  if (window < 0) throw std::invalid_argument("walk_forward: la ventana rolling no puede ser negativa");
  if (last_year < first_year) throw std::invalid_argument("walk_forward: el último año es anterior al primero");
  if (window == 0 && first_year < kFirstOosYear) {
    throw std::invalid_argument("walk_forward: en anchored el primer año fuera de muestra no puede ser anterior a " +
                                std::to_string(kFirstOosYear) + ", la ventana inicial es de " +
                                std::to_string(kInitialInSampleYears) + " años");
  }
  if (window > 0 && first_year - window < kFirstInSampleYear) {
    throw std::invalid_argument("walk_forward: una ventana de " + std::to_string(window) +
                                " años antes de " + std::to_string(first_year) + " empieza antes de " +
                                std::to_string(kFirstInSampleYear));
  }
  const int last_oos_day = schedule.year_end_day(last_year);
  if (last_oos_day < 0) {
    throw std::invalid_argument("walk_forward: el año " + std::to_string(last_year) + " no está en los datos");
  }

  // Todas las simulaciones deben compartir los días para que los índices valgan para todas.
  const int sim_first = first_session_of(schedule, kFirstInSampleYear);
  for (const GridRun& run : runs) {
    if (run.sim.first_day != sim_first || run.sim.last_day != runs.front().sim.last_day) {
      throw std::invalid_argument("walk_forward: las simulaciones no empiezan en la primera sesión de " +
                                  std::to_string(kFirstInSampleYear) + " o no acaban el mismo día");
    }
    if (run.plan.size() != schedule.decisions.size()) {
      throw std::invalid_argument("walk_forward: un plan no tiene una entrada por decisión");
    }
  }
  if (runs.front().sim.last_day < last_oos_day) {
    throw std::invalid_argument("walk_forward: las simulaciones acaban antes del final de " +
                                std::to_string(last_year));
  }
  const std::size_t first_decision = first_decision_of_year(schedule, first_year);

  WalkForwardResult result;
  result.options = options;

  // ---- Elección de parámetros de cada año con la ventana in-sample.
  std::vector<std::vector<double>> net;
  net.reserve(runs.size());
  for (const GridRun& run : runs) net.push_back(net_returns(run.sim, options.cost_bp));
  const Benchmarks bench = benchmarks_for(data, runs.front().sim);

  for (int year = first_year; year <= last_year; ++year) {
    const int window_first = window > 0 ? first_session_of(schedule, year - window) : sim_first;
    const int window_last = schedule.year_end_day(year - 1);
    if (window_last < 0) {
      throw std::invalid_argument("walk_forward: el año " + std::to_string(year - 1) + " no está en los datos");
    }
    const std::size_t begin = static_cast<std::size_t>(window_first - sim_first);
    const std::size_t end = static_cast<std::size_t>(window_last - sim_first) + 1;

    std::vector<Candidate> candidates(runs.size());
    for (std::size_t k = 0; k < runs.size(); ++k) {
      Candidate& c = candidates[k];
      c.sharpe = sharpe_ratio(net[k], bench.risk_free, begin, end);
      c.mean_return = mean_return(net[k], begin, end);
      for (std::size_t d = begin; d < end; ++d) c.turnover += runs[k].sim.turnover[d];
    }
    const Selection chosen = select_best(candidates);

    Step step;
    step.year = year;
    step.grid_index = chosen.index;
    step.params = runs[chosen.index].params;
    step.window_first_day = window_first;
    step.window_last_day = window_last;
    step.in_sample_sharpe = candidates[chosen.index].sharpe;
    step.in_sample_mean = candidates[chosen.index].mean_return;
    step.in_sample_turnover = candidates[chosen.index].turnover;
    step.by_mean = chosen.by_mean;
    result.steps.push_back(step);
  }

  // ---- Plan encadenado: cada decisión usa la combinación elegida para el año en que se ejecuta.
  Plan chained(schedule.decisions.size());
  int previous_year = 0;
  for (std::size_t i = first_decision; i < schedule.decisions.size(); ++i) {
    const int exec_year = year_of(data, schedule.decisions[i].execution_day);
    if (exec_year > last_year) break;
    const Step& step = result.steps[static_cast<std::size_t>(exec_year - first_year)];
    chained[i] = runs[step.grid_index].plan[i];
    // La primera decisión de cada año es la que cambia de cartera: tiene que operar.
    if (exec_year != previous_year && !chained[i]) {
      throw std::logic_error("walk_forward: la primera decisión de " + std::to_string(exec_year) +
                             " no tiene pesos y la cartera no podría pasar a los parámetros nuevos");
    }
    previous_year = exec_year;
  }

  result.sim = simulate(data, schedule, chained, first_decision, last_oos_day);
  result.net = net_returns(result.sim, options.cost_bp);
  return result;
}

SimResult simulate_control(const MarketData& data, const Schedule& schedule, int first_oos_year,
                           int last_oos_year) {
  if (last_oos_year < first_oos_year) throw std::invalid_argument("simulate_control: el último año es anterior al primero");
  const int last_oos_day = schedule.year_end_day(last_oos_year);
  if (last_oos_day < 0) {
    throw std::invalid_argument("simulate_control: el año " + std::to_string(last_oos_year) + " no está en los datos");
  }
  const std::size_t first_decision = first_decision_of_year(schedule, first_oos_year);
  const Plan plan = make_control_plan(data, schedule);
  return simulate(data, schedule, plan, first_decision, last_oos_day);
}

}  // namespace tfg
