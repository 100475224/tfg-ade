"""
RSP (Invesco S&P 500 Equal Weight ETF): referencia que separa el efecto de
equiponderar del sesgo de supervivencia de la cartera de control.

Descarga una sola vez el Adj Close diario de RSP con yfinance, con los mismos
parametros que la descarga de precios (auto_adjust=False, 2005-01-01 a
2025-01-01 exclusivo), congela el crudo con su fecha de descarga y su sha256 y
lo alinea al calendario de SPY. No rellena ningun hueco: si falta un dia en el
periodo fuera de muestra, el script se para.

Uso:
    python script_rsp.py                 # usa el crudo congelado si existe
    python script_rsp.py --redescargar   # fuerza una descarga nueva
"""

import argparse
import hashlib
import io
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
RAW_DIR    = BASE_DIR / "data" / "raw"
CLEAN_DIR  = BASE_DIR / "data" / "clean"
RAW_CSV      = RAW_DIR / "rsp_raw.csv"
RAW_MANIFEST = RAW_DIR / "rsp_manifest.json"

TICKER = "RSP"
START  = "2005-01-01"
END    = "2025-01-01"          # exclusivo en yfinance: el ultimo dia es el 31-12-2024
OOS_DESDE = "2007-12-31"       # sesion anterior al 2-1-2008: hace falta para el primer rendimiento
OOS_HASTA = "2024-12-31"
UMBRAL_EXTREMO = 0.15          # movimientos diarios de mas del 15 % se listan para revisarlos


def sha256(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def descargar() -> tuple[pd.DataFrame, str]:
    import yfinance as yf
    df = None
    for intento in (1, 2):   # reintento unico, como en la descarga de precios
        df = yf.download(TICKER, start=START, end=END, auto_adjust=False,
                         progress=False, threads=False)
        if df is not None and not df.empty:
            break
        print(f"  Intento {intento} sin datos")
    if df is None or df.empty:
        sys.exit(f"Yahoo no ha devuelto datos de {TICKER}.")
    if isinstance(df.columns, pd.MultiIndex):   # (campo, ticker) en versiones recientes
        df = df.xs(TICKER, axis=1, level=-1)
    falta = [c for c in ("Adj Close", "Close", "Volume") if c not in df.columns]
    if falta:
        sys.exit(f"Faltan columnas en la descarga: {falta}. Hay: {list(df.columns)}")
    out = df[["Adj Close", "Close", "Volume"]].copy()
    out.index = pd.DatetimeIndex(out.index).tz_localize(None).normalize()
    out.index.name = "Date"
    return out, yf.__version__


def a_texto(df: pd.DataFrame) -> bytes:
    buf = io.StringIO()
    df.to_csv(buf, date_format="%Y-%m-%d")
    return buf.getvalue().encode()


def leer_crudo(contenido: bytes) -> pd.DataFrame:
    df = pd.read_csv(io.BytesIO(contenido), parse_dates=["Date"], index_col="Date")
    if df.index.has_duplicates:
        sys.exit("Fechas duplicadas en el crudo de RSP.")
    return df.sort_index()


def main():
    ap = argparse.ArgumentParser(description="RSP alineado al calendario de SPY.")
    ap.add_argument("--redescargar", action="store_true")
    args = ap.parse_args()
    RAW_DIR.mkdir(parents=True, exist_ok=True)

    if RAW_CSV.exists() and not args.redescargar:
        print(f"Usando crudo congelado: {RAW_CSV}")
        contenido = RAW_CSV.read_bytes()
        if RAW_MANIFEST.exists():
            if sha256(contenido) != json.loads(RAW_MANIFEST.read_text())["sha256"]:
                sys.exit(f"{RAW_CSV.name} no coincide con el sha256 del manifiesto.")
        else:
            print(f"Aviso: no hay {RAW_MANIFEST.name}, no se puede verificar el crudo.")
        crudo = leer_crudo(contenido)
    else:
        print(f"Descargando {TICKER} de Yahoo ({START} a {END}, end exclusivo)...")
        df, version_yf = descargar()
        contenido = a_texto(df)
        crudo = leer_crudo(contenido)
        RAW_CSV.write_bytes(contenido)
        manifest = {
            "descargado_utc": datetime.now(timezone.utc).isoformat(),
            "fuente": "Yahoo Finance via yfinance",
            "ticker": TICKER,
            "descripcion": "Invesco S&P 500 Equal Weight ETF",
            "periodo": {"start": START, "end_exclusivo": END},
            "auto_adjust": False,
            "campos": ["Adj Close", "Close", "Volume"],
            "sha256": sha256(contenido),
            "n_bytes": len(contenido),
            "versiones": {"python": sys.version.split()[0], "pandas": pd.__version__,
                          "yfinance": version_yf},
            "rango_real": {"primera_fecha": str(crudo.index.min().date()),
                           "ultima_fecha": str(crudo.index.max().date()),
                           "n_filas": int(len(crudo))},
        }
        RAW_MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False))
        print(f"Crudo congelado en {RAW_CSV}")

    # Calendario de SPY
    bench = pd.read_csv(CLEAN_DIR / "benchmark.csv", parse_dates=["Date"], index_col="Date")
    cal = bench.index
    adj = crudo["Adj Close"].reindex(cal)
    fuera_cal = crudo.index.difference(cal)
    tramo = adj.loc[OOS_DESDE:OOS_HASTA]
    huecos = tramo[tramo.isna()]
    if not huecos.empty:
        sys.exit(f"RSP tiene {len(huecos)} huecos entre {OOS_DESDE} y {OOS_HASTA}, "
                 f"el primero el {huecos.index[0].date()}. Hay que revisarlo antes de seguir.")
    ret = tramo.pct_change().iloc[1:]
    ret_spy = bench["SPY"].loc[OOS_DESDE:OOS_HASTA].pct_change().iloc[1:]
    extremos = ret[ret.abs() > UMBRAL_EXTREMO]
    ratio = (crudo["Adj Close"] / crudo["Close"]).loc[OOS_DESDE:OOS_HASTA]
    salto_ratio = ratio.pct_change().abs().iloc[1:]

    adj.to_frame(name=TICKER).to_csv(CLEAN_DIR / "rsp.csv", index_label="Date",
                                     date_format="%Y-%m-%d", float_format="%.6f", na_rep="")
    log = {
        "generado_utc": datetime.now(timezone.utc).isoformat(),
        "crudo_sha256": sha256(contenido),
        "calendario_spy": {"n_dias": int(len(cal)), "primera": str(cal.min().date()),
                           "ultima": str(cal.max().date())},
        "primera_fecha_rsp": str(adj.first_valid_index().date()),
        "dias_sin_dato_en_calendario": int(adj.isna().sum()),
        "huecos_2008_2024": 0,
        "fechas_yahoo_fuera_calendario": [str(d.date()) for d in fuera_cal],
        "sesiones_oos": int(len(ret)),
        "correlacion_diaria_con_spy": round(float(ret.corr(ret_spy)), 4),
        "max_subida": [str(ret.idxmax().date()), round(float(ret.max()), 4)],
        "max_caida": [str(ret.idxmin().date()), round(float(ret.min()), 4)],
        "movimientos_extremos": {str(d.date()): round(float(v), 4) for d, v in extremos.items()},
        "max_salto_adj_close_sobre_close": [str(salto_ratio.idxmax().date()), round(float(salto_ratio.max()), 4)],
    }
    (CLEAN_DIR / "rsp_log.json").write_text(json.dumps(log, indent=2, ensure_ascii=False))

    print("\n--- RSP ---")
    print(f"Primera fecha con precio: {log['primera_fecha_rsp']}")
    print(f"Calendario SPY: {len(cal)} sesiones. Huecos de RSP entre {OOS_DESDE} y {OOS_HASTA}: 0")
    print(f"Fechas de Yahoo fuera del calendario de SPY: {len(fuera_cal)}")
    print(f"Sesiones con rentabilidad 2008-2024: {len(ret)}")
    print(f"Correlacion diaria con SPY: {log['correlacion_diaria_con_spy']}")
    print(f"Mayor subida: {log['max_subida']}   Mayor caida: {log['max_caida']}")
    print(f"Movimientos de mas del {UMBRAL_EXTREMO:.0%}: {log['movimientos_extremos'] or 'ninguno'}")
    print(f"Mayor salto diario de Adj Close / Close: {log['max_salto_adj_close_sobre_close']}")
    print(f"\nEscrito en: {CLEAN_DIR / 'rsp.csv'}")


if __name__ == "__main__":
    main()
