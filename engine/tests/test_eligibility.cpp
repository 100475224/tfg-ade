#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "calendar.hpp"
#include "doctest.h"
#include "eligibility.hpp"
#include "real_data.hpp"
#include "synthetic.hpp"

using namespace tfg;

namespace {

Decision make_decision(int decision_day, int base_day) {
  Decision d;
  d.decision_day = decision_day;
  d.execution_day = decision_day + 1;
  d.base_day = base_day;
  return d;
}

std::vector<std::size_t> eligible_at(const MarketData& md, const Decision& d) {
  return eligible_assets(PriceHistory(md, d.decision_day), d);
}

using Indices = std::vector<std::size_t>;

}  // namespace

TEST_CASE("eligibility: exige precio en el día base y en el día de decisión") {
  // Decisión en el día 6, base en el día 2. Los activos A a F, por orden alfabético.
  //  A cotiza desde el 0                       elegible
  //  B cotiza desde el 2, justo el día base     elegible (llega al límite)
  //  C cotiza desde el 3, un día después        no elegible
  //  D cotiza desde el 7, después de la decisión no elegible
  //  E tiene un hueco justo en el día base      no elegible
  //  F tiene un hueco justo en el día de decisión no elegible
  MarketData md = make_market(10, {"A", "B", "C", "D", "E", "F"}, {0, 2, 3, 7, 0, 0});
  md.price[4][2] = kNaN;
  md.price[5][6] = kNaN;
  Decision d = make_decision(6, 2);
  CHECK(eligible_at(md, d) == Indices{0, 1});
}

TEST_CASE("eligibility: el límite es exacto, un día más de histórico cambia el resultado") {
  // Mismo mercado y misma decisión, solo se mueve la salida a bolsa de X un día
  Decision d = make_decision(6, 3);
  CHECK(eligible_at(make_market(10, {"X"}, {3}), d) == Indices{0});
  CHECK(eligible_at(make_market(10, {"X"}, {4}), d).empty());
  CHECK(eligible_at(make_market(10, {"X"}, {2}), d) == Indices{0});
}

TEST_CASE("eligibility: en el primer rebalanceo la base es el primer precio") {
  // Con base_day = 0 solo valen los activos que ya cotizan el primer día
  MarketData md = make_market(10, {"A", "B", "C"}, {0, 1, 0});
  Decision d = make_decision(5, 0);
  CHECK(eligible_at(md, d) == Indices{0, 2});
}

TEST_CASE("eligibility: la lista sale en orden alfabético") {
  MarketData md = make_market(10, {"AAA", "BBB", "CCC", "DDD", "EEE"}, {0, 0, 5, 0, 0});
  Decision d = make_decision(6, 1);
  Indices e = eligible_at(md, d);
  REQUIRE(e.size() == 4);
  CHECK(std::is_sorted(e.begin(), e.end()));
  std::vector<std::string> names;
  for (std::size_t a : e) names.push_back(md.ticker[a]);
  CHECK(std::is_sorted(names.begin(), names.end()));
  CHECK(names == std::vector<std::string>{"AAA", "BBB", "DDD", "EEE"});
}

TEST_CASE("eligibility: no puede saber lo que pasa después de la fecha de decisión") {
  // t = 6. G sale a bolsa el día 8 y H deja de cotizar el día 7, los dos en el futuro.
  // Se compara con el mismo mercado con todo lo posterior a t borrado o alterado.
  MarketData md = make_market(12, {"A", "G", "H"}, {0, 8, 0});
  for (std::size_t d = 7; d < 12; ++d) md.price[2][d] = kNaN;   // H desaparece después de t
  md.last_valid[2] = 6;
  Decision d = make_decision(6, 2);
  Indices base = eligible_at(md, d);
  CHECK(base == Indices{0, 2});   // H sigue siendo elegible en t, nadie puede saber su futuro

  MarketData wrecked = md;
  for (std::size_t a = 0; a < 3; ++a) {
    for (std::size_t day = 7; day < 12; ++day) {
      wrecked.price[a][day] = (a == 1) ? 123.0 : kNaN;
      wrecked.ret[a][day] = 5.0;
    }
  }
  wrecked.first_valid[1] = 1;    // G "cotizaría" desde antes de la decisión en esta versión
  wrecked.last_valid[0] = 0;
  CHECK(eligible_at(wrecked, d) == base);
}

TEST_CASE("eligibility: la vista debe terminar justo en el día de decisión") {
  MarketData md = make_market(10, {"A"}, {0});
  Decision d = make_decision(6, 2);
  CHECK_THROWS_AS(eligible_assets(PriceHistory(md, 5), d), std::invalid_argument);
  CHECK_THROWS_AS(eligible_assets(PriceHistory(md, 7), d), std::invalid_argument);
  CHECK_NOTHROW(eligible_assets(PriceHistory(md, 6), d));
  CHECK(contains_text(message_of<std::invalid_argument>(
                          [&] { eligible_assets(PriceHistory(md, 7), d); }),
                      "decisión"));
}

TEST_CASE("eligibility: una base posterior a la decisión es leer el futuro") {
  MarketData md = make_market(10, {"A"}, {0});
  Decision d = make_decision(6, 8);
  CHECK_THROWS_AS(eligible_assets(PriceHistory(md, 6), d), LookAheadError);
}

TEST_CASE("eligibility: sin ningún activo elegible la lista queda vacía") {
  MarketData md = make_market(10, {"A", "B"}, {6, 6});
  CHECK(eligible_at(md, make_decision(6, 2)).empty());
}

TEST_CASE("eligibility: con datos reales, GEV nunca es elegible y la regla cubre las 200 sesiones") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const int gev = md.index_of_ticker("GEV");
  REQUIRE(gev >= 0);

  Indices previous;
  for (std::size_t i = 0; i < s.decisions.size(); ++i) {
    const Decision& d = s.decisions[i];
    CAPTURE(md.date[d.decision_day]);
    Indices e = eligible_at(md, d);

    // GEV tiene 193 sesiones: nunca llega a 12 meses antes del último fin de mes
    CHECK(std::find(e.begin(), e.end(), static_cast<std::size_t>(gev)) == e.end());

    // La regla de 12 meses garantiza al menos 200 sesiones para la media lenta
    CHECK(d.decision_day - d.base_day >= 200);

    // Oráculo independiente: sin huecos interiores, tener precio en la base y en t es
    // lo mismo que haber empezado a cotizar en la base o antes y no haber terminado
    Indices oracle;
    for (std::size_t a = 0; a < md.n_assets(); ++a) {
      if (md.first_valid[a] <= d.base_day && md.last_valid[a] >= d.decision_day) oracle.push_back(a);
    }
    CHECK(e == oracle);

    // Sin salidas ni huecos, el universo elegible solo crece con el tiempo
    CHECK(std::includes(e.begin(), e.end(), previous.begin(), previous.end()));
    previous = e;
  }

  // Primer rebalanceo: solo los que ya cotizan el 3 de enero de 2005
  const Decision& first = s.decisions.front();
  Indices first_eligible = eligible_at(md, first);
  std::size_t listed_at_start = 0;
  for (std::size_t a = 0; a < md.n_assets(); ++a) {
    if (md.first_valid[a] == 0) ++listed_at_start;
  }
  CHECK(first_eligible.size() == listed_at_start);
  CHECK(listed_at_start < md.n_assets());   // hay activos que salieron a bolsa después

  // Al final casi todos son elegibles, pero GEV no
  Indices last = eligible_at(md, s.decisions.back());
  CHECK(last.size() < md.n_assets());
  CHECK(last.size() > listed_at_start);
}

TEST_CASE("eligibility: con datos reales, TSLA entra cuando cumple 12 meses y no antes") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const int tsla = md.index_of_ticker("TSLA");
  REQUIRE(tsla >= 0);
  REQUIRE(md.date[md.first_valid[tsla]] == 20100629);   // sale a bolsa el 29 de junio de 2010

  auto is_eligible_at = [&](int yyyymmdd) {
    for (const Decision& d : s.decisions) {
      if (md.date[d.decision_day] == yyyymmdd) {
        Indices e = eligible_at(md, d);
        return std::find(e.begin(), e.end(), static_cast<std::size_t>(tsla)) != e.end();
      }
    }
    FAIL("no hay decisión el " << yyyymmdd);
    return false;
  };
  // Mayo de 2011: la base es el 28 de mayo de 2010, antes de su salida a bolsa
  CHECK_FALSE(is_eligible_at(20110531));
  // Junio de 2011: la base es el 30 de junio de 2010, con TSLA ya cotizando
  CHECK(is_eligible_at(20110630));
  CHECK(is_eligible_at(20111230));
}
