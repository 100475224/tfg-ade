#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "doctest.h"
#include "metrics.hpp"
#include "real_data.hpp"
#include "synthetic.hpp"

using namespace tfg;

namespace {

const double kNaNValue = std::numeric_limits<double>::quiet_NaN();

// Serie determinista idéntica a la del script de Python que generó los valores esperados
// (statsmodels y numpy): benchmark, tipo libre de riesgo y una cartera con residuo AR(1).
struct Fixture {
  std::vector<double> ret, bench, rf;
};

Fixture make_fixture(int n) {
  Fixture f;
  double e = 0.0;
  for (int t = 1; t <= n; ++t) {
    const double bt = 0.0003 + 0.01 * std::sin(0.31 * t) + 0.004 * std::cos(1.7 * t + 0.5);
    const double rft = 0.00005 + 0.00002 * std::sin(0.011 * t);
    e = 0.6 * e + 0.006 * std::sin(2.3 * t + 1) * std::cos(0.17 * t);
    f.bench.push_back(bt);
    f.rf.push_back(rft);
    f.ret.push_back(0.0002 + 0.8 * bt + e);
  }
  return f;
}

// Valores calculados con numpy y statsmodels (OLS con cov_type='HAC', maxlags = L,
// use_correction=False), que es la convención del diseño.
struct Expected {
  const char* name;
  std::size_t n;
  int lags;
  double cagr, vol, sharpe, alpha, alpha_t, beta, beta_t, r2, te, ir, dd_depth;
  int dd_peak, dd_trough, dd_recovery;
};

const Expected kExpected[] = {
  {"a", 300, 5, 0.11828981585296439, 0.1024230604650758, 0.9901835483695786,
   0.04247116671914626, 4.8228643492848535, 0.8004841595242463, 103.57970511832426, 0.8978382319183037,
   0.04070448541332417, 0.6824562023277118, -0.04997892111827429, 151, 161, 170},
  {"b", 780, 6, 0.13107803582100264, 0.10214229914390609, 1.1233150144811141,
   0.04832479755488234, 7.46733816791972, 0.800282328263676, 189.82890834100272, 0.8984176113973528,
   0.04054087622813633, 0.783182603807113, -0.05080800331736757, 477, 487, 495},
  {"c", 4280, 9, 0.11214535489831245, 0.10205441891251883, 0.9671632531682745,
   0.047521125688748354, 23.513108339143447, 0.7998968184542616, 556.2131636187477, 0.8981567735560051,
   0.040572412173151405, 0.8556865879910546, -0.051272634521150495, 1408, 1418, 1427}
};

// Compara con una tolerancia relativa de 1e-9 (absoluta si el valor es menor que 1).
void check_close(double got, double want) {
  CHECK(std::fabs(got - want) <= 1e-9 * std::max(1.0, std::fabs(want)));
}

}  // namespace

// ------------------------------------------------------------------ retardos

TEST_CASE("metrics: retardos de Newey-West, la regla del diseño") {
  CHECK(newey_west_lags(4280) == 9);   // el caso del diseño: unas 4.280 observaciones out-of-sample
  CHECK(newey_west_lags(100) == 4);    // 4 · 1^(2/9)
  CHECK(newey_west_lags(300) == 5);
  CHECK(newey_west_lags(780) == 6);
  CHECK(newey_west_lags(4781) == 9);   // el periodo completo
}

// ------------------------------------------------------------------- pérdida máxima

TEST_CASE("metrics: pérdida máxima de una curva a mano") {
  // máximo 1,2 (posición 3), mínimo 0,6 (posición 4), recupera en la posición 6 con 1,3
  std::vector<double> curve = {1.0, 1.1, 0.99, 1.2, 0.6, 0.9, 1.3};
  Drawdown dd = max_drawdown(curve);
  CHECK(dd.depth == doctest::Approx(-0.5));
  CHECK(dd.peak == 3);
  CHECK(dd.trough == 4);
  CHECK(dd.recovery == 6);

  std::vector<double> series = drawdown_series(curve);
  REQUIRE(series.size() == curve.size());
  CHECK(series[0] == 0.0);
  CHECK(series[1] == 0.0);
  CHECK(series[2] == doctest::Approx(0.99 / 1.1 - 1.0));
  CHECK(series[4] == doctest::Approx(-0.5));
  CHECK(series[6] == 0.0);
}

TEST_CASE("metrics: la pérdida máxima sin recuperación, sin caída y con empates") {
  Drawdown never = max_drawdown({1.0, 2.0, 1.0, 1.5});
  CHECK(never.depth == doctest::Approx(-0.5));
  CHECK(never.peak == 1);
  CHECK(never.trough == 2);
  CHECK(never.recovery == -1);   // no vuelve a 2,0

  Drawdown rising = max_drawdown({1.0, 1.1, 1.2});
  CHECK(rising.depth == 0.0);
  CHECK(rising.peak == 0);
  CHECK(rising.trough == 0);
  CHECK(rising.recovery == 0);

  // la curva empieza cayendo: el máximo es el primer punto
  Drawdown start = max_drawdown({1.0, 0.8, 0.9});
  CHECK(start.peak == 0);
  CHECK(start.trough == 1);
  CHECK(start.recovery == -1);

  // dos caídas iguales: gana la primera
  Drawdown tie = max_drawdown({1.0, 0.5, 1.0, 0.5});
  CHECK(tie.trough == 1);
  CHECK(tie.recovery == 2);   // vuelve a 1,0 exactamente: >= cuenta como recuperación

  CHECK_THROWS_AS(max_drawdown({}), std::invalid_argument);
  CHECK_THROWS_AS(max_drawdown({1.0, 0.0}), std::invalid_argument);
}

TEST_CASE("metrics: la curva de rentabilidades incluye el punto de partida") {
  std::vector<double> r = {0.1, -0.1, 0.5, 0.2};
  std::vector<double> curve = curve_from_returns(r, 1, 3);   // solo -0,1 y 0,5
  REQUIRE(curve.size() == 3);
  CHECK(curve[0] == 1.0);
  CHECK(curve[1] == doctest::Approx(0.9));
  CHECK(curve[2] == doctest::Approx(1.35));
  CHECK(curve_from_returns(r, 0, 4, 100.0).front() == 100.0);
  CHECK(curve_from_returns(r, 2, 2).size() == 1);
  CHECK_THROWS_AS(curve_from_returns(r, 3, 5), std::invalid_argument);
}

// --------------------------------------------------------------------- Sharpe a mano

TEST_CASE("metrics: Sharpe a mano, con y sin tipo libre de riesgo") {
  // exceso 0,01 y 0,03: media 0,02, desviación muestral 0,0141421
  std::vector<double> r = {0.01, 0.03};
  std::vector<double> zero = {0.0, 0.0};
  const double sd = std::sqrt(2.0) * 0.01;
  CHECK(sharpe_ratio(r, zero, 0, 2) == doctest::Approx(0.02 / sd * std::sqrt(252.0)));
  // con rf = 0,005 los excesos son 0,005 y 0,025: media 0,015 y la misma desviación
  std::vector<double> rf = {0.005, 0.005};
  CHECK(sharpe_ratio(r, rf, 0, 2) == doctest::Approx(0.015 / sd * std::sqrt(252.0)));
  // desviación nula: NaN
  CHECK(std::isnan(sharpe_ratio({0.01, 0.01, 0.01}, {0.0, 0.0, 0.0}, 0, 3)));
  // el rango recorta
  CHECK(sharpe_ratio({9.0, 0.01, 0.03, 9.0}, {0.0, 0.0, 0.0, 0.0}, 1, 3) == doctest::Approx(0.02 / sd * std::sqrt(252.0)));
  CHECK(mean_return({9.0, 0.01, 0.03, 9.0}, 1, 3) == doctest::Approx(0.02));
}

TEST_CASE("metrics: la regresión de un activo contra sí mismo y contra el doble") {
  Fixture f = make_fixture(300);
  // la cartera es el benchmark: alfa 0, beta 1, R² 1, tracking error 0
  Regression same = capm_regression(f.bench, f.bench, f.rf, 0, 300);
  CHECK(same.alpha == doctest::Approx(0.0).epsilon(1e-12));
  CHECK(same.beta == doctest::Approx(1.0));
  CHECK(same.r2 == doctest::Approx(1.0));
  CHECK(tracking_error(f.bench, f.bench, 0, 300) == 0.0);
  CHECK(std::isnan(information_ratio(f.bench, f.bench, 0, 300)));

  // y = rf + 2 (b - rf) + 0,001: beta 2 y alfa diario 0,001 exactos
  std::vector<double> doubled(300);
  for (std::size_t i = 0; i < 300; ++i) doubled[i] = f.rf[i] + 2.0 * (f.bench[i] - f.rf[i]) + 0.001;
  Regression two = capm_regression(doubled, f.bench, f.rf, 0, 300);
  CHECK(two.beta == doctest::Approx(2.0));
  CHECK(two.alpha == doctest::Approx(0.001 * 252.0));
  CHECK(two.r2 == doctest::Approx(1.0));
}

// ------------------------------------------------- contra statsmodels y numpy

TEST_CASE("metrics: coincide con statsmodels (HAC de Bartlett) y numpy") {
  Fixture all = make_fixture(5000);
  struct Range { std::size_t begin, end; };
  const Range ranges[] = {{0, 300}, {40, 820}, {0, 4280}};
  for (std::size_t c = 0; c < 3; ++c) {
    const Expected& e = kExpected[c];
    CAPTURE(e.name);
    Metrics m = compute_metrics(all.ret, all.bench, all.rf, ranges[c].begin, ranges[c].end);
    CHECK(m.n == e.n);
    CHECK(m.capm.lags == e.lags);
    check_close(m.cagr, e.cagr);
    check_close(m.volatility, e.vol);
    check_close(m.sharpe, e.sharpe);
    check_close(m.capm.alpha, e.alpha);
    check_close(m.capm.alpha_t, e.alpha_t);
    check_close(m.capm.beta, e.beta);
    check_close(m.capm.beta_t, e.beta_t);
    check_close(m.capm.r2, e.r2);
    check_close(m.tracking_error, e.te);
    check_close(m.information_ratio, e.ir);
    check_close(m.drawdown.depth, e.dd_depth);
    CHECK(m.drawdown.peak == e.dd_peak);
    CHECK(m.drawdown.trough == e.dd_trough);
    CHECK(m.drawdown.recovery == e.dd_recovery);
  }
}

TEST_CASE("metrics: calcular sobre un rango es lo mismo que sobre la serie recortada") {
  Fixture all = make_fixture(1000);
  Fixture cut;
  cut.ret.assign(all.ret.begin() + 100, all.ret.begin() + 700);
  cut.bench.assign(all.bench.begin() + 100, all.bench.begin() + 700);
  cut.rf.assign(all.rf.begin() + 100, all.rf.begin() + 700);
  Metrics a = compute_metrics(all.ret, all.bench, all.rf, 100, 700);
  Metrics b = compute_metrics(cut.ret, cut.bench, cut.rf, 0, 600);
  CHECK(a.cagr == b.cagr);
  CHECK(a.sharpe == b.sharpe);
  CHECK(a.capm.alpha == b.capm.alpha);
  CHECK(a.capm.alpha_t == b.capm.alpha_t);
  CHECK(a.tracking_error == b.tracking_error);
  CHECK(a.drawdown.depth == b.drawdown.depth);
  CHECK(a.drawdown.peak == b.drawdown.peak);
}

// ------------------------------------------------------------------------ errores

TEST_CASE("metrics: series incoherentes o con valores no finitos se rechazan") {
  Fixture f = make_fixture(50);
  std::vector<double> short_rf(f.rf.begin(), f.rf.end() - 1);
  CHECK_THROWS_AS(sharpe_ratio(f.ret, short_rf, 0, 50), std::invalid_argument);
  CHECK_THROWS_AS(capm_regression(f.ret, f.bench, short_rf, 0, 50), std::invalid_argument);
  CHECK_THROWS_AS(compute_metrics(f.ret, short_rf, f.rf, 0, 50), std::invalid_argument);
  CHECK_THROWS_AS(sharpe_ratio(f.ret, f.rf, 10, 5), std::invalid_argument);
  CHECK_THROWS_AS(sharpe_ratio(f.ret, f.rf, 0, 51), std::invalid_argument);
  CHECK_THROWS_AS(sharpe_ratio(f.ret, f.rf, 0, 1), std::invalid_argument);    // una observación
  CHECK_THROWS_AS(compute_metrics(f.ret, f.bench, f.rf, 0, 2), std::invalid_argument);
  CHECK_THROWS_AS(mean_return(f.ret, 3, 3), std::invalid_argument);
  std::vector<double> bad = f.ret;
  bad[20] = kNaNValue;
  CHECK_THROWS_AS(sharpe_ratio(bad, f.rf, 0, 50), std::invalid_argument);
  CHECK_NOTHROW(sharpe_ratio(bad, f.rf, 0, 20));          // el NaN queda fuera del rango
  CHECK_THROWS_AS(compute_metrics(bad, f.bench, f.rf, 0, 50), std::invalid_argument);
  CHECK_THROWS_AS(tracking_error(bad, f.bench, 0, 50), std::invalid_argument);
}

TEST_CASE("metrics: un benchmark que no se mueve da una regresión indefinida") {
  Fixture f = make_fixture(50);
  std::vector<double> flat = f.rf;   // exceso del mercado exactamente cero
  Regression r = capm_regression(f.ret, flat, f.rf, 0, 50);
  CHECK(std::isnan(r.beta));
  CHECK(std::isnan(r.alpha));
  CHECK(std::isnan(r.alpha_t));
}

// ------------------------------------------------------ alineación con la simulación

TEST_CASE("metrics: benchmark y tipo libre de riesgo valen 0 el primer día de la serie") {
  MarketData md = make_market(20, {"A"}, {0});
  for (std::size_t d = 1; d < 20; ++d) {
    md.spy_ret[d] = 0.001 * static_cast<double>(d);
    md.rf_daily[d] = 0.0001 * static_cast<double>(d);
  }
  Schedule s;
  s.decisions.push_back(make_monthly_decision(5));
  Plan plan = {Weights{{1.0}, 0.0}};
  SimResult r = simulate(md, s, plan, 0, 12);
  Benchmarks b = benchmarks_for(md, r);
  REQUIRE(b.spy.size() == r.n_days());
  CHECK(b.spy[0] == 0.0);
  CHECK(b.risk_free[0] == 0.0);
  for (std::size_t k = 1; k < r.n_days(); ++k) {
    const std::size_t day = static_cast<std::size_t>(r.day(k));
    CHECK(b.spy[k] == md.spy_ret[day]);
    CHECK(b.risk_free[k] == md.rf_daily[day]);
  }
  // y el primer día (el 6) no ve el rendimiento de SPY de ese día
  CHECK(md.spy_ret[6] != 0.0);
}

// ---------------------------------------------------------------------- datos reales

TEST_CASE("metrics: con datos reales, SPY contra sí mismo y su pérdida máxima") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const int last = static_cast<int>(md.n_days()) - 1;
  SimResult r = simulate(md, s, make_control_plan(md, s), 0, last);
  Benchmarks b = benchmarks_for(md, r);
  const std::size_t n = r.n_days();

  // la serie de SPY con su primer día a cero
  Metrics spy = compute_metrics(b.spy, b, 0, n);
  CHECK(spy.n == n);
  CHECK(spy.capm.lags == 9);
  CHECK(spy.capm.beta == doctest::Approx(1.0));
  CHECK(spy.capm.alpha == doctest::Approx(0.0).epsilon(1e-9));
  CHECK(spy.capm.r2 == doctest::Approx(1.0));
  CHECK(spy.tracking_error == 0.0);

  // el valor final de la curva de SPY es el cociente de sus precios entre el primer y el último día
  const double ratio = md.spy_price[static_cast<std::size_t>(last)] / md.spy_price[static_cast<std::size_t>(r.first_day)];
  std::vector<double> curve = curve_from_returns(b.spy, 0, n);
  CHECK(curve.back() == doctest::Approx(ratio).epsilon(1e-9));
  CHECK(spy.cagr == doctest::Approx(std::pow(ratio, 252.0 / static_cast<double>(n)) - 1.0).epsilon(1e-9));

  // La crisis de 2008: el máximo previo es el 9 de octubre de 2007 y el mínimo el 9 de marzo de 2009
  // (la posición j de la curva es el cierre del día first_day + j - 1)
  auto date_of = [&](int j) { return md.date[static_cast<std::size_t>(r.first_day + j - 1)]; };
  CHECK(date_of(spy.drawdown.peak) == 20071009);
  CHECK(date_of(spy.drawdown.trough) == 20090309);
  CHECK(spy.drawdown.depth < -0.50);
  CHECK(spy.drawdown.depth > -0.58);
  CHECK(spy.drawdown.recovery > spy.drawdown.trough);   // en los datos SPY recupera el máximo
}

TEST_CASE("metrics: con datos reales, todas las carteras tienen métricas coherentes y el coste las empeora") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const int last = static_cast<int>(md.n_days()) - 1;

  std::vector<std::pair<std::string, Plan>> plans;
  for (const Params& p : crossover_grid()) plans.push_back({label(p), make_plan(md, s, p)});
  for (const Params& p : momentum_grid(false)) plans.push_back({label(p), make_plan(md, s, p)});
  plans.push_back({"control", make_control_plan(md, s)});

  for (const auto& [name, plan] : plans) {
    CAPTURE(name);
    SimResult r = simulate(md, s, plan, 0, last);
    Benchmarks b = benchmarks_for(md, r);
    const std::size_t n = r.n_days();
    Metrics at0 = compute_metrics(net_returns(r, 0.0), b, 0, n);
    Metrics at10 = compute_metrics(net_returns(r, 10.0), b, 0, n);
    Metrics at50 = compute_metrics(net_returns(r, 50.0), b, 0, n);

    for (const Metrics* m : {&at0, &at10, &at50}) {
      CHECK(std::isfinite(m->sharpe));
      CHECK(std::isfinite(m->capm.alpha_t));
      CHECK(m->capm.r2 >= 0.0);
      CHECK(m->capm.r2 <= 1.0);
      CHECK(m->capm.beta > 0.0);
      CHECK(m->capm.beta < 1.3);
      CHECK(m->drawdown.depth > -1.0);
      CHECK(m->drawdown.depth <= 0.0);
      CHECK(m->drawdown.peak <= m->drawdown.trough);
      CHECK(m->tracking_error > 0.0);
      CHECK(m->volatility > 0.0);
    }
    // con más coste, menos rentabilidad acumulada, siempre que haya algo de turnover
    CHECK(at0.cagr > at10.cagr);
    CHECK(at10.cagr > at50.cagr);
    if (name == "control") {
      // equiponderar 492 acciones se mueve casi igual que el mercado
      CHECK(at10.capm.beta > 0.8);
      CHECK(at10.capm.r2 > 0.8);
    }
  }
}
