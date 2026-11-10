#include <cmath>
#include <cstdint>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "doctest.h"
#include "real_data.hpp"
#include "reference_sim.hpp"
#include "simulator.hpp"
#include "synthetic.hpp"

using namespace tfg;

namespace {

// Pone la serie completa de precios de un activo.
void set_series(MarketData& md, std::size_t asset, const std::vector<double>& prices) {
  std::vector<std::pair<int, double>> all;
  for (std::size_t d = 0; d < prices.size(); ++d) all.push_back({static_cast<int>(d), prices[d]});
  set_prices(md, asset, 100.0, all);
}

// Calendario inventado: decisiones en los días dados, ejecución al día siguiente.
Schedule make_schedule_at(const std::vector<int>& decision_days) {
  Schedule s;
  for (int t : decision_days) s.decisions.push_back(make_monthly_decision(t));
  return s;
}

Weights make_weights(std::vector<double> assets, double cash) {
  Weights w;
  w.asset = std::move(assets);
  w.cash = cash;
  return w;
}

void set_rf(MarketData& md, double daily) {
  for (std::size_t d = 1; d < md.n_days(); ++d) md.rf_daily[d] = daily;
}

// Compara el valor acumulado de las rentabilidades netas con el de referencia.
void check_against_reference(const MarketData& md, const Schedule& s, const Plan& plan,
                             std::size_t first_decision, int last_day, double cost_bp) {
  SimResult r = simulate(md, s, plan, first_decision, last_day);
  std::vector<double> net = net_returns(r, cost_bp);
  std::vector<double> ref = reference_values(md, s, plan, first_decision, last_day, cost_bp);
  REQUIRE(net.size() == ref.size());
  double value = 1.0;
  double worst = 0.0;
  for (std::size_t k = 0; k < net.size(); ++k) {
    value *= 1.0 + net[k];
    worst = std::max(worst, std::fabs(value / ref[k] - 1.0));
  }
  CAPTURE(cost_bp);
  CHECK(worst < 1e-10);
}

}  // namespace

// ---------------------------------------------------------------------- a mano

TEST_CASE("simulador: todo en liquidez rinde el tipo libre de riesgo") {
  MarketData md = make_market(20, {"A", "B"}, {0, 0});
  set_rf(md, 0.001);
  Schedule s = make_schedule_at({5});
  Plan plan = {make_weights({0.0, 0.0}, 1.0)};
  SimResult r = simulate(md, s, plan, 0, 19);
  REQUIRE(r.first_day == 6);
  REQUIRE(r.n_days() == 14);
  CHECK(r.gross_return[0] == 0.0);   // la cartera nace al cierre del primer día
  for (std::size_t k = 1; k < r.n_days(); ++k) {
    CHECK(r.gross_return[k] == doctest::Approx(0.001));
    CHECK(r.turnover[k] == 0.0);
    CHECK(r.cash_weight[k] == doctest::Approx(1.0));
  }
  CHECK(r.turnover[0] == 0.0);   // entrar en liquidez no compra nada
}

TEST_CASE("simulador: la entrada paga el coste del objetivo completo y la rentabilidad empieza al día siguiente") {
  MarketData md = make_market(20, {"A"}, {0});
  std::vector<double> p(20, 100.0);
  for (std::size_t d = 8; d < 20; ++d) p[d] = 100.0 + 10.0 * static_cast<double>(d - 7);   // sube desde el día 8
  set_series(md, 0, p);
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({5});   // ejecución el día 6
  Plan plan = {make_weights({1.0}, 0.0)};
  SimResult r = simulate(md, s, plan, 0, 12);
  CHECK(r.turnover[0] == doctest::Approx(1.0));
  CHECK(r.gross_return[0] == 0.0);
  CHECK(r.gross_return[1] == 0.0);   // día 7: precio igual
  CHECK(r.gross_return[2] == doctest::Approx(110.0 / 100.0 - 1.0));   // día 8
  CHECK(r.gross_return[3] == doctest::Approx(120.0 / 110.0 - 1.0));
  // 10 pb por lado: entrar con todo cuesta 10 pb, el primer día de la serie
  std::vector<double> net10 = net_returns(r, 10.0);
  CHECK(net10[0] == doctest::Approx(-0.001));
  CHECK(net10[2] == doctest::Approx(r.gross_return[2]));
  std::vector<double> net0 = net_returns(r, 0.0);
  CHECK(net0 == r.gross_return);
}

TEST_CASE("simulador: la ejecución es al cierre de t+1 y ese día lo gana la cartera vieja") {
  // Decisión 1 (día 4, ejecución 5): todo en B, que no se mueve.
  // Decisión 2 (día 9, ejecución 10): todo en A. A sube un 50 % justo el día 10.
  MarketData md = make_market(20, {"A", "B"}, {0, 0});
  std::vector<double> a(20, 100.0), b(20, 100.0);
  for (std::size_t d = 10; d < 20; ++d) a[d] = 150.0;
  for (std::size_t d = 11; d < 20; ++d) a[d] = 150.0 * (1.0 + 0.1 * static_cast<double>(d - 10));
  set_series(md, 0, a);
  set_series(md, 1, b);
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({4, 9});
  Plan plan = {make_weights({0.0, 1.0}, 0.0), make_weights({1.0, 0.0}, 0.0)};
  SimResult r = simulate(md, s, plan, 0, 14);
  const std::size_t day10 = static_cast<std::size_t>(10 - r.first_day);
  CHECK(r.gross_return[day10] == doctest::Approx(0.0));            // el salto del 50 % no es suyo
  CHECK(r.turnover[day10] == doctest::Approx(2.0));                // vende todo B, compra todo A
  CHECK(r.gross_return[day10 + 1] == doctest::Approx(0.1));        // la subida del día 11 sí
}

TEST_CASE("simulador: los pesos derivan entre rebalanceos") {
  // 50/50 entre A y B. A sube un 10 % el día 4, y otro 10 % el día 5. B no se mueve.
  MarketData md = make_market(12, {"A", "B"}, {0, 0});
  std::vector<double> a(12, 100.0), b(12, 100.0);
  for (std::size_t d = 4; d < 12; ++d) a[d] = 110.0;
  for (std::size_t d = 5; d < 12; ++d) a[d] = 121.0;
  set_series(md, 0, a);
  set_series(md, 1, b);
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2});   // ejecución el día 3
  Plan plan = {make_weights({0.5, 0.5}, 0.0)};
  SimResult r = simulate(md, s, plan, 0, 9);
  // valor: 0,5 · A/100 + 0,5. Día 4: 1,05. Día 5: 1,105.
  const std::size_t d4 = static_cast<std::size_t>(4 - r.first_day);
  CHECK(r.gross_return[d4] == doctest::Approx(0.05));
  CHECK(r.gross_return[d4 + 1] == doctest::Approx(1.105 / 1.05 - 1.0));
  // y los pesos que quedan al final son los derivados, no 50/50
  CHECK(r.final_asset_weights[0] == doctest::Approx(0.5 * 1.21 / 1.105));
  CHECK(r.final_asset_weights[1] == doctest::Approx(0.5 / 1.105));
  CHECK(r.final_cash_weight == doctest::Approx(0.0).epsilon(1e-12));
}

TEST_CASE("simulador: el turnover se mide contra los pesos derivados y no contra el objetivo anterior") {
  // A se duplica entre los dos rebalanceos. Derivado 2/3 y 1/3, objetivo otra vez 50/50.
  MarketData md = make_market(20, {"A", "B"}, {0, 0});
  std::vector<double> a(20, 100.0), b(20, 100.0);
  for (std::size_t d = 5; d < 20; ++d) a[d] = 200.0;
  set_series(md, 0, a);
  set_series(md, 1, b);
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2, 9});
  Plan plan = {make_weights({0.5, 0.5}, 0.0), make_weights({0.5, 0.5}, 0.0)};
  SimResult r = simulate(md, s, plan, 0, 15);
  const std::size_t second = static_cast<std::size_t>(10 - r.first_day);
  CHECK(r.turnover[second] == doctest::Approx(1.0 / 3.0));   // |0,5 - 2/3| + |0,5 - 1/3|
  // y el coste de 10 pb sobre ese turnover baja la rentabilidad de ese día
  std::vector<double> net = net_returns(r, 10.0);
  CHECK(net[second] == doctest::Approx((1.0 + r.gross_return[second]) * (1.0 - 0.001 / 3.0) - 1.0));
}

TEST_CASE("simulador: sin plan en una decisión no se opera, no se paga y los pesos siguen derivando") {
  MarketData md = make_market(20, {"A"}, {0});
  std::vector<double> a(20, 100.0);
  for (std::size_t d = 8; d < 20; ++d) a[d] = 120.0;
  set_series(md, 0, a);
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2, 6, 10});
  Plan plan = {make_weights({0.5}, 0.5), std::nullopt, std::nullopt};
  SimResult r = simulate(md, s, plan, 0, 18);
  for (std::size_t k = 1; k < r.n_days(); ++k) CHECK(r.turnover[k] == 0.0);
  CHECK(r.final_asset_weights[0] == doctest::Approx(0.5 * 1.2 / (0.5 * 1.2 + 0.5)));
}

TEST_CASE("simulador: las decisiones cuya ejecución cae después del último día no se ejecutan") {
  MarketData md = make_market(20, {"A"}, {0});
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2, 10});
  Plan plan = {make_weights({1.0}, 0.0), make_weights({0.5}, 0.5)};
  SimResult r = simulate(md, s, plan, 0, 10);   // la segunda se ejecutaría el día 11
  CHECK(r.final_asset_weights[0] > 0.99);
  SimResult r2 = simulate(md, s, plan, 0, 11);
  CHECK(r2.final_asset_weights[0] == doctest::Approx(0.5));
}

TEST_CASE("simulador: empezar en una decisión posterior ignora las anteriores") {
  MarketData md = make_market(30, {"A", "B"}, {0, 0});
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2, 12});
  Plan plan = {make_weights({1.0, 0.0}, 0.0), make_weights({0.0, 1.0}, 0.0)};
  SimResult r = simulate(md, s, plan, 1, 25);
  CHECK(r.first_day == 13);
  CHECK(r.turnover[0] == doctest::Approx(1.0));   // entra desde liquidez, no desde la cartera anterior
  CHECK(r.final_asset_weights[0] == 0.0);
}

// ----------------------------------------------------------------------- errores

TEST_CASE("simulador: argumentos incoherentes se rechazan") {
  MarketData md = make_market(20, {"A"}, {0});
  set_rf(md, 0.0);
  Schedule s = make_schedule_at({2, 8});
  Plan good = {make_weights({1.0}, 0.0), std::nullopt};
  CHECK_NOTHROW(simulate(md, s, good, 0, 15));
  CHECK_THROWS_AS(simulate(md, s, Plan{good[0]}, 0, 15), std::invalid_argument);          // plan corto
  CHECK_THROWS_AS(simulate(md, s, good, 2, 15), std::invalid_argument);                    // decisión inexistente
  CHECK_THROWS_AS(simulate(md, s, Plan{std::nullopt, good[0]}, 0, 15), std::invalid_argument);   // sin pesos al inicio
  CHECK_THROWS_AS(simulate(md, s, good, 0, 2), std::invalid_argument);                     // último día antes de la ejecución
  CHECK_THROWS_AS(simulate(md, s, good, 0, 20), std::invalid_argument);                    // fuera de los datos
  CHECK_NOTHROW(simulate(md, s, good, 0, 3));                                              // un solo día
  Plan wrong_size = {make_weights({0.5, 0.5}, 0.0), std::nullopt};
  CHECK_THROWS_AS(simulate(md, s, wrong_size, 0, 15), std::invalid_argument);
  Plan not_one = {make_weights({0.5}, 0.0), std::nullopt};
  CHECK_THROWS_AS(simulate(md, s, not_one, 0, 15), std::logic_error);
  CHECK_THROWS_AS(net_returns(simulate(md, s, good, 0, 15), -1.0), std::invalid_argument);
}

TEST_CASE("simulador: un activo con peso y sin rentabilidad es un error de datos") {
  MarketData md = make_market(20, {"A"}, {0});
  set_rf(md, 0.0);
  set_prices(md, 0, 100.0, {{9, kNaN}});
  Schedule s = make_schedule_at({2});
  Plan plan = {make_weights({1.0}, 0.0)};
  CHECK_THROWS_AS(simulate(md, s, plan, 0, 15), DataError);
  CHECK_NOTHROW(simulate(md, s, plan, 0, 8));   // antes del hueco no hay problema
  // el mismo hueco en un activo sin peso no molesta
  Plan cash = {make_weights({0.0}, 1.0)};
  CHECK_NOTHROW(simulate(md, s, cash, 0, 15));
  // y sin tipo libre de riesgo tampoco se puede simular
  MarketData no_rf = make_market(20, {"A"}, {0});
  no_rf.rf_daily[9] = kNaN;
  CHECK_THROWS_AS(simulate(no_rf, s, cash, 0, 15), DataError);
}

// ------------------------------------------------------- contra el simulador de referencia

TEST_CASE("simulador: coincide con un simulador de referencia en un mercado aleatorio, con y sin costes") {
  // 12 activos con caminatas aleatorias, 600 días y planes de pesos aleatorios, algunos con liquidez
  std::mt19937_64 rng(12345);
  auto uniform = [&]() { return static_cast<double>(rng() >> 11) / 9007199254740992.0; };
  const std::size_t n_assets = 12;
  const int n_days = 600;
  std::vector<std::string> tickers;
  for (std::size_t i = 0; i < n_assets; ++i) tickers.push_back(std::string(1, static_cast<char>('A' + i)));
  MarketData md = make_market(n_days, tickers, std::vector<int>(n_assets, 0));
  for (std::size_t a = 0; a < n_assets; ++a) {
    std::vector<double> p(static_cast<std::size_t>(n_days));
    p[0] = 50.0 + 100.0 * uniform();
    for (std::size_t d = 1; d < p.size(); ++d) p[d] = p[d - 1] * (1.0 + 0.04 * (uniform() - 0.5));
    set_series(md, a, p);
  }
  for (std::size_t d = 1; d < md.n_days(); ++d) md.rf_daily[d] = 0.00015 + 0.0001 * uniform();

  std::vector<int> days;
  for (int t = 40; t < n_days - 1; t += 21) days.push_back(t);
  Schedule s = make_schedule_at(days);
  Plan plan(days.size());
  for (std::size_t i = 0; i < days.size(); ++i) {
    if (i % 4 == 3) continue;   // algunas decisiones sin operar
    Weights w;
    w.asset.assign(n_assets, 0.0);
    double total = 0.0;
    for (std::size_t a = 0; a < n_assets; ++a) {
      if (uniform() < 0.5) {
        w.asset[a] = uniform();
        total += w.asset[a];
      }
    }
    const double cash_part = uniform() < 0.3 ? uniform() * (total > 0 ? total : 1.0) : 0.0;
    const double all = total + cash_part;
    if (all == 0.0) {
      w.cash = 1.0;
    } else {
      for (double& x : w.asset) x /= all;
      w.cash = cash_part / all;
    }
    plan[i] = w;
  }
  plan[0] = plan[0] ? plan[0] : make_weights(std::vector<double>(n_assets, 1.0 / n_assets), 0.0);

  for (double cost : {0.0, 5.0, 10.0, 20.0, 50.0}) {
    check_against_reference(md, s, plan, 0, n_days - 1, cost);
  }
  check_against_reference(md, s, plan, 4, 400, 10.0);   // empezando más tarde y acabando antes

  // los pesos al final suman 1 después de cientos de derivas
  SimResult r = simulate(md, s, plan, 0, n_days - 1);
  double sum = r.final_cash_weight;
  for (double w : r.final_asset_weights) sum += w;
  CHECK(sum == doctest::Approx(1.0).epsilon(1e-12));
}

TEST_CASE("simulador: el coste aplicado después equivale a simular con el coste dentro, nivel a nivel") {
  // Es la prueba que pide el diseño: los pesos no dependen del coste, así que una simulación
  // bruta compartida y el coste aplicado a posteriori dan lo mismo que simular cada nivel.
  MarketData md = make_market(120, {"A", "B", "C"}, {0, 0, 0});
  std::mt19937_64 rng(7);
  for (std::size_t a = 0; a < 3; ++a) {
    std::vector<double> p(120, 100.0);
    for (std::size_t d = 1; d < p.size(); ++d) p[d] = p[d - 1] * (1.0 + 0.06 * (static_cast<double>(rng() % 1000) / 1000.0 - 0.5));
    set_series(md, a, p);
  }
  set_rf(md, 0.0002);
  Schedule s = make_schedule_at({10, 30, 50, 70, 90});
  Plan plan = {make_weights({0.5, 0.5, 0.0}, 0.0), make_weights({0.0, 0.5, 0.5}, 0.0),
               make_weights({0.3, 0.3, 0.3}, 0.1), make_weights({1.0, 0.0, 0.0}, 0.0),
               make_weights({0.0, 0.0, 0.0}, 1.0)};
  SimResult shared = simulate(md, s, plan, 0, 119);
  for (double cost : {0.0, 5.0, 10.0, 20.0, 50.0}) {
    check_against_reference(md, s, plan, 0, 119, cost);
  }
  // mismos pesos con cualquier coste: el turnover bruto es único
  CHECK(shared.turnover[0] == doctest::Approx(1.0));
}

// ------------------------------------------------------------------------- planes

TEST_CASE("plan: el momentum con K = 3 solo tiene pesos en marzo, junio, septiembre y diciembre") {
  MarketData md = make_market(400, {"A", "B", "C", "D", "E", "F"}, {0, 0, 0, 0, 0, 0});
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0);
  Schedule s;
  for (int i = 0; i < 12; ++i) s.decisions.push_back(make_monthly_decision(260 + 10 * i, 1 + i));   // meses 1 a 12
  Plan quarterly = make_plan(md, s, make_momentum(3, 3));
  Plan monthly = make_plan(md, s, make_momentum(3, 1));
  Plan control = make_control_plan(md, s);
  REQUIRE(quarterly.size() == 12);
  for (int i = 0; i < 12; ++i) {
    const int month = 1 + i;
    CAPTURE(month);
    CHECK(quarterly[static_cast<std::size_t>(i)].has_value() == (month % 3 == 0));
    CHECK(monthly[static_cast<std::size_t>(i)].has_value());
    CHECK(control[static_cast<std::size_t>(i)].has_value());
  }
}

// ----------------------------------------------------------------------- datos reales

TEST_CASE("simulador: con datos reales, todas las carteras simulan y coinciden con la referencia") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);
  const int last = static_cast<int>(md.n_days()) - 1;

  std::vector<std::pair<std::string, Plan>> plans;
  for (const Params& p : crossover_grid()) plans.push_back({label(p), make_plan(md, s, p)});
  for (const Params& p : momentum_grid(false)) plans.push_back({label(p), make_plan(md, s, p)});
  plans.push_back({"MOM(J=12,K=1,skip)", make_plan(md, s, make_momentum(12, 1, true))});
  plans.push_back({"control", make_control_plan(md, s)});

  for (const auto& [name, plan] : plans) {
    CAPTURE(name);
    SimResult r = simulate(md, s, plan, 0, last);
    REQUIRE(r.first_day == s.decisions.front().execution_day);
    REQUIRE(r.last_day == last);
    // la serie empieza el 3 de enero de 2006
    CHECK(md.date[static_cast<std::size_t>(r.first_day)] == 20060103);

    for (std::size_t k = 0; k < r.n_days(); ++k) {
      REQUIRE(std::isfinite(r.gross_return[k]));
      CHECK(r.gross_return[k] > -0.5);
      CHECK(r.gross_return[k] < 0.5);
      CHECK(r.cash_weight[k] >= -1e-12);
      CHECK(r.cash_weight[k] <= 1.0 + 1e-12);
      CHECK(r.turnover[k] >= 0.0);
      CHECK(r.turnover[k] <= 2.0 + 1e-12);
    }
    // turnover solo en las ejecuciones que tienen plan
    std::size_t executions = 0;
    for (std::size_t i = 0; i < s.decisions.size(); ++i) {
      if (!plan[i]) continue;
      ++executions;
      // (una ejecución puede tener turnover cero, p. ej. de liquidez a liquidez)
    }
    std::size_t days_with_turnover = 0;
    for (double t : r.turnover) if (t > 0.0) ++days_with_turnover;
    CHECK(days_with_turnover <= executions);

    // la última decisión (nov 2024) se ejecuta el 2 de dic de 2024 y la serie llega a fin de año
    double sum = r.final_cash_weight;
    for (double w : r.final_asset_weights) sum += w;
    CHECK(sum == doctest::Approx(1.0).epsilon(1e-9));

    for (double cost : {0.0, 10.0, 50.0}) check_against_reference(md, s, plan, 0, last, cost);
  }

  // control: siempre invertida entera
  SimResult control = simulate(md, s, plans.back().second, 0, last);
  for (std::size_t k = 1; k < control.n_days(); ++k) CHECK(control.cash_weight[k] < 1e-12);   // k = 0 es antes de comprar
}
