#include "calendar.hpp"

#include <algorithm>
#include <string>

#include "config.hpp"

namespace tfg {

namespace {

int year_of(int yyyymmdd) { return yyyymmdd / 10000; }
int month_of(int yyyymmdd) { return yyyymmdd / 100 % 100; }
// Número de mes consecutivo, para restar meses sin pensar en años.
int month_number(int yyyymmdd) { return year_of(yyyymmdd) * 12 + (month_of(yyyymmdd) - 1); }

struct MonthEnd {
  int number;  // month_number
  int day;     // índice de la última sesión del mes
};

std::string month_text(int number) {
  int y = number / 12;
  int m = number % 12 + 1;
  return std::to_string(y) + "-" + (m < 10 ? "0" : "") + std::to_string(m);
}

}  // namespace

int Schedule::year_end_day(int year) const {
  for (const YearEnd& ye : year_ends) {
    if (ye.year == year) return ye.day;
  }
  return -1;
}

Schedule build_schedule(const std::vector<int>& dates) {
  const int n = static_cast<int>(dates.size());
  if (n < 2) throw DataError("calendario: hacen falta al menos dos sesiones");
  for (int d = 1; d < n; ++d) {
    if (dates[d] <= dates[d - 1]) {
      throw DataError("calendario: las fechas no son estrictamente crecientes en la posición " +
                      std::to_string(d));
    }
  }

  // Última sesión de cada mes de calendario, y última sesión de cada año.
  std::vector<MonthEnd> month_ends;
  Schedule schedule;
  for (int d = 0; d < n; ++d) {
    const bool last_of_month = (d + 1 == n) || (month_number(dates[d + 1]) != month_number(dates[d]));
    if (last_of_month) month_ends.push_back({month_number(dates[d]), d});
    const bool last_of_year = (d + 1 == n) || (year_of(dates[d + 1]) != year_of(dates[d]));
    if (last_of_year) schedule.year_ends.push_back({year_of(dates[d]), d});
  }

  // Un mes de calendario sin ninguna sesión indica un fichero con un agujero.
  for (std::size_t i = 1; i < month_ends.size(); ++i) {
    if (month_ends[i].number != month_ends[i - 1].number + 1) {
      throw DataError("calendario: no hay sesiones en " + month_text(month_ends[i - 1].number + 1));
    }
  }

  const int first_number = month_ends.front().number;
  const int first_decision_number = first_number + kEligibilityMonths - 1;

  for (std::size_t i = 0; i < month_ends.size(); ++i) {
    const MonthEnd& me = month_ends[i];
    if (me.number < first_decision_number) continue;
    if (me.day + 1 >= n) continue;  // el último fin de mes del fichero no se puede ejecutar

    Decision dec;
    for (int back = 0; back <= kMaxMonthsBack; ++back) {
      const int number = me.number - back;
      // Los meses son consecutivos, así que su posición es directa. Si el mes es anterior
      // al primer dato se usa el primer precio.
      dec.month_end_back[static_cast<std::size_t>(back)] =
          number < first_number ? 0 : month_ends[static_cast<std::size_t>(number - first_number)].day;
    }
    dec.decision_day = me.day;
    dec.execution_day = me.day + 1;
    dec.base_day = dec.month_end_back[kEligibilityMonths];
    dec.year = year_of(dates[me.day]);
    dec.month = month_of(dates[me.day]);
    schedule.decisions.push_back(dec);
  }

  if (schedule.decisions.empty()) {
    throw DataError("calendario: no hay ninguna decisión ejecutable, hacen falta más de " +
                    std::to_string(kEligibilityMonths) + " meses de datos");
  }
  return schedule;
}

}  // namespace tfg
