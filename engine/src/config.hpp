#pragma once
// Constantes del experimento y rejillas de parámetros.
// Todo número que viene del documento de diseño vive aquí y en ningún otro sitio.

#include <array>
#include <compare>
#include <string>
#include <vector>

namespace tfg {

// ---------------------------------------------------------------- calendario
inline constexpr int kTradingDaysPerYear = 252;   // anualización: x252 y raíz de 252
inline constexpr int kFirstInSampleYear = 2006;   // primer dato usable (3 ene 2006)
inline constexpr int kInitialInSampleYears = 2;   // anchored: ventana inicial 2006-2007
inline constexpr int kFirstOosYear = kFirstInSampleYear + kInitialInSampleYears;  // 2008
inline constexpr int kLastOosYear = 2024;
// Histórico mínimo para que un activo sea elegible, en meses de calendario. Es el de la
// estrategia más exigente y el mismo para las tres carteras.
inline constexpr int kEligibilityMonths = 12;
// Meses hacia atrás que el calendario resuelve para cada decisión: la formación más larga
// del momentum (12 meses) más el mes del salto de la prueba de robustez.
inline constexpr int kMaxMonthsBack = kEligibilityMonths + 1;
inline constexpr int kRollingWindowYears = 5;     // prueba de robustez rolling
inline constexpr int kFirstRollingOosYear = kFirstInSampleYear + kRollingWindowYears;  // 2011

// --------------------------------------------------------------------- costes
inline constexpr std::array<int, 5> kCostLevelsBp = {0, 5, 10, 20, 50};
inline constexpr int kBaseCostBp = 10;            // caso base, por lado

// ------------------------------------------------------------------- tolerancias
inline constexpr double kWeightTolerance = 1e-9;  // los pesos suman 1 con esta tolerancia

// ------------------------------------------------------------------------ riesgo
inline constexpr std::array<double, 2> kVarLevels = {0.95, 0.99};

// ---------------------------------------------------------------------- regímenes
// Un mercado bajista es una caída de SPY de más del 20 % (estricto) desde un máximo.
inline constexpr double kBearThreshold = 0.20;

// ------------------------------------------------------------ parámetros de estrategia
enum class Family { Crossover, Momentum };

// Una combinación de parámetros. Es un valor: se copia, se compara y se ordena.
// El orden es el de la rejilla (familia, luego los campos en el orden de
// declaración), que es el desempate final de la selección.
struct Params {
  Family family = Family::Crossover;
  int fast = 0;      // F: media rápida (cruce)
  int slow = 0;      // L: media lenta (cruce)
  int lookback = 0;  // J: meses de formación (momentum)
  int hold = 0;      // K: meses de mantenimiento (momentum)
  bool skip_month = false;  // salto del último mes (solo robustez, momentum)

  auto operator<=>(const Params&) const = default;
};

inline Params make_crossover(int fast, int slow) {
  return Params{Family::Crossover, fast, slow, 0, 0, false};
}

inline Params make_momentum(int lookback, int hold, bool skip_month = false) {
  return Params{Family::Momentum, 0, 0, lookback, hold, skip_month};
}

// Cruce de medias: F en {10, 20, 50}, L en {100, 150, 200}, con F < L.
// Orden: F y luego L.
inline std::vector<Params> crossover_grid() {
  std::vector<Params> grid;
  for (int f : {10, 20, 50}) {
    for (int l : {100, 150, 200}) {
      if (f < l) grid.push_back(make_crossover(f, l));
    }
  }
  return grid;
}

// Momentum: J en {3, 6, 9, 12}, K en {1, 3}. Orden: J y luego K.
inline std::vector<Params> momentum_grid(bool skip_month = false) {
  std::vector<Params> grid;
  for (int j : {3, 6, 9, 12}) {
    for (int k : {1, 3}) grid.push_back(make_momentum(j, k, skip_month));
  }
  return grid;
}

// Etiqueta legible, usada en los ficheros de salida.
inline std::string label(const Params& p) {
  if (p.family == Family::Crossover) {
    return "MA(" + std::to_string(p.fast) + "," + std::to_string(p.slow) + ")";
  }
  return "MOM(J=" + std::to_string(p.lookback) + ",K=" + std::to_string(p.hold) +
         (p.skip_month ? ",skip" : "") + ")";
}

}  // namespace tfg
