#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "calendar_market.hpp"
#include "doctest.h"
#include "metrics.hpp"
#include "real_data.hpp"
#include "report.hpp"
#include "risk.hpp"
#include "walkforward.hpp"

using namespace tfg;

namespace {

const double kNan = std::numeric_limits<double>::quiet_NaN();

std::vector<Params> full_grid() {
  std::vector<Params> grid = crossover_grid();
  for (const Params& p : momentum_grid(false)) grid.push_back(p);
  return grid;
}

SimResult blank_sim(int first_day, int last_day) {
  SimResult s;
  s.first_day = first_day;
  s.last_day = last_day;
  s.gross_return.assign(static_cast<std::size_t>(last_day - first_day) + 1, 0.0);
  return s;
}

int first_day_of_year(const MarketData& md, int year) {
  for (std::size_t d = 0; d < md.n_days(); ++d) {
    if (md.date[d] / 10000 >= year) return static_cast<int>(d);
  }
  return -1;
}
int last_day_of_year(const MarketData& md, int year) {
  int last = -1;
  for (std::size_t d = 0; d < md.n_days(); ++d) {
    if (md.date[d] / 10000 <= year) last = static_cast<int>(d);
  }
  return last;
}

// ---------------------------------------------------------------- SPY con episodios conocidos
// Camino construido a mano: máximos en los días 300, 1100 y 1900, caídas del 30 %, 25 % y 30 %
// (esta última sin recuperar hasta el final) y dos caídas que NO son bajistas (15 % y 19 %).
// Los tramos bajistas esperados son (300, 400], (1100, 1200] y (1900, último día].
MarketData market_with_known_bears() {
  CalendarMarketSpec spec;
  MarketData md = make_calendar_market(spec);
  const std::size_t n = md.n_days();
  md.spy_price.assign(n, 100.0);
  md.spy_ret.assign(n, kNaN);
  for (std::size_t d = 1; d < n; ++d) {
    double factor;
    if (d <= 300) factor = 1.001;
    else if (d <= 400) factor = std::pow(0.7, 1.0 / 100);
    else if (d <= 700) factor = std::pow(1.1 / 0.7, 1.0 / 300);
    else if (d <= 800) factor = std::pow(0.85, 1.0 / 100);
    else if (d <= 1100) factor = std::pow(1.3 / 0.85, 1.0 / 300);
    else if (d <= 1200) factor = std::pow(0.75, 1.0 / 100);
    else if (d <= 1400) factor = std::pow(1.2 / 0.75, 1.0 / 200);
    else if (d <= 1500) factor = std::pow(0.81, 1.0 / 100);
    else if (d <= 1900) factor = 1.001;
    else factor = std::pow(0.7, 1.0 / static_cast<double>(n - 1 - 1900));
    md.spy_price[d] = md.spy_price[d - 1] * factor;
    md.spy_ret[d] = md.spy_price[d] / md.spy_price[d - 1] - 1.0;
  }
  return md;
}

bool is_bear_day(const MarketData& md, int d) {
  const int last = static_cast<int>(md.n_days()) - 1;
  return (d > 300 && d <= 400) || (d > 1100 && d <= 1200) || (d > 1900 && d <= last);
}

// ------------------------------------------------------------------------------------ CSV
std::vector<std::string> split_csv_line(const std::string& line) {
  std::vector<std::string> cells;
  std::string cur;
  bool quoted = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (quoted) {
      if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') { cur += '"'; ++i; }
      else if (c == '"') quoted = false;
      else cur += c;
    } else if (c == '"') quoted = true;
    else if (c == ',') { cells.push_back(cur); cur.clear(); }
    else cur += c;
  }
  cells.push_back(cur);
  return cells;
}

std::vector<std::vector<std::string>> parse_csv(const std::string& text) {
  std::vector<std::vector<std::string>> rows;
  std::size_t pos = 0;
  while (pos < text.size()) {
    const std::size_t nl = text.find('\n', pos);
    REQUIRE(nl != std::string::npos);   // todas las líneas terminan en salto
    rows.push_back(split_csv_line(text.substr(pos, nl - pos)));
    pos = nl + 1;
  }
  return rows;
}

// ------------------------------------------------------------------- estrategia de referencia
struct Fixture {
  MarketData md;
  Schedule schedule;
  std::vector<GridRun> runs;
};

Fixture make_fixture(const CalendarMarketSpec& spec = CalendarMarketSpec{}) {
  Fixture f;
  f.md = make_calendar_market(spec);
  f.schedule = build_schedule(f.md);
  f.runs = simulate_grid(f.md, f.schedule, full_grid());
  return f;
}

std::vector<WalkForwardResult> run_costs(const Fixture& f, const std::vector<double>& costs, int first_year,
                                         int last_year, int window = 0) {
  std::vector<WalkForwardResult> out;
  for (const double c : costs) {
    WalkForwardOptions o;
    o.cost_bp = c;
    o.first_oos_year = first_year;
    o.last_oos_year = last_year;
    o.window_years = window;
    out.push_back(walk_forward(f.md, f.schedule, f.runs, o));
  }
  return out;
}

double manual_cagr(const std::vector<double>& r) {
  double g = 1.0;
  for (const double x : r) g *= 1.0 + x;
  return std::pow(g, 252.0 / static_cast<double>(r.size())) - 1.0;
}

}  // namespace

// ======================================================================= regímenes

TEST_CASE("regime_segments: episodios conocidos, recortes y cobertura exacta") {
  const MarketData md = market_with_known_bears();
  const int last = static_cast<int>(md.n_days()) - 1;
  REQUIRE(last > 2000);

  // Los episodios del SPY construido son los esperados (comprueba el propio montaje).
  const std::vector<Episode> episodes = bear_episodes(md.spy_price, kBearThreshold);
  REQUIRE(episodes.size() == 3);
  CHECK(episodes[0].peak == 300);
  CHECK(episodes[0].trough == 400);
  CHECK(episodes[1].peak == 1100);
  CHECK(episodes[1].trough == 1200);
  CHECK(episodes[2].peak == 1900);
  CHECK(episodes[2].trough == static_cast<std::size_t>(last));

  SUBCASE("periodo amplio: tres bajistas sin recortar y alcistas en los huecos") {
    const std::vector<Segment> s = regime_segments(md, 200, last);
    REQUIRE(s.size() == 6);
    const Regime expect[] = {Regime::Bull, Regime::Bear, Regime::Bull, Regime::Bear, Regime::Bull, Regime::Bear};
    const int firsts[] = {200, 301, 401, 1101, 1201, 1901};
    const int lasts[] = {300, 400, 1100, 1200, 1900, last};
    for (std::size_t i = 0; i < 6; ++i) {
      CHECK(s[i].regime == expect[i]);
      CHECK(s[i].first_day == firsts[i]);
      CHECK(s[i].last_day == lasts[i]);
      CHECK_FALSE(s[i].clipped);
    }
    CHECK(s[1].peak_day == 300);
    CHECK(s[1].trough_day == 400);
    CHECK(s[5].peak_day == 1900);
  }
  SUBCASE("el periodo empieza y acaba dentro de un episodio: se recorta y se marca") {
    const std::vector<Segment> s = regime_segments(md, 350, 1150);
    REQUIRE(s.size() == 3);
    CHECK(s[0].regime == Regime::Bear);
    CHECK(s[0].first_day == 350);
    CHECK(s[0].last_day == 400);
    CHECK(s[0].clipped);
    CHECK(s[0].peak_day == 300);
    CHECK(s[1].regime == Regime::Bull);
    CHECK(s[1].first_day == 401);
    CHECK(s[1].last_day == 1100);
    CHECK(s[2].regime == Regime::Bear);
    CHECK(s[2].first_day == 1101);
    CHECK(s[2].last_day == 1150);
    CHECK(s[2].clipped);
  }
  SUBCASE("un episodio justo dentro del periodo no se marca como recortado") {
    const std::vector<Segment> s = regime_segments(md, 301, 400);
    REQUIRE(s.size() == 1);
    CHECK(s[0].regime == Regime::Bear);
    CHECK_FALSE(s[0].clipped);
    const std::vector<Segment> t = regime_segments(md, 300, 400);   // el día del máximo es alcista
    REQUIRE(t.size() == 2);
    CHECK(t[0].regime == Regime::Bull);
    CHECK(t[0].first_day == 300);
    CHECK(t[0].last_day == 300);
    CHECK(t[1].first_day == 301);
    CHECK_FALSE(t[1].clipped);
  }
  SUBCASE("periodos de un solo día") {
    const std::vector<Segment> bull = regime_segments(md, 1000, 1000);
    REQUIRE(bull.size() == 1);
    CHECK(bull[0].regime == Regime::Bull);
    const std::vector<Segment> bear = regime_segments(md, 400, 400);
    REQUIRE(bear.size() == 1);
    CHECK(bear[0].regime == Regime::Bear);
    CHECK(bear[0].clipped);
  }
  SUBCASE("sin ningún episodio dentro del periodo todo es alcista") {
    const std::vector<Segment> s = regime_segments(md, 0, 299);
    REQUIRE(s.size() == 1);
    CHECK(s[0].regime == Regime::Bull);
    CHECK(s[0].first_day == 0);
    CHECK(s[0].last_day == 299);
  }
  SUBCASE("el umbral manda: con el 10 % también cuentan las caídas del 15 % y 19 %") {
    const std::vector<Segment> s = regime_segments(md, 0, last, 0.10);
    std::size_t bears = 0;
    for (const Segment& x : s) bears += x.regime == Regime::Bear ? 1 : 0;
    CHECK(bears > 3);
  }
  SUBCASE("cada día cae en el régimen que dicen los episodios, para muchos periodos") {
    const int firsts[] = {0, 1, 250, 301, 399, 1100, 1190, 1899, 1900, 1950};
    const int lasts_extra[] = {0, 1, 5, 120, 700, 3000};
    for (const int f : firsts) {
      for (const int extra : lasts_extra) {
        const int l = std::min(last, f + extra);
        const std::vector<Segment> s = regime_segments(md, f, l);
        REQUIRE_FALSE(s.empty());
        CHECK(s.front().first_day == f);
        CHECK(s.back().last_day == l);
        for (std::size_t i = 0; i < s.size(); ++i) {
          CHECK(s[i].first_day <= s[i].last_day);
          if (i > 0) {
            CHECK(s[i].first_day == s[i - 1].last_day + 1);
            CHECK(s[i].regime != s[i - 1].regime);   // alternan
          }
          for (int d = s[i].first_day; d <= s[i].last_day; ++d) {
            CHECK(is_bear_day(md, d) == (s[i].regime == Regime::Bear));
          }
        }
      }
    }
  }
  SUBCASE("periodos incorrectos") {
    CHECK_THROWS_AS(regime_segments(md, -1, 10), std::invalid_argument);
    CHECK_THROWS_AS(regime_segments(md, 10, 9), std::invalid_argument);
    CHECK_THROWS_AS(regime_segments(md, 10, last + 1), std::invalid_argument);
  }
}

// ================================================================== filas de métricas

TEST_CASE("range_row: fechas de la pérdida máxima construidas a mano") {
  const MarketData md = market_with_known_bears();
  const int first = first_day_of_year(md, 2007);
  const SimResult sim = blank_sim(first, first + 599);
  const Frame frame = make_frame(md, sim);
  REQUIRE(frame.n_days() == 600);

  std::vector<double> net(600, 0.0);
  net[100] = 0.10;
  net[200] = -0.20;
  net[300] = 0.30;

  SUBCASE("rango completo") {
    const MetricRow r = full_row(frame, "s", "a", 10.0, net);
    REQUIRE(r.metrics.has_value());
    CHECK(r.scope == "full");
    CHECK(r.n == 600);
    CHECK(r.first_day == first);
    CHECK(r.last_day == first + 599);
    CHECK(r.metrics->drawdown.depth == doctest::Approx(0.88 / 1.1 - 1.0).epsilon(1e-12));
    // la curva sube a 1,1 al cierre del día 100 (posición 100), baja a 0,88 el 200 y vuelve a 1,144 el 300
    CHECK(r.dd_peak_day == first + 100);
    CHECK(r.dd_trough_day == first + 200);
    CHECK(r.dd_recovery_day == first + 300);
    CHECK(r.cost_bp == 10.0);
    CHECK(r.scenario == "s");
    CHECK(r.arm == "a");
  }
  SUBCASE("subrango: el máximo es el cierre anterior al rango") {
    const MetricRow r = range_row(frame, "s", "a", 0.0, "year", "x", net, 150, 400);
    REQUIRE(r.metrics.has_value());
    CHECK(r.first_day == first + 150);
    CHECK(r.last_day == first + 399);
    CHECK(r.n == 250);
    CHECK(r.dd_peak_day == first + 149);
    CHECK(r.dd_trough_day == first + 200);
    CHECK(r.dd_recovery_day == first + 300);
    CHECK(r.metrics->drawdown.depth == doctest::Approx(-0.2).epsilon(1e-12));
  }
  SUBCASE("sin recuperación") {
    std::vector<double> sink(600, 0.0);
    sink[50] = -0.3;
    const MetricRow r = full_row(frame, "s", "a", 0.0, sink);
    CHECK(r.dd_peak_day == first);   // la cartera nace el primer día: no hay cierre anterior
    CHECK(r.dd_trough_day == first + 50);
    CHECK(r.dd_recovery_day == -1);
  }
  SUBCASE("sin caída no hay fechas") {
    const std::vector<double> up(600, 0.001);
    const MetricRow r = full_row(frame, "s", "a", 0.0, up);
    REQUIRE(r.metrics.has_value());
    CHECK(r.metrics->drawdown.depth == 0.0);
    CHECK(r.dd_peak_day == -1);
    CHECK(r.dd_trough_day == -1);
    CHECK(r.dd_recovery_day == -1);
  }
  SUBCASE("menos de tres observaciones: fila sin métricas pero con n y fechas") {
    const MetricRow r = range_row(frame, "s", "a", 0.0, "year", "x", net, 10, 12);
    CHECK_FALSE(r.metrics.has_value());
    CHECK(r.n == 2);
    CHECK(r.first_day == first + 10);
    CHECK(r.last_day == first + 11);
    CHECK(r.dd_peak_day == -1);
  }
  SUBCASE("exactamente tres observaciones ya dan métricas") {
    const MetricRow r = range_row(frame, "s", "a", 0.0, "year", "x", net, 10, 13);
    CHECK(r.n == 3);
    CHECK(r.metrics.has_value());
  }
  SUBCASE("entradas incorrectas") {
    CHECK_THROWS_AS(range_row(frame, "s", "a", 0.0, "year", "x", net, 5, 5), std::invalid_argument);
    CHECK_THROWS_AS(range_row(frame, "s", "a", 0.0, "year", "x", net, 5, 601), std::invalid_argument);
    CHECK_THROWS_AS(range_row(frame, "s", "a", 0.0, "year", "x", std::vector<double>(599, 0.0), 0, 10),
                    std::invalid_argument);
    Frame empty;
    CHECK_THROWS_AS(full_row(empty, "s", "a", 0.0, net), std::invalid_argument);
  }
}

TEST_CASE("metric_rows: años y regímenes reparten el periodo y componen el total") {
  const MarketData md = market_with_known_bears();
  const int first = 350, last = 1950;
  const SimResult sim = blank_sim(first, last);
  const Frame frame = make_frame(md, sim);
  const std::size_t n = frame.n_days();
  REQUIRE(n == 1601);

  // La estrategia de prueba es media posición en SPY más una oscilación determinista.
  std::vector<double> net(n);
  for (std::size_t k = 0; k < n; ++k) net[k] = 0.5 * frame.bench.spy[k] + 0.0004 * std::sin(0.37 * static_cast<double>(k));

  const std::vector<MetricRow> rows = metric_rows(frame, "main", "strat", 10.0, net);
  REQUIRE_FALSE(rows.empty());
  CHECK(rows.front().scope == "full");

  const MetricRow& full = rows.front();
  REQUIRE(full.metrics.has_value());
  const double full_growth = std::pow(1.0 + full.metrics->cagr, static_cast<double>(n) / 252.0);
  CHECK(full.metrics->cagr == doctest::Approx(manual_cagr(net)).epsilon(1e-12));

  std::vector<const MetricRow*> years, segs, aggs;
  for (const MetricRow& r : rows) {
    CHECK(r.scenario == "main");
    CHECK(r.arm == "strat");
    CHECK(r.cost_bp == 10.0);
    if (r.scope == "year") years.push_back(&r);
    else if (r.scope == "bull" || r.scope == "bear") segs.push_back(&r);
    else if (r.scope == "bull_all" || r.scope == "bear_all") aggs.push_back(&r);
    else CHECK(r.scope == "full");
  }

  SUBCASE("años: consecutivos, en su año natural y componen el total") {
    std::set<int> distinct;
    for (int d = first; d <= last; ++d) distinct.insert(md.date[static_cast<std::size_t>(d)] / 10000);
    REQUIRE(years.size() == distinct.size());
    std::size_t total = 0;
    double growth = 1.0;
    int expected_year = *distinct.begin();
    for (std::size_t i = 0; i < years.size(); ++i) {
      const MetricRow& r = *years[i];
      CHECK(r.label == std::to_string(expected_year++));
      CHECK(md.date[static_cast<std::size_t>(r.first_day)] / 10000 == std::stoi(r.label));
      CHECK(md.date[static_cast<std::size_t>(r.last_day)] / 10000 == std::stoi(r.label));
      if (i > 0) CHECK(r.first_day == years[i - 1]->last_day + 1);
      REQUIRE(r.metrics.has_value());
      total += r.n;
      growth *= std::pow(1.0 + r.metrics->cagr, static_cast<double>(r.n) / 252.0);
    }
    CHECK(years.front()->first_day == first);
    CHECK(years.back()->last_day == last);
    CHECK(total == n);
    CHECK(growth == doctest::Approx(full_growth).epsilon(1e-9));
  }
  SUBCASE("tramos: los esperados, recortes marcados y suma exacta") {
    REQUIRE(segs.size() == 5);
    const char* scopes[] = {"bear", "bull", "bear", "bull", "bear"};
    const int firsts[] = {350, 401, 1101, 1201, 1901};
    const int lasts[] = {400, 1100, 1200, 1900, 1950};
    const bool clipped[] = {true, false, false, false, true};
    std::size_t total = 0;
    for (std::size_t i = 0; i < 5; ++i) {
      CHECK(segs[i]->scope == scopes[i]);
      CHECK(segs[i]->first_day == firsts[i]);
      CHECK(segs[i]->last_day == lasts[i]);
      CHECK(segs[i]->clipped == clipped[i]);
      total += segs[i]->n;
    }
    CHECK(total == n);
    // etiqueta: fechas del episodio de SPY para los bajistas, del tramo para los alcistas
    CHECK(segs[0]->label == iso_date(md.date[300]) + "/" + iso_date(md.date[400]));
    CHECK(segs[1]->label == iso_date(md.date[401]) + "/" + iso_date(md.date[1100]));
  }
  SUBCASE("agregados: días de cada régimen pegados, comprobados día a día") {
    REQUIRE(aggs.size() == 2);
    CHECK(aggs[0]->scope == "bull_all");
    CHECK(aggs[1]->scope == "bear_all");
    std::vector<double> bull, bear, bull_spy, bear_spy, bull_rf, bear_rf;
    for (std::size_t k = 0; k < n; ++k) {
      const bool b = is_bear_day(md, first + static_cast<int>(k));
      (b ? bear : bull).push_back(net[k]);
      (b ? bear_spy : bull_spy).push_back(frame.bench.spy[k]);
      (b ? bear_rf : bull_rf).push_back(frame.bench.risk_free[k]);
    }
    CHECK(aggs[0]->n == bull.size());
    CHECK(aggs[1]->n == bear.size());
    REQUIRE(aggs[0]->metrics.has_value());
    REQUIRE(aggs[1]->metrics.has_value());
    CHECK(aggs[0]->metrics->cagr == doctest::Approx(manual_cagr(bull)).epsilon(1e-12));
    CHECK(aggs[1]->metrics->cagr == doctest::Approx(manual_cagr(bear)).epsilon(1e-12));
    // Sharpe y regresión frente a SPY con el SPY y el tipo libre de riesgo de los mismos días
    const Metrics& mb = *aggs[0]->metrics;
    const Metrics& mr = *aggs[1]->metrics;
    CHECK(mb.sharpe == sharpe_ratio(bull, bull_rf, 0, bull.size()));
    CHECK(mr.sharpe == sharpe_ratio(bear, bear_rf, 0, bear.size()));
    CHECK(mb.capm.beta == capm_regression(bull, bull_spy, bull_rf, 0, bull.size()).beta);
    CHECK(mr.capm.beta == capm_regression(bear, bear_spy, bear_rf, 0, bear.size()).beta);
    CHECK(mr.capm.alpha == capm_regression(bear, bear_spy, bear_rf, 0, bear.size()).alpha);
    CHECK(mr.tracking_error == tracking_error(bear, bear_spy, 0, bear.size()));
    CHECK(mb.capm.beta == doctest::Approx(0.5).epsilon(0.02));   // media posición en SPY
    // sin fechas en los agregados
    CHECK(aggs[0]->first_day == -1);
    CHECK(aggs[0]->dd_peak_day == -1);
    // el crecimiento de los dos regímenes compone el del periodo
    const double g = std::pow(1.0 + aggs[0]->metrics->cagr, static_cast<double>(bull.size()) / 252.0) *
                     std::pow(1.0 + aggs[1]->metrics->cagr, static_cast<double>(bear.size()) / 252.0);
    CHECK(g == doctest::Approx(full_growth).epsilon(1e-9));
    // la media posición en SPY pierde en los mercados bajistas y gana en los alcistas
    CHECK(aggs[1]->metrics->cagr < 0.0);
    CHECK(aggs[0]->metrics->cagr > 0.0);
  }
  SUBCASE("un periodo sin episodios no tiene agregado bajista") {
    const SimResult calm = blank_sim(10, 250);
    const Frame f = make_frame(md, calm);
    const std::vector<MetricRow> r = regime_rows(f, "s", "a", 0.0, std::vector<double>(f.n_days(), 0.001));
    REQUIRE(r.size() == 2);   // un tramo alcista y su agregado
    CHECK(r[0].scope == "bull");
    CHECK(r[1].scope == "bull_all");
  }
}

TEST_CASE("el brazo SPY: su CAGR sale de los precios y no de las rentabilidades") {
  const MarketData md = market_with_known_bears();
  const SimResult sim = blank_sim(500, 1500);
  const Frame frame = make_frame(md, sim);
  const MetricRow r = full_row(frame, "s", "SPY", 0.0, frame.bench.spy);
  REQUIRE(r.metrics.has_value());
  // el día 0 de la serie vale 0: SPY entra al cierre del primer día
  const double growth = md.spy_price[1500] / md.spy_price[500];
  CHECK(r.metrics->cagr == doctest::Approx(std::pow(growth, 252.0 / 1001.0) - 1.0).epsilon(1e-12));
}

// ==================================================================== umbral de coste

TEST_CASE("breakeven_cost: interpolación y estados") {
  const std::vector<double> costs = {0, 5, 10, 20, 50};
  SUBCASE("cruce entre dos niveles, interpolado linealmente") {
    const Breakeven b = breakeven_cost(costs, {0.03, 0.01, -0.01, -0.02, -0.05});
    CHECK(b.status == BreakevenStatus::Crosses);
    CHECK(b.cost_bp == doctest::Approx(7.5).epsilon(1e-12));   // 5 + 0,01 / 0,02 * 5
  }
  SUBCASE("el cruce se informa en el primer nivel no positivo, con la pendiente de ese tramo") {
    const Breakeven b = breakeven_cost(costs, {0.04, 0.03, 0.02, -0.06, -0.07});
    CHECK(b.status == BreakevenStatus::Crosses);
    CHECK(b.cost_bp == doctest::Approx(10.0 + 0.02 / 0.08 * 10.0).epsilon(1e-12));   // 12,5
  }
  SUBCASE("una diferencia exactamente cero en un nivel cuenta como cruce en ese nivel") {
    const Breakeven b = breakeven_cost(costs, {0.02, 0.01, 0.0, -0.01, -0.03});
    CHECK(b.status == BreakevenStatus::Crosses);
    CHECK(b.cost_bp == doctest::Approx(10.0).epsilon(1e-12));
  }
  SUBCASE("la ventaja se anula justo en el último nivel: es un cruce, no siempre por encima") {
    const Breakeven b = breakeven_cost(costs, {0.02, 0.01, 0.01, 0.01, 0.0});
    CHECK(b.status == BreakevenStatus::Crosses);
    CHECK(b.cost_bp == doctest::Approx(50.0).epsilon(1e-12));
  }
  SUBCASE("siempre por encima: el umbral queda por encima del último nivel") {
    const Breakeven b = breakeven_cost(costs, {0.05, 0.04, 0.03, 0.02, 0.001});
    CHECK(b.status == BreakevenStatus::AlwaysAbove);
    CHECK(b.cost_bp == 50.0);
  }
  SUBCASE("no bate ni sin costes") {
    const Breakeven neg = breakeven_cost(costs, {-0.01, -0.02, -0.03, -0.04, -0.05});
    CHECK(neg.status == BreakevenStatus::AlwaysBelow);
    CHECK(neg.cost_bp == 0.0);
    const Breakeven zero = breakeven_cost(costs, {0.0, -0.02, -0.03, -0.04, -0.05});
    CHECK(zero.status == BreakevenStatus::AlwaysBelow);
  }
  SUBCASE("NaN en cualquier nivel: indefinido") {
    const Breakeven b = breakeven_cost(costs, {0.03, kNan, 0.01, -0.01, -0.02});
    CHECK(b.status == BreakevenStatus::Undefined);
  }
  SUBCASE("un NaN no se salta aunque el cruce esté antes") {
    CHECK(breakeven_cost(costs, {0.03, -0.01, -0.02, -0.03, kNan}).status == BreakevenStatus::Undefined);
  }
  SUBCASE("solo dos niveles") {
    const Breakeven b = breakeven_cost({0, 10}, {0.01, -0.03});
    CHECK(b.status == BreakevenStatus::Crosses);
    CHECK(b.cost_bp == doctest::Approx(2.5).epsilon(1e-12));
  }
  SUBCASE("entradas incorrectas") {
    CHECK_THROWS_AS(breakeven_cost({0}, {0.01}), std::invalid_argument);
    CHECK_THROWS_AS(breakeven_cost({0, 5}, {0.01}), std::invalid_argument);
    CHECK_THROWS_AS(breakeven_cost({0, 5, 5}, {0.01, 0.0, -0.1}), std::invalid_argument);
    CHECK_THROWS_AS(breakeven_cost({5, 0}, {0.01, 0.0}), std::invalid_argument);
    CHECK_THROWS_AS(breakeven_cost({0, kNan}, {0.01, 0.0}), std::invalid_argument);
  }
}

// ============================================================================== VaR

TEST_CASE("var_rows: VaR histórico y paramétrico contra un cálculo directo") {
  const MarketData md = market_with_known_bears();
  const SimResult sim = blank_sim(300, 1299);   // 1000 días
  const Frame frame = make_frame(md, sim);
  std::vector<double> net(1000);
  for (std::size_t k = 0; k < net.size(); ++k) {
    net[k] = 0.01 * std::sin(0.91 * static_cast<double>(k)) + 0.002 * std::cos(0.13 * static_cast<double>(k * k % 97));
  }
  const std::vector<VarRow> rows = var_rows(frame, "s", "a", 5.0, net);
  REQUIRE(rows.size() == 4);   // histórico 95, 99 y paramétrico 95, 99

  std::vector<double> sorted = net;
  std::sort(sorted.begin(), sorted.end());
  double mean = 0.0;
  for (const double x : net) mean += x;
  mean /= 1000.0;
  double ss = 0.0;
  for (const double x : net) ss += (x - mean) * (x - mean);
  const double sd = std::sqrt(ss / 999.0);

  std::size_t seen = 0;
  for (const VarRow& r : rows) {
    CHECK(r.scenario == "s");
    CHECK(r.arm == "a");
    CHECK(r.cost_bp == 5.0);
    if (r.method == VarMethod::Historical) {
      const std::size_t k = r.confidence == 0.95 ? 50 : 10;   // ceil(1000 (1 - c))
      CHECK(r.var == -sorted[k - 1]);
      ++seen;
    } else {
      const double z = r.confidence == 0.95 ? 1.6448536269514722 : 2.3263478740408408;
      CHECK(r.var == doctest::Approx(z * sd - mean).epsilon(1e-9));
      ++seen;
    }
    CHECK(r.var > 0.0);
  }
  CHECK(seen == 4);
  // la rejilla de niveles es la de la configuración, en este orden
  CHECK(rows[0].method == VarMethod::Historical);
  CHECK(rows[0].confidence == kVarLevels[0]);
  CHECK(rows[1].confidence == kVarLevels[1]);
  CHECK(rows[2].method == VarMethod::Parametric);
  CHECK(rows[3].confidence == kVarLevels[1]);
  CHECK_THROWS_AS(var_rows(frame, "s", "a", 0.0, std::vector<double>(999, 0.0)), std::invalid_argument);
}

// =================================================== excepciones del VaR del walk-forward

namespace {

// Reconstrucción de las excepciones de un año sin usar las simulaciones del walk-forward ni sus
// rangos: plan nuevo de la combinación elegida, simulación TRUNCADA al fin del año anterior.
struct ExpectedExceptions {
  double var = 0.0;
  std::size_t n = 0, exceptions = 0;
};

ExpectedExceptions expected_exceptions(const MarketData& md, const Schedule& s, const WalkForwardResult& wf,
                                       const Step& step, VarMethod method, double confidence) {
  const int window_end = last_day_of_year(md, step.year - 1);
  const int window_start = wf.options.window_years > 0 ? first_day_of_year(md, step.year - wf.options.window_years)
                                                       : first_day_of_year(md, kFirstInSampleYear);
  const SimResult sim = simulate(md, s, make_plan(md, s, step.params), 0, window_end);
  const std::vector<double> net = net_returns(sim, wf.options.cost_bp);
  std::vector<double> window;
  for (int d = window_start; d <= window_end; ++d) window.push_back(net[static_cast<std::size_t>(d - sim.first_day)]);

  ExpectedExceptions e;
  if (method == VarMethod::Historical) {
    std::vector<double> sorted = window;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t k = static_cast<std::size_t>(std::ceil(static_cast<double>(sorted.size()) * (1.0 - confidence) - 1e-9));
    e.var = -sorted[std::max<std::size_t>(k, 1) - 1];
  } else {
    double mean = 0.0;
    for (const double x : window) mean += x;
    mean /= static_cast<double>(window.size());
    double ss = 0.0;
    for (const double x : window) ss += (x - mean) * (x - mean);
    e.var = normal_quantile(confidence) * std::sqrt(ss / static_cast<double>(window.size() - 1)) - mean;
  }
  for (int d = first_day_of_year(md, step.year); d <= last_day_of_year(md, step.year); ++d) {
    ++e.n;
    if (wf.net[static_cast<std::size_t>(d - wf.sim.first_day)] < -e.var) ++e.exceptions;
  }
  return e;
}

}  // namespace

TEST_CASE("exception_report: cada año contra una reconstrucción independiente") {
  const Fixture f = make_fixture();
  const std::vector<double> costs = {0.0, 10.0, 50.0};
  const std::vector<WalkForwardResult> wfs = run_costs(f, costs, 2008, 2012);

  for (const WalkForwardResult& wf : wfs) {
    const Frame frame = make_frame(f.md, wf.sim);
    const ExceptionReport rep = exception_report(frame, "main", "strat", f.runs, wf);
    REQUIRE(rep.by_year.size() == 5 * 4);
    REQUIRE(rep.pooled.size() == 4);

    std::map<std::pair<VarMethod, double>, std::pair<std::size_t, std::size_t>> pooled;
    std::size_t row_index = 0;
    for (const Step& step : wf.steps) {
      for (const VarMethod m : {VarMethod::Historical, VarMethod::Parametric}) {
        for (const double c : kVarLevels) {
          const ExceptionRow& r = rep.by_year[row_index++];
          const ExpectedExceptions e = expected_exceptions(f.md, f.schedule, wf, step, m, c);
          CHECK(r.year == step.year);
          CHECK(r.method == m);
          CHECK(r.confidence == c);
          CHECK(r.cost_bp == wf.options.cost_bp);
          CHECK(r.scenario == "main");
          CHECK(r.arm == "strat");
          CHECK(r.var == doctest::Approx(e.var).epsilon(1e-12));
          CHECK(r.test.n == e.n);
          CHECK(r.test.exceptions == e.exceptions);
          CHECK(r.test.expected == doctest::Approx(static_cast<double>(e.n) * (1.0 - c)).epsilon(1e-12));
          const ExceptionTest t = exception_test(e.n, e.exceptions, c);
          CHECK(r.test.z == t.z);
          CHECK(r.test.understates_risk == t.understates_risk);
          pooled[{m, c}].first += e.n;
          pooled[{m, c}].second += e.exceptions;
        }
      }
    }
    std::size_t p = 0;
    for (const VarMethod m : {VarMethod::Historical, VarMethod::Parametric}) {
      for (const double c : kVarLevels) {
        const PooledExceptionRow& r = rep.pooled[p++];
        CHECK(r.method == m);
        CHECK(r.confidence == c);
        CHECK(r.test.n == pooled[{m, c}].first);
        CHECK(r.test.n == wf.net.size());   // los años reparten el periodo
        CHECK(r.test.exceptions == pooled[{m, c}].second);
      }
    }
  }
}

TEST_CASE("exception_report: rolling usa la ventana rolling, no la anchored") {
  const Fixture f = make_fixture();
  const std::vector<WalkForwardResult> wfs = run_costs(f, {10.0}, 2009, 2012, 3);
  const WalkForwardResult& wf = wfs.front();
  const Frame frame = make_frame(f.md, wf.sim);
  const ExceptionReport rep = exception_report(frame, "roll", "strat", f.runs, wf);
  REQUIRE(rep.by_year.size() == 4 * 4);
  std::size_t i = 0;
  for (const Step& step : wf.steps) {
    for (const VarMethod m : {VarMethod::Historical, VarMethod::Parametric}) {
      for (const double c : kVarLevels) {
        const ExpectedExceptions e = expected_exceptions(f.md, f.schedule, wf, step, m, c);
        CHECK(rep.by_year[i].var == doctest::Approx(e.var).epsilon(1e-12));
        CHECK(rep.by_year[i].test.exceptions == e.exceptions);
        ++i;
      }
    }
  }
}

TEST_CASE("exception_report: no mira al futuro") {
  CalendarMarketSpec spec;
  const Fixture a = make_fixture(spec);
  const WalkForwardResult wa = run_costs(a, {10.0}, 2008, 2012).front();
  const ExceptionReport ra = exception_report(make_frame(a.md, wa.sim), "s", "a", a.runs, wa);

  // Se revuelven los precios posteriores al último día de 2010: los años 2008 a 2010 no pueden cambiar.
  Fixture b;
  b.md = make_calendar_market(spec);
  scramble_after(b.md, last_day_of_year(b.md, 2010), 99);
  b.schedule = build_schedule(b.md);
  b.runs = simulate_grid(b.md, b.schedule, full_grid());
  const WalkForwardResult wb = run_costs(b, {10.0}, 2008, 2012).front();
  const ExceptionReport rb = exception_report(make_frame(b.md, wb.sim), "s", "a", b.runs, wb);

  REQUIRE(ra.by_year.size() == rb.by_year.size());
  bool later_changed = false;
  for (std::size_t i = 0; i < ra.by_year.size(); ++i) {
    if (ra.by_year[i].year <= 2010) {
      CHECK(ra.by_year[i].var == rb.by_year[i].var);
      CHECK(ra.by_year[i].test.exceptions == rb.by_year[i].test.exceptions);
      CHECK(ra.by_year[i].test.n == rb.by_year[i].test.n);
    } else if (ra.by_year[i].var != rb.by_year[i].var) {
      later_changed = true;
    }
  }
  CHECK(later_changed);   // el revuelto sí se nota después, así que la comparación es significativa
}

TEST_CASE("exception_report: entradas incorrectas") {
  const Fixture f = make_fixture();
  WalkForwardResult wf = run_costs(f, {10.0}, 2008, 2010).front();
  const Frame frame = make_frame(f.md, wf.sim);
  SUBCASE("serie de otro tamaño") {
    WalkForwardResult bad = wf;
    bad.net.pop_back();
    CHECK_THROWS_AS(exception_report(frame, "s", "a", f.runs, bad), std::invalid_argument);
  }
  SUBCASE("sin pasos") {
    WalkForwardResult bad = wf;
    bad.steps.clear();
    CHECK_THROWS_AS(exception_report(frame, "s", "a", f.runs, bad), std::invalid_argument);
  }
  SUBCASE("índice de rejilla inexistente") {
    WalkForwardResult bad = wf;
    bad.steps[0].grid_index = f.runs.size();
    CHECK_THROWS_AS(exception_report(frame, "s", "a", f.runs, bad), std::invalid_argument);
  }
}

// =========================================================================== el informe

TEST_CASE("add_strategy y add_references: estructura y coherencia entre carteras") {
  const Fixture f = make_fixture();
  const std::vector<double> costs = {0.0, 5.0, 10.0, 20.0, 50.0};
  const std::vector<WalkForwardResult> wfs = run_costs(f, costs, 2008, 2012);

  Report report;
  add_strategy(report, f.md, f.schedule, "main", "Crossover", f.runs, wfs);
  add_references(report, f.md, f.schedule, "main", 2008, 2012, costs);

  const auto rows_of = [&](const std::string& arm, double cost, const std::string& scope) {
    std::vector<const MetricRow*> out;
    for (const MetricRow& r : report.metrics) {
      if (r.arm == arm && r.cost_bp == cost && r.scope == scope) out.push_back(&r);
    }
    return out;
  };

  const int first = first_day_of_year(f.md, 2008);
  const int last = last_day_of_year(f.md, 2012);
  const std::size_t n = static_cast<std::size_t>(last - first) + 1;

  SUBCASE("las tres carteras comparten periodo y la fila completa de la estrategia sale de su curva") {
    for (const double c : costs) {
      const std::vector<const MetricRow*> s = rows_of("Crossover", c, "full");
      const std::vector<const MetricRow*> k = rows_of("Control", c, "full");
      REQUIRE(s.size() == 1);
      REQUIRE(k.size() == 1);
      CHECK(s[0]->first_day == first);
      CHECK(s[0]->last_day == last);
      CHECK(k[0]->first_day == first);
      CHECK(k[0]->last_day == last);
      CHECK(s[0]->n == n);
    }
    const std::vector<const MetricRow*> spy = rows_of("SPY", 0.0, "full");
    REQUIRE(spy.size() == 1);
    CHECK(spy[0]->first_day == first);
    CHECK(spy[0]->last_day == last);
    CHECK(rows_of("SPY", 10.0, "full").empty());   // SPY no paga costes: solo existe a coste cero
    for (std::size_t i = 0; i < costs.size(); ++i) {
      const MetricRow* s = rows_of("Crossover", costs[i], "full")[0];
      REQUIRE(s->metrics.has_value());
      CHECK(s->metrics->cagr == doctest::Approx(manual_cagr(wfs[i].net)).epsilon(1e-12));
    }
  }
  SUBCASE("el control sale de su propia simulación y el SPY de los precios") {
    const SimResult control = simulate_control(f.md, f.schedule, 2008, 2012);
    for (const double c : costs) {
      const MetricRow* k = rows_of("Control", c, "full")[0];
      REQUIRE(k->metrics.has_value());
      CHECK(k->metrics->cagr == doctest::Approx(manual_cagr(net_returns(control, c))).epsilon(1e-12));
    }
    const MetricRow* spy = rows_of("SPY", 0.0, "full")[0];
    REQUIRE(spy->metrics.has_value());
    CHECK(spy->metrics->cagr ==
          doctest::Approx(std::pow(f.md.spy_price[static_cast<std::size_t>(last)] / f.md.spy_price[static_cast<std::size_t>(first)],
                                   252.0 / static_cast<double>(n)) - 1.0)
              .epsilon(1e-12));
  }
  SUBCASE("más coste nunca sube la rentabilidad del control, que tiene parámetros fijos") {
    // En la estrategia con walk-forward no está garantizado: cada nivel de coste vuelve a elegir.
    for (const char* arm : {"Control"}) {
      double previous = std::numeric_limits<double>::infinity();
      for (const double c : costs) {
        const double cagr = rows_of(arm, c, "full")[0]->metrics->cagr;
        CHECK(cagr <= previous);
        previous = cagr;
      }
    }
  }
  SUBCASE("hay VaR de las tres carteras y excepciones y parámetros solo de la estrategia") {
    std::set<std::string> arms;
    for (const VarRow& v : report.var) arms.insert(v.arm);
    CHECK(arms == std::set<std::string>{"Control", "Crossover", "SPY"});
    CHECK(report.var.size() == (costs.size() * 2 + 1) * 4);
    CHECK(report.exceptions.size() == costs.size() * 5 * 4);
    CHECK(report.pooled_exceptions.size() == costs.size() * 4);
    CHECK(report.choices.size() == costs.size() * 5);
    for (const ExceptionRow& e : report.exceptions) CHECK(e.arm == "Crossover");
    for (const ChoiceRow& c : report.choices) CHECK(c.arm == "Crossover");
  }
  SUBCASE("los parámetros elegidos son los del walk-forward de ese coste") {
    std::size_t i = 0;
    for (const WalkForwardResult& wf : wfs) {
      for (const Step& s : wf.steps) {
        const ChoiceRow& c = report.choices[i++];
        CHECK(c.cost_bp == wf.options.cost_bp);
        CHECK(c.step.year == s.year);
        CHECK(c.step.grid_index == s.grid_index);
        CHECK(c.step.params == s.params);
      }
    }
  }
  SUBCASE("umbrales de coste: cuatro, recalculados a mano con las curvas") {
    REQUIRE(report.breakevens.size() == 4);
    const SimResult control = simulate_control(f.md, f.schedule, 2008, 2012);
    const Frame frame = make_frame(f.md, control);
    const double spy_cagr = manual_cagr(frame.bench.spy);
    const double spy_sharpe = sharpe_ratio(frame.bench.spy, frame.bench.risk_free, 0, n);
    std::vector<double> d_cagr_spy, d_sh_spy, d_cagr_ctl, d_sh_ctl;
    for (std::size_t i = 0; i < costs.size(); ++i) {
      const std::vector<double> ctl = net_returns(control, costs[i]);
      d_cagr_spy.push_back(manual_cagr(wfs[i].net) - spy_cagr);
      d_sh_spy.push_back(sharpe_ratio(wfs[i].net, frame.bench.risk_free, 0, n) - spy_sharpe);
      d_cagr_ctl.push_back(manual_cagr(wfs[i].net) - manual_cagr(ctl));
      d_sh_ctl.push_back(sharpe_ratio(wfs[i].net, frame.bench.risk_free, 0, n) - sharpe_ratio(ctl, frame.bench.risk_free, 0, n));
    }
    const std::vector<double>* diffs[] = {&d_cagr_spy, &d_sh_spy, &d_cagr_ctl, &d_sh_ctl};
    const char* versus[] = {"SPY", "SPY", "Control", "Control"};
    const char* measure[] = {"cagr", "sharpe", "cagr", "sharpe"};
    for (std::size_t i = 0; i < 4; ++i) {
      const BreakevenRow& b = report.breakevens[i];
      CHECK(b.scenario == "main");
      CHECK(b.arm == "Crossover");
      CHECK(b.versus == versus[i]);
      CHECK(b.measure == measure[i]);
      const Breakeven expected = breakeven_cost(costs, *diffs[i]);
      CHECK(b.breakeven.status == expected.status);
      CHECK(b.breakeven.cost_bp == doctest::Approx(expected.cost_bp).epsilon(1e-9));
    }
  }
}

TEST_CASE("add_strategy: un solo coste no calcula umbrales, y las entradas se validan") {
  const Fixture f = make_fixture();
  const std::vector<WalkForwardResult> one = run_costs(f, {10.0}, 2008, 2010);
  Report report;
  add_strategy(report, f.md, f.schedule, "s", "a", f.runs, one);
  CHECK(report.breakevens.empty());
  CHECK_FALSE(report.metrics.empty());

  Report r2;
  CHECK_THROWS_AS(add_strategy(r2, f.md, f.schedule, "s", "a", f.runs, {}), std::invalid_argument);
  std::vector<WalkForwardResult> wrong_order = run_costs(f, {10.0, 0.0}, 2008, 2010);
  CHECK_THROWS_AS(add_strategy(r2, f.md, f.schedule, "s", "a", f.runs, wrong_order), std::invalid_argument);
  std::vector<WalkForwardResult> repeated = run_costs(f, {10.0, 10.0}, 2008, 2010);
  CHECK_THROWS_AS(add_strategy(r2, f.md, f.schedule, "s", "a", f.runs, repeated), std::invalid_argument);
  std::vector<WalkForwardResult> mixed = run_costs(f, {0.0}, 2008, 2010);
  const std::vector<WalkForwardResult> other_end = run_costs(f, {10.0}, 2008, 2011);
  mixed.push_back(other_end.front());
  CHECK_THROWS_AS(add_strategy(r2, f.md, f.schedule, "s", "a", f.runs, mixed), std::invalid_argument);
  std::vector<WalkForwardResult> mixed_window = run_costs(f, {0.0}, 2009, 2011);
  const std::vector<WalkForwardResult> rolling = run_costs(f, {10.0}, 2009, 2011, 3);
  mixed_window.push_back(rolling.front());
  CHECK_THROWS_AS(add_strategy(r2, f.md, f.schedule, "s", "a", f.runs, mixed_window), std::invalid_argument);
  CHECK(r2.metrics.empty());   // las validaciones saltan antes de añadir nada
}

TEST_CASE("add_strategy: el rolling empieza en su primer año fuera de muestra") {
  const Fixture f = make_fixture();
  const std::vector<WalkForwardResult> wfs = run_costs(f, {0.0, 10.0}, 2009, 2012, 3);
  Report report;
  add_strategy(report, f.md, f.schedule, "rolling", "MOM", f.runs, wfs);
  for (const MetricRow& r : report.metrics) {
    if (r.scope == "full") {
      CHECK(r.first_day == first_day_of_year(f.md, 2009));
      CHECK(r.last_day == last_day_of_year(f.md, 2012));
    }
  }
  CHECK(report.choices.size() == 2 * 4);
}

TEST_CASE("add_grid_sweep: cada combinación con parámetros fijos, contra una simulación nueva") {
  const Fixture f = make_fixture();
  const std::vector<double> costs = {0.0, 10.0};
  Report report;
  add_grid_sweep(report, f.md, f.schedule, "sweep", f.runs, 2008, 2012, costs);
  REQUIRE(report.metrics.size() == f.runs.size() * costs.size());

  // primera decisión: la que se toma el último día de 2007
  std::size_t first_decision = f.schedule.decisions.size();
  for (std::size_t i = 0; i < f.schedule.decisions.size(); ++i) {
    if (f.schedule.decisions[i].decision_day == last_day_of_year(f.md, 2007)) first_decision = i;
  }
  REQUIRE(first_decision < f.schedule.decisions.size());

  std::size_t i = 0;
  for (const GridRun& run : f.runs) {
    const SimResult sim = simulate(f.md, f.schedule, make_plan(f.md, f.schedule, run.params), first_decision,
                                   last_day_of_year(f.md, 2012));
    const Benchmarks bm = benchmarks_for(f.md, sim);
    for (const double c : costs) {
      const MetricRow& r = report.metrics[i++];
      const std::vector<double> net = net_returns(sim, c);
      CHECK(r.arm == label(run.params));
      CHECK(r.scope == "full");
      CHECK(r.scenario == "sweep");
      CHECK(r.cost_bp == c);
      CHECK(r.first_day == sim.first_day);
      CHECK(r.last_day == sim.last_day);
      REQUIRE(r.metrics.has_value());
      CHECK(r.metrics->sharpe == sharpe_ratio(net, bm.risk_free, 0, net.size()));
      CHECK(r.metrics->cagr == doctest::Approx(manual_cagr(net)).epsilon(1e-12));
    }
  }
}

TEST_CASE("add_grid_sweep: con un solo año fuera de muestra coincide con el walk-forward de ese año") {
  const Fixture f = make_fixture();
  const WalkForwardResult wf = run_costs(f, {10.0}, 2008, 2008).front();
  Report report;
  add_grid_sweep(report, f.md, f.schedule, "sweep", f.runs, 2008, 2008, {10.0});
  const MetricRow& row = report.metrics[wf.steps[0].grid_index];
  CHECK(row.arm == label(wf.steps[0].params));
  const Frame frame = make_frame(f.md, wf.sim);
  const MetricRow chain = full_row(frame, "sweep", row.arm, 10.0, wf.net);
  REQUIRE(row.metrics.has_value());
  CHECK(row.metrics->cagr == chain.metrics->cagr);
  CHECK(row.metrics->sharpe == chain.metrics->sharpe);
  CHECK(row.metrics->drawdown.depth == chain.metrics->drawdown.depth);
}

TEST_CASE("add_grid_sweep: año final inexistente") {
  const Fixture f = make_fixture();
  Report report;
  CHECK_THROWS_AS(add_grid_sweep(report, f.md, f.schedule, "s", f.runs, 2008, 2030, {0.0}), std::invalid_argument);
}

// ================================================================================ CSV

TEST_CASE("CSV: campos, números y fechas") {
  CHECK(csv_field("abc") == "abc");
  CHECK(csv_field("a,b") == "\"a,b\"");
  CHECK(csv_field("di \"hola\"") == "\"di \"\"hola\"\"\"");
  CHECK(csv_field("a\nb") == "\"a\nb\"");
  CHECK(csv_field("") == "");
  CHECK(csv_number(kNan).empty());
  CHECK(csv_number(std::numeric_limits<double>::infinity()) == "inf");
  CHECK(csv_number(-std::numeric_limits<double>::infinity()) == "-inf");
  CHECK(csv_number(0.0) == "0");
  CHECK(csv_number(10.0) == "10");
  for (const double v : {0.1, 0.1 + 0.2, -1.0 / 3.0, 1e-300, 123456789.123456789, -0.55555555555555558}) {
    CHECK(std::strtod(csv_number(v).c_str(), nullptr) == v);   // ida y vuelta exacta
  }
  CHECK(iso_date(20080102) == "2008-01-02");
  CHECK(iso_date(20241231) == "2024-12-31");
  CHECK(iso_date(-1) == "");
}

TEST_CASE("metrics_csv: columnas coherentes, números exactos, vacíos y comillas") {
  const MarketData md = market_with_known_bears();
  const SimResult sim = blank_sim(350, 949);
  const Frame frame = make_frame(md, sim);
  std::vector<double> net(frame.n_days());
  for (std::size_t k = 0; k < net.size(); ++k) net[k] = 0.0003 + 0.01 * std::sin(0.7 * static_cast<double>(k));
  std::vector<MetricRow> rows = metric_rows(frame, "main, 2008", "ma\"x", 10.0, net);
  rows.push_back(range_row(frame, "main", "short", 0.0, "year", "x", net, 0, 2));   // sin métricas
  rows.push_back(full_row(frame, "main", "flat", 0.0, frame.bench.risk_free));   // exceso exactamente 0: Sharpe indefinido

  const std::string text = metrics_csv(md, rows);
  const std::vector<std::vector<std::string>> table = parse_csv(text);
  REQUIRE(table.size() == rows.size() + 1);
  const std::size_t width = table[0].size();
  CHECK(width == 24);
  for (const auto& line : table) CHECK(line.size() == width);

  const auto column = [&](const std::string& name) {
    for (std::size_t i = 0; i < width; ++i) {
      if (table[0][i] == name) return i;
    }
    FAIL("falta la columna " << name);
    return std::size_t{0};
  };

  // primera fila de datos: la completa
  const std::vector<std::string>& r0 = table[1];
  CHECK(r0[column("scenario")] == "main, 2008");
  CHECK(r0[column("arm")] == "ma\"x");
  CHECK(r0[column("scope")] == "full");
  CHECK(r0[column("first_date")] == iso_date(md.date[350]));
  CHECK(r0[column("last_date")] == iso_date(md.date[949]));
  CHECK(r0[column("n")] == "600");
  CHECK(r0[column("clipped")] == "0");
  REQUIRE(rows[0].metrics.has_value());
  const Metrics& m = *rows[0].metrics;
  CHECK(std::strtod(r0[column("cagr")].c_str(), nullptr) == m.cagr);
  CHECK(std::strtod(r0[column("volatility")].c_str(), nullptr) == m.volatility);
  CHECK(std::strtod(r0[column("sharpe")].c_str(), nullptr) == m.sharpe);
  CHECK(std::strtod(r0[column("alpha")].c_str(), nullptr) == m.capm.alpha);
  CHECK(std::strtod(r0[column("alpha_t")].c_str(), nullptr) == m.capm.alpha_t);
  CHECK(std::strtod(r0[column("beta")].c_str(), nullptr) == m.capm.beta);
  CHECK(std::strtod(r0[column("beta_t")].c_str(), nullptr) == m.capm.beta_t);
  CHECK(std::strtod(r0[column("r2")].c_str(), nullptr) == m.capm.r2);
  CHECK(std::stoi(r0[column("nw_lags")]) == m.capm.lags);
  CHECK(std::strtod(r0[column("tracking_error")].c_str(), nullptr) == m.tracking_error);
  CHECK(std::strtod(r0[column("information_ratio")].c_str(), nullptr) == m.information_ratio);
  CHECK(std::strtod(r0[column("max_drawdown")].c_str(), nullptr) == m.drawdown.depth);
  CHECK(r0[column("dd_peak_date")] == iso_date(md.date[static_cast<std::size_t>(rows[0].dd_peak_day)]));
  CHECK(r0[column("dd_trough_date")] == iso_date(md.date[static_cast<std::size_t>(rows[0].dd_trough_day)]));

  // una fila de tramo recortado lleva clipped = 1
  bool saw_clipped = false;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    CHECK((table[i + 1][column("clipped")] == "1") == rows[i].clipped);
    saw_clipped = saw_clipped || rows[i].clipped;
  }
  CHECK(saw_clipped);

  // sin métricas: celdas vacías, n y fechas presentes
  const std::vector<std::string>& short_row = table[table.size() - 2];
  CHECK(short_row[column("arm")] == "short");
  CHECK(short_row[column("n")] == "2");
  CHECK(short_row[column("cagr")].empty());
  CHECK(short_row[column("max_drawdown")].empty());
  CHECK(short_row[column("dd_peak_date")].empty());
  CHECK(short_row[column("first_date")] == iso_date(md.date[350]));

  // Sharpe indefinido (exceso constante): celda vacía, no "nan"
  const std::vector<std::string>& flat = table.back();
  CHECK(flat[column("sharpe")].empty());
  const std::string body = text.substr(text.find('\n'));   // sin la cabecera, que contiene "information"
  CHECK(body.find("nan") == std::string::npos);
  CHECK(body.find("inf") == std::string::npos);
  // los agregados no llevan fechas
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].scope == "bull_all" || rows[i].scope == "bear_all") {
      CHECK(table[i + 1][column("first_date")].empty());
      CHECK(table[i + 1][column("dd_peak_date")].empty());
    }
  }
}

TEST_CASE("var, excepciones, elecciones y umbrales: CSV con las columnas de su cabecera") {
  const Fixture f = make_fixture();
  const std::vector<double> costs = {0.0, 10.0, 50.0};
  Report report;
  add_strategy(report, f.md, f.schedule, "main", "MOM", f.runs, run_costs(f, costs, 2008, 2012));
  add_references(report, f.md, f.schedule, "main", 2008, 2012, costs);

  const auto check_width = [](const std::string& text, std::size_t rows, std::size_t width) {
    const std::vector<std::vector<std::string>> t = parse_csv(text);
    REQUIRE(t.size() == rows + 1);
    CHECK(t[0].size() == width);
    for (const auto& line : t) CHECK(line.size() == width);
    return t;
  };

  const auto var = check_width(var_csv(report.var), report.var.size(), 6);
  CHECK(var[1][3] == "historical");
  CHECK(std::strtod(var[1][5].c_str(), nullptr) == report.var[0].var);

  const auto ex = check_width(exceptions_csv(report.exceptions), report.exceptions.size(), 12);
  CHECK(std::stoi(ex[1][3]) == report.exceptions[0].year);
  CHECK(std::stoul(ex[1][8]) == report.exceptions[0].test.exceptions);
  CHECK(ex[1][11] == (report.exceptions[0].test.understates_risk ? "1" : "0"));

  const auto pooled = check_width(pooled_exceptions_csv(report.pooled_exceptions), report.pooled_exceptions.size(), 10);
  CHECK(std::stoul(pooled[1][5]) == report.pooled_exceptions[0].test.n);

  const auto ch = check_width(choices_csv(f.md, report.choices), report.choices.size(), 18);
  for (std::size_t i = 0; i < report.choices.size(); ++i) {
    const Step& s = report.choices[i].step;
    CHECK(ch[i + 1][3] == std::to_string(s.year));
    CHECK(ch[i + 1][4] == (s.params.family == Family::Crossover ? "crossover" : "momentum"));
    CHECK(ch[i + 1][10] == label(s.params));
    CHECK(ch[i + 1][12] == iso_date(f.md.date[static_cast<std::size_t>(s.window_first_day)]));
    CHECK(ch[i + 1][13] == iso_date(f.md.date[static_cast<std::size_t>(s.window_last_day)]));
    CHECK(ch[i + 1][17] == (s.by_mean ? "1" : "0"));
    CHECK(std::strtod(ch[i + 1][14].c_str(), nullptr) == doctest::Approx(s.in_sample_sharpe));
  }

  const auto be = check_width(breakevens_csv(report.breakevens), report.breakevens.size(), 6);
  REQUIRE(report.breakevens.size() == 4);
  for (std::size_t i = 0; i < 4; ++i) {
    const BreakevenRow& b = report.breakevens[i];
    const char* names[] = {"crosses", "always_above", "always_below", "undefined"};
    CHECK(be[i + 1][4] == names[static_cast<int>(b.breakeven.status)]);
    if (b.breakeven.status != BreakevenStatus::Undefined) {
      CHECK(std::strtod(be[i + 1][5].c_str(), nullptr) == b.breakeven.cost_bp);
    }
  }

  // curvas: una por estrategia y coste, una por coste del control y una de SPY
  REQUIRE(report.curves.size() == 3 + 3 + 1);
  std::size_t total = 0;
  for (const CurveRow& c : report.curves) total += c.net.size();
  const auto cv = check_width(curves_csv(f.md, report.curves), total, 5);
  CHECK(cv[0][3] == "date");
  CHECK(cv[0][4] == "net_return");
  std::size_t at = 1;
  for (const CurveRow& c : report.curves) {
    CHECK(cv[at][0] == c.scenario);
    CHECK(cv[at][1] == c.arm);
    CHECK(std::strtod(cv[at][2].c_str(), nullptr) == c.cost_bp);
    CHECK(cv[at][3] == iso_date(f.md.date[static_cast<std::size_t>(c.first_day)]));
    CHECK(cv[at + c.net.size() - 1][3] == iso_date(f.md.date[static_cast<std::size_t>(c.first_day) + c.net.size() - 1]));
    for (std::size_t k = 0; k < c.net.size(); ++k) {
      CHECK(std::strtod(cv[at + k][4].c_str(), nullptr) == c.net[k]);   // 17 cifras: ida y vuelta exacta
    }
    at += c.net.size();
  }
  // las curvas son las mismas series que usan las métricas
  const std::vector<WalkForwardResult> wfs = run_costs(f, costs, 2008, 2012);
  for (std::size_t i = 0; i < costs.size(); ++i) {
    CHECK(report.curves[i].arm == "MOM");
    CHECK(report.curves[i].cost_bp == costs[i]);
    CHECK(report.curves[i].net == wfs[i].net);
    CHECK(report.curves[3 + i].arm == "Control");
  }
  // todas arrancan el primer día fuera de muestra, calculado aparte, y el control y SPY son sus series
  const int first_oos = first_day_of_year(f.md, 2008);
  const SimResult control = simulate_control(f.md, f.schedule, 2008, 2012);
  for (const CurveRow& c : report.curves) {
    CHECK(c.first_day == first_oos);
    CHECK(c.net.size() == static_cast<std::size_t>(last_day_of_year(f.md, 2012) - first_oos) + 1);
  }
  for (std::size_t i = 0; i < costs.size(); ++i) CHECK(report.curves[3 + i].net == net_returns(control, costs[i]));
  CHECK(report.curves.back().net == make_frame(f.md, control).bench.spy);
  CHECK(report.curves.back().arm == "SPY");
  CHECK(report.curves.back().cost_bp == 0.0);
  CHECK(report.curves.back().net.size() == report.curves.front().net.size());

  // un umbral indefinido deja la celda vacía
  const std::string undefined = breakevens_csv({BreakevenRow{"s", "a", "SPY", "cagr", Breakeven{}}});
  CHECK(parse_csv(undefined)[1][5].empty());
  CHECK(parse_csv(undefined)[1][4] == "undefined");
}

// ======================================================================= datos reales

TEST_CASE("report con datos reales: regímenes de SPY en el periodo fuera de muestra") {
  const auto dir = real_data_dir();
  if (!dir) return;
  const MarketData md = load_market_data(dir->string());
  const Schedule schedule = build_schedule(md);
  const int first = first_day_of_year(md, 2008);
  const int last = last_day_of_year(md, 2024);
  const std::vector<Segment> s = regime_segments(md, first, last);

  // Tres mercados bajistas de SPY (2007 a 2009, 2020 y 2022) con bajos y fechas de los datos reales.
  REQUIRE(s.size() == 6);   // bajista, alcista, bajista, alcista, bajista, alcista
  const Regime expect[] = {Regime::Bear, Regime::Bull, Regime::Bear, Regime::Bull, Regime::Bear, Regime::Bull};
  CHECK(s[0].regime == Regime::Bear);
  CHECK(s[0].clipped);   // el episodio empieza en 2007
  CHECK(md.date[static_cast<std::size_t>(s[0].peak_day)] == 20071009);
  CHECK(md.date[static_cast<std::size_t>(s[0].first_day)] == md.date[static_cast<std::size_t>(first)]);
  CHECK(md.date[static_cast<std::size_t>(s[0].trough_day)] == 20090309);
  CHECK(md.date[static_cast<std::size_t>(s[2].peak_day)] == 20200219);
  CHECK(md.date[static_cast<std::size_t>(s[2].trough_day)] == 20200323);
  CHECK(md.date[static_cast<std::size_t>(s[4].peak_day)] == 20220103);
  CHECK(md.date[static_cast<std::size_t>(s[4].trough_day)] == 20221012);
  for (std::size_t i = 1; i < 6; ++i) CHECK(s[i].regime == expect[i]);
  CHECK(s[2].clipped == false);
  CHECK(s[4].clipped == false);
  CHECK(s.back().regime == Regime::Bull);
  CHECK(s.back().last_day == last);
  (void)schedule;
}

TEST_CASE("report con datos reales: informe completo coherente") {
  const auto dir = real_data_dir();
  if (!dir) return;
  const MarketData md = load_market_data(dir->string());
  const Schedule schedule = build_schedule(md);
  const std::vector<GridRun> runs = simulate_grid(md, schedule, crossover_grid());
  const std::vector<double> costs(kCostLevelsBp.begin(), kCostLevelsBp.end());

  std::vector<WalkForwardResult> wfs;
  for (const double c : costs) {
    WalkForwardOptions o;
    o.cost_bp = c;
    wfs.push_back(walk_forward(md, schedule, runs, o));
  }
  Report report;
  add_strategy(report, md, schedule, "main", "Crossover", runs, wfs);
  add_references(report, md, schedule, "main", kFirstOosYear, kLastOosYear, costs);

  const std::size_t n = wfs.front().net.size();
  CHECK(report.choices.size() == costs.size() * 17);
  CHECK(report.breakevens.size() == 4);
  for (const PooledExceptionRow& p : report.pooled_exceptions) {
    CHECK(p.test.n == n);
    CHECK(p.test.expected == doctest::Approx(static_cast<double>(n) * (1.0 - p.confidence)).epsilon(1e-12));
  }

  // los 17 años y los seis tramos (tres bajistas y tres alcistas) de la estrategia a 10 pb
  for (const MetricRow& r : report.metrics) {
    if (r.scope == "full") CHECK(r.n == n);
  }
  std::size_t years = 0, bears = 0, bulls = 0;
  for (const MetricRow& r : report.metrics) {
    if (r.arm != "Crossover" || r.cost_bp != 10.0) continue;
    years += r.scope == "year" ? 1 : 0;
    bears += r.scope == "bear" ? 1 : 0;
    bulls += r.scope == "bull" ? 1 : 0;
  }
  CHECK(years == 17);
  CHECK(bears == 3);
  CHECK(bulls == 3);

  // SPY: el CAGR sale de los precios de los datos reales
  const int first = first_day_of_year(md, 2008);
  const int last = last_day_of_year(md, 2024);
  for (const MetricRow& r : report.metrics) {
    if (r.arm == "SPY" && r.scope == "full") {
      REQUIRE(r.metrics.has_value());
      CHECK(r.metrics->cagr == doctest::Approx(std::pow(md.spy_price[static_cast<std::size_t>(last)] /
                                                            md.spy_price[static_cast<std::size_t>(first)],
                                                        252.0 / static_cast<double>(n)) - 1.0)
                                    .epsilon(1e-12));
    }
  }
}

TEST_CASE("CSV: todas las columnas de excepciones, elecciones y umbrales, con valores a mano") {
  const MarketData md = market_with_known_bears();

  ExceptionRow e;
  e.scenario = "main";
  e.arm = "MA";
  e.cost_bp = 10.0;
  e.year = 2013;
  e.method = VarMethod::Parametric;
  e.confidence = 0.99;
  e.var = 0.0321;
  e.test = exception_test(250, 5, 0.99);   // esperadas 2,5, z > 0
  const auto ex = parse_csv(exceptions_csv({e}));
  REQUIRE(ex.size() == 2);
  const std::vector<std::string>& r = ex[1];
  REQUIRE(r.size() == 12);
  CHECK(r[0] == "main");
  CHECK(r[1] == "MA");
  CHECK(std::strtod(r[2].c_str(), nullptr) == 10.0);
  CHECK(r[3] == "2013");
  CHECK(r[4] == "parametric");
  CHECK(std::strtod(r[5].c_str(), nullptr) == 0.99);
  CHECK(std::strtod(r[6].c_str(), nullptr) == 0.0321);
  CHECK(r[7] == "250");
  CHECK(r[8] == "5");
  CHECK(std::strtod(r[9].c_str(), nullptr) == e.test.expected);
  CHECK(std::strtod(r[10].c_str(), nullptr) == e.test.z);
  CHECK(r[11] == "0");
  CHECK(e.test.expected != e.test.z);

  PooledExceptionRow p;
  p.scenario = "main";
  p.arm = "MA";
  p.cost_bp = 5.0;
  p.method = VarMethod::Historical;
  p.confidence = 0.95;
  p.test = exception_test(4000, 260, 0.95);   // z grande, infravalora
  const auto pc = parse_csv(pooled_exceptions_csv({p}));
  REQUIRE(pc[1].size() == 10);
  CHECK(pc[1][3] == "historical");
  CHECK(pc[1][5] == "4000");
  CHECK(pc[1][6] == "260");
  CHECK(std::strtod(pc[1][7].c_str(), nullptr) == p.test.expected);
  CHECK(std::strtod(pc[1][8].c_str(), nullptr) == p.test.z);
  CHECK(pc[1][9] == "1");

  ChoiceRow cross;
  cross.scenario = "main";
  cross.arm = "MA";
  cross.cost_bp = 10.0;
  cross.step.year = 2009;
  cross.step.params = make_crossover(20, 100);
  cross.step.grid_index = 4;
  cross.step.window_first_day = 300;
  cross.step.window_last_day = 900;
  cross.step.in_sample_sharpe = 0.75;
  cross.step.in_sample_mean = 0.0004;
  cross.step.in_sample_turnover = 12.5;
  cross.step.by_mean = true;
  ChoiceRow mom = cross;
  mom.step.year = 2010;
  mom.step.params = Params{Family::Momentum, 0, 0, 9, 3, true};
  mom.step.by_mean = false;
  const auto ch = parse_csv(choices_csv(md, {cross, mom}));
  REQUIRE(ch.size() == 3);
  const std::vector<std::string> a = {"main", "MA", "10", "2009", "crossover", "20", "100", "0", "0", "0",
                                      label(cross.step.params), "4", iso_date(md.date[300]), iso_date(md.date[900])};
  for (std::size_t i = 0; i < a.size(); ++i) CHECK(ch[1][i] == a[i]);
  CHECK(std::strtod(ch[1][14].c_str(), nullptr) == 0.75);
  CHECK(std::strtod(ch[1][15].c_str(), nullptr) == 0.0004);
  CHECK(std::strtod(ch[1][16].c_str(), nullptr) == 12.5);
  CHECK(ch[1][17] == "1");
  CHECK(ch[2][3] == "2010");
  CHECK(ch[2][4] == "momentum");
  CHECK(ch[2][5] == "0");
  CHECK(ch[2][6] == "0");
  CHECK(ch[2][7] == "9");
  CHECK(ch[2][8] == "3");
  CHECK(ch[2][9] == "1");
  CHECK(ch[2][10] == "MOM(J=9,K=3,skip)");
  CHECK(ch[2][17] == "0");

  const auto be = parse_csv(breakevens_csv({
      BreakevenRow{"s", "a", "SPY", "cagr", Breakeven{BreakevenStatus::Crosses, 7.5}},
      BreakevenRow{"s", "a", "SPY", "sharpe", Breakeven{BreakevenStatus::AlwaysAbove, 50.0}},
      BreakevenRow{"s", "a", "Control", "cagr", Breakeven{BreakevenStatus::AlwaysBelow, 0.0}},
      BreakevenRow{"s", "a", "Control", "sharpe", Breakeven{BreakevenStatus::Undefined, 0.0}}}));
  REQUIRE(be.size() == 5);
  CHECK(be[1][4] == "crosses");
  CHECK(be[2][4] == "always_above");
  CHECK(be[3][4] == "always_below");
  CHECK(be[4][4] == "undefined");
  CHECK(be[1][2] == "SPY");
  CHECK(be[3][2] == "Control");
  CHECK(be[2][3] == "sharpe");
  CHECK(std::strtod(be[1][5].c_str(), nullptr) == 7.5);
  CHECK(std::strtod(be[2][5].c_str(), nullptr) == 50.0);
  CHECK(std::strtod(be[3][5].c_str(), nullptr) == 0.0);
  CHECK(be[4][5].empty());
}
