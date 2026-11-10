"""
Paso 3: limpieza y exportacion del contrato de datos.
Lee el crudo congelado, define el calendario de trading por SPY, realinea el
universo, descarta columnas sin datos y exporta prices.csv y benchmark.csv.
No rellena ningun hueco: los sin-dato quedan como celda vacia.
"""

import json
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
DATA_DIR   = BASE_DIR / "data"
RAW_DIR    = DATA_DIR / "raw"
CLEAN_DIR  = DATA_DIR / "clean"
CLEAN_DIR.mkdir(parents=True, exist_ok=True)

BENCHMARK = "SPY"
DECIMALES = "%.6f"


def clasificar(mask, calendario):
    """Clasifica los huecos de un ticker a partir de su mascara notna."""
    idx_true = np.flatnonzero(mask)
    if len(idx_true) == 0:
        return None
    pos_first, pos_last = int(idx_true[0]), int(idx_true[-1])
    return {
        "first_date": str(calendario[pos_first].date()),
        "last_date":  str(calendario[pos_last].date()),
        "n_obs":      int(mask.sum()),
        "n_inicial":  pos_first,                                   # NaN antes de cotizar
        "n_interior": int((~mask[pos_first:pos_last + 1]).sum()),  # gaps dentro de su vida
        "n_final":    int(len(mask) - pos_last - 1),               # NaN tras el ultimo dato
    }


def main():
    crudo = pd.read_parquet(RAW_DIR / "prices_raw.parquet")
    crudo.index = pd.to_datetime(crudo.index)

    if BENCHMARK not in crudo.columns or crudo[BENCHMARK].notna().sum() == 0:
        raise SystemExit(f"{BENCHMARK} no esta en el crudo o viene vacio. Abortando.")

    # Calendario de trading = fechas en que el benchmark tiene precio.
    spy = crudo[BENCHMARK].dropna()
    calendario = spy.index.sort_values()

    # Realinea el universo (sin SPY) al calendario del benchmark.
    universo = crudo.drop(columns=[BENCHMARK]).reindex(calendario)

    # Descarte: solo columnas enteras NaN (spin-offs sin histórico en el rango).
    descartados = sorted(c for c in universo.columns if universo[c].notna().sum() == 0)
    universo = universo.drop(columns=descartados)
    universo = universo.reindex(sorted(universo.columns), axis=1)  # columnas alfabeticas

    # Clasificacion de huecos por ticker.
    filas = []
    for c in universo.columns:
        info = clasificar(universo[c].notna().values, calendario)
        info["symbol"] = c
        filas.append(info)
    cobertura = (pd.DataFrame(filas).set_index("symbol")
                 [["first_date", "last_date", "n_obs", "n_inicial", "n_interior", "n_final"]]
                 .sort_values("n_interior", ascending=False))

    # --- Exportar el contrato ---------------------------------------------
    universo.to_csv(CLEAN_DIR / "prices.csv", index_label="Date",
                    date_format="%Y-%m-%d", float_format=DECIMALES, na_rep="")
    spy.reindex(calendario).to_frame(name=BENCHMARK).to_csv(
        CLEAN_DIR / "benchmark.csv", index_label="Date",
        date_format="%Y-%m-%d", float_format=DECIMALES, na_rep="")
    cobertura.to_csv(CLEAN_DIR / "coverage.csv")   # tabla para revisar en Excel

    # --- Log de limpieza para la metodologia ------------------------------
    con_inicial  = cobertura[cobertura["n_inicial"]  > 0]
    con_interior = cobertura[cobertura["n_interior"] > 0]
    con_final    = cobertura[cobertura["n_final"]    > 0]
    log = {
        "limpiado_utc": datetime.now(timezone.utc).isoformat(),
        "crudo_fuente": "data/raw/prices_raw.parquet",
        "benchmark": BENCHMARK,
        "calendario": {
            "primera_fecha": str(calendario.min().date()),
            "ultima_fecha":  str(calendario.max().date()),
            "n_dias_trading": int(len(calendario)),
        },
        "descartados_sin_datos": descartados,
        "tickers_finales": int(universo.shape[1]),
        "huecos": {
            "tickers_con_hueco_inicial":  int(len(con_inicial)),   # no cotizaban en 2005
            "tickers_con_hueco_interior": int(len(con_interior)),  # sospechosos a revisar
            "tickers_con_hueco_final":    int(len(con_final)),     # dejaron de cotizar antes
            "total_huecos_interiores":    int(cobertura["n_interior"].sum()),
        },
        "politica_huecos": "sin relleno; sin-dato = celda vacia",
    }
    with open(CLEAN_DIR / "cleaning_log.json", "w") as f:
        json.dump(log, f, indent=2, ensure_ascii=False)

    # --- Resumen en consola -----------------------------------------------
    print("--- Limpieza ---")
    print(f"Dias de trading: {len(calendario)} "
          f"({log['calendario']['primera_fecha']} a {log['calendario']['ultima_fecha']})")
    print(f"Descartados sin datos ({len(descartados)}): {descartados}")
    print(f"Tickers finales: {universo.shape[1]}")
    print(f"Huecos: {len(con_inicial)} con inicial, {len(con_interior)} con interior, "
          f"{len(con_final)} con final")
    print("\nTop 10 por huecos interiores (revisa estos en coverage.csv):")
    print(cobertura.head(10).to_string())
    print(f"\nEscrito en: {CLEAN_DIR}")


if __name__ == "__main__":
    main()