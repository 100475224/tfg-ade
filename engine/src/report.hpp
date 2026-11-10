#pragma once
// Informe de resultados (documento de diseño, Decisiones 1, 3 y 4). Convierte las simulaciones
// y los walk-forward en filas de números: no decide nada ni toca la estrategia. El formato es
// largo (una fila por escenario, cartera, coste y tramo) para que Python pueda pivotarlo en las
// tablas y figuras del TFG sin que el motor decida la presentación.
//
// Conceptos:
//  - Escenario: una ejecución completa con su periodo (principal 2008-2024, rolling 2011-2024...).
//  - Cartera ("arm"): la estrategia del walk-forward, el control o SPY. El control paga costes y SPY no.
//  - Marco (Frame): el periodo de una simulación y lo que se alinea con él: SPY, tipo libre de riesgo
//    y los tramos de régimen de mercado.
//  - Tramo (scope): el periodo completo, cada año, cada tramo alcista o bajista, y el agregado de
//    todos los tramos de un régimen.
//
// Regímenes: los episodios bajistas se calculan sobre la serie COMPLETA de SPY (el de 2007 empieza
// antes del periodo evaluado) y después se recortan al periodo. El tramo bajista va del cierre del
// máximo al cierre del mínimo, así que sus rentabilidades son las de los días posteriores al máximo
// hasta el día del mínimo. El resto es alcista. Los regímenes solo trocean la evaluación.
//
// Agregados: la rentabilidad de un régimen se calcula pegando los días de todos sus tramos. La
// pérdida máxima de un agregado se mide sobre esa curva pegada y no tiene fechas.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "calendar.hpp"
#include "config.hpp"
#include "data.hpp"
#include "metrics.hpp"
#include "risk.hpp"
#include "simulator.hpp"
#include "walkforward.hpp"

namespace tfg {

// ------------------------------------------------------------------------ regímenes

enum class Regime { Bull, Bear };

struct Segment {
  Regime regime = Regime::Bull;
  int first_day = 0;          // primer día con rentabilidad dentro del periodo (índice de día)
  int last_day = 0;
  int peak_day = -1;          // máximo y mínimo del episodio de SPY, solo en los bajistas
  int trough_day = -1;
  bool clipped = false;       // el episodio de SPY empieza antes o acaba después del periodo
};

// Tramos alcista y bajista que cubren exactamente [first_day, last_day], en orden temporal.
// Un episodio bajista es una caída de SPY estrictamente mayor que `threshold` (bear_episodes).
std::vector<Segment> regime_segments(const MarketData& data, int first_day, int last_day,
                                     double threshold = kBearThreshold);

// ---------------------------------------------------------------------------- marco

struct Frame {
  const MarketData* data = nullptr;
  int first_day = 0;
  int last_day = 0;
  Benchmarks bench;               // SPY y tipo libre de riesgo alineados con el periodo
  std::vector<Segment> segments;
  std::size_t n_days() const { return static_cast<std::size_t>(last_day - first_day) + 1; }
};

// Marco de una simulación (su primer y último día). `data` debe sobrevivir al marco.
Frame make_frame(const MarketData& data, const SimResult& period);

// ----------------------------------------------------------------------------- métricas

struct MetricRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  std::string scope;        // "full", "year", "bull", "bear", "bull_all", "bear_all"
  std::string label;        // año, o fechas de SPY del episodio, o "all"
  bool clipped = false;
  int first_day = -1;       // rango evaluado, -1 en los agregados
  int last_day = -1;
  std::size_t n = 0;
  std::optional<Metrics> metrics;   // vacío si hay menos de 3 observaciones
  // Fechas de la pérdida máxima como índices de día (-1 si no hay, y siempre en los agregados).
  // La posición 0 de la curva es el cierre anterior al primer rendimiento.
  int dd_peak_day = -1;
  int dd_trough_day = -1;
  int dd_recovery_day = -1;
};

// Una fila de un rango contiguo [begin, end) de posiciones del marco.
MetricRow range_row(const Frame& frame, const std::string& scenario, const std::string& arm, double cost_bp,
                    const std::string& scope, const std::string& label, const std::vector<double>& net,
                    std::size_t begin, std::size_t end);

MetricRow full_row(const Frame& frame, const std::string& scenario, const std::string& arm, double cost_bp,
                   const std::vector<double>& net);
// Una fila por año natural presente en el periodo (el primero y el último pueden ser parciales).
std::vector<MetricRow> year_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                 double cost_bp, const std::vector<double>& net);
// Una fila por tramo y un agregado por régimen (si el régimen existe).
std::vector<MetricRow> regime_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                   double cost_bp, const std::vector<double>& net);
// full_row, year_rows y regime_rows seguidas. La primera es la del periodo completo.
std::vector<MetricRow> metric_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                   double cost_bp, const std::vector<double>& net);

// -------------------------------------------------------------------------------- VaR

struct VarRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  VarMethod method = VarMethod::Historical;
  double confidence = 0.0;
  double var = 0.0;           // pérdida positiva diaria sobre todo el periodo
};

// VaR histórico y paramétrico a los niveles de kVarLevels sobre todo el periodo.
std::vector<VarRow> var_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                             double cost_bp, const std::vector<double>& net);

struct ExceptionRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  int year = 0;
  VarMethod method = VarMethod::Historical;
  double confidence = 0.0;
  double var = 0.0;
  ExceptionTest test;
};

struct PooledExceptionRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  VarMethod method = VarMethod::Historical;
  double confidence = 0.0;
  ExceptionTest test;         // todos los años juntos
};

struct ExceptionReport {
  std::vector<ExceptionRow> by_year;
  std::vector<PooledExceptionRow> pooled;
};

// Contraste de excepciones del protocolo de la Decisión 1: para cada año fuera de muestra, el VaR se
// estima con las rentabilidades netas de la combinación elegida en su ventana in-sample y se cuentan
// los días de ese año en que la curva real del walk-forward pierde más que el VaR.
ExceptionReport exception_report(const Frame& frame, const std::string& scenario, const std::string& arm,
                                 const std::vector<GridRun>& runs, const WalkForwardResult& wf);

// ----------------------------------------------------------------- parámetros elegidos

struct ChoiceRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  Step step;
};

std::vector<ChoiceRow> choice_rows(const std::string& scenario, const std::string& arm,
                                   const WalkForwardResult& wf);

// ----------------------------------------------------------------------- umbral de coste

enum class BreakevenStatus {
  Crosses,       // la ventaja pasa de positiva a no positiva entre dos niveles: cost_bp está interpolado
  AlwaysAbove,   // positiva en todos los niveles probados: el umbral está por encima del último (cost_bp)
  AlwaysBelow,   // no positiva ya sin costes: nunca bate (cost_bp es el primer nivel)
  Undefined      // hay algún NaN en las diferencias
};

struct Breakeven {
  BreakevenStatus status = BreakevenStatus::Undefined;
  double cost_bp = 0.0;
};

// Coste al que la ventaja `diff` (estrategia menos referencia, un valor por nivel de coste) se anula,
// con interpolación lineal entre niveles. Se informa del primer cruce. `costs` debe ser estrictamente
// creciente y del mismo tamaño que `diff`, con al menos dos niveles.
Breakeven breakeven_cost(const std::vector<double>& costs, const std::vector<double>& diff);

struct BreakevenRow {
  std::string scenario;
  std::string arm;
  std::string versus;     // "SPY" o "Control"
  std::string measure;    // "cagr" o "sharpe"
  Breakeven breakeven;
};

// -------------------------------------------------------------------------------- curvas

// Rentabilidad neta diaria de una cartera, para dibujar curvas de valor y caídas. La posición k
// corresponde al día `first_day + k`. La rentabilidad de la primera posición es 0 en las
// estrategias y el control (nacen en liquidez al cierre) y la de SPY en el resto.
struct CurveRow {
  std::string scenario;
  std::string arm;
  double cost_bp = 0.0;
  int first_day = 0;
  std::vector<double> net;
};

// ------------------------------------------------------------------------------ informe

struct Report {
  std::vector<MetricRow> metrics;
  std::vector<VarRow> var;
  std::vector<ExceptionRow> exceptions;
  std::vector<PooledExceptionRow> pooled_exceptions;
  std::vector<ChoiceRow> choices;
  std::vector<BreakevenRow> breakevens;
  std::vector<CurveRow> curves;   // las estrategias, el control y SPY. El barrido no guarda curvas.
};

// Añade una estrategia: sus filas a cada nivel de coste (un walk-forward por nivel, con el mismo
// periodo y la misma ventana), sus excepciones de VaR, sus parámetros elegidos y, si hay al menos
// dos niveles, su umbral de coste frente a SPY y frente al control. `by_cost` en orden de coste creciente.
void add_strategy(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                  const std::string& arm, const std::vector<GridRun>& runs,
                  const std::vector<WalkForwardResult>& by_cost);

// Añade el control (a cada coste de `costs`) y SPY (sin coste) sobre el periodo dado.
void add_references(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                    int first_oos_year, int last_oos_year, const std::vector<double>& costs);

// Barrido de la rejilla: cada combinación con parámetros fijos desde el primer día fuera de muestra,
// a cada coste. Es descriptivo (análisis de sensibilidad) y no interviene en ninguna elección. La
// fila lleva la etiqueta de la combinación como cartera y el tramo "full".
void add_grid_sweep(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                    const std::vector<GridRun>& runs, int first_oos_year, int last_oos_year,
                    const std::vector<double>& costs);

// ------------------------------------------------------------------------------- CSV

// Fecha yyyymmdd a "yyyy-mm-dd".
std::string iso_date(int yyyymmdd);

// Un campo de CSV: entre comillas si lleva coma, comilla o salto de línea.
std::string csv_field(const std::string& text);
// Un número con 17 cifras significativas (reproducible). NaN es la celda vacía.
std::string csv_number(double value);

// Cada función devuelve el CSV completo con su cabecera, líneas terminadas en '\n'.
std::string metrics_csv(const MarketData& data, const std::vector<MetricRow>& rows);
std::string var_csv(const std::vector<VarRow>& rows);
std::string exceptions_csv(const std::vector<ExceptionRow>& rows);
std::string pooled_exceptions_csv(const std::vector<PooledExceptionRow>& rows);
std::string choices_csv(const MarketData& data, const std::vector<ChoiceRow>& rows);
std::string breakevens_csv(const std::vector<BreakevenRow>& rows);
// Una fila por sesión de cada curva: scenario,arm,cost_bp,date,net_return.
std::string curves_csv(const MarketData& data, const std::vector<CurveRow>& rows);

}  // namespace tfg
