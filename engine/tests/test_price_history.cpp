#include <stdexcept>
#include <string>
#include <vector>

#include "doctest.h"
#include "price_history.hpp"
#include "synthetic.hpp"

using namespace tfg;

TEST_CASE("price_history: deja leer hasta t incluido y lanza un error un día más allá") {
  MarketData md = make_market(10, {"A", "B"}, {0, 0});
  PriceHistory h(md, 5);
  CHECK(h.last_day() == 5);
  CHECK(h.price(0, 0) == 100.0);
  CHECK(h.price(0, 5) == 105.0);   // t incluido
  CHECK(h.price(1, 5) == 115.0);
  CHECK(h.ret(0, 5) == doctest::Approx(105.0 / 104.0 - 1.0));

  // el día t + 1 existe en los datos, pero la vista no lo enseña
  CHECK_THROWS_AS(h.price(0, 6), LookAheadError);
  CHECK_THROWS_AS(h.ret(0, 6), LookAheadError);
  CHECK_THROWS_AS(h.has_price(0, 6), LookAheadError);
  CHECK_THROWS_AS(h.price(1, 9), LookAheadError);
  CHECK(contains_text(message_of<LookAheadError>([&] { h.price(0, 7); }), "futuro"));
  CHECK(contains_text(message_of<LookAheadError>([&] { h.price(0, 7); }), "día 7"));
}

TEST_CASE("price_history: con t en el último día de los datos todo es visible") {
  MarketData md = make_market(10, {"A"}, {0});
  PriceHistory h(md, 9);
  CHECK(h.price(0, 9) == 109.0);
  CHECK_THROWS_AS(h.price(0, 10), LookAheadError);
}

TEST_CASE("price_history: el primer día con precio solo se revela si ya ha ocurrido") {
  // C sale a bolsa el día 7
  MarketData md = make_market(10, {"A", "B", "C"}, {0, 3, 7});
  CHECK(PriceHistory(md, 5).first_valid(0) == 0);
  CHECK(PriceHistory(md, 5).first_valid(1) == 3);
  CHECK(PriceHistory(md, 5).first_valid(2) == -1);   // en t = 5 no se sabe cuándo saldrá
  CHECK(PriceHistory(md, 6).first_valid(2) == -1);
  CHECK(PriceHistory(md, 7).first_valid(2) == 7);    // el día de la salida ya es pasado
  CHECK(PriceHistory(md, 9).first_valid(2) == 7);
}

TEST_CASE("price_history: has_price distingue un activo que aún no cotiza de uno que sí") {
  MarketData md = make_market(10, {"A", "B"}, {0, 4});
  PriceHistory h(md, 6);
  CHECK(h.has_price(0, 0));
  CHECK_FALSE(h.has_price(1, 3));   // B sale a bolsa el día 4
  CHECK(h.has_price(1, 4));
  CHECK(std::isnan(h.price(1, 3)));
  // un hueco en medio también es NaN
  md.price[0][2] = kNaN;
  CHECK_FALSE(h.has_price(0, 2));
}

TEST_CASE("price_history: cambiar el futuro no cambia nada de lo que se ve") {
  // El mismo mercado, con todo lo posterior a t = 4 destruido: precios absurdos, huecos y
  // fechas de salida a bolsa distintas. Una vista honesta no puede notar la diferencia.
  MarketData md = make_market(12, {"A", "B", "C"}, {0, 2, 8});
  MarketData future_changed = md;
  for (std::size_t a = 0; a < 3; ++a) {
    for (std::size_t d = 5; d < 12; ++d) {
      future_changed.price[a][d] = (d % 2 == 0) ? 1.0e9 : kNaN;
      future_changed.ret[a][d] = 1.0e9;
    }
  }
  future_changed.first_valid[2] = 5;   // C cotizaría desde el día 5 en vez del 8
  future_changed.last_valid[0] = 6;

  PriceHistory h1(md, 4);
  PriceHistory h2(future_changed, 4);
  for (std::size_t a = 0; a < 3; ++a) {
    CAPTURE(a);
    CHECK(h1.first_valid(a) == h2.first_valid(a));
    for (int d = 0; d <= 4; ++d) {
      CAPTURE(d);
      const double p1 = h1.price(a, d);
      const double p2 = h2.price(a, d);
      CHECK(((std::isnan(p1) && std::isnan(p2)) || p1 == p2));
    }
    // y tampoco hay forma de llegar a lo que cambió
    CHECK_THROWS_AS(h2.price(a, 5), LookAheadError);
  }
}

TEST_CASE("price_history: rechaza un t fuera de los datos, un día negativo y un activo inexistente") {
  MarketData md = make_market(10, {"A", "B"}, {0, 0});
  CHECK_THROWS_AS(PriceHistory(md, -1), std::out_of_range);
  CHECK_THROWS_AS(PriceHistory(md, 10), std::out_of_range);
  PriceHistory h(md, 5);
  CHECK_THROWS_AS(h.price(0, -1), std::out_of_range);
  CHECK_THROWS_AS(h.price(2, 0), std::out_of_range);
  CHECK_THROWS_AS(h.ret(7, 0), std::out_of_range);
  CHECK_THROWS_AS(h.first_valid(2), std::out_of_range);
  CHECK_THROWS_AS(h.ticker(2), std::out_of_range);
  CHECK(h.ticker(1) == "B");
  CHECK(h.n_assets() == 2);
}

TEST_CASE("price_history: no se construye desde un MarketData temporal") {
  // Una referencia a un temporal quedaría colgando. El constructor está borrado.
  CHECK_FALSE(std::is_constructible_v<PriceHistory, MarketData, int>);
  CHECK(std::is_constructible_v<PriceHistory, const MarketData&, int>);
}
