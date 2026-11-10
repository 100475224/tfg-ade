#pragma once
// Las tres carteras del experimento como funciones puras: reciben lo que se sabe en la
// fecha de decisión t y devuelven los pesos objetivo. No guardan estado, no calculan
// fechas y no ven nada posterior a t (reciben un PriceHistory, que lanza LookAheadError).
//
// Qué hace cada una (documento de diseño, Decisión 1):
//  - Cruce de medias: cada activo elegible tiene reservada una parte fija 1/N. Si su media
//    rápida está por encima de la lenta, esa parte va al activo. Si no, va a liquidez.
//  - Momentum: se ordenan los elegibles por rentabilidad pasada y se compra el tercio
//    superior (⌊n/3⌋ activos) equiponderado. Empates por orden alfabético del ticker.
//  - Control: todos los elegibles equiponderados.

#include <cstddef>
#include <optional>
#include <vector>

#include "calendar.hpp"
#include "config.hpp"
#include "data.hpp"
#include "price_history.hpp"

namespace tfg {

// Pesos objetivo. `asset` tiene una posición por activo del universo (cero si no se
// invierte en él) y `cash` es la parte en liquidez. Deben sumar 1 y no ser negativos.
struct Weights {
  std::vector<double> asset;
  double cash = 0.0;
};

// Comprueba las invariantes (suma 1 con kWeightTolerance, ningún peso negativo ni NaN).
// Lanza std::logic_error si no se cumplen: unos pesos inválidos son un fallo del
// programa, no de los datos.
void check_weights(const Weights& weights);

// Cruce de medias simples sobre los últimos `fast` y `slow` precios, ambos hasta t incluido.
// `eligible` son las posiciones elegibles en orden creciente. Señal de compra si la media
// rápida es estrictamente mayor que la lenta.
// Lanza DataError si un activo elegible tiene un hueco en la ventana.
Weights crossover_weights(const PriceHistory& history, const std::vector<std::size_t>& eligible,
                          int fast, int slow);

// Momentum cross-sectional. La rentabilidad de formación es P(fin) / P(inicio) - 1, con
// inicio = fin de mes de hace `lookback` meses y fin = t. Con `skip_month` la formación
// termina un mes antes (fin = hace 1 mes, inicio = hace lookback + 1 meses).
// Entran en el ranking los elegibles con precio en el día de inicio. Sin salto son todos.
// Con salto y 12 meses de formación puede faltar alguno, que se deja fuera.
// Si ⌊n/3⌋ es cero, toda la cartera queda en liquidez.
Weights momentum_weights(const PriceHistory& history, const Decision& decision,
                         const std::vector<std::size_t>& eligible, int lookback, bool skip_month);

// Todos los elegibles con el mismo peso. Sin elegibles, todo a liquidez.
Weights control_weights(const PriceHistory& history, const std::vector<std::size_t>& eligible);

// ¿Hay que reponer la cartera en esta decisión? El cruce y el momentum con K = 1 lo hacen
// todos los meses. El momentum con K = 3 solo a fin de marzo, junio, septiembre y diciembre.
// Entre rebalanceos el simulador deja correr los pesos. Lanza std::invalid_argument si K
// no es 1 ni 3.
bool is_rebalance_decision(const Params& params, const Decision& decision);

// Pesos objetivo de una combinación de parámetros: calcula los elegibles, aplica la
// estrategia y valida el resultado. La vista debe terminar en el día de decisión.
Weights target_weights(const Params& params, const PriceHistory& history, const Decision& decision);

// Lo mismo para la cartera de control.
Weights control_target_weights(const PriceHistory& history, const Decision& decision);

// Plan de una cartera: para cada decisión del calendario, los pesos objetivo o nada si ese
// mes no se opera (el momentum con K = 3 fuera de marzo, junio, septiembre y diciembre).
// Es lo único que el simulador necesita saber de una estrategia, y como cada entrada solo
// depende de lo ocurrido hasta su fecha de decisión, el plan de una combinación se calcula
// una vez y se reutiliza en todos los pasos del walk-forward.
using Plan = std::vector<std::optional<Weights>>;

Plan make_plan(const MarketData& data, const Schedule& schedule, const Params& params);
// La cartera de control repone todos los meses.
Plan make_control_plan(const MarketData& data, const Schedule& schedule);

}  // namespace tfg
