#pragma once
// Orquestador del experimento (documento de diseño, Decisiones 1 a 4). Decide qué se ejecuta y con
// qué parámetros, y entrega el informe ya construido. No calcula nada propio: cada número sale de
// los módulos anteriores. Está separado de `main` para que se pueda probar sin tocar el disco.
//
// Escenarios (columna `scenario` de los ficheros):
//  - `main`: anchored, del primer al último año fuera de muestra, a cada nivel de coste. Una cartera
//    por familia (`Crossover`, `Momentum`), más el control y SPY.
//  - `rolling`: desde el primer año del rolling. Cada familia con ventana rolling (`... rolling`) y
//    con anchored también desde ese año (`... anchored`), más el control y SPY de ese tramo.
//  - `skip_month`: momentum con salto de un mes (`Momentum skip`), solo al coste base y con su
//    propia rejilla. Es una prueba de robustez fuera de la rejilla principal.
//  - `sweep`: cada combinación de las dos rejillas principales con parámetros fijos, a cada coste.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "calendar.hpp"
#include "config.hpp"
#include "data.hpp"
#include "report.hpp"

namespace tfg {

struct ExperimentOptions {
  std::vector<double> costs = {kCostLevelsBp.begin(), kCostLevelsBp.end()};   // estrictamente crecientes
  double base_cost_bp = kBaseCostBp;
  int first_oos_year = kFirstOosYear;
  int last_oos_year = kLastOosYear;
  int rolling_first_year = kFirstRollingOosYear;
  int rolling_window_years = kRollingWindowYears;
  bool run_rolling = true;
  bool run_skip_month = true;
  bool run_sweep = true;
};

// Recibe una línea de avance por etapa. Puede ser nulo.
using Progress = std::function<void(const std::string&)>;

Report run_experiment(const MarketData& data, const Schedule& schedule, const ExperimentOptions& options = {},
                      const Progress& progress = nullptr);

struct OutputFile {
  std::string name;
  std::string content;
};

// Los siete CSV del informe, en este orden: metrics, var, exceptions, exceptions_pooled, choices,
// breakevens, curves.
std::vector<OutputFile> render_outputs(const MarketData& data, const Report& report);

// Crea la carpeta si no existe y escribe los ficheros (sobrescribe los que ya estén). Lanza
// std::runtime_error con la ruta si algo falla.
void write_outputs(const std::filesystem::path& dir, const std::vector<OutputFile>& files);

}  // namespace tfg
