#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "calendar.hpp"
#include "doctest.h"
#include "real_data.hpp"

using namespace tfg;

namespace {

// Días desde 1970-01-01 (algoritmo de Hinnant), para saber el día de la semana.
long days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const long yoe = y - era * 400;
  const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

bool is_weekday(int ymd) {
  long z = days_from_civil(ymd / 10000, ymd / 100 % 100, ymd % 100);
  long dow = ((z % 7) + 11) % 7;  // 1970-01-01 fue jueves; 0 = domingo
  return dow >= 1 && dow <= 5;
}

int days_in_month(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return (m == 2 && leap) ? 29 : d[m - 1];
}

// Todos los días laborables entre dos fechas, quitando los festivos indicados.
std::vector<int> weekdays(int from, int to, const std::set<int>& holidays = {}) {
  std::vector<int> out;
  for (int y = from / 10000; y <= to / 10000; ++y) {
    for (int m = 1; m <= 12; ++m) {
      for (int d = 1; d <= days_in_month(y, m); ++d) {
        int ymd = y * 10000 + m * 100 + d;
        if (ymd < from || ymd > to) continue;
        if (is_weekday(ymd) && !holidays.count(ymd)) out.push_back(ymd);
      }
    }
  }
  return out;
}

// Festivos de la bolsa que afectan a los fines de mes que se prueban a mano.
const std::set<int> kHolidays = {20060102, 20051225 /* domingo, sin efecto */};

std::string error_of(const std::function<void()>& f) {
  try {
    f();
  } catch (const DataError& e) {
    return e.what();
  }
  return "";
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("calendar: el generador de días laborables acierta el día de la semana") {
  CHECK(is_weekday(20051230));   // viernes
  CHECK_FALSE(is_weekday(20051231));  // sábado
  CHECK_FALSE(is_weekday(20060101));  // domingo
  CHECK(is_weekday(20060102));   // lunes
  CHECK(is_weekday(20241129));   // viernes
}

TEST_CASE("calendar: primera decisión el 30 de dic de 2005 y ejecución el 3 de ene de 2006") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  Schedule s = build_schedule(dates);
  const Decision& first = s.decisions.front();
  CHECK(dates[first.decision_day] == 20051230);
  CHECK(dates[first.execution_day] == 20060103);  // el lunes 2 de enero es festivo
  CHECK(first.execution_day == first.decision_day + 1);
  CHECK(first.base_day == 0);                     // el diciembre de 2004 no existe
  CHECK(dates[first.base_day] == 20050103);
  CHECK(first.year == 2005);
  CHECK(first.month == 12);
}

TEST_CASE("calendar: la última decisión es la del penúltimo mes, sin ejecución en el último") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  Schedule s = build_schedule(dates);
  const Decision& last = s.decisions.back();
  CHECK(dates[last.decision_day] == 20241129);
  CHECK(dates[last.execution_day] == 20241202);
  // Dic 2005 a nov 2024, ambos incluidos
  CHECK(s.decisions.size() == 228);
  for (const Decision& d : s.decisions) CHECK(d.execution_day < static_cast<int>(dates.size()));
}

TEST_CASE("calendar: contra un cálculo independiente, cada decisión es el último día de su mes") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  // Oráculo: último día por mes con un mapa, sin comparar con el siguiente
  std::map<int, int> last_of_month;  // yyyymm -> yyyymmdd
  for (int d : dates) last_of_month[d / 100] = d;

  Schedule s = build_schedule(dates);
  for (const Decision& dec : s.decisions) {
    int date = dates[dec.decision_day];
    CAPTURE(date);
    CHECK(last_of_month.at(date / 100) == date);
    // la ejecución es la sesión siguiente y cae en otro mes
    CHECK(dates[dec.execution_day] / 100 != date / 100);
    CHECK(dec.year == date / 10000);
    CHECK(dec.month == date / 100 % 100);
  }
  // sin repeticiones y en orden
  for (std::size_t i = 1; i < s.decisions.size(); ++i) {
    CHECK(s.decisions[i].decision_day > s.decisions[i - 1].decision_day);
  }
}

TEST_CASE("calendar: la base es el último día del mismo mes de hace 12 meses") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  std::map<int, int> last_of_month;
  for (int d : dates) last_of_month[d / 100] = d;

  Schedule s = build_schedule(dates);
  for (std::size_t i = 1; i < s.decisions.size(); ++i) {
    int date = dates[s.decisions[i].decision_day];
    int base_yyyymm = (date / 10000 - 1) * 100 + date / 100 % 100;
    CAPTURE(date);
    CHECK(dates[s.decisions[i].base_day] == last_of_month.at(base_yyyymm));
  }
  // dos casos a mano
  auto at = [&](int ymd) -> const Decision& {
    for (const Decision& d : s.decisions)
      if (dates[d.decision_day] == ymd) return d;
    FAIL("no hay decisión el " << ymd);
    return s.decisions.front();
  };
  CHECK(dates[at(20060131).base_day] == 20050131);
  CHECK(dates[at(20061229).base_day] == 20051230);
}

TEST_CASE("calendar: month_end_back[m] es el último día del mes de hace m meses") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  std::map<int, int> last_of_month;
  for (int d : dates) last_of_month[d / 100] = d;

  Schedule s = build_schedule(dates);
  for (const Decision& dec : s.decisions) {
    const int date = dates[dec.decision_day];
    CAPTURE(date);
    CHECK(dec.month_end_back[0] == dec.decision_day);
    CHECK(dec.month_end_back[kEligibilityMonths] == dec.base_day);
    for (int m = 0; m <= kMaxMonthsBack; ++m) {
      CAPTURE(m);
      // Oráculo: restar meses sobre yyyymm con aritmética propia
      int months = (date / 10000) * 12 + (date / 100 % 100 - 1) - m;
      int yyyymm = (months / 12) * 100 + months % 12 + 1;
      auto it = last_of_month.find(yyyymm);
      const int expected = it == last_of_month.end() ? 0 : it->second;   // antes del dato: día 0
      CHECK(dates[dec.month_end_back[static_cast<std::size_t>(m)]] == (it == last_of_month.end() ? dates[0] : expected));
    }
    // siempre hacia atrás y en orden
    for (int m = 1; m <= kMaxMonthsBack; ++m) {
      CHECK(dec.month_end_back[static_cast<std::size_t>(m)] <=
            dec.month_end_back[static_cast<std::size_t>(m - 1)]);
    }
  }
  // Primera decisión (30 dic 2005): 3 meses atrás es septiembre de 2005, 12 y 13 caen antes del dato
  const Decision& first = s.decisions.front();
  CHECK(dates[first.month_end_back[3]] == 20050930);
  CHECK(dates[first.month_end_back[11]] == 20050131);
  CHECK(first.month_end_back[12] == 0);
  CHECK(first.month_end_back[13] == 0);
}

TEST_CASE("calendar: un festivo en el último día laborable mueve la decisión al día anterior") {
  // 30 de dic de 2005 cerrado: el fin de mes es el jueves 29
  std::set<int> hol = {20051230, 20060102};
  std::vector<int> dates = weekdays(20050103, 20061231, hol);
  Schedule s = build_schedule(dates);
  CHECK(dates[s.decisions.front().decision_day] == 20051229);
  CHECK(dates[s.decisions.front().execution_day] == 20060103);
}

TEST_CASE("calendar: los cierres de año son la última sesión de cada año") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  Schedule s = build_schedule(dates);
  REQUIRE(s.year_ends.size() == 20);
  CHECK(s.year_ends.front().year == 2005);
  CHECK(dates[s.year_ends.front().day] == 20051230);
  CHECK(s.year_ends.back().year == 2024);
  CHECK(s.year_ends.back().day == static_cast<int>(dates.size()) - 1);
  CHECK(dates[s.year_end_day(2007)] == 20071231);  // lunes
  CHECK(s.year_end_day(1999) == -1);
  CHECK(s.year_end_day(2025) == -1);
}

TEST_CASE("calendar: el diciembre de cada año es una decisión, por tanto un trimestre completo") {
  std::vector<int> dates = weekdays(20050103, 20241231, kHolidays);
  Schedule s = build_schedule(dates);
  for (int year = 2005; year <= 2023; ++year) {
    bool found = false;
    for (const Decision& d : s.decisions) {
      if (d.year == year && d.month == 12) {
        found = true;
        CHECK(d.decision_day == s.year_end_day(year));
      }
    }
    CAPTURE(year);
    CHECK(found);
  }
}

TEST_CASE("calendar: con 13 meses de datos hay exactamente una decisión") {
  std::vector<int> dates = weekdays(20050103, 20060131);
  Schedule s = build_schedule(dates);
  REQUIRE(s.decisions.size() == 1);
  CHECK(dates[s.decisions[0].decision_day] == 20051230);
  CHECK(dates[s.decisions[0].execution_day] == 20060102);
}

TEST_CASE("calendar: rechaza datos insuficientes, desordenados o con meses vacíos") {
  // 12 meses justos: el último fin de mes no tiene ejecución
  CHECK(contains(error_of([] { build_schedule(weekdays(20050103, 20051231)); }),
                 "ninguna decisión"));
  CHECK(contains(error_of([] { build_schedule(std::vector<int>{20050103}); }), "al menos dos"));
  CHECK(contains(error_of([] { build_schedule(std::vector<int>{}); }), "al menos dos"));

  std::vector<int> unsorted = weekdays(20050103, 20060131);
  std::swap(unsorted[5], unsorted[6]);
  CHECK(contains(error_of([&] { build_schedule(unsorted); }), "estrictamente crecientes"));

  std::vector<int> dup = weekdays(20050103, 20060131);
  dup[10] = dup[9];
  CHECK(contains(error_of([&] { build_schedule(dup); }), "estrictamente crecientes"));

  // falta todo marzo de 2005
  std::vector<int> hole;
  for (int d : weekdays(20050103, 20060131)) {
    if (d / 100 != 200503) hole.push_back(d);
  }
  std::string msg = error_of([&] { build_schedule(hole); });
  CHECK(contains(msg, "2005-03"));
}

TEST_CASE("calendar: con datos reales (5033 sesiones) la primera decisión es el 30 de dic de 2005") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const Decision& first = s.decisions.front();
  CHECK(md.date[first.decision_day] == 20051230);
  CHECK(md.date[first.execution_day] == 20060103);
  CHECK(md.date[first.base_day] == 20050103);
  CHECK(md.date[s.decisions.back().decision_day] == 20241129);
  CHECK(s.decisions.size() == 228);
  CHECK(md.date[s.year_end_day(2007)] == 20071231);
  CHECK(md.date[s.year_end_day(2024)] == 20241231);
}
