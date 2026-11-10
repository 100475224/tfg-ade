#pragma once
// Simulador diario de una cartera. Recibe un plan de pesos objetivo por decisión y devuelve
// la rentabilidad bruta de cada día, el turnover de cada rebalanceo y la parte en liquidez.
//
// Convenciones de tiempo (documento de diseño, Decisiones 1 y 4):
//  - Los pesos con los que se vive el día d son los que quedaron fijados al cierre de d-1.
//    La rentabilidad del día d es Σ w_i · ret_i[d] + w_liquidez · rf_diaria[d].
//  - Una decisión en t se ejecuta al cierre de t+1 (Decision::execution_day). Ese día todavía
//    lo gana la cartera vieja. Al cierre, los pesos han derivado con los precios, el turnover
//    se mide contra esos pesos derivados y la cartera pasa a los pesos objetivo, que rigen
//    desde t+2.
//  - La cartera nace al cierre del primer día de ejecución, 100 % en liquidez y con valor 1,
//    y compra su primer objetivo en ese mismo cierre. Su rentabilidad bruta ese día es 0 y el
//    turnover de entrada es Σ objetivo.
//  - Entre rebalanceos no se opera: sin coste y con los pesos derivando.
//
// El simulador no conoce los costes. Los pesos tras operar son siempre los objetivo, así que
// la simulación bruta no depende del coste y se comparte entre los cinco niveles: net_returns
// lo aplica después sobre la rentabilidad y el turnover de cada día.

#include <cstddef>
#include <vector>

#include "calendar.hpp"
#include "data.hpp"
#include "strategies.hpp"

namespace tfg {

struct SimResult {
  int first_day = 0;   // primer día de la serie: el de la primera ejecución
  int last_day = 0;
  // Los tres vectores tienen una posición por día, la k corresponde al día first_day + k.
  std::vector<double> gross_return;   // rentabilidad bruta, 0 el primer día
  std::vector<double> turnover;       // Σ |objetivo - derivado| en los días de ejecución, 0 en el resto
  std::vector<double> cash_weight;    // parte en liquidez con la que se llega al día
  // Pesos al cierre del último día, ya tras operar si ese día se ejecutó una decisión.
  std::vector<double> final_asset_weights;
  double final_cash_weight = 1.0;

  std::size_t n_days() const { return gross_return.size(); }
  int day(std::size_t k) const { return first_day + static_cast<int>(k); }
};

// Simula desde la ejecución de la decisión `first_decision` hasta `last_day` incluido.
// `plan` tiene una entrada por decisión del calendario y la de `first_decision` debe tener
// pesos. Las decisiones cuya ejecución cae después de `last_day` no se ejecutan.
//
// Lanza std::invalid_argument si los argumentos no cuadran, y DataError si un activo con
// peso no tiene rentabilidad un día.
SimResult simulate(const MarketData& data, const Schedule& schedule, const Plan& plan,
                   std::size_t first_decision, int last_day);

// Rentabilidad neta diaria con un coste de `cost_bp` puntos básicos por lado:
// (1 + bruta) · (1 - c · turnover) - 1, con c = cost_bp / 10000. Equivale a descontar
// c · V · Σ|objetivo - derivado| del valor de la cartera al cierre de cada ejecución.
std::vector<double> net_returns(const SimResult& result, double cost_bp);

}  // namespace tfg
