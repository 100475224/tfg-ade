#include "eligibility.hpp"

#include <stdexcept>
#include <string>

namespace tfg {

std::vector<std::size_t> eligible_assets(const PriceHistory& history, const Decision& decision) {
  if (history.last_day() != decision.decision_day) {
    throw std::invalid_argument(
        "eligibility: la vista termina en el día " + std::to_string(history.last_day()) +
        " y la decisión es del día " + std::to_string(decision.decision_day));
  }

  std::vector<std::size_t> eligible;
  eligible.reserve(history.n_assets());
  for (std::size_t a = 0; a < history.n_assets(); ++a) {
    // Precio en el fin de mes de hace 12 meses y en el día de decisión. Los dos accesos
    // pasan por PriceHistory, que lanzaría LookAheadError si base_day pasara de t.
    if (history.has_price(a, decision.base_day) && history.has_price(a, decision.decision_day)) {
      eligible.push_back(a);
    }
  }
  return eligible;
}

}  // namespace tfg
