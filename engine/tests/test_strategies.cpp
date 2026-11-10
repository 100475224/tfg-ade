#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "doctest.h"
#include "eligibility.hpp"
#include "real_data.hpp"
#include "strategies.hpp"
#include "synthetic.hpp"

using namespace tfg;

namespace {

using Indices = std::vector<std::size_t>;

std::vector<std::string> names(const MarketData& md, const std::vector<double>& weights) {
  std::vector<std::string> out;
  for (std::size_t a = 0; a < weights.size(); ++a) {
    if (weights[a] > 0.0) out.push_back(md.ticker[a]);
  }
  return out;
}

// Mercado de n activos A, B, C... con 300 días y precio 100 constante.
MarketData flat_market(std::size_t n, int n_days = 300) {
  std::vector<std::string> tickers;
  for (std::size_t i = 0; i < n; ++i) tickers.push_back(std::string(1, static_cast<char>('A' + i)));
  MarketData md = make_market(n_days, tickers, std::vector<int>(n, 0));
  for (std::size_t a = 0; a < n; ++a) set_prices(md, a, 100.0);
  return md;
}

Indices all_assets(const MarketData& md) {
  Indices e(md.n_assets());
  std::iota(e.begin(), e.end(), std::size_t{0});
  return e;
}

// Pone los precios de los últimos 4 días (t-3 a t) de un activo.
void set_tail(MarketData& md, std::size_t a, int t, double p0, double p1, double p2, double p3) {
  set_prices(md, a, 100.0, {{t - 3, p0}, {t - 2, p1}, {t - 1, p2}, {t, p3}});
}

}  // namespace

// ------------------------------------------------------------------ check_weights

TEST_CASE("pesos: acepta unos pesos válidos y rechaza los que no suman 1 o son negativos") {
  Weights ok;
  ok.asset = {0.25, 0.25, 0.0};
  ok.cash = 0.5;
  CHECK_NOTHROW(check_weights(ok));

  Weights off = ok;
  off.cash = 0.4;
  CHECK_THROWS_AS(check_weights(off), std::logic_error);

  Weights negative = ok;
  negative.asset[2] = -0.1;
  negative.cash = 0.6;   // sigue sumando 1, pero con un peso negativo
  CHECK_THROWS_AS(check_weights(negative), std::logic_error);

  Weights nan = ok;
  nan.asset[0] = kNaN;
  CHECK_THROWS_AS(check_weights(nan), std::logic_error);
  Weights nan_cash = ok;
  nan_cash.cash = kNaN;
  CHECK_THROWS_AS(check_weights(nan_cash), std::logic_error);
}

TEST_CASE("pesos: la tolerancia es de 1e-9") {
  Weights w;
  w.asset = {0.5};
  w.cash = 0.5 + 1e-10;
  CHECK_NOTHROW(check_weights(w));
  w.cash = 0.5 + 1e-8;
  CHECK_THROWS_AS(check_weights(w), std::logic_error);
}

// ----------------------------------------------------------------- cruce de medias

TEST_CASE("cruce: señal de compra si la media rápida supera a la lenta, a mano") {
  const int t = 100;
  MarketData md = flat_market(4);
  // rápida = 2 sesiones, lenta = 4 sesiones, últimos cuatro precios:
  set_tail(md, 0, t, 10, 10, 10, 16);   // A: rápida 13, lenta 11,5     sube, compra
  set_tail(md, 1, t, 16, 10, 10, 10);   // B: rápida 10, lenta 11,5     baja, liquidez
  set_tail(md, 2, t, 8, 8, 8, 8);       // C: rápida 8, lenta 8         igual, liquidez
  set_tail(md, 3, t, 4, 6, 6, 4);       // D: rápida 5, lenta 5         empate, liquidez

  Weights w = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  CHECK(w.asset[0] == doctest::Approx(0.25));
  CHECK(w.asset[1] == 0.0);
  CHECK(w.asset[2] == 0.0);
  CHECK(w.asset[3] == 0.0);
  CHECK(w.cash == doctest::Approx(0.75));
  CHECK_NOTHROW(check_weights(w));
}

TEST_CASE("cruce: sin ninguna señal todo es liquidez y con todas la cartera está invertida") {
  const int t = 100;
  MarketData md = flat_market(3);
  for (std::size_t a = 0; a < 3; ++a) set_tail(md, a, t, 20, 18, 16, 14);   // todas bajan
  Weights down = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  CHECK(down.cash == doctest::Approx(1.0));
  CHECK(std::accumulate(down.asset.begin(), down.asset.end(), 0.0) == 0.0);

  for (std::size_t a = 0; a < 3; ++a) set_tail(md, a, t, 14, 16, 18, 20);   // todas suben
  Weights up = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  CHECK(up.cash == doctest::Approx(0.0).epsilon(1e-12));
  for (double x : up.asset) CHECK(x == doctest::Approx(1.0 / 3.0));
}

TEST_CASE("cruce: la parte de cada activo no depende de cuántos tienen señal") {
  // Con partes fijas 1/N, que otro activo pierda la señal no cambia el peso del que la mantiene
  const int t = 100;
  MarketData md = flat_market(4);
  for (std::size_t a = 0; a < 4; ++a) set_tail(md, a, t, 14, 16, 18, 20);
  Weights four = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  set_tail(md, 3, t, 20, 18, 16, 14);
  Weights three = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  for (std::size_t a = 0; a < 3; ++a) CHECK(four.asset[a] == three.asset[a]);
  CHECK(three.cash == doctest::Approx(0.25));
}

TEST_CASE("cruce: solo reparte entre los activos elegibles") {
  const int t = 100;
  MarketData md = flat_market(5);
  for (std::size_t a = 0; a < 5; ++a) set_tail(md, a, t, 14, 16, 18, 20);
  Indices eligible = {0, 2, 3};   // B y E no son elegibles aunque tengan señal
  Weights w = crossover_weights(PriceHistory(md, t), eligible, 2, 4);
  CHECK(w.asset[1] == 0.0);
  CHECK(w.asset[4] == 0.0);
  CHECK(w.asset[0] == doctest::Approx(1.0 / 3.0));
  CHECK(w.cash == doctest::Approx(0.0).epsilon(1e-12));
}

TEST_CASE("cruce: ventanas largas usan exactamente las sesiones pedidas") {
  // Rápida 3 y lenta 6 sobre la secuencia ...,1,1,1,9,9,9 (ventana lenta = todo): rápida 9, lenta 5
  const int t = 100;
  MarketData md = flat_market(1);
  set_prices(md, 0, 1.0, {{t - 2, 9}, {t - 1, 9}, {t, 9}});
  CHECK(crossover_weights(PriceHistory(md, t), {0}, 3, 6).asset[0] == 1.0);
  // Un día antes de la ventana lenta (t-6) no debe influir: lo pongo enorme
  set_prices(md, 0, 1.0, {{t - 2, 9}, {t - 1, 9}, {t, 9}, {t - 6, 1000}});
  CHECK(crossover_weights(PriceHistory(md, t), {0}, 3, 6).asset[0] == 1.0);
  // Pero el día t-5, que sí entra en la lenta, lo cambia: lenta = (1000+1+1+9+9+9)/6 > rápida 9
  set_prices(md, 0, 1.0, {{t - 2, 9}, {t - 1, 9}, {t, 9}, {t - 5, 1000}});
  CHECK(crossover_weights(PriceHistory(md, t), {0}, 3, 6).asset[0] == 0.0);
}

TEST_CASE("cruce: lo posterior a t no cambia el resultado") {
  const int t = 100;
  MarketData md = flat_market(3);
  for (std::size_t a = 0; a < 3; ++a) set_tail(md, a, t, 14, 16, 18, 20);
  MarketData wrecked = md;
  for (std::size_t a = 0; a < 3; ++a) {
    for (int d = t + 1; d < 300; ++d) wrecked.price[a][static_cast<std::size_t>(d)] = 1.0e9 * (a + 1);
  }
  Weights w1 = crossover_weights(PriceHistory(md, t), all_assets(md), 2, 4);
  Weights w2 = crossover_weights(PriceHistory(wrecked, t), all_assets(wrecked), 2, 4);
  CHECK(w1.asset == w2.asset);
  CHECK(w1.cash == w2.cash);
}

TEST_CASE("cruce: sin elegibles todo es liquidez y los parámetros malos se rechazan") {
  MarketData md = flat_market(2);
  PriceHistory h(md, 100);
  Weights none = crossover_weights(h, {}, 2, 4);
  CHECK(none.cash == 1.0);
  CHECK_NOTHROW(check_weights(none));
  CHECK_THROWS_AS(crossover_weights(h, {0}, 4, 4), std::invalid_argument);
  CHECK_THROWS_AS(crossover_weights(h, {0}, 5, 4), std::invalid_argument);
  CHECK_THROWS_AS(crossover_weights(h, {0}, 0, 4), std::invalid_argument);
}

TEST_CASE("cruce: un hueco en la ventana o histórico insuficiente es un error de datos") {
  MarketData md = flat_market(1);
  set_prices(md, 0, 100.0, {{97, kNaN}});
  CHECK_THROWS_AS(crossover_weights(PriceHistory(md, 100), {0}, 2, 4), DataError);   // la lenta de 4 incluye el día 97
  CHECK_NOTHROW(crossover_weights(PriceHistory(md, 100), {0}, 2, 3));                // la lenta de 3 empieza en el 98
  // la ventana lenta no cabe antes del día 0
  MarketData fresh = flat_market(1);
  CHECK_THROWS_AS(crossover_weights(PriceHistory(fresh, 5), {0}, 2, 10), DataError);
}

// ------------------------------------------------------------------------ momentum

TEST_CASE("momentum: compra el tercio superior por rentabilidad, a mano") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);   // J = 3 -> inicio en el día 147
  const int start = dec.month_end_back[3];
  REQUIRE(start == 147);
  MarketData md = flat_market(9);
  const double r[9] = {0.05, 0.30, -0.10, 0.20, 0.10, 0.00, 0.25, -0.20, 0.15};
  for (std::size_t a = 0; a < 9; ++a) set_prices(md, a, 100.0, {{t, 100.0 * (1.0 + r[a])}});

  Weights w = momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false);
  // 9 elegibles, tercio superior = 3: B (0,30), G (0,25), D (0,20)
  CHECK(names(md, w.asset) == std::vector<std::string>{"B", "D", "G"});
  CHECK(w.asset[1] == doctest::Approx(1.0 / 3.0));
  CHECK(w.asset[3] == doctest::Approx(1.0 / 3.0));
  CHECK(w.asset[6] == doctest::Approx(1.0 / 3.0));
  CHECK(w.cash == 0.0);
  CHECK_NOTHROW(check_weights(w));
}

TEST_CASE("momentum: el tercio superior es el suelo de n/3") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  struct Case { std::size_t n; std::size_t top; };
  for (Case c : {Case{3, 1}, Case{4, 1}, Case{5, 1}, Case{6, 2}, Case{8, 2}, Case{9, 3}, Case{10, 3}, Case{11, 3}, Case{12, 4}}) {
    CAPTURE(c.n);
    MarketData md = flat_market(c.n);
    for (std::size_t a = 0; a < c.n; ++a) {
      set_prices(md, a, 100.0, {{t, 100.0 + static_cast<double>(a)}});   // la última es la mejor
    }
    Weights w = momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false);
    CHECK(static_cast<std::size_t>(std::count_if(w.asset.begin(), w.asset.end(), [](double x) { return x > 0; })) == c.top);
    CHECK(w.cash == 0.0);
    // y son los de mayor rentabilidad: los últimos `top`
    for (std::size_t a = c.n - c.top; a < c.n; ++a) CHECK(w.asset[a] > 0.0);
  }
}

TEST_CASE("momentum: con menos de 3 elegibles toda la cartera queda en liquidez") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  MarketData md = flat_market(2);
  Weights w = momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false);
  CHECK(w.cash == 1.0);
  CHECK_NOTHROW(check_weights(w));
  Weights none = momentum_weights(PriceHistory(md, t), dec, {}, 3, false);
  CHECK(none.cash == 1.0);
}

TEST_CASE("momentum: los empates en la frontera se resuelven por orden alfabético") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  MarketData md = flat_market(6);   // tercio superior = 2
  // A, B, C y F empatan exactamente en 10 %, D en 5 %, E en 20 %
  const double end[6] = {110, 110, 110, 105, 120, 110};
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0, {{t, end[a]}});
  Weights w = momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false);
  CHECK(names(md, w.asset) == std::vector<std::string>{"A", "E"});

  // Si el empate cruza la frontera de otra forma: E y A empatan arriba y B, C, F detrás
  const double end2[6] = {120, 110, 110, 105, 120, 110};
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0, {{t, end2[a]}});
  CHECK(names(md, momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false).asset) ==
        std::vector<std::string>{"A", "E"});
  // Tres empatados arriba, entra el primero alfabético que cabe: B, C y F empatan, solo hay 2 plazas
  const double end3[6] = {90, 120, 120, 105, 80, 120};
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0, {{t, end3[a]}});
  CHECK(names(md, momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false).asset) ==
        std::vector<std::string>{"B", "C"});
}

TEST_CASE("momentum: la formación usa el día del mes correcto y no un día más ni uno menos") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  const int start = dec.month_end_back[6];   // J = 6
  REQUIRE(start == 84);
  // A: todo el movimiento en el día de inicio (de 50 a 100 después). B: en el día siguiente.
  MarketData md = flat_market(3);
  set_prices(md, 0, 100.0, {{start, 50.0}, {t, 110.0}});    // rentabilidad real: 110/50 - 1 = 120 %
  set_prices(md, 1, 100.0, {{start, 100.0}, {t, 150.0}});   // 50 %
  set_prices(md, 2, 100.0, {{start, 100.0}, {t, 120.0}});   // 20 %
  CHECK(names(md, momentum_weights(PriceHistory(md, t), dec, all_assets(md), 6, false).asset) ==
        std::vector<std::string>{"A"});
  // Un día antes o después del inicio no cuenta: ponemos un precio absurdo en start-1 y start+1
  md.price[1][static_cast<std::size_t>(start - 1)] = 1.0;
  md.price[1][static_cast<std::size_t>(start + 1)] = 1.0;
  CHECK(names(md, momentum_weights(PriceHistory(md, t), dec, all_assets(md), 6, false).asset) ==
        std::vector<std::string>{"A"});
  // Con J = 3 el inicio es otro (día 147) y no se ve ni A ni lo de arriba
  const int start3 = dec.month_end_back[3];
  set_prices(md, 0, 100.0, {{start3, 100.0}, {t, 105.0}});
  set_prices(md, 1, 100.0, {{start3, 100.0}, {t, 150.0}});
  set_prices(md, 2, 100.0, {{start3, 100.0}, {t, 120.0}});
  CHECK(names(md, momentum_weights(PriceHistory(md, t), dec, all_assets(md), 3, false).asset) ==
        std::vector<std::string>{"B"});
}

TEST_CASE("momentum: con salto la formación termina un mes antes y empieza un mes antes") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  MarketData md = flat_market(3);
  // J = 3 con salto: fin = hace 1 mes (día 189), inicio = hace 4 meses (día 126)
  const int end = dec.month_end_back[1];
  const int start = dec.month_end_back[4];
  REQUIRE(end == 189);
  REQUIRE(start == 126);
  set_prices(md, 0, 100.0, {{start, 100.0}, {end, 130.0}, {t, 90.0}});   // buena hasta el mes pasado, cae el último
  set_prices(md, 1, 100.0, {{start, 100.0}, {end, 110.0}, {t, 140.0}});   // sube el último mes
  set_prices(md, 2, 100.0, {{start, 100.0}, {end, 100.0}, {t, 100.0}});
  PriceHistory h(md, t);
  CHECK(names(md, momentum_weights(h, dec, all_assets(md), 3, true).asset) == std::vector<std::string>{"A"});
  CHECK(names(md, momentum_weights(h, dec, all_assets(md), 3, false).asset) == std::vector<std::string>{"B"});
}

TEST_CASE("momentum: con salto y 12 meses se deja fuera a quien no tiene precio 13 meses atrás") {
  const int t = 290;
  Decision dec = make_monthly_decision(t);
  const int start = dec.month_end_back[13];   // 290 - 273 = 17
  REQUIRE(start == 17);
  // 9 activos. I sale a bolsa en el día 20: tiene 12 meses de histórico, no 13.
  std::vector<std::string> tickers = {"A", "B", "C", "D", "E", "F", "G", "H", "I"};
  std::vector<int> first(9, 0);
  first[8] = 20;
  MarketData md = make_market(300, tickers, first);
  for (std::size_t a = 0; a < 9; ++a) set_prices(md, a, 100.0, {{dec.month_end_back[1], 100.0 + static_cast<double>(a)}});
  PriceHistory h(md, t);
  Indices eligible = all_assets(md);
  // sin salto: el inicio es el día 38 (hace 12 meses), I ya cotiza. Entra al ranking con 9
  Weights plain = momentum_weights(h, dec, eligible, 12, false);
  CHECK(std::count_if(plain.asset.begin(), plain.asset.end(), [](double x) { return x > 0; }) == 3);
  // con salto: I no tiene precio en el día 17, sale del ranking y quedan 8 -> tercio = 2
  Weights skip = momentum_weights(h, dec, eligible, 12, true);
  CHECK(skip.asset[8] == 0.0);
  CHECK(std::count_if(skip.asset.begin(), skip.asset.end(), [](double x) { return x > 0; }) == 2);
}

TEST_CASE("momentum: solo puntúa a los elegibles") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  MarketData md = flat_market(6);
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0, {{t, 100.0 + 10.0 * static_cast<double>(a)}});
  Indices eligible = {0, 1, 2};   // F, E, D rentan más pero no son elegibles
  Weights w = momentum_weights(PriceHistory(md, t), dec, eligible, 3, false);
  CHECK(names(md, w.asset) == std::vector<std::string>{"C"});
}

TEST_CASE("momentum: lo posterior a t no cambia el resultado") {
  const int t = 210;
  Decision dec = make_monthly_decision(t);
  MarketData md = flat_market(6);
  for (std::size_t a = 0; a < 6; ++a) set_prices(md, a, 100.0, {{t, 100.0 + 5.0 * static_cast<double>(a)}});
  MarketData wrecked = md;
  for (std::size_t a = 0; a < 6; ++a) {
    for (int d = t + 1; d < 300; ++d) wrecked.price[a][static_cast<std::size_t>(d)] = 1.0e9 * (6 - a);
  }
  Weights w1 = momentum_weights(PriceHistory(md, t), dec, all_assets(md), 6, false);
  Weights w2 = momentum_weights(PriceHistory(wrecked, t), dec, all_assets(wrecked), 6, false);
  CHECK(w1.asset == w2.asset);
}

TEST_CASE("momentum: parámetros fuera de la tabla del calendario se rechazan") {
  MarketData md = flat_market(3);
  Decision dec = make_monthly_decision(210);
  PriceHistory h(md, 210);
  CHECK_THROWS_AS(momentum_weights(h, dec, all_assets(md), 0, false), std::invalid_argument);
  CHECK_THROWS_AS(momentum_weights(h, dec, all_assets(md), 14, false), std::invalid_argument);
  CHECK_THROWS_AS(momentum_weights(h, dec, all_assets(md), 13, true), std::invalid_argument);   // 13 + salto = 14 meses
  CHECK_NOTHROW(momentum_weights(h, dec, all_assets(md), 13, false));                            // llega justo a la tabla
  CHECK_NOTHROW(momentum_weights(h, dec, all_assets(md), 12, true));
}

// ------------------------------------------------------------------------ control

TEST_CASE("control: todos los elegibles con el mismo peso") {
  MarketData md = flat_market(5);
  PriceHistory h(md, 100);
  Weights w = control_weights(h, {0, 2, 4});
  CHECK(w.asset[0] == doctest::Approx(1.0 / 3.0));
  CHECK(w.asset[2] == doctest::Approx(1.0 / 3.0));
  CHECK(w.asset[4] == doctest::Approx(1.0 / 3.0));
  CHECK(w.asset[1] == 0.0);
  CHECK(w.cash == 0.0);
  CHECK_NOTHROW(check_weights(w));
  CHECK(control_weights(h, {}).cash == 1.0);
}

// ---------------------------------------------------------------------- rebalanceo

TEST_CASE("rebalanceo: el momentum con K = 3 solo repone en marzo, junio, septiembre y diciembre") {
  for (int month = 1; month <= 12; ++month) {
    CAPTURE(month);
    Decision d = make_monthly_decision(100, month);
    CHECK(is_rebalance_decision(make_crossover(20, 100), d));
    CHECK(is_rebalance_decision(make_momentum(6, 1), d));
    CHECK(is_rebalance_decision(make_momentum(6, 3), d) == (month == 3 || month == 6 || month == 9 || month == 12));
    CHECK(is_rebalance_decision(make_momentum(6, 3, true), d) == (month % 3 == 0));
  }
  CHECK_THROWS_AS(is_rebalance_decision(make_momentum(6, 2), make_monthly_decision(100)), std::invalid_argument);
}

// ----------------------------------------------------------------- target_weights

TEST_CASE("target_weights: aplica la elegibilidad antes de la estrategia") {
  // 300 días, decisión en t = 270: la base (hace 12 meses) es el día 18
  const int t = 270;
  Decision dec = make_monthly_decision(t);
  REQUIRE(dec.base_day == 18);
  // D sale a bolsa en el día 19 (un día después de la base), no es elegible aunque suba mucho
  MarketData md = make_market(300, {"A", "B", "C", "D"}, {0, 0, 0, 19});
  for (std::size_t a = 0; a < 4; ++a) set_prices(md, a, 100.0);
  set_prices(md, 3, 100.0, {{t, 500.0}});
  set_prices(md, 0, 100.0, {{t, 130.0}});
  set_prices(md, 1, 100.0, {{t, 110.0}});
  PriceHistory h(md, t);

  Weights control = control_target_weights(h, dec);
  CHECK(control.asset[3] == 0.0);
  CHECK(control.asset[0] == doctest::Approx(1.0 / 3.0));

  Weights mom = target_weights(make_momentum(3, 1), h, dec);   // 3 elegibles -> top 1 = A
  CHECK(names(md, mom.asset) == std::vector<std::string>{"A"});
  CHECK(mom.asset[3] == 0.0);

  Weights cross = target_weights(make_crossover(10, 100), h, dec);
  CHECK(cross.asset[3] == 0.0);
  CHECK_NOTHROW(check_weights(cross));
}

TEST_CASE("target_weights: la vista debe terminar en el día de decisión") {
  MarketData md = flat_market(3);
  Decision dec = make_monthly_decision(270);
  CHECK_THROWS_AS(target_weights(make_momentum(3, 1), PriceHistory(md, 260), dec), std::invalid_argument);
  CHECK_THROWS_AS(control_target_weights(PriceHistory(md, 280), dec), std::invalid_argument);
}

// ------------------------------------------------------------------ datos reales

namespace {

// Oráculo independiente de calendario: último día de cada mes de hace m meses, desde las fechas.
int month_end_oracle(const MarketData& md, int date_yyyymmdd, int months_back) {
  std::map<int, int> last_of_month;
  for (std::size_t d = 0; d < md.n_days(); ++d) last_of_month[md.date[d] / 100] = static_cast<int>(d);
  int months = (date_yyyymmdd / 10000) * 12 + (date_yyyymmdd / 100 % 100 - 1) - months_back;
  int yyyymm = (months / 12) * 100 + months % 12 + 1;
  auto it = last_of_month.find(yyyymm);
  return it == last_of_month.end() ? 0 : it->second;
}

}  // namespace

TEST_CASE("estrategias: con datos reales, todas las combinaciones dan pesos válidos en cada decisión") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);

  std::vector<Params> grid = crossover_grid();
  for (const Params& p : momentum_grid(false)) grid.push_back(p);
  for (const Params& p : momentum_grid(true)) grid.push_back(p);
  REQUIRE(grid.size() == 9 + 8 + 8);

  for (const Decision& dec : s.decisions) {
    PriceHistory h(md, dec.decision_day);
    CAPTURE(md.date[dec.decision_day]);
    const Indices eligible = eligible_assets(h, dec);
    const double n = static_cast<double>(eligible.size());

    Weights control = control_target_weights(h, dec);
    CHECK(std::count_if(control.asset.begin(), control.asset.end(), [](double x) { return x > 0; }) ==
          static_cast<long>(eligible.size()));
    CHECK(control.cash == 0.0);

    for (const Params& p : grid) {
      CAPTURE(label(p));
      Weights w = target_weights(p, h, dec);   // valida suma 1 y no negativos
      // nada fuera de los elegibles
      for (std::size_t a = 0; a < w.asset.size(); ++a) {
        if (w.asset[a] > 0.0) CHECK(std::binary_search(eligible.begin(), eligible.end(), a));
      }
      const long held = std::count_if(w.asset.begin(), w.asset.end(), [](double x) { return x > 0; });
      if (p.family == Family::Crossover) {
        // cada parte vale 1/N: el peso invertido es held / N y la liquidez el resto
        CHECK(static_cast<double>(held) / n + w.cash == doctest::Approx(1.0));
      } else {
        CHECK(w.cash == 0.0);
        if (!p.skip_month) CHECK(static_cast<std::size_t>(held) == eligible.size() / 3);
        else CHECK(static_cast<std::size_t>(held) <= eligible.size() / 3);
      }
    }
  }
}

TEST_CASE("estrategias: con datos reales, el cruce y el momentum coinciden con un cálculo independiente") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  Schedule s = build_schedule(md);

  for (const Decision& dec : s.decisions) {
    PriceHistory h(md, dec.decision_day);
    CAPTURE(md.date[dec.decision_day]);
    const Indices eligible = eligible_assets(h, dec);
    const int t = dec.decision_day;

    // Cruce (50, 200) y (10, 100): medias en long double directamente sobre md.price
    for (auto [f, l] : {std::pair{50, 200}, std::pair{10, 100}}) {
      CAPTURE(f);
      Weights w = target_weights(make_crossover(f, l), h, dec);
      for (std::size_t a : eligible) {
        long double fast = 0, slow = 0;
        for (int d = t - f + 1; d <= t; ++d) fast += md.price[a][static_cast<std::size_t>(d)];
        for (int d = t - l + 1; d <= t; ++d) slow += md.price[a][static_cast<std::size_t>(d)];
        const bool buy = fast / f > slow / l;
        CAPTURE(md.ticker[a]);
        CHECK((w.asset[a] > 0.0) == buy);
      }
    }

    // Momentum: ranking por (rentabilidad descendente, ticker ascendente), fechas por mapa
    for (int skip : {0, 1}) {
      for (int j : {3, 6, 9, 12}) {
        CAPTURE(j);
        CAPTURE(skip);
        const int date = md.date[t];
        const int end_day = skip ? month_end_oracle(md, date, 1) : t;
        const int start_day = month_end_oracle(md, date, j + skip);
        std::vector<std::pair<double, std::string>> ranking;   // (-rentabilidad, ticker)
        for (std::size_t a : eligible) {
          if (std::isnan(md.price[a][static_cast<std::size_t>(start_day)])) continue;
          const double r = md.price[a][static_cast<std::size_t>(end_day)] / md.price[a][static_cast<std::size_t>(start_day)] - 1.0;
          ranking.push_back({-r, md.ticker[a]});
        }
        std::sort(ranking.begin(), ranking.end());
        std::set<std::string> expected;
        for (std::size_t i = 0; i < ranking.size() / 3; ++i) expected.insert(ranking[i].second);

        Weights w = target_weights(make_momentum(j, 1, skip == 1), h, dec);
        std::set<std::string> got;
        for (const std::string& name : names(md, w.asset)) got.insert(name);
        CHECK(got == expected);
      }
    }
  }
}
