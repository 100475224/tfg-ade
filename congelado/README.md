# Datos congelados del TFG

Lo que no se puede volver a obtener y de lo que dependen todas las cifras del TFG.

- `prices_raw.parquet` y `manifest.json`: precios ajustados de Yahoo Finance descargados el 13-10-2026.
- `dtb3_raw.csv` y `riskfree_manifest.json`: serie DTB3 de FRED descargada el 29-10-2026.
- `sp500_universe_2026-10-06.csv`: lista de componentes del S&P 500 de Wikipedia a 6-10-2026.
- `exclusiones.csv`: las 7 acciones excluidas por datos defectuosos, con motivo y fuente (decisión manual).
- `veredictos.csv`: veredicto de los 91 movimientos extremos revisados, con motivo y fuente (decisión manual).

Para regenerar `data/` a partir de aquí: copiar los cuatro primeros ficheros a `data/raw/` y los dos últimos a
`data/review/`, y ejecutar `Python/script_limpieza.py`, `Scripts/script_riskfree.py`,
`Scripts/script_exclusiones.py` y `Scripts/script_extremos_v3.py`. El resultado es idéntico byte a byte.
