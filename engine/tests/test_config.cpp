#include <algorithm>
#include <set>
#include <string>

#include "config.hpp"
#include "doctest.h"

using namespace tfg;

TEST_CASE("config: la rejilla del cruce tiene 9 combinaciones con F < L") {
  std::vector<Params> g = crossover_grid();
  CHECK(g.size() == 9);
  for (const Params& p : g) {
    CHECK(p.family == Family::Crossover);
    CHECK(p.fast < p.slow);
  }
}

TEST_CASE("config: el orden de la rejilla del cruce es F y luego L") {
  std::vector<Params> g = crossover_grid();
  CHECK(g.front() == make_crossover(10, 100));
  CHECK(g[1] == make_crossover(10, 150));
  CHECK(g[3] == make_crossover(20, 100));
  CHECK(g.back() == make_crossover(50, 200));
  CHECK(std::is_sorted(g.begin(), g.end()));
}

TEST_CASE("config: la rejilla del momentum tiene 8 combinaciones, J y luego K") {
  std::vector<Params> g = momentum_grid();
  CHECK(g.size() == 8);
  CHECK(g.front() == make_momentum(3, 1));
  CHECK(g[1] == make_momentum(3, 3));
  CHECK(g[2] == make_momentum(6, 1));
  CHECK(g.back() == make_momentum(12, 3));
  CHECK(std::is_sorted(g.begin(), g.end()));
  for (const Params& p : g) CHECK_FALSE(p.skip_month);
}

TEST_CASE("config: la variante con salto de mes solo cambia esa marca") {
  std::vector<Params> base = momentum_grid(false);
  std::vector<Params> skip = momentum_grid(true);
  REQUIRE(base.size() == skip.size());
  for (std::size_t i = 0; i < base.size(); ++i) {
    CHECK(skip[i].skip_month);
    CHECK(skip[i].lookback == base[i].lookback);
    CHECK(skip[i].hold == base[i].hold);
  }
}

TEST_CASE("config: las etiquetas son únicas y legibles") {
  std::set<std::string> seen;
  for (const Params& p : crossover_grid()) seen.insert(label(p));
  for (const Params& p : momentum_grid()) seen.insert(label(p));
  CHECK(seen.size() == 17);
  CHECK(label(make_crossover(50, 200)) == "MA(50,200)");
  CHECK(label(make_momentum(12, 3)) == "MOM(J=12,K=3)");
  CHECK(label(make_momentum(12, 3, true)) == "MOM(J=12,K=3,skip)");
}

TEST_CASE("config: las constantes derivadas del diseño") {
  CHECK(kFirstOosYear == 2008);
  CHECK(kFirstRollingOosYear == 2011);
  CHECK(kLastOosYear - kFirstOosYear + 1 == 17);
  CHECK(kLastOosYear - kFirstRollingOosYear + 1 == 14);
  CHECK(kEligibilityMonths == 12);
  CHECK(kCostLevelsBp.size() == 5);
  CHECK(std::count(kCostLevelsBp.begin(), kCostLevelsBp.end(), kBaseCostBp) == 1);
}
