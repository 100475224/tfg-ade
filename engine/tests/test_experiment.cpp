#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "calendar_market.hpp"
#include "doctest.h"
#include "experiment.hpp"
#include "real_data.hpp"
#include "walkforward.hpp"

using namespace tfg;

namespace {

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

double manual_cagr(const std::vector<double>& r) {
  double g = 1.0;
  for (const double x : r) g *= 1.0 + x;
  return std::pow(g, 252.0 / static_cast<double>(r.size())) - 1.0;
}

struct Small {
  MarketData md;
  Schedule schedule;
  ExperimentOptions options;
  Report report;
};

// Mercado sintético de 2005 a 2014 y un experimento reducido: tres costes y 2008 a 2014, con el
// rolling desde 2011. El resto de opciones son las reales.
Small run_small() {
  Small s;
  CalendarMarketSpec spec;
  spec.last_year = 2014;
  s.md = make_calendar_market(spec);
  s.schedule = build_schedule(s.md);
  s.options.costs = {0.0, 10.0, 50.0};
  s.options.last_oos_year = 2014;
  s.report = run_experiment(s.md, s.schedule, s.options);
  return s;
}

const MetricRow* find_full(const Report& r, const std::string& scenario, const std::string& arm, double cost) {
  for (const MetricRow& m : r.metrics) {
    if (m.scenario == scenario && m.arm == arm && m.cost_bp == cost && m.scope == "full") return &m;
  }
  return nullptr;
}

std::size_t count_lines(const std::string& text) { return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')); }

}  // namespace

TEST_CASE("experimento: las opciones incorrectas se rechazan") {
  CalendarMarketSpec spec;
  spec.last_year = 2014;
  const MarketData md = make_calendar_market(spec);
  const Schedule schedule = build_schedule(md);
  // Se comprueba el mensaje: otro punto del código también podría lanzar invalid_argument.
  const auto fails = [&](const ExperimentOptions& o) {
    try {
      run_experiment(md, schedule, o);
      FAIL("no lanzó ninguna excepción");
    } catch (const std::invalid_argument& e) {
      CHECK(std::string(e.what()).rfind("run_experiment:", 0) == 0);
    }
  };
  ExperimentOptions o;
  o.last_oos_year = 2014;
  SUBCASE("sin costes") { o.costs = {}; fails(o); }
  SUBCASE("costes desordenados") { o.costs = {0.0, 10.0, 5.0}; fails(o); }
  SUBCASE("costes repetidos") { o.costs = {0.0, 10.0, 10.0}; fails(o); }
  SUBCASE("coste negativo") { o.costs = {-1.0, 10.0}; fails(o); }
  SUBCASE("coste base negativo") { o.base_cost_bp = -5.0; fails(o); }
  SUBCASE("último año antes del primero") { o.last_oos_year = 2007; o.run_rolling = false; fails(o); }
  SUBCASE("ventana rolling no positiva") { o.rolling_window_years = 0; fails(o); }
  SUBCASE("rolling antes del periodo") { o.rolling_first_year = 2007; fails(o); }
  SUBCASE("rolling después del periodo") { o.rolling_first_year = 2015; fails(o); }
  SUBCASE("las comprobaciones del rolling no se hacen si no se pide") {
    o.run_rolling = false;
    o.rolling_first_year = 1999;
    o.costs = {0.0};
    CHECK_NOTHROW(run_experiment(md, schedule, o));
  }
}

TEST_CASE("experimento: escenarios, carteras, costes y periodos") {
  const Small s = run_small();
  const Report& r = s.report;

  SUBCASE("ninguna fila se repite") {
    std::set<std::tuple<std::string, std::string, double, std::string, std::string>> keys;
    for (const MetricRow& m : r.metrics) {
      CHECK(keys.insert({m.scenario, m.arm, m.cost_bp, m.scope, m.label}).second);
    }
  }
  SUBCASE("carteras de cada escenario") {
    std::map<std::string, std::set<std::string>> arms;
    for (const MetricRow& m : r.metrics) arms[m.scenario].insert(m.arm);
    CHECK(arms["main"] == std::set<std::string>{"Control", "Crossover", "Momentum", "SPY"});
    CHECK(arms["rolling"] == std::set<std::string>{"Control", "Crossover anchored", "Crossover rolling", "Momentum anchored",
                                                   "Momentum rolling", "SPY"});
    CHECK(arms["skip_month"] == std::set<std::string>{"Momentum skip"});
    std::set<std::string> sweep;
    for (const Params& p : crossover_grid()) sweep.insert(label(p));
    for (const Params& p : momentum_grid(false)) sweep.insert(label(p));
    CHECK(arms["sweep"] == sweep);
    CHECK(sweep.size() == 17);
    CHECK(arms.size() == 4);
  }
  SUBCASE("niveles de coste: estrategias y control a todos, SPY solo a cero, el salto solo al base") {
    std::map<std::pair<std::string, std::string>, std::set<double>> costs;
    for (const MetricRow& m : r.metrics) costs[{m.scenario, m.arm}].insert(m.cost_bp);
    const std::set<double> all = {0.0, 10.0, 50.0};
    CHECK(costs[{"main", "Crossover"}] == all);
    CHECK(costs[{"main", "Momentum"}] == all);
    CHECK(costs[{"main", "Control"}] == all);
    CHECK(costs[{"main", "SPY"}] == std::set<double>{0.0});
    CHECK(costs[{"rolling", "Crossover rolling"}] == all);
    CHECK(costs[{"rolling", "Control"}] == all);
    CHECK(costs[{"rolling", "SPY"}] == std::set<double>{0.0});
    CHECK(costs[{"skip_month", "Momentum skip"}] == std::set<double>{10.0});
    CHECK(costs[{"sweep", "MA(20,100)"}] == all);
  }
  SUBCASE("periodos: el principal y el barrido desde 2008, el rolling desde 2011, todos hasta 2014") {
    const int last = last_day_of_year(s.md, 2014);
    for (const MetricRow& m : r.metrics) {
      if (m.scope != "full") continue;
      CHECK(m.last_day == last);
      const int expected_first = first_day_of_year(s.md, m.scenario == "rolling" ? 2011 : 2008);
      CHECK(m.first_day == expected_first);
    }
  }
  SUBCASE("hay filas por año y por régimen además de la completa") {
    std::size_t years = 0;
    for (const MetricRow& m : r.metrics) {
      if (m.scenario == "main" && m.arm == "Crossover" && m.cost_bp == 10.0 && m.scope == "year") ++years;
    }
    CHECK(years == 7);
  }
  SUBCASE("elecciones: una por año, coste y variante, con la familia y la rejilla que toca") {
    std::map<std::pair<std::string, std::string>, std::size_t> per_arm;
    std::set<Params> crossover, momentum, skip;
    for (const Params& p : crossover_grid()) crossover.insert(p);
    for (const Params& p : momentum_grid(false)) momentum.insert(p);
    for (const Params& p : momentum_grid(true)) skip.insert(p);
    for (const ChoiceRow& c : r.choices) {
      ++per_arm[{c.scenario, c.arm}];
      if (c.arm.rfind("Crossover", 0) == 0) CHECK(crossover.count(c.step.params) == 1);
      if (c.arm.rfind("Momentum skip", 0) == 0) {
        CHECK(skip.count(c.step.params) == 1);
        CHECK(c.step.params.skip_month);
      } else if (c.arm.rfind("Momentum", 0) == 0) {
        CHECK(momentum.count(c.step.params) == 1);
        CHECK_FALSE(c.step.params.skip_month);
      }
    }
    CHECK(per_arm[{"main", "Crossover"}] == 3 * 7);
    CHECK(per_arm[{"main", "Momentum"}] == 3 * 7);
    CHECK(per_arm[{"rolling", "Crossover anchored"}] == 3 * 4);
    CHECK(per_arm[{"rolling", "Momentum rolling"}] == 3 * 4);
    CHECK(per_arm[{"skip_month", "Momentum skip"}] == 7);
    CHECK(r.choices.size() == 2 * 21 + 4 * 12 + 7);
  }
  SUBCASE("ventanas: el anchored parte de 2006 y el rolling de cinco años atrás") {
    for (const ChoiceRow& c : r.choices) {
      if (c.scenario == "main" || c.scenario == "skip_month" || c.arm.find("anchored") != std::string::npos) {
        CHECK(c.step.window_first_day == first_day_of_year(s.md, 2006));
      } else {
        REQUIRE(c.arm.find("rolling") != std::string::npos);
        CHECK(c.step.window_first_day == first_day_of_year(s.md, c.step.year - 5));
      }
      CHECK(c.step.window_last_day == last_day_of_year(s.md, c.step.year - 1));
    }
  }
  SUBCASE("umbrales de coste: cuatro por cartera con varios costes y ninguno para el salto") {
    std::map<std::pair<std::string, std::string>, std::size_t> per_arm;
    for (const BreakevenRow& b : r.breakevens) ++per_arm[{b.scenario, b.arm}];
    CHECK(per_arm.size() == 2 + 4);
    for (const auto& kv : per_arm) CHECK(kv.second == 4);
    CHECK(per_arm.count({"skip_month", "Momentum skip"}) == 0);
  }
  SUBCASE("excepciones y VaR: solo estrategias las primeras, también control y SPY el segundo") {
    for (const ExceptionRow& e : r.exceptions) CHECK(e.arm != "Control");
    for (const ExceptionRow& e : r.exceptions) CHECK(e.arm != "SPY");
    std::set<std::string> var_arms;
    for (const VarRow& v : r.var) var_arms.insert(v.arm);
    CHECK(var_arms.count("Control") == 1);
    CHECK(var_arms.count("SPY") == 1);
    CHECK(var_arms.count("Crossover") == 1);
    CHECK(var_arms.count("Momentum skip") == 1);
  }
}

TEST_CASE("experimento: las filas completas coinciden con walk-forwards pedidos a mano") {
  const Small s = run_small();
  const std::vector<GridRun> cross = simulate_grid(s.md, s.schedule, crossover_grid());
  const std::vector<GridRun> mom = simulate_grid(s.md, s.schedule, momentum_grid(false));
  const std::vector<GridRun> skip = simulate_grid(s.md, s.schedule, momentum_grid(true));

  const auto check = [&](const std::string& scenario, const std::string& arm, const std::vector<GridRun>& runs,
                         double cost, int first, int window) {
    WalkForwardOptions o;
    o.cost_bp = cost;
    o.first_oos_year = first;
    o.last_oos_year = 2014;
    o.window_years = window;
    const WalkForwardResult wf = walk_forward(s.md, s.schedule, runs, o);
    const MetricRow* row = find_full(s.report, scenario, arm, cost);
    REQUIRE(row != nullptr);
    REQUIRE(row->metrics.has_value());
    CHECK(row->metrics->cagr == doctest::Approx(manual_cagr(wf.net)).epsilon(1e-12));
    CHECK(row->n == wf.net.size());
  };
  for (const double c : {0.0, 10.0, 50.0}) {
    check("main", "Crossover", cross, c, 2008, 0);
    check("main", "Momentum", mom, c, 2008, 0);
    check("rolling", "Crossover anchored", cross, c, 2011, 0);
    check("rolling", "Crossover rolling", cross, c, 2011, 5);
    check("rolling", "Momentum anchored", mom, c, 2011, 0);
    check("rolling", "Momentum rolling", mom, c, 2011, 5);
  }
  check("skip_month", "Momentum skip", skip, 10.0, 2008, 0);

  // el control y SPY del rolling cubren su mismo tramo
  const SimResult control = simulate_control(s.md, s.schedule, 2011, 2014);
  const MetricRow* ctl = find_full(s.report, "rolling", "Control", 10.0);
  REQUIRE(ctl != nullptr);
  CHECK(ctl->metrics->cagr == doctest::Approx(manual_cagr(net_returns(control, 10.0))).epsilon(1e-12));
}

TEST_CASE("experimento: se pueden apagar el rolling, el salto y el barrido") {
  CalendarMarketSpec spec;
  spec.last_year = 2012;
  const MarketData md = make_calendar_market(spec);
  const Schedule schedule = build_schedule(md);
  ExperimentOptions o;
  o.costs = {0.0, 10.0};
  o.last_oos_year = 2012;
  o.run_rolling = false;
  o.run_skip_month = false;
  o.run_sweep = false;
  const Report r = run_experiment(md, schedule, o);
  std::set<std::string> scenarios;
  for (const MetricRow& m : r.metrics) scenarios.insert(m.scenario);
  CHECK(scenarios == std::set<std::string>{"main"});
  CHECK(r.choices.size() == 2 * 2 * 5);
}

TEST_CASE("experimento: avance, repetibilidad y ficheros de salida") {
  CalendarMarketSpec spec;
  spec.last_year = 2012;
  const MarketData md = make_calendar_market(spec);
  const Schedule schedule = build_schedule(md);
  ExperimentOptions o;
  o.costs = {0.0, 10.0};
  o.last_oos_year = 2012;
  o.rolling_first_year = 2011;

  std::vector<std::string> lines;
  const Report a = run_experiment(md, schedule, o, [&](const std::string& l) { lines.push_back(l); });
  CHECK(lines.size() >= 8);
  for (const std::string& l : lines) CHECK_FALSE(l.empty());
  const Report b = run_experiment(md, schedule, o);   // sin callback

  const std::vector<OutputFile> fa = render_outputs(md, a);
  const std::vector<OutputFile> fb = render_outputs(md, b);
  REQUIRE(fa.size() == 7);
  REQUIRE(fb.size() == 7);
  const char* names[] = {"metrics.csv", "var.csv", "exceptions.csv", "exceptions_pooled.csv", "choices.csv", "breakevens.csv", "curves.csv"};
  const char* heads[] = {"scenario,arm,cost_bp,scope,", "scenario,arm,cost_bp,method,confidence,var\n",
                         "scenario,arm,cost_bp,year,method,", "scenario,arm,cost_bp,method,confidence,n,",
                         "scenario,arm,cost_bp,year,family,", "scenario,arm,versus,measure,status,cost_bp\n", "scenario,arm,cost_bp,date,net_return\n"};
  std::size_t curve_rows = 0;
  for (const CurveRow& c : a.curves) curve_rows += c.net.size();
  const std::size_t rows[] = {a.metrics.size(), a.var.size(), a.exceptions.size(), a.pooled_exceptions.size(),
                              a.choices.size(), a.breakevens.size(), curve_rows};
  for (std::size_t i = 0; i < 7; ++i) {
    CHECK(fa[i].name == names[i]);
    CHECK(fa[i].content == fb[i].content);   // dos ejecuciones dan los mismos bytes
    CHECK(fa[i].content.rfind(heads[i], 0) == 0);
    CHECK(count_lines(fa[i].content) == rows[i] + 1);
    CHECK(fa[i].content.back() == '\n');
  }

  SUBCASE("escritura en una carpeta nueva y sobrescritura") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "tfg_test_out" / "nivel1" / "nivel2";
    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "tfg_test_out");
    write_outputs(dir, fa);
    for (const OutputFile& f : fa) {
      std::ifstream in(dir / f.name, std::ios::binary);
      REQUIRE(in.good());
      std::stringstream ss;
      ss << in.rdbuf();
      CHECK(ss.str() == f.content);
    }
    std::vector<OutputFile> shorter = {{"metrics.csv", "x\n"}};
    write_outputs(dir, shorter);   // sobrescribe y deja los demás
    std::ifstream in(dir / "metrics.csv", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK(ss.str() == "x\n");
    CHECK(std::filesystem::exists(dir / "var.csv"));
    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "tfg_test_out");
  }
  SUBCASE("no se puede escribir bajo un fichero") {
    const std::filesystem::path base = std::filesystem::temp_directory_path() / "tfg_test_file";
    std::filesystem::remove_all(base);
    { std::ofstream f(base); f << "no soy una carpeta"; }
    try {
      write_outputs(base / "dentro", fa);
      FAIL("no lanzó ninguna excepción");
    } catch (const std::runtime_error& e) {
      CHECK(std::string(e.what()).find("no se pudo crear la carpeta") != std::string::npos);
    }
    std::filesystem::remove_all(base);
  }
  SUBCASE("el nombre de un fichero ya existe como carpeta") {
    const std::filesystem::path base = std::filesystem::temp_directory_path() / "tfg_test_dir";
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base / "metrics.csv");
    try {
      write_outputs(base, fa);
      FAIL("no lanzó ninguna excepción");
    } catch (const std::runtime_error& e) {
      CHECK(std::string(e.what()).find("no se pudo abrir") != std::string::npos);
    }
    std::filesystem::remove_all(base);
  }
}

TEST_CASE("experimento con datos reales: ejecución completa") {
  const auto dir = real_data_dir();
  if (!dir) return;
  const MarketData md = load_market_data(dir->string());
  const Schedule schedule = build_schedule(md);
  const Report r = run_experiment(md, schedule);

  // 17 años en el principal y 14 en el rolling, a 5 costes, y 17 para el salto a un solo coste
  CHECK(r.choices.size() == 2 * 5 * 17 + 4 * 5 * 14 + 17);
  CHECK(r.breakevens.size() == 2 * 4 + 4 * 4);
  // 31 walk-forwards (10 principales, 20 del rolling y 1 con salto), cuatro contrastes cada uno
  CHECK(r.pooled_exceptions.size() == 31 * 4);
  CHECK(r.exceptions.size() == (10 * 17 + 20 * 14 + 17) * 4);

  std::set<std::tuple<std::string, std::string, double, std::string, std::string>> keys;
  for (const MetricRow& m : r.metrics) CHECK(keys.insert({m.scenario, m.arm, m.cost_bp, m.scope, m.label}).second);

  const int first_2008 = first_day_of_year(md, 2008);
  const int first_2011 = first_day_of_year(md, 2011);
  const int last = last_day_of_year(md, 2024);
  CHECK(md.date[static_cast<std::size_t>(first_2008)] == 20080102);
  CHECK(md.date[static_cast<std::size_t>(last)] == 20241231);
  for (const MetricRow& m : r.metrics) {
    if (m.scope != "full") continue;
    CHECK(m.last_day == last);
    CHECK(m.first_day == (m.scenario == "rolling" ? first_2011 : first_2008));
    CHECK(m.n == static_cast<std::size_t>(m.last_day - m.first_day) + 1);
    CHECK(m.metrics.has_value());
  }

  // Con parámetros fijos (control y barrido) más coste nunca sube el CAGR. En las estrategias con
  // walk-forward sí podría, porque cada nivel de coste vuelve a elegir los parámetros.
  std::map<std::pair<std::string, std::string>, std::map<double, double>> cagr;
  for (const MetricRow& m : r.metrics) {
    if (m.scope == "full" && m.metrics && (m.scenario == "sweep" || m.arm == "Control")) {
      cagr[{m.scenario, m.arm}][m.cost_bp] = m.metrics->cagr;
    }
  }
  CHECK(cagr.size() == 17 + 2);
  for (const auto& kv : cagr) {
    double previous = std::numeric_limits<double>::infinity();
    for (const auto& c : kv.second) {
      CHECK(c.second <= previous);
      previous = c.second;
    }
  }

  // el barrido tiene las 17 combinaciones a los 5 costes
  std::size_t sweep = 0;
  for (const MetricRow& m : r.metrics) sweep += (m.scenario == "sweep" && m.scope == "full") ? 1 : 0;
  CHECK(sweep == 17 * 5);

  const std::vector<OutputFile> files = render_outputs(md, r);
  REQUIRE(files.size() == 7);
  for (const OutputFile& f : files) CHECK(f.content.size() > 100);
}
