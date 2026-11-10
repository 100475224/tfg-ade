#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "data.hpp"
#include "doctest.h"
#include "real_data.hpp"

using namespace tfg;

namespace {

// Fixture mínimo y válido: 2 activos, 4 sesiones.
//   AAA: 10, 11, 12.1, 12.1       BBB: (sin dato), 20, 22, 11
const std::string kPrices =
    "Date,AAA,BBB\n"
    "2020-01-02,10.000000,\n"
    "2020-01-03,11.000000,20.000000\n"
    "2020-01-06,12.100000,22.000000\n"
    "2020-01-07,12.100000,11.000000\n";
const std::string kBench =
    "Date,SPY\n"
    "2020-01-02,100.000000\n"
    "2020-01-03,101.000000\n"
    "2020-01-06,102.000000\n"
    "2020-01-07,103.000000\n";
// Tipo anual en %, con huecos en los días 2 y 4.
const std::string kRf =
    "Date,DTB3\n"
    "2020-01-02,5.0\n"
    "2020-01-03,\n"
    "2020-01-06,4.0\n"
    "2020-01-07,\n";

MarketData load(const std::string& p = kPrices, const std::string& b = kBench,
                const std::string& r = kRf) {
  return build_market_data(p, b, r);
}

// Mensaje del error que lanza `f`, o "" si no lanza DataError.
std::string error_of(const std::function<void()>& f) {
  try {
    f();
  } catch (const DataError& e) {
    return e.what();
  }
  return "";
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("data: carga un fixture válido con las dimensiones correctas") {
  MarketData md = load();
  CHECK(md.n_days() == 4);
  CHECK(md.n_assets() == 2);
  CHECK(md.date.front() == 20200102);
  CHECK(md.date.back() == 20200107);
  CHECK(md.ticker[0] == "AAA");
  CHECK(md.ticker[1] == "BBB");
  CHECK(md.price[0][2] == doctest::Approx(12.1));
  CHECK(md.spy_price[3] == doctest::Approx(103.0));
}

TEST_CASE("data: la celda vacía es NaN y marca el primer y último día válidos") {
  MarketData md = load();
  CHECK(std::isnan(md.price[1][0]));
  CHECK(md.first_valid[0] == 0);
  CHECK(md.first_valid[1] == 1);
  CHECK(md.last_valid[0] == 3);
  CHECK(md.last_valid[1] == 3);
}

TEST_CASE("data: rentabilidades simples, NaN el día 0 y donde falta algún precio") {
  MarketData md = load();
  CHECK(std::isnan(md.ret[0][0]));
  CHECK(md.ret[0][1] == doctest::Approx(0.10));
  CHECK(md.ret[0][2] == doctest::Approx(0.10));
  CHECK(md.ret[0][3] == doctest::Approx(0.0));
  CHECK(std::isnan(md.ret[1][0]));
  CHECK(std::isnan(md.ret[1][1]));  // ayer no cotizaba
  CHECK(md.ret[1][2] == doctest::Approx(0.10));
  CHECK(md.ret[1][3] == doctest::Approx(-0.50));
  CHECK(std::isnan(md.spy_ret[0]));
  CHECK(md.spy_ret[1] == doctest::Approx(0.01));
}

TEST_CASE("data: un hueco interior no inventa rentabilidad ni la del día siguiente") {
  std::string p =
      "Date,AAA\n"
      "2020-01-02,10.000000\n"
      "2020-01-03,\n"
      "2020-01-06,12.000000\n"
      "2020-01-07,13.200000\n";
  MarketData md = build_market_data(p, kBench, kRf);
  CHECK(std::isnan(md.ret[0][1]));
  CHECK(std::isnan(md.ret[0][2]));  // el precio de ayer no existe
  CHECK(md.ret[0][3] == doctest::Approx(0.10));
}

TEST_CASE("data: 252 sesiones del tipo diario acumulan el tipo anual") {
  double daily = daily_rate_from_annual_pct(5.0);
  CHECK(std::pow(1.0 + daily, 252) == doctest::Approx(1.05).epsilon(1e-12));
  CHECK(daily_rate_from_annual_pct(0.0) == 0.0);
}

TEST_CASE("data: el tipo de ayer remunera la sesión de hoy y se arrastra si falta") {
  MarketData md = load();
  CHECK(std::isnan(md.rf_daily[0]));
  // Día 1 usa el tipo del día 0 (5.0).
  CHECK(md.rf_daily[1] == doctest::Approx(daily_rate_from_annual_pct(5.0)).epsilon(1e-15));
  // Día 2 usa el tipo del día 1, que falta, así que rige el 5.0 arrastrado.
  CHECK(md.rf_daily[2] == doctest::Approx(daily_rate_from_annual_pct(5.0)).epsilon(1e-15));
  // Día 3 usa el tipo del día 2 (4.0), no el del día 3.
  CHECK(md.rf_daily[3] == doctest::Approx(daily_rate_from_annual_pct(4.0)).epsilon(1e-15));
}

TEST_CASE("data: index_of_date e index_of_ticker") {
  MarketData md = load();
  CHECK(md.index_of_date(20200106) == 2);
  CHECK(md.index_of_date(20200104) == -1);  // fin de semana
  CHECK(md.index_of_ticker("BBB") == 1);
  CHECK(md.index_of_ticker("ZZZ") == -1);
}

TEST_CASE("data: acepta finales de línea Windows") {
  std::string p = kPrices, b = kBench, r = kRf;
  auto crlf = [](std::string& s) {
    std::string out;
    for (char c : s) {
      if (c == '\n') out += '\r';
      out += c;
    }
    s = out;
  };
  crlf(p);
  crlf(b);
  crlf(r);
  MarketData md = load(p, b, r);
  CHECK(md.n_days() == 4);
  CHECK(md.price[0][1] == doctest::Approx(11.0));
}

// ---------------------------------------------------------------- rechazos
TEST_CASE("data: rechaza fechas mal formadas o inexistentes") {
  for (std::string bad : {"2020/01/02", "2020-1-2", "02-01-2020", "2020-02-30", "2021-02-29",
                          "2020-13-01", "20200102", "2020-01-0x"}) {
    std::string p = "Date,AAA\n" + bad + ",10.000000\n2020-01-03,11.000000\n";
    std::string msg = error_of([&] { build_market_data(p, kBench, kRf); });
    CAPTURE(bad);
    CHECK(contains(msg, "prices.csv:2"));
  }
  // 29 de febrero de un año bisiesto sí existe
  std::string leap = "Date,AAA\n2020-02-28,10.0\n2020-02-29,11.0\n";
  std::string b = "Date,SPY\n2020-02-28,100.0\n2020-02-29,101.0\n";
  std::string r = "Date,DTB3\n2020-02-28,1.0\n2020-02-29,1.0\n";
  CHECK_NOTHROW(build_market_data(leap, b, r));
}

TEST_CASE("data: rechaza fechas repetidas o desordenadas") {
  std::string dup = "Date,AAA\n2020-01-02,10.0\n2020-01-02,11.0\n";
  std::string msg = error_of([&] { build_market_data(dup, kBench, kRf); });
  CHECK(contains(msg, "prices.csv:3"));
  CHECK(contains(msg, "repetida"));

  std::string ooo = "Date,AAA\n2020-01-03,10.0\n2020-01-02,11.0\n";
  msg = error_of([&] { build_market_data(ooo, kBench, kRf); });
  CHECK(contains(msg, "fuera de orden"));
}

TEST_CASE("data: rechaza cabeceras incorrectas") {
  CHECK(contains(error_of([&] { build_market_data("Fecha,AAA\n2020-01-02,1.0\n", kBench, kRf); }),
                 "prices.csv:1"));
  // BOM al principio: no se arregla, se avisa
  CHECK(contains(
      error_of([&] { build_market_data("\xEF\xBB\xBF" "Date,AAA\n2020-01-02,1.0\n", kBench, kRf); }),
      "prices.csv:1"));
  // tickers desordenados
  CHECK(contains(error_of([&] {
                   build_market_data("Date,BBB,AAA\n2020-01-02,1.0,1.0\n", kBench, kRf);
                 }),
                 "orden alfabético"));
  // tickers repetidos
  CHECK(contains(error_of([&] {
                   build_market_data("Date,AAA,AAA\n2020-01-02,1.0,1.0\n", kBench, kRf);
                 }),
                 "orden alfabético"));
  // ticker con minúsculas
  CHECK(contains(error_of([&] {
                   build_market_data("Date,aaa\n2020-01-02,1.0\n", kBench, kRf);
                 }),
                 "no válido"));
  // benchmark y riesgo libre con otra columna
  CHECK(contains(error_of([&] {
                   build_market_data(kPrices, "Date,QQQ\n2020-01-02,1.0\n", kRf);
                 }),
                 "Date,SPY"));
  CHECK(contains(error_of([&] {
                   build_market_data(kPrices, kBench, "Date,IRX\n2020-01-02,1.0\n");
                 }),
                 "Date,DTB3"));
}

TEST_CASE("data: rechaza filas con número de campos incorrecto") {
  std::string p = "Date,AAA,BBB\n2020-01-02,10.0\n";
  std::string msg = error_of([&] { build_market_data(p, kBench, kRf); });
  CHECK(contains(msg, "prices.csv:2"));
  CHECK(contains(msg, "campos"));
}

TEST_CASE("data: rechaza celdas de precio que no son un precio") {
  for (std::string bad : {"abc", "nan", "NaN", "inf", "-inf", "0", "0.000000", "-5.0", " 10.0",
                          "10.0 ", "1,5", "10.0x", "1e999"}) {
    // "1,5" añade un campo y falla por número de campos, el resto por contenido
    std::string p = "Date,AAA\n2020-01-02," + bad + "\n2020-01-03,11.0\n";
    CAPTURE(bad);
    CHECK(contains(error_of([&] { build_market_data(p, kBench, kRf); }), "prices.csv:2"));
  }
}

TEST_CASE("data: rechaza un ticker sin ningún precio") {
  std::string p = "Date,AAA,BBB\n2020-01-02,10.0,\n2020-01-03,11.0,\n";
  std::string msg = error_of([&] { build_market_data(p, kBench, kRf); });
  CHECK(contains(msg, "BBB"));
  CHECK(contains(msg, "ningún precio"));
}

TEST_CASE("data: rechaza ficheros vacíos o sin filas") {
  CHECK(contains(error_of([&] { build_market_data("", kBench, kRf); }), "vacío"));
  CHECK(contains(error_of([&] { build_market_data("Date,AAA\n", kBench, kRf); }),
                 "ninguna fila"));
  CHECK(contains(error_of([&] { build_market_data(kPrices, "Date,SPY\n2020-01-02,\n", kRf); }),
                 "benchmark.csv"));
}

TEST_CASE("data: rechaza líneas vacías en medio del fichero") {
  std::string p = "Date,AAA\n2020-01-02,10.0\n\n2020-01-03,11.0\n";
  CHECK(contains(error_of([&] { build_market_data(p, kBench, kRf); }), "prices.csv:3"));
}

TEST_CASE("data: el benchmark no puede tener huecos y debe coincidir en fechas") {
  std::string gap =
      "Date,SPY\n2020-01-02,100.0\n2020-01-03,\n2020-01-06,102.0\n2020-01-07,103.0\n";
  CHECK(contains(error_of([&] { build_market_data(kPrices, gap, kRf); }), "celda vacía"));

  std::string other_date =
      "Date,SPY\n2020-01-02,100.0\n2020-01-03,101.0\n2020-01-07,102.0\n2020-01-08,103.0\n";
  std::string msg = error_of([&] { build_market_data(kPrices, other_date, kRf); });
  CHECK(contains(msg, "benchmark.csv:4"));
  CHECK(contains(msg, "no coincide"));

  std::string shorter = "Date,SPY\n2020-01-02,100.0\n2020-01-03,101.0\n";
  CHECK(contains(error_of([&] { build_market_data(kPrices, shorter, kRf); }), "fechas"));
}

TEST_CASE("data: el riesgo libre debe coincidir en fechas, ser numérico y empezar con dato") {
  std::string other =
      "Date,DTB3\n2020-01-02,5.0\n2020-01-03,5.0\n2020-01-06,5.0\n2020-01-08,5.0\n";
  CHECK(contains(error_of([&] { build_market_data(kPrices, kBench, other); }), "riskfree.csv:5"));

  std::string text =
      "Date,DTB3\n2020-01-02,5.0\n2020-01-03,n/a\n2020-01-06,5.0\n2020-01-07,5.0\n";
  CHECK(contains(error_of([&] { build_market_data(kPrices, kBench, text); }), "riskfree.csv:3"));

  std::string first_blank =
      "Date,DTB3\n2020-01-02,\n2020-01-03,5.0\n2020-01-06,5.0\n2020-01-07,5.0\n";
  std::string msg = error_of([&] { build_market_data(kPrices, kBench, first_blank); });
  CHECK(contains(msg, "riskfree.csv:2"));
  CHECK(contains(msg, "script_riskfree.py"));
}

TEST_CASE("data: rechaza un precio de SPY no positivo") {
  for (std::string bad : {"0.000000", "-3.0"}) {
    std::string b = "Date,SPY\n2020-01-02,100.0\n2020-01-03," + bad + "\n2020-01-06,102.0\n2020-01-07,103.0\n";
    CAPTURE(bad);
    std::string msg = error_of([&] { build_market_data(kPrices, b, kRf); });
    CHECK(contains(msg, "benchmark.csv:3"));
    CHECK(contains(msg, "no es positivo"));
  }
}

TEST_CASE("data: rechaza un tipo menor o igual que -100") {
  std::string rf = "Date,DTB3\n2020-01-02,5.0\n2020-01-03,-100.0\n2020-01-06,4.0\n2020-01-07,4.0\n";
  std::string msg = error_of([&] { build_market_data(kPrices, kBench, rf); });
  CHECK(contains(msg, "riskfree.csv:3"));
  CHECK(contains(msg, "fuera de rango"));
}

TEST_CASE("data: rechaza una cabecera terminada en coma") {
  std::string msg = error_of([&] { build_market_data("Date,AAA,\n2020-01-02,1.0,\n", kBench, kRf); });
  CHECK(contains(msg, "prices.csv:1"));
  CHECK(contains(msg, "sin nombre"));
}

TEST_CASE("data: un tipo cero o negativo pequeño es válido") {
  std::string rf = "Date,DTB3\n2020-01-02,0.0\n2020-01-03,-0.05\n2020-01-06,0.01\n2020-01-07,0.0\n";
  MarketData md = load(kPrices, kBench, rf);
  CHECK(md.rf_daily[1] == 0.0);
  CHECK(md.rf_daily[2] < 0.0);
}

TEST_CASE("data: el mensaje de un fichero que no existe nombra la ruta") {
  std::string msg = error_of([&] { load_market_data("/ruta/que/no/existe"); });
  CHECK(contains(msg, "/ruta/que/no/existe/prices.csv"));
}

// Directorio temporal con nombre único que se borra al salir, también si la prueba falla.
struct TempDir {
  std::filesystem::path path;
  TempDir() {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = std::filesystem::temp_directory_path() / ("tfg_engine_test_" + std::to_string(stamp));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
};

TEST_CASE("data: load_market_data lee los tres ficheros de un directorio") {
  TempDir tmp;
  std::ofstream(tmp.path / "prices.csv", std::ios::binary) << kPrices;
  std::ofstream(tmp.path / "benchmark.csv", std::ios::binary) << kBench;
  std::ofstream(tmp.path / "riskfree.csv", std::ios::binary) << kRf;
  MarketData md = load_market_data(tmp.path.string());
  CHECK(md.n_days() == 4);
  CHECK(md.n_assets() == 2);
}

// Prueba contra los datos reales (ver real_data.hpp).
TEST_CASE("data: carga real (492 activos tras las exclusiones, 5033 sesiones, GEV con 193)") {
  auto dir = real_data_dir();
  if (!dir) return;
  MarketData md = load_market_data(dir->string());
  CHECK(md.n_assets() == 492);
  CHECK(md.n_days() == 5033);
  CHECK(md.date.front() == 20050103);
  CHECK(md.date.back() == 20241231);

  // Los siete tickers con datos defectuosos se excluyeron del universo
  for (const char* t : {"AMCR", "DHR", "EXPE", "FERG", "JCI", "SW", "TKO"}) {
    CAPTURE(t);
    CHECK(md.index_of_ticker(t) == -1);
  }

  int gev = md.index_of_ticker("GEV");
  REQUIRE(gev >= 0);
  CHECK(md.last_valid[gev] - md.first_valid[gev] + 1 == 193);
  CHECK(md.date[md.first_valid[gev]] == 20240327);

  // La limpieza declaró cero huecos interiores
  std::size_t interior_gaps = 0;
  for (std::size_t a = 0; a < md.n_assets(); ++a) {
    for (int d = md.first_valid[a]; d <= md.last_valid[a]; ++d) {
      if (std::isnan(md.price[a][d])) ++interior_gaps;
    }
  }
  CHECK(interior_gaps == 0);

  // La limpieza declaró cero huecos finales: todos cotizan el último día
  std::size_t ended_early = 0;
  for (std::size_t a = 0; a < md.n_assets(); ++a) {
    if (md.last_valid[a] != static_cast<int>(md.n_days()) - 1) ++ended_early;
  }
  CHECK(ended_early == 0);

  // Ningún tipo diario puede quedar sin definir a partir del día 1
  for (std::size_t d = 1; d < md.n_days(); ++d) CHECK(std::isfinite(md.rf_daily[d]));
}
