#include "data.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "config.hpp"

namespace tfg {

namespace {

// ------------------------------------------------------------------ errores
[[noreturn]] void fail(const std::string& file, std::size_t line, const std::string& msg) {
  std::ostringstream os;
  os << file << ":" << line << ": " << msg;
  throw DataError(os.str());
}

[[noreturn]] void fail_file(const std::string& file, const std::string& msg) {
  throw DataError(file + ": " + msg);
}

// ---------------------------------------------------------------- texto CSV
struct Line {
  std::size_t number;      // 1-based, para los mensajes
  std::string_view text;
};

// Separa en líneas. Acepta \n y \r\n. Una línea vacía final (el \n del último
// registro) no cuenta, pero una línea vacía en medio es un error.
std::vector<Line> split_lines(std::string_view text, const std::string& file) {
  std::vector<Line> lines;
  std::size_t start = 0;
  std::size_t number = 1;
  while (start < text.size()) {
    std::size_t end = text.find('\n', start);
    std::string_view row =
        text.substr(start, (end == std::string_view::npos ? text.size() : end) - start);
    if (!row.empty() && row.back() == '\r') row.remove_suffix(1);
    if (row.empty()) fail(file, number, "línea vacía");
    lines.push_back({number, row});
    if (end == std::string_view::npos) break;
    start = end + 1;
    ++number;
  }
  return lines;
}

std::vector<std::string_view> split_fields(std::string_view row) {
  std::vector<std::string_view> fields;
  std::size_t start = 0;
  while (true) {
    std::size_t comma = row.find(',', start);
    if (comma == std::string_view::npos) {
      fields.push_back(row.substr(start));
      break;
    }
    fields.push_back(row.substr(start, comma - start));
    start = comma + 1;
  }
  return fields;
}

// ------------------------------------------------------------------- fechas
bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int days_in_month(int y, int m) {
  static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return (m == 2 && is_leap(y)) ? 29 : kDays[m - 1];
}

// Solo acepta YYYY-MM-DD con una fecha de calendario real.
int parse_date(std::string_view s, const std::string& file, std::size_t line) {
  auto digit = [](char c) { return c >= '0' && c <= '9'; };
  bool ok = s.size() == 10 && s[4] == '-' && s[7] == '-';
  for (std::size_t i = 0; ok && i < s.size(); ++i) {
    if (i != 4 && i != 7 && !digit(s[i])) ok = false;
  }
  if (!ok) {
    fail(file, line, "fecha '" + std::string(s) + "' no tiene el formato YYYY-MM-DD");
  }
  int y = std::stoi(std::string(s.substr(0, 4)));
  int m = std::stoi(std::string(s.substr(5, 2)));
  int d = std::stoi(std::string(s.substr(8, 2)));
  if (m < 1 || m > 12 || d < 1 || d > days_in_month(y, m)) {
    fail(file, line, "fecha '" + std::string(s) + "' no existe en el calendario");
  }
  return y * 10000 + m * 100 + d;
}

// ------------------------------------------------------------------ números
// Convierte el texto completo de la celda. Rechaza texto, espacios, nan e inf.
double parse_number(std::string_view s, const std::string& file, std::size_t line,
                    const std::string& column) {
  double v = 0.0;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  auto res = std::from_chars(first, last, v);
  if (res.ec != std::errc{} || res.ptr != last || !std::isfinite(v)) {
    fail(file, line, "columna " + column + ": '" + std::string(s) + "' no es un número válido");
  }
  return v;
}

// ------------------------------------------------------------------- tablas
enum class CellRule {
  PriceOrEmpty,    // precio > 0 o celda vacía (prices.csv)
  PriceRequired,   // precio > 0, sin huecos (benchmark.csv)
  RateOrEmpty,     // tipo finito o celda vacía (riskfree.csv)
};

struct Table {
  std::vector<std::string> header;           // sin la columna Date
  std::vector<int> date;
  std::vector<std::vector<double>> col;      // [columna][fila], NaN si vacía
};

Table parse_table(std::string_view text, const std::string& file, CellRule rule) {
  if (text.empty()) fail_file(file, "fichero vacío");
  std::vector<Line> lines = split_lines(text, file);

  std::vector<std::string_view> head = split_fields(lines[0].text);
  if (head.size() < 2 || head[0] != "Date") {
    fail(file, 1, "la cabecera debe empezar por 'Date' seguida de al menos una columna");
  }
  Table t;
  for (std::size_t c = 1; c < head.size(); ++c) {
    if (head[c].empty()) fail(file, 1, "columna sin nombre");
    t.header.emplace_back(head[c]);
  }
  if (lines.size() < 2) fail_file(file, "no tiene ninguna fila de datos");

  const std::size_t n_rows = lines.size() - 1;
  const std::size_t n_cols = t.header.size();
  t.date.reserve(n_rows);
  t.col.assign(n_cols, {});
  for (auto& c : t.col) c.reserve(n_rows);

  for (std::size_t r = 1; r < lines.size(); ++r) {
    const Line& ln = lines[r];
    std::vector<std::string_view> f = split_fields(ln.text);
    if (f.size() != n_cols + 1) {
      fail(file, ln.number,
           "tiene " + std::to_string(f.size()) + " campos y la cabecera " +
               std::to_string(n_cols + 1));
    }
    int d = parse_date(f[0], file, ln.number);
    if (!t.date.empty() && d <= t.date.back()) {
      fail(file, ln.number,
           "fecha " + std::string(f[0]) + (d == t.date.back() ? " repetida" : " fuera de orden"));
    }
    t.date.push_back(d);

    for (std::size_t c = 0; c < n_cols; ++c) {
      std::string_view cell = f[c + 1];
      double v;
      if (cell.empty()) {
        if (rule == CellRule::PriceRequired) {
          fail(file, ln.number, "columna " + t.header[c] + ": celda vacía no permitida");
        }
        v = kNaN;
      } else {
        v = parse_number(cell, file, ln.number, t.header[c]);
        if (rule != CellRule::RateOrEmpty && v <= 0.0) {
          fail(file, ln.number,
               "columna " + t.header[c] + ": precio '" + std::string(cell) + "' no es positivo");
        }
        if (rule == CellRule::RateOrEmpty && v <= -100.0) {
          fail(file, ln.number,
               "columna " + t.header[c] + ": tipo '" + std::string(cell) + "' fuera de rango");
        }
      }
      t.col[c].push_back(v);
    }
  }
  return t;
}

bool valid_ticker_name(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s) {
    bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
    if (!ok) return false;
  }
  return true;
}

void require_same_dates(const std::vector<int>& ref, const std::string& ref_name,
                        const std::vector<int>& other, const std::string& other_name) {
  if (ref.size() != other.size()) {
    fail_file(other_name, "tiene " + std::to_string(other.size()) + " fechas y " + ref_name +
                              " tiene " + std::to_string(ref.size()));
  }
  for (std::size_t i = 0; i < ref.size(); ++i) {
    if (ref[i] != other[i]) {
      fail(other_name, i + 2,
           "la fecha " + std::to_string(other[i]) + " no coincide con la de " + ref_name + " (" +
               std::to_string(ref[i]) + ")");
    }
  }
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw DataError(path + ": no se puede abrir el fichero");
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

}  // namespace

// ------------------------------------------------------------------ MarketData
int MarketData::index_of_date(int yyyymmdd) const {
  auto it = std::lower_bound(date.begin(), date.end(), yyyymmdd);
  if (it == date.end() || *it != yyyymmdd) return -1;
  return static_cast<int>(it - date.begin());
}

int MarketData::index_of_ticker(std::string_view name) const {
  auto it = std::lower_bound(ticker.begin(), ticker.end(), name,
                             [](const std::string& a, std::string_view b) { return a < b; });
  if (it == ticker.end() || *it != name) return -1;
  return static_cast<int>(it - ticker.begin());
}

double daily_rate_from_annual_pct(double annual_pct) {
  return std::pow(1.0 + annual_pct / 100.0, 1.0 / kTradingDaysPerYear) - 1.0;
}

MarketData build_market_data(std::string_view prices_csv, std::string_view benchmark_csv,
                             std::string_view riskfree_csv, const std::string& prices_name,
                             const std::string& benchmark_name,
                             const std::string& riskfree_name) {
  MarketData md;

  // ---- precios del universo
  Table prices = parse_table(prices_csv, prices_name, CellRule::PriceOrEmpty);
  for (std::size_t c = 0; c < prices.header.size(); ++c) {
    if (!valid_ticker_name(prices.header[c])) {
      fail(prices_name, 1, "ticker '" + prices.header[c] + "' no válido");
    }
    if (c > 0 && !(prices.header[c - 1] < prices.header[c])) {
      fail(prices_name, 1,
           "los tickers deben estar en orden alfabético y sin repetir: '" + prices.header[c - 1] +
               "' seguido de '" + prices.header[c] + "'");
    }
  }
  md.date = std::move(prices.date);
  md.ticker = std::move(prices.header);
  md.price = std::move(prices.col);

  const std::size_t n_days = md.date.size();
  const std::size_t n_assets = md.ticker.size();

  md.first_valid.assign(n_assets, -1);
  md.last_valid.assign(n_assets, -1);
  md.ret.assign(n_assets, std::vector<double>(n_days, kNaN));
  for (std::size_t a = 0; a < n_assets; ++a) {
    const std::vector<double>& p = md.price[a];
    for (std::size_t d = 0; d < n_days; ++d) {
      if (std::isnan(p[d])) continue;
      if (md.first_valid[a] < 0) md.first_valid[a] = static_cast<int>(d);
      md.last_valid[a] = static_cast<int>(d);
    }
    if (md.first_valid[a] < 0) {
      fail_file(prices_name, "el ticker " + md.ticker[a] + " no tiene ningún precio");
    }
    for (std::size_t d = 1; d < n_days; ++d) {
      if (!std::isnan(p[d]) && !std::isnan(p[d - 1])) md.ret[a][d] = p[d] / p[d - 1] - 1.0;
    }
  }

  // ---- benchmark (SPY): mismas fechas, sin huecos
  Table bench = parse_table(benchmark_csv, benchmark_name, CellRule::PriceRequired);
  if (bench.header.size() != 1 || bench.header[0] != "SPY") {
    fail(benchmark_name, 1, "la cabecera debe ser exactamente 'Date,SPY'");
  }
  require_same_dates(md.date, prices_name, bench.date, benchmark_name);
  md.spy_price = std::move(bench.col[0]);
  md.spy_ret.assign(n_days, kNaN);
  for (std::size_t d = 1; d < n_days; ++d) {
    md.spy_ret[d] = md.spy_price[d] / md.spy_price[d - 1] - 1.0;
  }

  // ---- tipo libre de riesgo: mismas fechas, huecos permitidos
  Table rf = parse_table(riskfree_csv, riskfree_name, CellRule::RateOrEmpty);
  if (rf.header.size() != 1 || rf.header[0] != "DTB3") {
    fail(riskfree_name, 1, "la cabecera debe ser exactamente 'Date,DTB3'");
  }
  require_same_dates(md.date, prices_name, rf.date, riskfree_name);
  const std::vector<double>& rate = rf.col[0];
  if (std::isnan(rate[0])) {
    fail(riskfree_name, 2,
         "el primer día no tiene tipo y no hay ninguno anterior que arrastrar. "
         "Hay que regenerar el fichero con script_riskfree.py");
  }
  md.rf_daily.assign(n_days, kNaN);
  double carried = rate[0];
  for (std::size_t d = 1; d < n_days; ++d) {
    // El tipo del día d-1 remunera de d-1 a d. Si ese día no hay tipo, rige el último.
    if (!std::isnan(rate[d - 1])) carried = rate[d - 1];
    md.rf_daily[d] = daily_rate_from_annual_pct(carried);
  }
  return md;
}

MarketData load_market_data(const std::string& dir) {
  const std::filesystem::path base(dir);
  const std::string p = (base / "prices.csv").string();
  const std::string b = (base / "benchmark.csv").string();
  const std::string r = (base / "riskfree.csv").string();
  const std::string ptxt = read_file(p);
  const std::string btxt = read_file(b);
  const std::string rtxt = read_file(r);
  return build_market_data(ptxt, btxt, rtxt, p, b, r);
}

}  // namespace tfg
