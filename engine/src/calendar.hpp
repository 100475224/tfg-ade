#pragma once
// Calendario del experimento. Es el único sitio donde se calculan las fechas de
// decisión y de ejecución. El simulador no calcula fechas, solo las recibe.
//
// Convenciones (documento de diseño, Decisión 1):
//  - Fecha de decisión t: la última sesión del fichero de cada mes de calendario.
//  - Fecha de ejecución: la sesión siguiente del fichero. La sesión de ejecución la
//    gana la cartera vieja y los pesos nuevos rigen desde la sesión posterior.
//  - Todo es un índice de día de MarketData::date.

#include <array>
#include <vector>

#include "config.hpp"
#include "data.hpp"

namespace tfg {

struct Decision {
  int decision_day = 0;   // t: último día del mes
  int execution_day = 0;  // t+1: sesión siguiente del fichero
  // Último día del mes de hace 12 meses (base de la regla de elegibilidad). En el
  // primer rebalanceo ese mes es anterior al primer dato y se usa el primer precio.
  int base_day = 0;
  // Último día del mes de hace m meses, para m de 0 a kMaxMonthsBack. El 0 es el propio
  // día de decisión y el 12 coincide con base_day. Si ese mes es anterior al primer dato se
  // usa el primer precio (día 0), igual que en base_day. Es la única forma que tienen las
  // estrategias de ubicar "hace J meses": no calculan fechas, las leen de aquí.
  std::array<int, kMaxMonthsBack + 1> month_end_back{};
  int year = 0;
  int month = 0;          // 1 a 12, para elegir los trimestres del momentum con K = 3
};

struct YearEnd {
  int year = 0;
  int day = 0;            // última sesión del año
};

struct Schedule {
  std::vector<Decision> decisions;  // en orden temporal, todas con ejecución posible
  std::vector<YearEnd> year_ends;   // en orden temporal

  // Índice de la última sesión del año, o -1 si ese año no está en los datos.
  int year_end_day(int year) const;
};

// Construye el calendario a partir de las fechas yyyymmdd del fichero de precios.
// Lanza DataError si las fechas no son estrictamente crecientes, si algún mes de
// calendario entre el primero y el último no tiene sesiones, o si no queda ninguna
// decisión ejecutable.
//
// Primera decisión: el primer fin de mes que cumple kEligibilityMonths contando el mes
// anterior al primer dato como base. Con datos desde el 3 de enero de 2005 es el 30 de
// diciembre de 2005. La última decisión ejecutable es la del penúltimo mes, porque el
// último fin de mes del fichero no tiene sesión siguiente.
Schedule build_schedule(const std::vector<int>& dates);

inline Schedule build_schedule(const MarketData& md) { return build_schedule(md.date); }

}  // namespace tfg
