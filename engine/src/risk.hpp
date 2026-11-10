#pragma once
// Riesgo de pérdida (documento de diseño, Decisión 1): VaR histórico y paramétrico, contraste
// de excepciones y episodios bajistas de una curva (la regla del 20 % sobre SPY).
//
// El VaR es una pérdida positiva en unidades de rentabilidad diaria: 0,021 es un 2,1 % del
// valor de la cartera en un día. Si en la ventana no hay pérdidas, el VaR histórico sale
// negativo (una ganancia) y se devuelve tal cual, sin recortarlo a cero.
//
// Como en metrics, las funciones trabajan sobre un rango [begin, end) de una serie diaria.

#include <cstddef>
#include <vector>

namespace tfg {

// ----------------------------------------------------------------------------- VaR

// Cuantil de la normal estándar (inversa de la función de distribución) con precisión de
// doble. Acklam con un paso de refinamiento. `p` debe estar en (0, 1).
double normal_quantile(double p);

// k = ⌈n · (1 - c)⌉, con una tolerancia de 1e-9 para que 1000 · (1 - 0,99), que en coma
// flotante vale 10,000000000000009, dé 10 y no 11.
std::size_t tail_count(std::size_t n, double confidence);

// VaR histórico: menos la k-ésima peor rentabilidad, sin interpolar.
double historical_var(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                      double confidence);

// VaR paramétrico normal, z · σ - μ, con la media y la desviación típica muestral del rango.
double parametric_var(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                      double confidence);

enum class VarMethod { Historical, Parametric };

double value_at_risk(VarMethod method, const std::vector<double>& returns, std::size_t begin,
                     std::size_t end, double confidence);

// ------------------------------------------------------------------ excepciones

// Días del rango con una pérdida estrictamente mayor que el VaR (rentabilidad < -VaR).
std::size_t count_exceptions(const std::vector<double>& returns, std::size_t begin, std::size_t end,
                             double var);

// Contraste binomial: con un VaR correcto el número de excepciones tiene media n · p y
// desviación √(n · p · (1 - p)), con p = 1 - confianza. Un z mayor que 2 indica que el VaR
// infravalora el riesgo.
struct ExceptionTest {
  std::size_t n = 0;
  std::size_t exceptions = 0;
  double expected = 0.0;
  double z = 0.0;
  bool understates_risk = false;   // z > 2
};

ExceptionTest exception_test(std::size_t n, std::size_t exceptions, double confidence);

// El VaR se estima con el rango de estimación y se cuentan las excepciones en el rango
// siguiente, que la estimación no ha visto. Es el contraste de cada paso del walk-forward.
struct VarCheck {
  double var = 0.0;
  ExceptionTest test;
};

VarCheck check_var(VarMethod method, const std::vector<double>& returns, std::size_t fit_begin,
                   std::size_t fit_end, std::size_t test_begin, std::size_t test_end,
                   double confidence);

// ----------------------------------------------------------- episodios de drawdown

// Un episodio va desde un máximo hasta que la curva vuelve a ese nivel (o terminan los datos).
struct Episode {
  std::size_t peak = 0;
  std::size_t trough = 0;
  long recovery = -1;    // primera posición con valor >= al máximo, -1 si los datos terminan antes
  double depth = 0.0;    // negativa, caída del máximo al mínimo del episodio
};

// Todos los episodios con alguna caída, en orden temporal. Una curva que no cae no tiene ninguno.
std::vector<Episode> drawdown_episodes(const std::vector<double>& curve);

// Los episodios cuya caída supera `threshold` (estricto, 0,20 es el 20 %). El tramo bajista es
// el que va de `peak` a `trough`, y el resto de la curva es alcista.
std::vector<Episode> bear_episodes(const std::vector<double>& curve, double threshold = 0.20);

}  // namespace tfg
