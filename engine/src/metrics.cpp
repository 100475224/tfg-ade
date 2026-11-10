#include "metrics.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

#include "config.hpp"

namespace tfg {

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

void check_range(std::size_t size, std::size_t begin, std::size_t end, std::size_t min_n,
                 const char* who) {
  if (begin > end || end > size) {
    throw std::invalid_argument(std::string(who) + ": el rango [" + std::to_string(begin) + ", " +
                                std::to_string(end) + ") no cabe en una serie de " + std::to_string(size));
  }
  if (end - begin < min_n) {
    throw std::invalid_argument(std::string(who) + ": hacen falta al menos " + std::to_string(min_n) +
                                " observaciones y hay " + std::to_string(end - begin));
  }
}

void check_same_size(std::size_t a, std::size_t b, const char* who) {
  if (a != b) throw std::invalid_argument(std::string(who) + ": las series no tienen la misma longitud");
}

void check_finite(const std::vector<double>& v, std::size_t begin, std::size_t end, const char* who) {
  for (std::size_t i = begin; i < end; ++i) {
    if (!std::isfinite(v[i])) {
      throw std::invalid_argument(std::string(who) + ": la serie tiene un valor no finito en la posición " +
                                  std::to_string(i));
    }
  }
}

double mean_of(const std::vector<double>& v) {
  double sum = 0.0;
  for (double x : v) sum += x;
  return sum / static_cast<double>(v.size());
}

// Desviación típica muestral en dos pasadas.
double sample_std(const std::vector<double>& v, double mean) {
  double ss = 0.0;
  for (double x : v) ss += (x - mean) * (x - mean);
  return std::sqrt(ss / static_cast<double>(v.size() - 1));
}

std::vector<double> excess(const std::vector<double>& a, const std::vector<double>& b, std::size_t begin,
                           std::size_t end) {
  std::vector<double> out(end - begin);
  for (std::size_t i = begin; i < end; ++i) out[i - begin] = a[i] - b[i];
  return out;
}

double annualize_mean(double daily) { return daily * kTradingDaysPerYear; }
double annualize_std(double daily) { return daily * std::sqrt(static_cast<double>(kTradingDaysPerYear)); }

}  // namespace

int newey_west_lags(std::size_t n_observations) {
  return static_cast<int>(std::floor(4.0 * std::pow(static_cast<double>(n_observations) / 100.0, 2.0 / 9.0)));
}

// ------------------------------------------------------------------ pérdida máxima

std::vector<double> curve_from_returns(const std::vector<double>& returns, std::size_t begin,
                                       std::size_t end, double start) {
  check_range(returns.size(), begin, end, 0, "curve_from_returns");
  std::vector<double> curve;
  curve.reserve(end - begin + 1);
  curve.push_back(start);
  for (std::size_t i = begin; i < end; ++i) curve.push_back(curve.back() * (1.0 + returns[i]));
  return curve;
}

std::vector<double> drawdown_series(const std::vector<double>& curve) {
  std::vector<double> dd(curve.size());
  double peak = 0.0;
  for (std::size_t i = 0; i < curve.size(); ++i) {
    if (curve[i] > peak) peak = curve[i];
    dd[i] = curve[i] / peak - 1.0;
  }
  return dd;
}

Drawdown max_drawdown(const std::vector<double>& curve) {
  if (curve.empty()) throw std::invalid_argument("max_drawdown: la curva está vacía");
  Drawdown result;
  std::size_t peak_index = 0;
  for (std::size_t i = 0; i < curve.size(); ++i) {
    if (!(curve[i] > 0.0)) throw std::invalid_argument("max_drawdown: la curva tiene un valor no positivo");
    if (curve[i] > curve[peak_index]) peak_index = i;
    const double dd = curve[i] / curve[peak_index] - 1.0;
    if (dd < result.depth) {   // estrictamente menor: en un empate gana la caída más antigua
      result.depth = dd;
      result.peak = static_cast<int>(peak_index);
      result.trough = static_cast<int>(i);
    }
  }
  if (result.depth == 0.0) {   // la curva nunca cae: sin caída, sin recuperación pendiente
    result.peak = result.trough = result.recovery = 0;
    return result;
  }
  const double peak_value = curve[static_cast<std::size_t>(result.peak)];
  for (std::size_t i = static_cast<std::size_t>(result.trough) + 1; i < curve.size(); ++i) {
    if (curve[i] >= peak_value) {
      result.recovery = static_cast<int>(i);
      break;
    }
  }
  return result;
}

// ------------------------------------------------------------------------ medidas

double mean_return(const std::vector<double>& returns, std::size_t begin, std::size_t end) {
  check_range(returns.size(), begin, end, 1, "mean_return");
  check_finite(returns, begin, end, "mean_return");
  double sum = 0.0;
  for (std::size_t i = begin; i < end; ++i) sum += returns[i];
  return sum / static_cast<double>(end - begin);
}

double sharpe_ratio(const std::vector<double>& returns, const std::vector<double>& risk_free,
                    std::size_t begin, std::size_t end) {
  check_same_size(returns.size(), risk_free.size(), "sharpe_ratio");
  check_range(returns.size(), begin, end, 2, "sharpe_ratio");
  check_finite(returns, begin, end, "sharpe_ratio");
  check_finite(risk_free, begin, end, "sharpe_ratio");
  const std::vector<double> ex = excess(returns, risk_free, begin, end);
  const double mean = mean_of(ex);
  const double sd = sample_std(ex, mean);
  if (sd == 0.0) return kNan;
  return annualize_mean(mean) / annualize_std(sd);
}

Regression capm_regression(const std::vector<double>& returns, const std::vector<double>& benchmark,
                           const std::vector<double>& risk_free, std::size_t begin, std::size_t end) {
  check_same_size(returns.size(), benchmark.size(), "capm_regression");
  check_same_size(returns.size(), risk_free.size(), "capm_regression");
  check_range(returns.size(), begin, end, 3, "capm_regression");
  check_finite(returns, begin, end, "capm_regression");
  check_finite(benchmark, begin, end, "capm_regression");
  check_finite(risk_free, begin, end, "capm_regression");

  const std::size_t n = end - begin;
  const double nd = static_cast<double>(n);
  const std::vector<double> y = excess(returns, risk_free, begin, end);      // exceso de la cartera
  const std::vector<double> x = excess(benchmark, risk_free, begin, end);    // exceso del mercado
  const double x_mean = mean_of(x);
  const double y_mean = mean_of(y);

  double sxx = 0.0, sxy = 0.0, syy = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    sxx += (x[i] - x_mean) * (x[i] - x_mean);
    sxy += (x[i] - x_mean) * (y[i] - y_mean);
    syy += (y[i] - y_mean) * (y[i] - y_mean);
  }

  Regression reg;
  reg.lags = newey_west_lags(n);
  if (sxx == 0.0) {   // el benchmark no se mueve: no hay regresión
    reg.alpha = reg.alpha_t = reg.beta = reg.beta_t = reg.r2 = kNan;
    return reg;
  }
  const double beta = sxy / sxx;
  const double alpha = y_mean - beta * x_mean;

  std::vector<double> u(n);   // residuos
  double ssr = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    u[i] = y[i] - alpha - beta * x[i];
    ssr += u[i] * u[i];
  }

  // Covarianza sándwich: (X'X)^-1 S (X'X)^-1, con X = [1, x] y
  // S = Γ0 + Σ_{l=1..L} w_l (Γl + Γl'), w_l = 1 - l / (L + 1) (núcleo de Bartlett).
  // Los productos 2×2 se escriben a mano. Γl = Σ_t s_t s_{t-l}' con s_t = u_t (1, x_t).
  double g00 = 0.0, g01 = 0.0, g11 = 0.0;   // Γ0 es simétrica
  for (std::size_t t = 0; t < n; ++t) {
    const double s0 = u[t], s1 = u[t] * x[t];
    g00 += s0 * s0;
    g01 += s0 * s1;
    g11 += s1 * s1;
  }
  double s00 = g00, s01 = g01, s11 = g11;
  for (int l = 1; l <= reg.lags && static_cast<std::size_t>(l) < n; ++l) {
    const double w = 1.0 - static_cast<double>(l) / static_cast<double>(reg.lags + 1);
    double a00 = 0.0, a01 = 0.0, a10 = 0.0, a11 = 0.0;   // Γl, no simétrica
    for (std::size_t t = static_cast<std::size_t>(l); t < n; ++t) {
      const double s0 = u[t], s1 = u[t] * x[t];
      const double p0 = u[t - static_cast<std::size_t>(l)], p1 = u[t - static_cast<std::size_t>(l)] * x[t - static_cast<std::size_t>(l)];
      a00 += s0 * p0;
      a01 += s0 * p1;
      a10 += s1 * p0;
      a11 += s1 * p1;
    }
    s00 += w * (a00 + a00);
    s01 += w * (a01 + a10);
    s11 += w * (a11 + a11);
  }

  // (X'X)^-1 con X'X = [[n, Σx], [Σx, Σx²]]
  const double sum_x = nd * x_mean;
  const double sum_x2 = sxx + nd * x_mean * x_mean;
  const double det = nd * sum_x2 - sum_x * sum_x;
  const double i00 = sum_x2 / det, i01 = -sum_x / det, i11 = nd / det;
  // V = A S A con A simétrica
  const double m00 = i00 * s00 + i01 * s01;   // A S, fila 0
  const double m01 = i00 * s01 + i01 * s11;
  const double m10 = i01 * s00 + i11 * s01;   // A S, fila 1
  const double m11 = i01 * s01 + i11 * s11;
  const double v00 = m00 * i00 + m01 * i01;
  const double v11 = m10 * i01 + m11 * i11;

  reg.alpha = annualize_mean(alpha);
  reg.beta = beta;
  reg.alpha_t = alpha / std::sqrt(v00);
  reg.beta_t = beta / std::sqrt(v11);
  reg.r2 = syy == 0.0 ? kNan : 1.0 - ssr / syy;
  return reg;
}

double tracking_error(const std::vector<double>& returns, const std::vector<double>& benchmark,
                      std::size_t begin, std::size_t end) {
  check_same_size(returns.size(), benchmark.size(), "tracking_error");
  check_range(returns.size(), begin, end, 2, "tracking_error");
  check_finite(returns, begin, end, "tracking_error");
  check_finite(benchmark, begin, end, "tracking_error");
  const std::vector<double> diff = excess(returns, benchmark, begin, end);
  return annualize_std(sample_std(diff, mean_of(diff)));
}

double information_ratio(const std::vector<double>& returns, const std::vector<double>& benchmark,
                         std::size_t begin, std::size_t end) {
  check_same_size(returns.size(), benchmark.size(), "information_ratio");
  check_range(returns.size(), begin, end, 2, "information_ratio");
  check_finite(returns, begin, end, "information_ratio");
  check_finite(benchmark, begin, end, "information_ratio");
  const std::vector<double> diff = excess(returns, benchmark, begin, end);
  const double mean = mean_of(diff);
  const double sd = sample_std(diff, mean);
  if (sd == 0.0) return kNan;
  return annualize_mean(mean) / annualize_std(sd);
}

Metrics compute_metrics(const std::vector<double>& returns, const std::vector<double>& benchmark,
                        const std::vector<double>& risk_free, std::size_t begin, std::size_t end) {
  check_same_size(returns.size(), benchmark.size(), "compute_metrics");
  check_same_size(returns.size(), risk_free.size(), "compute_metrics");
  check_range(returns.size(), begin, end, 3, "compute_metrics");
  check_finite(returns, begin, end, "compute_metrics");

  Metrics m;
  m.n = end - begin;
  double growth = 1.0;
  for (std::size_t i = begin; i < end; ++i) growth *= 1.0 + returns[i];
  m.cagr = std::pow(growth, static_cast<double>(kTradingDaysPerYear) / static_cast<double>(m.n)) - 1.0;
  const std::vector<double> window(returns.begin() + static_cast<std::ptrdiff_t>(begin),
                                   returns.begin() + static_cast<std::ptrdiff_t>(end));
  m.volatility = annualize_std(sample_std(window, mean_of(window)));
  m.sharpe = sharpe_ratio(returns, risk_free, begin, end);
  m.capm = capm_regression(returns, benchmark, risk_free, begin, end);
  m.tracking_error = tracking_error(returns, benchmark, begin, end);
  m.information_ratio = information_ratio(returns, benchmark, begin, end);
  m.drawdown = max_drawdown(curve_from_returns(returns, begin, end));
  return m;
}

// ------------------------------------------------------------ alineación con la simulación

Benchmarks benchmarks_for(const MarketData& data, const SimResult& result) {
  Benchmarks b;
  b.spy.assign(result.n_days(), 0.0);
  b.risk_free.assign(result.n_days(), 0.0);
  for (std::size_t k = 1; k < result.n_days(); ++k) {   // el día 0 de la serie vale 0
    const std::size_t day = static_cast<std::size_t>(result.day(k));
    b.spy[k] = data.spy_ret[day];
    b.risk_free[k] = data.rf_daily[day];
  }
  return b;
}

}  // namespace tfg
