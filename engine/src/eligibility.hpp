#pragma once
// Regla de entrada al universo (documento de diseño, Decisión 3).
//
// Un activo es elegible en una fecha de decisión t si tiene precio en t y en el fin de
// mes de hace 12 meses (Decision::base_day). Es decir, si lleva al menos 12 meses
// cotizando, que es el requisito de la estrategia más exigente (la media lenta de 200
// sesiones cabe de sobra en 12 meses). La regla es la misma para el cruce de medias, el
// momentum y la cartera de control, para que la única diferencia entre ellos sea la regla
// de selección. En el primer rebalanceo el mes base es anterior al primer dato y la base
// es el primer precio disponible (lo resuelve calendar).
//
// La elegibilidad solo recibe un PriceHistory(t): lo que decide no puede depender de nada
// posterior a la fecha de decisión.

#include <cstddef>
#include <vector>

#include "calendar.hpp"
#include "price_history.hpp"

namespace tfg {

// Posiciones de los activos elegibles, en orden creciente. Como MarketData ordena los
// tickers alfabéticamente, el orden creciente de posición es el orden alfabético, que es
// el que usa el desempate del momentum.
//
// `history` debe terminar exactamente en el día de decisión. Si no, lanza
// std::invalid_argument: una vista más corta no vería el precio de t y una más larga
// dejaría ver días que la decisión no debe conocer.
std::vector<std::size_t> eligible_assets(const PriceHistory& history, const Decision& decision);

}  // namespace tfg
