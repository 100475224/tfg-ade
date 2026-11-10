#pragma once
// Vista de solo lectura de los datos de mercado hasta un día t.
//
// Es la pieza que hace imposible el look-ahead: las estrategias y la elegibilidad no
// reciben la matriz completa de precios, reciben un PriceHistory(t). Si una línea pide
// un día posterior a t, el programa lanza LookAheadError, también en la versión
// optimizada (no se usa assert, que desaparece al compilar con -DNDEBUG).
// Un desfase de índice se convierte así en un error visible, no en un resultado mejor
// de lo debido.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "data.hpp"

namespace tfg {

// Se pidió un dato posterior al último día visible. Es un error de programación, no de
// datos, por eso deriva de logic_error y no de DataError.
class LookAheadError : public std::logic_error {
 public:
  using std::logic_error::logic_error;
};

namespace detail {
[[noreturn]] void throw_look_ahead(int day, int last_day);
[[noreturn]] void throw_bad_day(int day);
[[noreturn]] void throw_bad_asset(std::size_t asset, std::size_t n_assets);
}  // namespace detail

class PriceHistory {
 public:
  // `last_day` es t: el último día visible, un índice de MarketData::date.
  // Lanza std::out_of_range si t no es un día de los datos.
  PriceHistory(const MarketData& data, int last_day);

  // La vista guarda una referencia a los datos, no una copia. Pasar un temporal la dejaría
  // apuntando a memoria liberada, así que no compila.
  PriceHistory(const MarketData&&, int) = delete;

  int last_day() const { return last_day_; }
  std::size_t n_assets() const { return data_->n_assets(); }

  // El nombre de un activo no es información del futuro. Los activos se identifican por su
  // posición, y las posiciones siguen el orden alfabético de ticker.
  const std::string& ticker(std::size_t asset) const;

  // Precio ajustado y rentabilidad simple del activo en un día. NaN si no hay dato.
  // Lanzan LookAheadError si day > t y std::out_of_range si day < 0 o el activo no existe.
  double price(std::size_t asset, int day) const {
    check(asset, day);
    return data_->price[asset][static_cast<std::size_t>(day)];
  }
  double ret(std::size_t asset, int day) const {
    check(asset, day);
    return data_->ret[asset][static_cast<std::size_t>(day)];
  }
  bool has_price(std::size_t asset, int day) const;

  // No hay un acceso a la serie completa a propósito: un span o un puntero no comprueba
  // los límites al indexar, y un índice mal calculado leería el futuro en silencio. Todo
  // pasa por price() y ret(), que sí los comprueban. El coste de la comprobación es dos
  // comparaciones por lectura.

  // Primer día con precio, o -1 si el activo todavía no cotiza en t. Saber que aún no cotiza
  // es información del pasado, pero la fecha de una salida a bolsa futura no se revela.
  int first_valid(std::size_t asset) const;

 private:
  void check(std::size_t asset, int day) const {
    if (asset >= data_->n_assets()) detail::throw_bad_asset(asset, data_->n_assets());
    if (day > last_day_) detail::throw_look_ahead(day, last_day_);
    if (day < 0) detail::throw_bad_day(day);
  }

  const MarketData* data_;
  int last_day_;
};

// El temporal no puede entrar por el constructor, pero se deja comprobado en compilación.
static_assert(!std::is_constructible_v<PriceHistory, MarketData, int>,
              "PriceHistory no debe construirse desde un MarketData temporal");

}  // namespace tfg
