#pragma once
// Walk-forward (documento de diseño, Decisión 4): elegir parámetros con lo que se sabía a
// final de cada año y estrenarlos el año siguiente, encadenando todos los años fuera de muestra
// en una sola simulación continua.
//
// Cómo encaja con el resto del motor:
//  - Cada combinación de la rejilla se simula UNA vez, desde la primera decisión (30 dic 2005)
//    hasta el final de los datos (simulate_grid). Como el simulador es causal (el día d solo
//    depende de decisiones ya ejecutadas antes de d), el tramo in-sample de cualquier paso es un
//    prefijo de esa simulación y no hace falta repetirla por paso ni por nivel de coste.
//  - El coste no entra en la simulación: se aplica después (net_returns). Cada nivel de coste es
//    un walk-forward completo y propio, porque la selección usa rentabilidades netas de ese nivel.
//  - La curva fuera de muestra se simula aparte con un plan encadenado: para cada decisión, la
//    entrada del plan de la combinación elegida para el año en que se ejecuta.
//
// La decisión del último día de diciembre de Y-1 se ejecuta el primer día de Y y ya usa los
// parámetros elegidos para Y: se asigna por año de ejecución, no por año de decisión. Esa
// decisión es de diciembre (mes 12, múltiplo de 3), así que un momentum con K = 3 siempre
// rebalancea en ella y el cambio de cartera es posible. Si algún día no lo fuera, se detiene.

#include <cstddef>
#include <vector>

#include "calendar.hpp"
#include "config.hpp"
#include "data.hpp"
#include "simulator.hpp"
#include "strategies.hpp"

namespace tfg {

// ------------------------------------------------------------------------- selección

// Lo que se sabe de una combinación en la ventana in-sample, con costes ya descontados.
struct Candidate {
  double sharpe = 0.0;        // NaN si no está definido (desviación cero, p. ej. siempre en liquidez)
  double mean_return = 0.0;   // media aritmética diaria de la rentabilidad neta
  double turnover = 0.0;      // suma del turnover de la ventana
};

struct Selection {
  std::size_t index = 0;   // posición en la lista de candidatas
  bool by_mean = false;    // true si se eligió por rentabilidad media y no por Sharpe
};

// Regla de la Decisión 4:
//  1. Gana el mayor Sharpe. Los Sharpe NaN no compiten.
//  2. Si el mejor Sharpe es negativo, o ninguno está definido, gana la mayor rentabilidad media
//     neta, entre todas las candidatas.
//  3. A igual criterio (valores exactamente iguales) gana el menor turnover.
//  4. Si también empatan, gana la primera de la lista, que es el orden de la rejilla.
// Lanza std::invalid_argument si la lista está vacía o si una media o un turnover no es finito.
Selection select_best(const std::vector<Candidate>& candidates);

// -------------------------------------------------------------------------- simulación

// Una combinación de la rejilla con su plan y su simulación bruta completa.
struct GridRun {
  Params params;
  Plan plan;
  SimResult sim;   // desde la primera decisión del calendario hasta el último día de los datos
};

// Simula cada combinación de `grid` una vez. El orden de `grid` es el orden de desempate.
std::vector<GridRun> simulate_grid(const MarketData& data, const Schedule& schedule,
                                   const std::vector<Params>& grid);

// ------------------------------------------------------------------------ walk-forward

struct WalkForwardOptions {
  double cost_bp = kBaseCostBp;        // por lado
  int first_oos_year = kFirstOosYear;
  int last_oos_year = kLastOosYear;
  // 0 = anchored (la ventana empieza en enero de 2006 y crece). Mayor que 0 = rolling con esa
  // cantidad de años justo antes del año evaluado.
  int window_years = 0;
};

// La elección de un paso: parámetros para el año `year`, elegidos con datos hasta fin de year - 1.
struct Step {
  int year = 0;
  std::size_t grid_index = 0;
  Params params;
  int window_first_day = 0;      // primer día de la ventana in-sample (índice de día)
  int window_last_day = 0;       // último día, el último de year - 1
  double in_sample_sharpe = 0.0; // de la elegida (puede ser NaN)
  double in_sample_mean = 0.0;
  double in_sample_turnover = 0.0;   // suma del turnover de la ventana
  bool by_mean = false;
};

struct WalkForwardResult {
  WalkForwardOptions options;
  std::vector<Step> steps;       // un paso por año, en orden
  SimResult sim;                 // simulación bruta continua, de la primera sesión de first_oos_year a la última de last_oos_year
  std::vector<double> net;       // net_returns(sim, options.cost_bp)
};

// Índice de la decisión cuyo día de decisión es la última sesión de year - 1, es decir, la primera
// que usa los parámetros de `year`. Lanza std::invalid_argument si year - 1 no está en los datos.
std::size_t first_decision_of_year(const Schedule& schedule, int year);

// Ejecuta el walk-forward con la rejilla ya simulada. Lanza std::invalid_argument si las opciones
// no caben en los datos o en la configuración del diseño (ventana inicial de 2 años en anchored,
// ventana dentro de 2006 o después en rolling).
WalkForwardResult walk_forward(const MarketData& data, const Schedule& schedule,
                               const std::vector<GridRun>& runs, const WalkForwardOptions& options);

// La cartera de control con el mismo inicio y fin que un walk-forward: nace en liquidez al
// cierre de la primera sesión de first_oos_year, compra todo equiponderado y repone cada mes.
SimResult simulate_control(const MarketData& data, const Schedule& schedule, int first_oos_year,
                           int last_oos_year);

}  // namespace tfg
