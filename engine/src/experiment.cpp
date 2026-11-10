#include "experiment.hpp"

#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "walkforward.hpp"

namespace tfg {

namespace {

void say(const Progress& progress, const std::string& line) {
  if (progress) progress(line);
}

void validate(const ExperimentOptions& o) {
  if (o.costs.empty()) throw std::invalid_argument("run_experiment: no hay niveles de coste");
  for (std::size_t i = 0; i < o.costs.size(); ++i) {
    if (!std::isfinite(o.costs[i]) || o.costs[i] < 0.0) {
      throw std::invalid_argument("run_experiment: un coste es negativo o no es finito");
    }
    if (i > 0 && !(o.costs[i] > o.costs[i - 1])) {
      throw std::invalid_argument("run_experiment: los costes deben ser estrictamente crecientes");
    }
  }
  if (!std::isfinite(o.base_cost_bp) || o.base_cost_bp < 0.0) {
    throw std::invalid_argument("run_experiment: el coste base es negativo o no es finito");
  }
  if (o.last_oos_year < o.first_oos_year) {
    throw std::invalid_argument("run_experiment: el último año fuera de muestra es anterior al primero");
  }
  if (o.run_rolling) {
    if (o.rolling_window_years <= 0) throw std::invalid_argument("run_experiment: la ventana rolling debe ser positiva");
    if (o.rolling_first_year < o.first_oos_year || o.rolling_first_year > o.last_oos_year) {
      throw std::invalid_argument("run_experiment: el primer año del rolling debe estar dentro del periodo fuera de muestra");
    }
  }
}

// Un walk-forward por nivel de coste con el mismo periodo y la misma ventana.
std::vector<WalkForwardResult> walk_forward_by_cost(const MarketData& data, const Schedule& schedule,
                                                    const std::vector<GridRun>& runs,
                                                    const std::vector<double>& costs, int first_year,
                                                    int last_year, int window_years) {
  std::vector<WalkForwardResult> out;
  out.reserve(costs.size());
  for (const double cost : costs) {
    WalkForwardOptions w;
    w.cost_bp = cost;
    w.first_oos_year = first_year;
    w.last_oos_year = last_year;
    w.window_years = window_years;
    out.push_back(walk_forward(data, schedule, runs, w));
  }
  return out;
}

struct Candidates {
  std::string name;
  std::vector<Params> grid;
};

}  // namespace

Report run_experiment(const MarketData& data, const Schedule& schedule, const ExperimentOptions& options,
                      const Progress& progress) {
  validate(options);
  const std::vector<Candidates> families = {{"Crossover", crossover_grid()}, {"Momentum", momentum_grid(false)}};
  Report report;

  for (const Candidates& family : families) {
    say(progress, "Simulando la rejilla de " + family.name + " (" + std::to_string(family.grid.size()) + " combinaciones)");
    const std::vector<GridRun> runs = simulate_grid(data, schedule, family.grid);

    say(progress, family.name + ": walk-forward anchored " + std::to_string(options.first_oos_year) + "-" +
                      std::to_string(options.last_oos_year) + " a " + std::to_string(options.costs.size()) + " costes");
    add_strategy(report, data, schedule, "main", family.name, runs,
                 walk_forward_by_cost(data, schedule, runs, options.costs, options.first_oos_year,
                                      options.last_oos_year, 0));

    if (options.run_rolling) {
      say(progress, family.name + ": rolling de " + std::to_string(options.rolling_window_years) + " años y anchored desde " +
                        std::to_string(options.rolling_first_year));
      add_strategy(report, data, schedule, "rolling", family.name + " anchored", runs,
                   walk_forward_by_cost(data, schedule, runs, options.costs, options.rolling_first_year,
                                        options.last_oos_year, 0));
      add_strategy(report, data, schedule, "rolling", family.name + " rolling", runs,
                   walk_forward_by_cost(data, schedule, runs, options.costs, options.rolling_first_year,
                                        options.last_oos_year, options.rolling_window_years));
    }
    if (options.run_sweep) {
      say(progress, family.name + ": barrido de la rejilla");
      add_grid_sweep(report, data, schedule, "sweep", runs, options.first_oos_year, options.last_oos_year,
                     options.costs);
    }
  }

  if (options.run_skip_month) {
    say(progress, "Momentum con salto de un mes al coste base");
    const std::vector<Params> grid = momentum_grid(true);
    const std::vector<GridRun> runs = simulate_grid(data, schedule, grid);
    add_strategy(report, data, schedule, "skip_month", "Momentum skip", runs,
                 walk_forward_by_cost(data, schedule, runs, {options.base_cost_bp}, options.first_oos_year,
                                      options.last_oos_year, 0));
  }

  say(progress, "Control y SPY");
  add_references(report, data, schedule, "main", options.first_oos_year, options.last_oos_year, options.costs);
  if (options.run_rolling) {
    add_references(report, data, schedule, "rolling", options.rolling_first_year, options.last_oos_year, options.costs);
  }
  return report;
}

std::vector<OutputFile> render_outputs(const MarketData& data, const Report& report) {
  return {{"metrics.csv", metrics_csv(data, report.metrics)},
          {"var.csv", var_csv(report.var)},
          {"exceptions.csv", exceptions_csv(report.exceptions)},
          {"exceptions_pooled.csv", pooled_exceptions_csv(report.pooled_exceptions)},
          {"choices.csv", choices_csv(data, report.choices)},
          {"breakevens.csv", breakevens_csv(report.breakevens)},
          {"curves.csv", curves_csv(data, report.curves)}};
}

void write_outputs(const std::filesystem::path& dir, const std::vector<OutputFile>& files) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) throw std::runtime_error("no se pudo crear la carpeta " + dir.string() + ": " + ec.message());
  for (const OutputFile& f : files) {
    const std::filesystem::path path = dir / f.name;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("no se pudo abrir " + path.string() + " para escribir");
    out.write(f.content.data(), static_cast<std::streamsize>(f.content.size()));
    out.close();
    if (!out) throw std::runtime_error("falló la escritura de " + path.string());
  }
}

}  // namespace tfg
