#pragma once
// Lectura y validación de los tres ficheros de data/clean/.
// El motor solo lee ficheros que ya cumplen el contrato de la limpieza. Si algo
// no lo cumple, se detiene con un mensaje que dice fichero y línea, y no intenta
// arreglarlo.

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tfg {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Cualquier incumplimiento del contrato de datos.
class DataError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Datos de mercado, inmutables una vez creados. Una serie contigua por activo:
// los recorridos temporales (medias, momentum) son lineales en memoria.
// Un precio ausente es NaN. Los índices de día son posiciones en `date`.
struct MarketData {
  std::vector<int> date;                    // yyyymmdd, estrictamente creciente
  std::vector<std::string> ticker;          // orden alfabético
  std::vector<std::vector<double>> price;   // [activo][día], NaN si no hay dato
  std::vector<std::vector<double>> ret;     // [activo][día], P[d]/P[d-1]-1, NaN si falta alguno
  std::vector<int> first_valid;             // primer día con precio de cada activo
  std::vector<int> last_valid;              // último día con precio de cada activo
  std::vector<double> spy_price;            // [día]
  std::vector<double> spy_ret;              // [día], NaN el día 0
  // Rentabilidad de la liquidez en la sesión d, es decir de d-1 a d. Usa el tipo
  // publicado el día d-1 (arrastrando el último publicado si ese día falta),
  // convertido a diario compuesto. NaN el día 0.
  std::vector<double> rf_daily;

  std::size_t n_days() const { return date.size(); }
  std::size_t n_assets() const { return ticker.size(); }

  // Posición de una fecha yyyymmdd, o -1 si no es sesión.
  int index_of_date(int yyyymmdd) const;
  // Posición de un ticker, o -1 si no existe.
  int index_of_ticker(std::string_view name) const;
};

// Tipo anual en % (como lo publica FRED) a rentabilidad diaria compuesta, de modo
// que 252 sesiones acumulan exactamente el tipo anual.
double daily_rate_from_annual_pct(double annual_pct);

// Construye y valida los datos a partir del texto de los tres ficheros.
// `*_name` solo sirve para los mensajes de error.
MarketData build_market_data(std::string_view prices_csv, std::string_view benchmark_csv,
                             std::string_view riskfree_csv,
                             const std::string& prices_name = "prices.csv",
                             const std::string& benchmark_name = "benchmark.csv",
                             const std::string& riskfree_name = "riskfree.csv");

// Lee prices.csv, benchmark.csv y riskfree.csv de un directorio (data/clean).
MarketData load_market_data(const std::string& dir);

}  // namespace tfg
