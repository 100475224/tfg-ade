#pragma once
// Ayuda común de las pruebas con datos reales.
// Solo se ejecutan si se define TFG_DATA_DIR con la ruta de data/clean. Si la variable
// no está definida, la prueba se omite con un aviso. Si está definida y faltan ficheros,
// FALLA: quien la define pide ejecutarla y no puede pasar en silencio sin comprobar nada.

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include "doctest.h"

inline std::optional<std::filesystem::path> real_data_dir() {
  const char* env = std::getenv("TFG_DATA_DIR");
  if (env == nullptr || std::string(env).empty()) {
    MESSAGE("TFG_DATA_DIR no está definida, prueba con datos reales omitida");
    return std::nullopt;
  }
  std::filesystem::path dir(env);
  for (const std::string name : {"prices.csv", "benchmark.csv", "riskfree.csv"}) {
    if (!std::filesystem::exists(dir / name)) {
      FAIL("TFG_DATA_DIR apunta a " << dir.string() << " y falta " << name);
    }
  }
  return dir;
}
