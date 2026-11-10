"""
Paso 2: descarga y congelado del crudo (universo S&P 500 + SPY).
Baja el Adj Close diario de 2005 a 2024 desde Yahoo con yfinance y lo persiste
sin limpiar, junto a un manifiesto de reproducibilidad.
La limpieza (calendario, huecos, CSV del contrato) es el paso siguiente.
"""

import json
import sys
import time
import warnings
from datetime import datetime, timezone
from pathlib import Path

import pandas as pd
import yfinance as yf

# --- Rutas relativas al propio script, no a donde ejecutes -----------------
# El script vive en TFG_ADE/Python/. La raiz del proyecto es su carpeta padre
# y los datos van en TFG_ADE/data/. Asi no importa desde donde lances python
# ni si la carpeta esta en iCloud o en Documentos.
SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
DATA_DIR   = BASE_DIR / "data"
RAW_DIR    = DATA_DIR / "raw"
RAW_DIR.mkdir(parents=True, exist_ok=True)

# --- Parametros de descarga ------------------------------------------------
START     = "2005-01-01"
END       = "2025-01-01"   # el end de yfinance es exclusivo: cierra en 2024-12-31
BENCHMARK = "SPY"
LOTE      = 50             # tickers por lote
PAUSA     = 1.0           # segundos entre lotes (cortesia con Yahoo)
SNAPSHOT_UNIVERSO = "2026-11-10"   # fecha de la lista del paso 1 (ancla survivorship)

# yfinance con pandas 3.0 escupe avisos de deprecacion inofensivos. Los callamos
# para no ensuciar la consola; no afectan a los datos descargados.
warnings.filterwarnings("ignore", category=FutureWarning)
warnings.filterwarnings("ignore", category=DeprecationWarning)


def localizar_universo():
    """Busca el CSV del paso 1 en data/ y, si no, junto al script."""
    for p in [DATA_DIR / "sp500_universe.csv", SCRIPT_DIR / "sp500_universe.csv"]:
        if p.exists():
            return p
    sys.exit("No encuentro sp500_universe.csv. Ponlo en data/ o en Python/.")


def descargar_lote(tickers):
    """Descarga un lote y devuelve un DataFrame de Adj Close (columna por ticker)."""
    df = yf.download(
        tickers, start=START, end=END,
        auto_adjust=False,   # explicito: queremos la columna Adj Close separada
        progress=False, threads=True,
    )
    if df.empty:
        return pd.DataFrame()
    adj = df["Adj Close"]            # con varios tickers las columnas son (campo, ticker)
    if isinstance(adj, pd.Series):   # con un solo ticker viene como Serie
        adj = adj.to_frame(name=tickers[0])
    return adj


def main():
    universo = pd.read_csv(localizar_universo())
    tickers = universo["symbol"].dropna().unique().tolist()
    a_descargar = tickers + [BENCHMARK]   # SPY va junto, se separa en la limpieza

    print(f"Universo: {len(tickers)} tickers + benchmark {BENCHMARK}")
    print(f"Periodo: {START} a {END} (end exclusivo)")
    print(f"Descargando en lotes de {LOTE}...\n")

    trozos = []
    for i in range(0, len(a_descargar), LOTE):
        lote = a_descargar[i:i + LOTE]
        print(f"  Lote {i // LOTE + 1}: {len(lote)} tickers...", end=" ", flush=True)
        trozos.append(descargar_lote(lote))
        print("ok")
        time.sleep(PAUSA)

    precios = pd.concat(trozos, axis=1).sort_index()
    precios.index.name = "Date"

    # Un fallido es una columna entera NaN: yfinance no lanza error, la devuelve vacia.
    conseguidos = [c for c in precios.columns if precios[c].notna().any()]
    fallidos    = [t for t in a_descargar if t not in conseguidos]

    if fallidos:   # reintento unico solo de los fallidos
        print(f"\nReintentando {len(fallidos)} fallidos: {fallidos}")
        adj = descargar_lote(fallidos)
        for c in adj.columns:
            if adj[c].notna().any():
                precios[c] = adj[c]
        conseguidos = [c for c in precios.columns if precios[c].notna().any()]
        fallidos    = [t for t in a_descargar if t not in conseguidos]

    raw_parquet = RAW_DIR / "prices_raw.parquet"
    precios.to_parquet(raw_parquet)

    manifest = {
        "descargado_utc": datetime.now(timezone.utc).isoformat(),
        "snapshot_universo": SNAPSHOT_UNIVERSO,
        "fuente": "Yahoo Finance via yfinance",
        "periodo": {"start": START, "end_exclusivo": END},
        "benchmark": BENCHMARK,
        "auto_adjust": False,
        "campo": "Adj Close",
        "versiones": {
            "python": sys.version.split()[0],
            "pandas": pd.__version__,
            "yfinance": yf.__version__,
        },
        "tickers_pedidos": len(a_descargar),
        "tickers_conseguidos": len(conseguidos),
        "tickers_fallidos": fallidos,
        "rango_real": {
            "primera_fecha": str(precios.index.min().date()),
            "ultima_fecha": str(precios.index.max().date()),
            "n_dias": int(len(precios)),
        },
    }
    with open(RAW_DIR / "manifest.json", "w") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)

    print("\n--- Resumen ---")
    print(f"Conseguidos: {len(conseguidos)} / {len(a_descargar)}")
    print(f"Fallidos: {fallidos if fallidos else 'ninguno'}")
    print(f"Rango: {manifest['rango_real']['primera_fecha']} a "
          f"{manifest['rango_real']['ultima_fecha']} "
          f"({manifest['rango_real']['n_dias']} dias)")
    print(f"Crudo: {raw_parquet}")
    print(f"Manifiesto: {RAW_DIR / 'manifest.json'}")


if __name__ == "__main__":
    main()