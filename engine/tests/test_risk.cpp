#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <vector>

#include "doctest.h"
#include "metrics.hpp"
#include "real_data.hpp"
#include "risk.hpp"
#include "synthetic.hpp"

using namespace tfg;

namespace {

// 100 rentabilidades (i - 50) / 1000 para i = 0..99: de -0,050 a 0,049 en pasos de 0,001.
std::vector<double> ladder() {
  std::vector<double> r(100);
  for (int i = 0; i < 100; ++i) r[static_cast<std::size_t>(i)] = (i - 50) / 1000.0;
  return r;
}

}  // namespace

// ------------------------------------------------------------------ cuantil normal

TEST_CASE("risk: el cuantil de la normal coincide con scipy") {
  struct Case { double p, z; };
  // valores de scipy.stats.norm.ppf
  const Case cases[] = {
      {1e-06, -4.753424308822899}, {0.001, -3.090232306167813}, {0.01, -2.3263478740408408},
      {0.025, -1.9599639845400545}, {0.05, -1.6448536269514729}, {0.1, -1.2815515655446004},
      {0.3, -0.5244005127080409}, {0.5, 0.0}, {0.7, 0.5244005127080407}, {0.9, 1.2815515655446004},
      {0.95, 1.6448536269514722}, {0.975, 1.959963984540054}, {0.99, 2.3263478740408408},
      {0.999, 3.090232306167813}, {0.999999, 4.753424308817087}};
  for (const Case& c : cases) {
    CAPTURE(c.p);
    // Cerca de 1 el cuantil está mal condicionado: 1 - 0,999999 en coma flotante ya arrastra un
    // error relativo de 1e-11, así que ahí se pide menos. Los niveles del experimento (0,95 y 0,99) son exactos.
    const double tol = c.p > 0.99999 ? 1e-10 : 1e-12;
    CHECK(std::fabs(normal_quantile(c.p) - c.z) < tol);
  }
  CHECK_THROWS_AS(normal_quantile(0.0), std::invalid_argument);
  CHECK_THROWS_AS(normal_quantile(1.0), std::invalid_argument);
  // simetría
  CHECK(normal_quantile(0.3) == doctest::Approx(-normal_quantile(0.7)).epsilon(1e-14));
}

// -------------------------------------------------------------------------- VaR

TEST_CASE("risk: k = techo de n(1 - c), sin que la coma flotante lo mueva") {
  CHECK(tail_count(100, 0.95) == 5);      // 100 * (1 - 0,95) = 5,000000000000004
  CHECK(tail_count(100, 0.99) == 1);      // 100 * (1 - 0,99) = 1,0000000000000009
  CHECK(tail_count(1000, 0.99) == 10);    // 10,000000000000009
  CHECK(tail_count(1000, 0.95) == 50);
  CHECK(tail_count(4280, 0.99) == 43);    // 42,8 -> 43, el caso del diseño
  CHECK(tail_count(4280, 0.95) == 214);   // 214,00000000000003
  CHECK(tail_count(250, 0.99) == 3);      // 2,5 -> 3
  CHECK(tail_count(10, 0.99) == 1);       // 0,1 -> 1 como mínimo
  CHECK(tail_count(101, 0.95) == 6);      // 5,05 -> 6
  CHECK(tail_count(10, 1.0 - 1e-12) == 1);   // n(1 - c) por debajo de la tolerancia: nunca cero
}

TEST_CASE("risk: VaR histórico, la k-ésima peor rentabilidad a mano") {
  std::vector<double> r = ladder();
  // 95 %: k = 5, la quinta peor es -0,046
  CHECK(historical_var(r, 0, 100, 0.95) == doctest::Approx(0.046));
  // 99 %: k = 1, la peor es -0,050
  CHECK(historical_var(r, 0, 100, 0.99) == doctest::Approx(0.050));
  // no depende del orden de las observaciones
  std::vector<double> shuffled = r;
  std::reverse(shuffled.begin(), shuffled.end());
  std::rotate(shuffled.begin(), shuffled.begin() + 37, shuffled.end());
  CHECK(historical_var(shuffled, 0, 100, 0.95) == historical_var(r, 0, 100, 0.95));
  // el rango recorta: solo las 50 primeras (-0,050 a -0,001), k = 3 al 95 % -> tercera peor, -0,048
  CHECK(historical_var(r, 0, 50, 0.95) == doctest::Approx(0.048));
  // el inicio del rango cuenta: las 50 últimas (0,000 a 0,049) tienen todas pérdida negativa,
  // la tercera peor es 0,002 y el VaR es -0,002
  CHECK(historical_var(r, 50, 100, 0.95) == doctest::Approx(-0.002));
  // y el final también: las observaciones 20..69 (-0,030 a 0,019), k = 3 -> tercera peor, -0,028
  CHECK(historical_var(r, 20, 70, 0.95) == doctest::Approx(0.028));
  // no interpola: con k = 3 el resultado es una observación, nunca un punto intermedio
  const double v = historical_var(r, 0, 50, 0.95);
  CHECK(std::count(r.begin(), r.end(), -v) == 1);
}

TEST_CASE("risk: VaR histórico sin pérdidas es negativo y no se recorta") {
  std::vector<double> gains = {0.01, 0.02, 0.03, 0.04, 0.05, 0.06, 0.07, 0.08, 0.09, 0.10};
  CHECK(historical_var(gains, 0, 10, 0.95) == doctest::Approx(-0.01));
}

TEST_CASE("risk: VaR paramétrico, z por sigma menos mu") {
  std::vector<double> r = {0.01, -0.01, 0.02, -0.02, 0.0};   // media 0, sigma muestral 0,0158114
  const double sd = std::sqrt(0.00025);
  CHECK(parametric_var(r, 0, 5, 0.95) == doctest::Approx(1.6448536269514722 * sd));
  CHECK(parametric_var(r, 0, 5, 0.99) == doctest::Approx(2.3263478740408408 * sd));
  // con media positiva el VaR baja: restar mu
  std::vector<double> shifted = {0.02, 0.0, 0.03, -0.01, 0.01};   // media 0,01, misma sigma
  CHECK(parametric_var(shifted, 0, 5, 0.95) == doctest::Approx(1.6448536269514722 * sd - 0.01));
}

TEST_CASE("risk: value_at_risk despacha al método pedido") {
  std::vector<double> r = ladder();
  CHECK(value_at_risk(VarMethod::Historical, r, 0, 100, 0.95) == historical_var(r, 0, 100, 0.95));
  CHECK(value_at_risk(VarMethod::Parametric, r, 0, 100, 0.95) == parametric_var(r, 0, 100, 0.95));
}

TEST_CASE("risk: confianza o rango incorrectos se rechazan") {
  std::vector<double> r = ladder();
  CHECK_THROWS_AS(historical_var(r, 0, 100, 0.0), std::invalid_argument);
  CHECK_THROWS_AS(historical_var(r, 0, 100, 1.0), std::invalid_argument);
  CHECK_THROWS_AS(parametric_var(r, 0, 100, 1.5), std::invalid_argument);
  CHECK_THROWS_AS(historical_var(r, 10, 5, 0.95), std::invalid_argument);
  CHECK_THROWS_AS(historical_var(r, 0, 101, 0.95), std::invalid_argument);
  CHECK_THROWS_AS(historical_var(r, 5, 5, 0.95), std::invalid_argument);
  CHECK_THROWS_AS(parametric_var(r, 5, 6, 0.95), std::invalid_argument);   // una observación
  r[10] = std::nan("");
  CHECK_THROWS_AS(historical_var(r, 0, 100, 0.95), std::invalid_argument);
  CHECK_NOTHROW(historical_var(r, 11, 100, 0.95));
}

// --------------------------------------------------------------- excepciones

TEST_CASE("risk: una excepción es una pérdida estrictamente mayor que el VaR") {
  std::vector<double> r = {-0.03, -0.02, -0.0200001, -0.019, 0.01, -0.05};
  CHECK(count_exceptions(r, 0, 6, 0.02) == 3);   // -0,03, -0,0200001 y -0,05; -0,02 exacto no cuenta
  CHECK(count_exceptions(r, 0, 6, 0.05) == 0);   // -0,05 es igual al VaR, no lo supera
  CHECK(count_exceptions(r, 1, 4, 0.02) == 1);
  CHECK(count_exceptions(r, 3, 3, 0.02) == 0);   // rango vacío
}

TEST_CASE("risk: contraste binomial de excepciones, a mano") {
  // n = 250 y 99 %: se esperan 2,5 excepciones con desviación √(250 · 0,01 · 0,99) = 1,5732
  ExceptionTest t = exception_test(250, 8, 0.99);
  CHECK(t.expected == doctest::Approx(2.5));
  CHECK(t.z == doctest::Approx(5.5 / std::sqrt(250 * 0.01 * 0.99)));
  CHECK(t.understates_risk);
  ExceptionTest ok = exception_test(250, 5, 0.99);   // z = 1,589
  CHECK(ok.z == doctest::Approx(2.5 / std::sqrt(250 * 0.01 * 0.99)));
  CHECK_FALSE(ok.understates_risk);
  // las excepciones de menos no marcan nada: una sola cola
  CHECK_FALSE(exception_test(250, 0, 0.99).understates_risk);
  // con n = 1000 la z de cero excepciones es -3,18: muy por debajo de -2 y aun así no marca
  CHECK(exception_test(1000, 0, 0.99).z < -3.0);
  CHECK_FALSE(exception_test(1000, 0, 0.99).understates_risk);
  // el límite es estricto: n = 400 al 95 % da media 20 y desviación √19 = 4,359, z = 2 exacto no marca
  ExceptionTest edge = exception_test(400, 20 + 9, 0.95);   // z = 9 / 4,3589 = 2,065
  CHECK(edge.understates_risk);
  ExceptionTest below = exception_test(400, 20 + 8, 0.95);   // z = 1,835
  CHECK_FALSE(below.understates_risk);
  // z = 2 exacto (n = 100, confianza 0,5: media 50, desviación 5, 60 excepciones) no marca, 61 sí
  CHECK(exception_test(100, 60, 0.5).z == 2.0);
  CHECK_FALSE(exception_test(100, 60, 0.5).understates_risk);
  CHECK(exception_test(100, 61, 0.5).understates_risk);
  CHECK_THROWS_AS(exception_test(0, 0, 0.99), std::invalid_argument);
  CHECK_THROWS_AS(exception_test(10, 11, 0.99), std::invalid_argument);
}

TEST_CASE("risk: check_var estima en un rango y cuenta en el siguiente") {
  // el rango de estimación es tranquilo (de -0,01 a 0,01) y el de contraste tiene tres días malos
  std::vector<double> r;
  for (int i = 0; i < 100; ++i) r.push_back(((i % 21) - 10) / 1000.0);   // -0,010 a 0,010
  for (int i = 0; i < 100; ++i) r.push_back(0.0);
  r[120] = -0.03;
  r[150] = -0.04;
  r[199] = -0.011;
  VarCheck c = check_var(VarMethod::Historical, r, 0, 100, 100, 200, 0.99);
  CHECK(c.var == doctest::Approx(0.010));            // la peor de las 100 en estimación (k = 1)
  CHECK(c.test.n == 100);
  CHECK(c.test.exceptions == 3);                     // -0,03, -0,04 y -0,011
  CHECK(c.test.expected == doctest::Approx(1.0));
  CHECK(c.test.z == doctest::Approx(2.0 / std::sqrt(100 * 0.01 * 0.99)));
  CHECK(c.test.understates_risk);                    // z = 2,01
  // el VaR se calcula solo con el rango de estimación: cambiar el de contraste no lo mueve
  r[120] = 0.5;
  CHECK(check_var(VarMethod::Historical, r, 0, 100, 100, 200, 0.99).var == c.var);
  // el contraste no puede solaparse con la estimación
  CHECK_THROWS_AS(check_var(VarMethod::Historical, r, 0, 100, 99, 200, 0.99), std::invalid_argument);
}

// ----------------------------------------------------------------- episodios

TEST_CASE("risk: episodios de drawdown a mano") {
  //          0    1    2   3    4    5   6    7   8   9    10
  std::vector<double> c = {100, 110, 90, 100, 120, 95, 130, 70, 72, 130, 131};
  std::vector<Episode> eps = drawdown_episodes(c);
  REQUIRE(eps.size() == 3);
  CHECK(eps[0].peak == 1);
  CHECK(eps[0].trough == 2);
  CHECK(eps[0].recovery == 4);                    // 120 >= 110
  CHECK(eps[0].depth == doctest::Approx(90.0 / 110.0 - 1.0));
  CHECK(eps[1].peak == 4);
  CHECK(eps[1].trough == 5);
  CHECK(eps[1].recovery == 6);
  CHECK(eps[1].depth == doctest::Approx(95.0 / 120.0 - 1.0));
  CHECK(eps[2].peak == 6);
  CHECK(eps[2].trough == 7);
  CHECK(eps[2].recovery == 9);                    // 130 vuelve exactamente al máximo: >= recupera
  CHECK(eps[2].depth == doctest::Approx(70.0 / 130.0 - 1.0));

  // bajistas con el 20 %: el segundo (-20,8 %) y el tercero (-46,2 %), no el primero (-18,2 %)
  std::vector<Episode> bears = bear_episodes(c, 0.20);
  REQUIRE(bears.size() == 2);
  CHECK(bears[0].peak == 4);
  CHECK(bears[1].peak == 6);
  CHECK(bear_episodes(c, 0.30).size() == 1);
  CHECK(bear_episodes(c, 0.10).size() == 3);
}

TEST_CASE("risk: un episodio sin recuperación, curvas planas y mínimos que se repiten") {
  std::vector<Episode> open = drawdown_episodes({100, 120, 80, 90});
  REQUIRE(open.size() == 1);
  CHECK(open[0].peak == 1);
  CHECK(open[0].trough == 2);
  CHECK(open[0].recovery == -1);

  CHECK(drawdown_episodes({1.0, 1.1, 1.2}).empty());
  CHECK(drawdown_episodes({1.0, 1.0, 1.0}).empty());
  CHECK(drawdown_episodes({}).empty());

  // dos mínimos iguales: gana el primero
  std::vector<Episode> tie = drawdown_episodes({100, 80, 90, 80, 100});
  REQUIRE(tie.size() == 1);
  CHECK(tie[0].trough == 1);
  CHECK(tie[0].recovery == 4);

  // caída ligeramente por debajo y por encima del umbral
  CHECK(bear_episodes({100, 79.99, 100}, 0.20).size() == 1);
  CHECK(bear_episodes({100, 80.01, 100}, 0.20).size() == 0);
  // profundidad exactamente igual al umbral (0,75 y 0,25 son exactos en binario): no es bajista
  CHECK(bear_episodes({100, 75, 100}, 0.25).size() == 0);
  CHECK(bear_episodes({100, 74, 100}, 0.25).size() == 1);
  CHECK_THROWS_AS(bear_episodes({100, 80}, 0.0), std::invalid_argument);
  CHECK_THROWS_AS(drawdown_episodes({100, 0.0}), std::invalid_argument);
}

TEST_CASE("risk: el mayor episodio es la pérdida máxima de metrics") {
  std::vector<double> c = {100, 110, 90, 100, 120, 95, 130, 70, 72, 130, 131, 100, 140, 90};
  Drawdown dd = max_drawdown(c);
  std::vector<Episode> eps = drawdown_episodes(c);
  const Episode* worst = &eps.front();
  for (const Episode& e : eps) if (e.depth < worst->depth) worst = &e;
  CHECK(dd.depth == doctest::Approx(worst->depth));
  CHECK(static_cast<std::size_t>(dd.peak) == worst->peak);
  CHECK(static_cast<std::size_t>(dd.trough) == worst->trough);
  CHECK(dd.recovery == worst->recovery);
}

// -------------------------------------------------------------------- datos reales

TEST_CASE("risk: con datos reales, los episodios bajistas de SPY son los tres del diseño") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  std::vector<Episode> bears = bear_episodes(md.spy_price, 0.20);
  auto date = [&](std::size_t i) { return md.date[i]; };
  REQUIRE(bears.size() == 3);
  // crisis financiera, covid y subidas de tipos de 2022
  CHECK(date(bears[0].peak) == 20071009);
  CHECK(date(bears[0].trough) == 20090309);
  CHECK(date(bears[1].peak) == 20200219);
  CHECK(date(bears[1].trough) == 20200323);
  CHECK(date(bears[2].peak) == 20220103);
  CHECK(date(bears[2].trough) == 20221012);
  // 2011 y finales de 2018 caen casi el 20 % pero no lo superan con el retorno total
  for (const Episode& e : drawdown_episodes(md.spy_price)) {
    const int y = date(e.peak) / 10000;
    if (y == 2011 || y == 2018) CHECK(e.depth > -0.20);
  }
}

TEST_CASE("risk: con datos reales, el VaR paramétrico infravalora al 99 % y 2008 rompe el VaR de 2006-2007") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  // rentabilidades diarias de SPY desde el 4 de enero de 2006 hasta el final
  auto first_of = [&](int yyyymmdd) {
    std::size_t i = 0;
    while (md.date[i] < yyyymmdd) ++i;
    return i;
  };
  const std::size_t b2006 = first_of(20060103) + 1, b2008 = first_of(20080101), b2009 = first_of(20090101);
  const std::size_t end = md.n_days();
  // 99 %: en una muestra con colas gruesas el histórico supera al paramétrico
  const double hist = historical_var(md.spy_ret, b2008, end, 0.99);
  const double param = parametric_var(md.spy_ret, b2008, end, 0.99);
  CHECK(hist > param);
  // estimando con 2006-2007 (años tranquilos), 2008 tiene muchas más excepciones de las esperadas
  VarCheck h = check_var(VarMethod::Historical, md.spy_ret, b2006, b2008, b2008, b2009, 0.99);
  VarCheck p = check_var(VarMethod::Parametric, md.spy_ret, b2006, b2008, b2008, b2009, 0.99);
  CHECK(h.test.understates_risk);
  CHECK(p.test.understates_risk);
  CHECK(h.test.exceptions > 5);
}
