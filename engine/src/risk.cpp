#include "risk.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

namespace tfg {

namespace {

void check_confidence(double confidence, const char* who) {
  if (!(confidence > 0.0 && confidence < 1.0)) {
    throw std::invalid_argument(std::string(who) + ": la confianza debe estar entre 0 y 1");
  }
}

void check_range(const std::vector<double>& v, std::size_t begin, std::size_t end, std::size_t min_n,
                 const char* who) {
  if (begin > end || end > v.size()) {
    throw std::invalid_argument(std::string(who) + ": el rango [" + std::to_string(begin) + ", " +
                                std::to_string(end) + ") no cabe en una serie de " + std::to_string(v.size()));
  }
  if (end - begin < min_n) {
    throw std::invalid_argument(std::string(who) + ": hacen falta al menos " + std::to_string(min_n) +
                                " observaciones y hay " + std::to_string(end - begin));
  }
  for (std::size_t i = begin; i < end; ++i) {
    if (!std::isfinite(v[i])) {
      throw std::invalid_argument(std::string(who) + ": la serie tiene un valor no finito en la posición " +
                                  std::to_string(i));
    }
  }
}

}  // namespace

double normal_quantile(double p) {
  if (!(p > 0.0 && p < 1.0)) throw std::invalid_argument("normal_quantile: p debe estar entre 0 y 1");
  // Algoritmo de Acklam: aproximación racional con error relativo de 1e-9.
  static const double a[] = {-3.969683028665376e+01, 2.209460984245205e+02, -2.759285104469687e+02,
                             1.383577518672690e+02,  -3.066479806614716e+01, 2.506628277459239e+00};
  static const double b[] = {-5.447609879822406e+01, 1.615858368580409e+02, -1.556989798598866e+02,
                             6.680131188771972e+01,  -1.328068155288572e+01};
  static const double c[] = {-7.784894002430293e-03, -3.223964580411365e-01, -2.400758277161838e+00,
                             -2.549732539343734e+00, 4.374664141464968e+00,  2.938163982698783e+00};
  static const double d[] = {7.784695709041462e-03, 3.224671290700398e-01, 2.445134137142996e+00,
                             3.754408661907416e+00};
  const double p_low = 0.02425;
  double x;
  if (p < p_low) {
    const double q = std::sqrt(-2.0 * std::log(p));
    x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
        ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
  } else if (p <= 1.0 - p_low) {
    const double q = p - 0.5;
    const double r = q * q;
    x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q /
        (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1.0);
  } else {
    const double q = std::sqrt(-2.0 * std::log(1.0 - p));
    x = -(((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
        ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
  }
  // Un paso de Halley con la función de distribución exacta lleva el error a precisión de doble.
  const double e = 0.5 * std::erfc(-x / std::sqrt(2.0)) - p;
  const double u = e * std::sqrt(2.0 * std::numbers::pi) * std::exp(x * x / 2.0);
  return x - u / (1.0 + x * u / 2.0);
}

std::size_t tail_count(std::size_t n, double confidence) {
  check_confidence(confidence, "tail_count");
  const double k = std::ceil(static_cast<double>(n) * (1.0 - confidence) - 1e-9);
  return k < 1.0 ? 1 : static_cast<std::size_t>(k);
}

double historical_var(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                      double confidence) {
  check_confidence(confidence, "historical_var");
  check_range(returns, begin, end, 1, "historical_var");
  const std::size_t n = end - begin;
  const std::size_t k = tail_count(n, confidence);
  if (k > n) throw std::invalid_argument("historical_var: la cola es mayor que la muestra");
  std::vector<double> sorted(returns.begin() + static_cast<std::ptrdiff_t>(begin),
                             returns.begin() + static_cast<std::ptrdiff_t>(end));
  std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(k - 1), sorted.end());
  return -sorted[k - 1];   // la k-ésima peor rentabilidad, de menor a mayor
}

double parametric_var(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                      double confidence) {
  check_confidence(confidence, "parametric_var");
  check_range(returns, begin, end, 2, "parametric_var");
  const std::size_t n = end - begin;
  double sum = 0.0;
  for (std::size_t i = begin; i < end; ++i) sum += returns[i];
  const double mean = sum / static_cast<double>(n);
  double ss = 0.0;
  for (std::size_t i = begin; i < end; ++i) ss += (returns[i] - mean) * (returns[i] - mean);
  const double sd = std::sqrt(ss / static_cast<double>(n - 1));
  return normal_quantile(confidence) * sd - mean;
}

double value_at_risk(VarMethod method, const std::vector<double>& returns, std::size_t begin,
                     std::size_t end, double confidence) {
  return method == VarMethod::Historical ? historical_var(returns, begin, end, confidence)
                                         : parametric_var(returns, begin, end, confidence);
}

std::size_t count_exceptions(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                             double var) {
  check_range(returns, begin, end, 0, "count_exceptions");
  std::size_t count = 0;
  for (std::size_t i = begin; i < end; ++i) {
    if (returns[i] < -var) ++count;
  }
  return count;
}

ExceptionTest exception_test(std::size_t n, std::size_t exceptions, double confidence) {
  check_confidence(confidence, "exception_test");
  if (n == 0 || exceptions > n) throw std::invalid_argument("exception_test: n y excepciones incoherentes");
  const double p = 1.0 - confidence;
  ExceptionTest t;
  t.n = n;
  t.exceptions = exceptions;
  t.expected = static_cast<double>(n) * p;
  t.z = (static_cast<double>(exceptions) - t.expected) /
        std::sqrt(static_cast<double>(n) * p * (1.0 - p));
  t.understates_risk = t.z > 2.0;
  return t;
}

VarCheck check_var(VarMethod method, const std::vector<double>& returns, std::size_t fit_begin,
                   std::size_t fit_end, std::size_t test_begin, std::size_t test_end,
                   double confidence) {
  if (test_begin < fit_end) {
    throw std::invalid_argument("check_var: el rango de contraste debe empezar donde acaba el de estimación");
  }
  VarCheck result;
  result.var = value_at_risk(method, returns, fit_begin, fit_end, confidence);
  check_range(returns, test_begin, test_end, 1, "check_var");
  result.test = exception_test(test_end - test_begin, count_exceptions(returns, test_begin, test_end, result.var),
                               confidence);
  return result;
}

std::vector<Episode> drawdown_episodes(const std::vector<double>& curve) {
  std::vector<Episode> episodes;
  if (curve.empty()) return episodes;
  for (double v : curve) {
    if (!(v > 0.0)) throw std::invalid_argument("drawdown_episodes: la curva tiene un valor no positivo");
  }
  std::size_t peak = 0;
  std::size_t trough = 0;
  bool open = false;
  auto close = [&](long recovery) {
    Episode e;
    e.peak = peak;
    e.trough = trough;
    e.recovery = recovery;
    e.depth = curve[trough] / curve[peak] - 1.0;
    episodes.push_back(e);
    open = false;
  };
  for (std::size_t i = 1; i < curve.size(); ++i) {
    if (curve[i] >= curve[peak]) {
      if (open) close(static_cast<long>(i));
      peak = i;
      trough = i;
    } else if (!open || curve[i] < curve[trough]) {
      trough = i;
      open = true;
    }
  }
  if (open) close(-1);
  return episodes;
}

std::vector<Episode> bear_episodes(const std::vector<double>& curve, double threshold) {
  if (!(threshold > 0.0 && threshold < 1.0)) throw std::invalid_argument("bear_episodes: el umbral debe estar entre 0 y 1");
  std::vector<Episode> bears;
  for (const Episode& e : drawdown_episodes(curve)) {
    if (e.depth < -threshold) bears.push_back(e);
  }
  return bears;
}

}  // namespace tfg
