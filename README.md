# Evaluación empírica de estrategias de inversión sistemáticas

Código y datos del Trabajo Fin de Grado de Lucas Vallejo en Administración de Empresas (Universidad Carlos III de Madrid, curso 2026-2027), tutorizado por Jesús Pérez Pérez.

El trabajo evalúa si dos estrategias basadas en precios, el momentum transversal y el cruce de medias móviles, aportan valor frente a la gestión pasiva en 492 acciones del S&P 500. La evaluación es fuera de muestra entre 2008 y 2024, con los parámetros elegidos cada año con validación walk-forward y costes de transacción. Las estrategias se comparan con SPY, con una cartera de control que invierte por igual en las mismas acciones y con RSP, el fondo equiponderado del S&P 500.

## Contenido

| Carpeta o archivo | Qué contiene |
|---|---|
| `congelado/` | Los datos descargados que ya no se pueden volver a obtener igual: precios de Yahoo Finance, tipo DTB3 de FRED, lista de componentes del S&P 500, precios de RSP y las dos decisiones manuales (acciones excluidas y veredicto de los 91 movimientos extremos, con su fuente). Ver `congelado/README.md`. |
| `Python/` y `Scripts/` | Descarga, limpieza y revisión de los datos. |
| `engine/` | Motor de backtesting en C++20 con sus 175 casos de prueba. Ver `engine/README.md`. |
| `generar_resultados.py` | Tablas y figuras del capítulo de resultados a partir de los CSV del motor. |
| `rsp.py` | Comparación de RSP con SPY y con las carteras del trabajo. |
| `tablas_extra.py` | Tablas del anexo (exclusiones, verificación) y de robustez. |
| `verificacion/` | Reimplementación independiente en Python que comprueba los resultados del motor. |
| `excel/` | Código que genera el Excel base de los cálculos. Ver `excel/README.md`. |

Las carpetas `data/` y `resultados/` no están en el repositorio porque se generan con los pasos siguientes.

## Cómo reproducir los resultados

Requisitos: Python 3.14 con los paquetes de `requirements.txt` (`pip install -r requirements.txt`), CMake y un compilador de C++20. Todos los comandos se ejecutan desde la raíz del repositorio.

1. **Datos.** Regenerar `data/` a partir de `congelado/`, como explica `congelado/README.md`. El resultado es idéntico byte a byte al usado en el trabajo.
2. **Motor.** Compilar, pasar las pruebas y ejecutar el experimento:

       cmake -S engine -B engine/build
       cmake --build engine/build
       ./engine/build/tests
       ./engine/build/tfg data/clean resultados/oficial

3. **Verificación independiente.** Las salidas se guardan porque la Tabla A.2 se construye con ellas:

       mkdir -p resultados/oficial/verificacion
       python3 verificacion/check_1_3.py > resultados/oficial/verificacion/check_1_3.txt
       python3 verificacion/check_4.py > resultados/oficial/verificacion/check_4.txt
       python3 verificacion/check_5.py > resultados/oficial/verificacion/check_5.txt

4. **Tablas y figuras.**

       python3 generar_resultados.py resultados/oficial resultados/oficial/informe
       python3 rsp.py
       python3 tablas_extra.py

   `tablas_extra.py` necesita además `resultados/replica/metrics.csv`, el resultado del motor con la segunda descarga de datos del 10 de noviembre de 2026 (prueba de robustez a la fecha de los datos, sección 4.6 de la memoria).

5. **Excel de los cálculos.** Ver `excel/README.md`.

## Fechas de los datos

- Precios de las acciones y de SPY: Yahoo Finance, descargados el 6 de octubre de 2026.
- Componentes del S&P 500: Wikipedia, a 6 de octubre de 2026.
- Tipo libre de riesgo (serie DTB3): FRED, descargado el 29 de octubre de 2026.
- Precios de RSP: Yahoo Finance, descargados el 2 de diciembre de 2026.
