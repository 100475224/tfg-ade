#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "calendar_market.hpp"
#include "doctest.h"
#include "metrics.hpp"
#include "real_data.hpp"
#include "reference_sim.hpp"
#include "synthetic.hpp"
#include "walkforward.hpp"

using namespace tfg;

namespace {

const double kNan = std::numeric_limits<double>::quiet_NaN();

Candidate cand(double sharpe, double mean, double turnover = 1.0) { return Candidate{sharpe, mean, turnover}; }

std::vector<Params> full_grid() {
  std::vector<Params> grid = crossover_grid();
  for (const Params& p : momentum_grid(false)) grid.push_back(p);
  return grid;
}

struct Fixture {
  MarketData md;
  Schedule schedule;
  std::vector<Params> grid;
  std::vector<GridRun> runs;
};

Fixture make_fixture(const CalendarMarketSpec& spec, const std::vector<Params>& grid) {
  Fixture f;
  f.md = make_calendar_market(spec);
  f.schedule = build_schedule(f.md);
  f.grid = grid;
  f.runs = simulate_grid(f.md, f.schedule, grid);
  return f;
}

// Primer y último índice de día de un rango de años, buscados en las fechas y no en el calendario.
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

// Elección de un año reconstruida desde cero: planes nuevos, simulación TRUNCADA al fin del año
// anterior (no un prefijo de la completa), rentabilidades netas, Sharpe y regla de selección.
struct Expected {
  Selection selection;
  std::vector<Candidate> candidates;
};

Expected expected_choice(const MarketData& md, const Schedule& s, const std::vector<Params>& grid, int year,
                         double cost_bp, int window_years) {
  const int end_day = last_day_of_year(md, year - 1);
  const int start_year = window_years > 0 ? year - window_years : kFirstInSampleYear;
  const int start_day = first_day_of_year(md, start_year);
  Expected e;
  for (const Params& p : grid) {
    const Plan plan = make_plan(md, s, p);
    const SimResult sim = simulate(md, s, plan, 0, end_day);
    const std::vector<double> net = net_returns(sim, cost_bp);
    const Benchmarks bm = benchmarks_for(md, sim);
    const std::size_t begin = static_cast<std::size_t>(start_day - sim.first_day);
    const std::size_t end = net.size();
    Candidate c;
    c.sharpe = sharpe_ratio(net, bm.risk_free, begin, end);
    c.mean_return = mean_return(net, begin, end);
    for (std::size_t d = begin; d < end; ++d) c.turnover += sim.turnover[d];
    e.candidates.push_back(c);
  }
  e.selection = select_best(e.candidates);
  return e;
}

// Plan encadenado reconstruido a mano a partir de las elecciones: la decisión i usa los parámetros
// del año en que se ejecuta.
Plan rebuild_chain(const MarketData& md, const Schedule& s, const std::vector<Step>& steps, int first_year,
                   int last_year) {
  std::map<Params, Plan> plans;
  Plan chain(s.decisions.size());
  for (std::size_t i = first_decision_of_year(s, first_year); i < s.decisions.size(); ++i) {
    const int exec_year = md.date[static_cast<std::size_t>(s.decisions[i].execution_day)] / 10000;
    if (exec_year > last_year) break;
    const Params& p = steps[static_cast<std::size_t>(exec_year - first_year)].params;
    auto it = plans.find(p);
    if (it == plans.end()) it = plans.emplace(p, make_plan(md, s, p)).first;
    chain[i] = it->second[i];
  }
  return chain;
}

void check_chain(const Fixture& f, const WalkForwardResult& r) {
  const Plan chain = rebuild_chain(f.md, f.schedule, r.steps, r.options.first_oos_year, r.options.last_oos_year);
  const std::size_t first = first_decision_of_year(f.schedule, r.options.first_oos_year);
  const int last_day = last_day_of_year(f.md, r.options.last_oos_year);
  const SimResult expected = simulate(f.md, f.schedule, chain, first, last_day);
  REQUIRE(r.sim.n_days() == expected.n_days());
  CHECK(r.sim.first_day == expected.first_day);
  CHECK(r.sim.last_day == expected.last_day);
  CHECK(r.sim.gross_return == expected.gross_return);
  CHECK(r.sim.turnover == expected.turnover);
  // y el simulador de referencia, que guarda títulos y dinero, da el mismo valor neto de costes
  const std::vector<double> ref = reference_values(f.md, f.schedule, chain, first, last_day, r.options.cost_bp);
  REQUIRE(ref.size() == r.net.size());
  double value = 1.0;
  double worst = 0.0;
  for (std::size_t k = 0; k < ref.size(); ++k) {
    value *= 1.0 + r.net[k];
    worst = std::max(worst, std::fabs(value / ref[k] - 1.0));
  }
  CHECK(worst < 1e-10);
}

}  // namespace

// ------------------------------------------------------------------------ selección

TEST_CASE("selección: gana el mayor Sharpe") {
  Selection s = select_best({cand(0.5, 1e-3), cand(0.9, -1e-3), cand(0.7, 5e-3)});
  CHECK(s.index == 1);
  CHECK_FALSE(s.by_mean);
  CHECK(select_best({cand(0.9, 0.0), cand(0.5, 0.0)}).index == 0);   // el mejor al principio
  CHECK(select_best({cand(0.5, 0.0), cand(0.9, 0.0)}).index == 1);   // y al final
}

TEST_CASE("selección: con todos los Sharpe negativos manda la rentabilidad media") {
  // la tercera tiene el peor Sharpe y la mejor media: la que menos pierde
  Selection s = select_best({cand(-0.5, 1e-4), cand(-0.2, -3e-4), cand(-0.9, 5e-4)});
  CHECK(s.index == 2);
  CHECK(s.by_mean);
}

TEST_CASE("selección: un Sharpe exactamente cero no activa la regla de la media") {
  Selection s = select_best({cand(0.0, -1e-3), cand(-1.0, 5e-3)});
  CHECK(s.index == 0);
  CHECK_FALSE(s.by_mean);
}

TEST_CASE("selección: los Sharpe NaN no compiten, pero su media sí cuenta cuando manda la media") {
  // una cartera siempre en liquidez tiene Sharpe indefinido
  Selection a = select_best({cand(kNan, 0.5), cand(0.3, 1e-4)});
  CHECK(a.index == 1);   // aunque la NaN tenga la mayor media, el Sharpe manda
  CHECK_FALSE(a.by_mean);
  Selection b = select_best({cand(kNan, 8e-5), cand(-0.1, -1e-4)});
  CHECK(b.index == 0);   // el mejor Sharpe es negativo: entre todas, la liquidez pierde menos
  CHECK(b.by_mean);
  Selection c = select_best({cand(kNan, 1e-4), cand(kNan, 3e-4), cand(kNan, 2e-4)});
  CHECK(c.index == 1);   // ninguno definido: manda la media
  CHECK(c.by_mean);
}

TEST_CASE("selección: los empates se resuelven por menor turnover y luego por el orden de la rejilla") {
  // empate de Sharpe: gana el menor turnover, y entre iguales la primera
  CHECK(select_best({cand(0.5, 0.0, 10.0), cand(0.5, 0.0, 4.0), cand(0.5, 0.0, 4.0)}).index == 1);
  // el desempate es el turnover y no la media
  CHECK(select_best({cand(0.5, 1e-3, 5.0), cand(0.5, 9e-4, 3.0)}).index == 1);
  // empate de media cuando manda la media
  Selection s = select_best({cand(-1.0, 2e-4, 9.0), cand(-0.5, 2e-4, 2.0), cand(-0.7, 2e-4, 2.0), cand(-0.2, 1e-4, 0.0)});
  CHECK(s.by_mean);
  CHECK(s.index == 1);
  // todo igual: la primera
  CHECK(select_best({cand(0.5, 0.0, 1.0), cand(0.5, 0.0, 1.0)}).index == 0);
  // un único candidato
  CHECK(select_best({cand(-2.0, -1.0, 3.0)}).index == 0);
}

TEST_CASE("selección: entradas inválidas") {
  CHECK_THROWS_AS(select_best({}), std::invalid_argument);
  CHECK_THROWS_AS(select_best({cand(0.1, kNan)}), std::invalid_argument);
  CHECK_THROWS_AS(select_best({cand(0.1, 0.0, kNan)}), std::invalid_argument);
  CHECK_THROWS_AS(select_best({cand(std::numeric_limits<double>::infinity(), 0.0)}), std::invalid_argument);
}

// --------------------------------------------------------------------- calendario

TEST_CASE("walk-forward: la primera decisión de cada año es la del último día del año anterior") {
  CalendarMarketSpec spec;
  spec.last_year = 2009;
  MarketData md = make_calendar_market(spec);
  Schedule s = build_schedule(md);
  for (int year : {2006, 2007, 2008, 2009}) {
    const std::size_t i = first_decision_of_year(s, year);
    CHECK(s.decisions[i].decision_day == last_day_of_year(md, year - 1));
    CHECK(s.decisions[i].execution_day == first_day_of_year(md, year));
    CHECK(s.decisions[i].month == 12);
  }
  CHECK_THROWS_AS(first_decision_of_year(s, 2005), std::invalid_argument);
  CHECK_THROWS_AS(first_decision_of_year(s, 2011), std::invalid_argument);
}

// ------------------------------------------------------------ elección in-sample

TEST_CASE("walk-forward: la elección de cada año coincide con una reconstrucción desde cero, anchored y rolling, a varios costes") {
  CalendarMarketSpec spec;
  spec.last_year = 2011;
  Fixture f = make_fixture(spec, full_grid());
  REQUIRE(f.runs.size() == 17);
  for (int window : {0, 2}) {
    for (double cost : {0.0, 10.0, 50.0}) {
      WalkForwardOptions o;
      o.cost_bp = cost;
      o.first_oos_year = 2008;
      o.last_oos_year = 2011;
      o.window_years = window;
      WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
      REQUIRE(r.steps.size() == 4);
      for (const Step& step : r.steps) {
        CAPTURE(window);
        CAPTURE(cost);
        CAPTURE(step.year);
        Expected e = expected_choice(f.md, f.schedule, f.grid, step.year, cost, window);
        CHECK(step.grid_index == e.selection.index);
        CHECK(step.by_mean == e.selection.by_mean);
        CHECK(step.params == f.grid[e.selection.index]);
        const Candidate& c = e.candidates[e.selection.index];
        if (std::isnan(c.sharpe)) {
          CHECK(std::isnan(step.in_sample_sharpe));
        } else {
          CHECK(step.in_sample_sharpe == doctest::Approx(c.sharpe).epsilon(1e-12));
        }
        CHECK(step.in_sample_mean == doctest::Approx(c.mean_return).epsilon(1e-12));
        CHECK(step.in_sample_turnover == doctest::Approx(c.turnover).epsilon(1e-12));
        CHECK(step.in_sample_turnover > 0.0);   // al menos la entrada
        // ventana: de la primera sesión del primer año al último día del año anterior
        const int start_year = window > 0 ? step.year - window : kFirstInSampleYear;
        CHECK(step.window_first_day == first_day_of_year(f.md, start_year));
        CHECK(step.window_last_day == last_day_of_year(f.md, step.year - 1));
      }
    }
  }
}

TEST_CASE("walk-forward: en el mercado de prueba la combinación ganadora cambia entre años") {
  // sin esto las pruebas de cambio de cartera no medirían nada
  CalendarMarketSpec spec;
  Fixture f = make_fixture(spec, full_grid());
  WalkForwardOptions o;
  o.last_oos_year = 2012;
  WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
  int changes = 0;
  for (std::size_t k = 1; k < r.steps.size(); ++k) {
    if (!(r.steps[k].params == r.steps[k - 1].params)) ++changes;
  }
  CHECK(changes >= 2);
}

TEST_CASE("walk-forward: en un mercado bajista las ventanas con Sharpe negativo eligen por la media") {
  CalendarMarketSpec spec;
  spec.last_year = 2010;
  spec.market_drift = -0.0012;
  spec.seed = 5;
  Fixture f = make_fixture(spec, full_grid());
  WalkForwardOptions o;
  o.last_oos_year = 2010;
  WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
  int by_mean = 0;
  for (const Step& step : r.steps) {
    Expected e = expected_choice(f.md, f.schedule, f.grid, step.year, o.cost_bp, 0);
    CHECK(step.by_mean == e.selection.by_mean);
    CHECK(step.grid_index == e.selection.index);
    if (step.by_mean) {
      ++by_mean;
      // la elegida es la de mayor media entre todas
      double best = -1.0;
      for (const Candidate& c : e.candidates) best = std::max(best, c.mean_return);
      CHECK(e.candidates[step.grid_index].mean_return == best);
    }
  }
  CHECK(by_mean >= 1);
}

// ------------------------------------------------------- curva out-of-sample continua

TEST_CASE("walk-forward: la curva encadenada coincide con el plan reconstruido y con el simulador de referencia") {
  CalendarMarketSpec spec;
  Fixture f = make_fixture(spec, full_grid());
  for (double cost : {0.0, 10.0, 50.0}) {
    WalkForwardOptions o;
    o.cost_bp = cost;
    o.last_oos_year = 2012;
    WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
    CAPTURE(cost);
    check_chain(f, r);
    // empieza el primer día de 2008 y acaba el último de 2012
    CHECK(r.sim.first_day == first_day_of_year(f.md, 2008));
    CHECK(r.sim.last_day == last_day_of_year(f.md, 2012));
    CHECK(r.net == net_returns(r.sim, cost));
  }
  WalkForwardOptions rolling;
  rolling.window_years = 2;
  rolling.last_oos_year = 2012;
  check_chain(f, walk_forward(f.md, f.schedule, f.runs, rolling));
}

TEST_CASE("walk-forward: el primer día de un año la cartera ya es la de los parámetros nuevos") {
  CalendarMarketSpec spec;
  Fixture f = make_fixture(spec, full_grid());
  WalkForwardOptions o;
  o.last_oos_year = 2012;
  WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
  int checked = 0;
  for (std::size_t k = 1; k < r.steps.size(); ++k) {
    const Params& old_params = r.steps[k - 1].params;
    const Params& new_params = r.steps[k].params;
    if (old_params == new_params) continue;
    const int year = r.steps[k].year;
    const std::size_t i = first_decision_of_year(f.schedule, year);
    const int exec = f.schedule.decisions[i].execution_day;
    // con los pesos de la decisión de diciembre, la rentabilidad del día siguiente a la ejecución
    // es Σ w · r + w_liquidez · rf, calculada a mano
    auto expected_return = [&](const Params& p) {
      const Plan plan = make_plan(f.md, f.schedule, p);
      REQUIRE(plan[i].has_value());
      const Weights& w = *plan[i];
      double g = w.cash * f.md.rf_daily[static_cast<std::size_t>(exec) + 1];
      for (std::size_t a = 0; a < f.md.n_assets(); ++a) g += w.asset[a] * f.md.ret[a][static_cast<std::size_t>(exec) + 1];
      return g;
    };
    const std::size_t pos = static_cast<std::size_t>(exec + 1 - r.sim.first_day);
    const double with_new = expected_return(new_params);
    const double with_old = expected_return(old_params);
    CAPTURE(year);
    CHECK(r.sim.gross_return[pos] == doctest::Approx(with_new).epsilon(1e-12));
    CHECK(std::fabs(with_new - with_old) > 1e-9);   // la prueba distingue una cartera de la otra
    // y ese día de ejecución sí hay turnover
    CHECK(r.sim.turnover[static_cast<std::size_t>(exec - r.sim.first_day)] > 0.0);
    ++checked;
  }
  CHECK(checked >= 2);
}

TEST_CASE("walk-forward: con una sola combinación la curva es la simulación de esa combinación desde 2008") {
  CalendarMarketSpec spec;
  spec.last_year = 2010;
  for (const Params& p : {make_crossover(20, 100), make_momentum(6, 3)}) {
    Fixture f = make_fixture(spec, {p});
    WalkForwardOptions o;
    o.last_oos_year = 2010;
    WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
    for (const Step& step : r.steps) CHECK(step.params == p);
    const Plan plan = make_plan(f.md, f.schedule, p);
    const SimResult direct = simulate(f.md, f.schedule, plan, first_decision_of_year(f.schedule, 2008),
                                      last_day_of_year(f.md, 2010));
    CHECK(r.sim.gross_return == direct.gross_return);
    CHECK(r.sim.turnover == direct.turnover);
    CHECK(r.sim.final_asset_weights == direct.final_asset_weights);
  }
}

TEST_CASE("walk-forward: la primera decisión de un año sin pesos se detiene") {
  CalendarMarketSpec spec;
  spec.last_year = 2010;
  Fixture f = make_fixture(spec, {make_momentum(6, 3)});
  WalkForwardOptions o;
  o.last_oos_year = 2010;
  CHECK_NOTHROW(walk_forward(f.md, f.schedule, f.runs, o));
  f.runs[0].plan[first_decision_of_year(f.schedule, 2009)].reset();
  std::string msg = message_of<std::logic_error>([&] { walk_forward(f.md, f.schedule, f.runs, o); });
  CHECK(contains_text(msg, "2009"));
}

// ----------------------------------------------------------------------- sin look-ahead

TEST_CASE("walk-forward: cambiar los datos posteriores a fin de año no altera nada anterior") {
  CalendarMarketSpec spec;
  Fixture a = make_fixture(spec, full_grid());
  const int cut_year = 2009;
  const int cut_day = last_day_of_year(a.md, cut_year);

  MarketData scrambled = a.md;
  scramble_after(scrambled, cut_day, 99);
  Schedule s2 = build_schedule(scrambled);
  std::vector<GridRun> runs2 = simulate_grid(scrambled, s2, full_grid());

  WalkForwardOptions o;
  o.last_oos_year = 2012;
  for (int window : {0, 2}) {
    o.window_years = window;
    WalkForwardResult r1 = walk_forward(a.md, a.schedule, a.runs, o);
    WalkForwardResult r2 = walk_forward(scrambled, s2, runs2, o);
    CAPTURE(window);
    // la elección de 2010 usa datos hasta el fin de 2009: igual. Las anteriores, también
    for (std::size_t k = 0; k < r1.steps.size(); ++k) {
      if (r1.steps[k].year > cut_year + 1) continue;
      CHECK(r1.steps[k].grid_index == r2.steps[k].grid_index);
      CHECK(r1.steps[k].in_sample_sharpe == r2.steps[k].in_sample_sharpe);
    }
    // las rentabilidades hasta el último día antes del cambio son idénticas bit a bit
    const std::size_t same = static_cast<std::size_t>(cut_day - r1.sim.first_day) + 1;
    REQUIRE(r1.net.size() > same);
    for (std::size_t k = 0; k < same; ++k) CHECK(r1.net[k] == r2.net[k]);
    // y la prueba tiene dientes: después del cambio, las curvas son otras
    CHECK(r1.net[same] != r2.net[same]);
  }
}

// ---------------------------------------------------------- control y argumentos

TEST_CASE("control: nace el mismo día que la estrategia y coincide con su simulación directa") {
  CalendarMarketSpec spec;
  Fixture f = make_fixture(spec, full_grid());
  WalkForwardOptions o;
  o.last_oos_year = 2012;
  WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
  SimResult control = simulate_control(f.md, f.schedule, 2008, 2012);
  CHECK(control.first_day == r.sim.first_day);
  CHECK(control.last_day == r.sim.last_day);
  const Plan plan = make_control_plan(f.md, f.schedule);
  SimResult direct = simulate(f.md, f.schedule, plan, first_decision_of_year(f.schedule, 2008), r.sim.last_day);
  CHECK(control.gross_return == direct.gross_return);
  CHECK(control.turnover == direct.turnover);
  CHECK_THROWS_AS(simulate_control(f.md, f.schedule, 2010, 2009), std::invalid_argument);
  CHECK_THROWS_AS(simulate_control(f.md, f.schedule, 2008, 2030), std::invalid_argument);
}

TEST_CASE("walk-forward: opciones que no caben se rechazan con un mensaje") {
  CalendarMarketSpec spec;
  spec.last_year = 2010;
  Fixture f = make_fixture(spec, full_grid());
  WalkForwardOptions ok;
  ok.last_oos_year = 2010;
  CHECK_NOTHROW(walk_forward(f.md, f.schedule, f.runs, ok));

  auto bad = [&](WalkForwardOptions o) {
    return message_of<std::invalid_argument>([&] { walk_forward(f.md, f.schedule, f.runs, o); });
  };
  WalkForwardOptions o = ok;
  o.cost_bp = -1.0;
  CHECK(contains_text(bad(o), "coste"));
  o = ok;
  o.last_oos_year = 2007;
  CHECK(contains_text(bad(o), "anterior"));
  o = ok;
  o.first_oos_year = 2007;   // anchored exige 2 años de ventana inicial
  CHECK(contains_text(bad(o), "2008"));
  o = ok;
  o.window_years = 3;        // 2008 - 3 = 2005, antes del primer año usable
  CHECK(contains_text(bad(o), "2006"));
  o = ok;
  o.window_years = -1;
  CHECK(contains_text(bad(o), "negativa"));
  o = ok;
  o.last_oos_year = 2013;    // no hay datos de 2013
  CHECK(contains_text(bad(o), "2013"));
  CHECK_THROWS_AS(walk_forward(f.md, f.schedule, {}, ok), std::invalid_argument);
  CHECK_THROWS_AS(simulate_grid(f.md, f.schedule, {}), std::invalid_argument);

  // simulaciones que no empiezan en 2006 o no acaban el mismo día: el mensaje dice cuál es el fallo,
  // porque otra comprobación posterior también lanzaría invalid_argument por un motivo distinto
  std::vector<GridRun> shifted = f.runs;
  shifted[3].sim = simulate(f.md, f.schedule, shifted[3].plan, 1, static_cast<int>(f.md.n_days()) - 1);
  CHECK(contains_text(message_of<std::invalid_argument>([&] { walk_forward(f.md, f.schedule, shifted, ok); }),
                      "primera sesión de 2006"));
  std::vector<GridRun> shorter = f.runs;
  shorter[2].sim = simulate(f.md, f.schedule, shorter[2].plan, 0, static_cast<int>(f.md.n_days()) - 30);
  CHECK(contains_text(message_of<std::invalid_argument>([&] { walk_forward(f.md, f.schedule, shorter, ok); }),
                      "el mismo día"));
  // todas acaban antes del final del último año evaluado
  std::vector<GridRun> all_short = f.runs;
  for (GridRun& run : all_short) {
    run.sim = simulate(f.md, f.schedule, run.plan, 0, static_cast<int>(f.md.n_days()) - 30);
  }
  CHECK(contains_text(message_of<std::invalid_argument>([&] { walk_forward(f.md, f.schedule, all_short, ok); }),
                      "acaban antes del final de 2010"));
  // un plan con otro número de decisiones
  std::vector<GridRun> bad_plan = f.runs;
  bad_plan[1].plan.pop_back();
  CHECK(contains_text(message_of<std::invalid_argument>([&] { walk_forward(f.md, f.schedule, bad_plan, ok); }),
                      "una entrada por decisión"));
}

// ----------------------------------------------------------------------- datos reales

TEST_CASE("walk-forward: con datos reales, los cinco niveles de coste y la reconstrucción de un paso") {
  auto dir = real_data_dir();
  if (!dir) return;
  Fixture f;
  f.md = load_market_data(dir->string());
  f.schedule = build_schedule(f.md);
  f.grid = full_grid();
  f.runs = simulate_grid(f.md, f.schedule, f.grid);

  const int first_session_2008 = f.md.index_of_date(20080102);
  const int last_session_2024 = f.md.index_of_date(20241231);
  REQUIRE(first_session_2008 >= 0);
  REQUIRE(last_session_2024 >= 0);

  for (int cost : kCostLevelsBp) {
    WalkForwardOptions o;
    o.cost_bp = cost;
    WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, o);
    CAPTURE(cost);
    REQUIRE(r.steps.size() == 17);
    for (std::size_t k = 0; k < r.steps.size(); ++k) CHECK(r.steps[k].year == 2008 + static_cast<int>(k));
    CHECK(r.sim.first_day == first_session_2008);
    CHECK(r.sim.last_day == last_session_2024);
    CHECK(r.net.size() == static_cast<std::size_t>(last_session_2024 - first_session_2008) + 1);
    for (double x : r.net) REQUIRE(std::isfinite(x));
    // primer paso: ventana 2006-2007, que acaba el 31 de diciembre de 2007
    CHECK(f.md.date[static_cast<std::size_t>(r.steps[0].window_last_day)] == 20071231);
    CHECK(f.md.date[static_cast<std::size_t>(r.steps[0].window_first_day)] == 20060103);
  }

  // el nivel de 10 pb: curva encadenada contra el plan reconstruido y el simulador de referencia
  WalkForwardOptions base;
  WalkForwardResult r = walk_forward(f.md, f.schedule, f.runs, base);
  check_chain(f, r);

  // y una elección reconstruida desde cero con una simulación truncada
  const Step& step = r.steps[4];   // 2012
  Expected e = expected_choice(f.md, f.schedule, f.grid, step.year, base.cost_bp, 0);
  CHECK(step.grid_index == e.selection.index);

  // control: mismo inicio y fin
  SimResult control = simulate_control(f.md, f.schedule, 2008, 2024);
  CHECK(control.first_day == r.sim.first_day);
  CHECK(control.last_day == r.sim.last_day);
}

TEST_CASE("walk-forward: con datos reales, cambiar los datos posteriores a 2015 no altera las elecciones hasta 2016") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  std::vector<GridRun> runs = simulate_grid(md, s, full_grid());
  const int cut_day = s.year_end_day(2015);
  REQUIRE(cut_day > 0);

  MarketData scrambled = md;
  scramble_after(scrambled, cut_day, 7);
  Schedule s2 = build_schedule(scrambled);
  std::vector<GridRun> runs2 = simulate_grid(scrambled, s2, full_grid());

  WalkForwardOptions o;
  WalkForwardResult r1 = walk_forward(md, s, runs, o);
  WalkForwardResult r2 = walk_forward(scrambled, s2, runs2, o);
  for (std::size_t k = 0; k < r1.steps.size(); ++k) {
    if (r1.steps[k].year > 2016) continue;
    CHECK(r1.steps[k].grid_index == r2.steps[k].grid_index);
  }
  const std::size_t same = static_cast<std::size_t>(cut_day - r1.sim.first_day) + 1;
  for (std::size_t k = 0; k < same; ++k) REQUIRE(r1.net[k] == r2.net[k]);
  CHECK(r1.net[same] != r2.net[same]);
}
