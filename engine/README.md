# Motor de backtesting del TFG

Estado: los 11 pasos del orden de construcción (`config`, `data`, `calendar`, `price_history`, `eligibility`, `strategies`, `simulator`, `metrics`, `risk`, `walkforward`, `report`, `experiment` con el binario `tfg` y `curves.csv`).

## Compilar y probar

    cmake -S . -B build
    cmake --build build
    ./build/tests

Para activar la prueba con los datos reales:

    TFG_DATA_DIR=/ruta/a/data/clean ./build/tests

Debe haber en esa carpeta `prices.csv`, `benchmark.csv` y `riskfree.csv`.

## Ejecutar el experimento

    ./build/tfg /ruta/a/data/clean /ruta/a/salida

   Lee `prices.csv`, `benchmark.csv` y `riskfree.csv`, ejecuta todos los escenarios (`main`, `rolling`,
   `skip_month` y `sweep`) y escribe en la carpeta de salida siete ficheros en formato largo:
   `metrics.csv`, `var.csv`, `exceptions.csv`, `exceptions_pooled.csv`, `choices.csv`, `breakevens.csv`
   y `curves.csv` (rentabilidad neta diaria de cada cartera, sin el barrido).
   Los números llevan 17 cifras significativas y una celda vacía significa medida no definida.

## Decisiones fijas

C++20, `-O2`, advertencias como errores, sin `-ffast-math`, una sola hebra.
Única dependencia: `tests/doctest.h` (doctest 2.4.11, sha256
`44faa038e9c3f9728efbda143748d01124ea0a27f4bf78f35a15d8fab2e039fb`).
Identificadores en inglés, comentarios en español.
