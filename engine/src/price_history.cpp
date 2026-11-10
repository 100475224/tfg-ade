#include "price_history.hpp"

#include <cmath>

namespace tfg {

namespace detail {

void throw_look_ahead(int day, int last_day) {
  throw LookAheadError("PriceHistory: se pidió el día " + std::to_string(day) +
                       " pero la vista termina en el día " + std::to_string(last_day) +
                       ". Eso es leer el futuro");
}

void throw_bad_day(int day) {
  throw std::out_of_range("PriceHistory: el día " + std::to_string(day) + " no existe");
}

void throw_bad_asset(std::size_t asset, std::size_t n_assets) {
  throw std::out_of_range("PriceHistory: el activo " + std::to_string(asset) +
                          " no existe, hay " + std::to_string(n_assets));
}

}  // namespace detail

PriceHistory::PriceHistory(const MarketData& data, int last_day)
    : data_(&data), last_day_(last_day) {
  if (last_day < 0 || static_cast<std::size_t>(last_day) >= data.n_days()) {
    throw std::out_of_range("PriceHistory: el último día visible " + std::to_string(last_day) +
                            " no está en los datos, que tienen " +
                            std::to_string(data.n_days()) + " días");
  }
}

const std::string& PriceHistory::ticker(std::size_t asset) const {
  if (asset >= data_->n_assets()) detail::throw_bad_asset(asset, data_->n_assets());
  return data_->ticker[asset];
}

bool PriceHistory::has_price(std::size_t asset, int day) const {
  return !std::isnan(price(asset, day));
}

int PriceHistory::first_valid(std::size_t asset) const {
  if (asset >= data_->n_assets()) detail::throw_bad_asset(asset, data_->n_assets());
  const int first = data_->first_valid[asset];
  return first <= last_day_ ? first : -1;
}

}  // namespace tfg
