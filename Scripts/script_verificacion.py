"""
Paso 6: verificacion tecnica de los eventos extremos.

Para cada evento de data/review/extremos.csv y extremos_split_fraccionario.csv comprueba,
con una descarga nueva de Close, Adj Close y Volume de Yahoo, tres cosas que separan un
movimiento real de un error de datos:

  vol_ratio     volumen del dia / mediana de las 20 sesiones anteriores. Una noticia
                real mueve volumen. Un error de datos o un split sin ajustar, no.
  salto_ajuste  variacion de la relacion Adj Close / Close ese dia. Debe ser casi cero
                salvo en un ex-dividendo. Un salto grande es un ajuste mal hecho (DHR).
  dif_close     rentabilidad del Adj Close descargado menos la del Close. Si difieren
                mucho, el ajuste de Yahoo introduce un movimiento que el Close no tiene.

Marcas (columna flags, separadas por espacio):
  AJUSTE      |salto_ajuste| > 3 %
  DIF_CLOSE   |dif_close| > 5 puntos
  POCO_VOL    vol_ratio < 2
  SIN_VOL     no hay volumen de referencia
  SIN_FECHA   la fecha del evento no esta en la descarga
  DERIVA      el Adj Close descargado hoy difiere de la rentabilidad congelada en mas
              de 5 puntos (Yahoo recalcula el historico, informa de cuanto)

Escribe data/review/extremos_verificacion.csv y extremos_verificacion_log.json.
No modifica ningun dato. El veredicto sigue siendo manual, en veredictos.csv.
"""

import hashlib
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
REVIEW_DIR = BASE_DIR / "data" / "review"

LISTADOS = (("extremos", REVIEW_DIR / "extremos.csv"),
            ("split_3_2", REVIEW_DIR / "extremos_split_fraccionario.csv"))
SALIDA = REVIEW_DIR / "extremos_verificacion.csv"
LOG    = REVIEW_DIR / "extremos_verificacion_log.json"

START, END = "2005-01-01", "2025-01-01"   # end es exclusivo en yfinance
VENTANA_VOL   = 20
UMBRAL_AJUSTE = 0.03
UMBRAL_DIF    = 0.05
UMBRAL_VOL    = 2.0
UMBRAL_DERIVA = 0.05


def sha256_fichero(ruta: Path) -> str:
    return hashlib.sha256(ruta.read_bytes()).hexdigest()


def verificar(eventos: pd.DataFrame, datos: dict) -> pd.DataFrame:
    """eventos: columnas Date (Timestamp), ticker, ret.
    datos: ticker -> DataFrame con indice de fechas y columnas Close, Adj Close, Volume.
    Funcion pura: no descarga ni escribe nada, para poder probarla."""
    filas = []
    for ev in eventos.itertuples():
        fila = {"Date": ev.Date, "ticker": ev.ticker, "ret": ev.ret,
                "ret_close": np.nan, "ret_adj_nuevo": np.nan, "dif_close": np.nan,
                "salto_ajuste": np.nan, "vol_dia": np.nan, "vol_mediana_20": np.nan,
                "vol_ratio": np.nan}
        flags = []
        s = datos.get(ev.ticker)
        i = -1 if s is None else s.index.get_indexer([ev.Date])[0]
        if i < 1:
            flags.append("SIN_FECHA")
        else:
            close, adj, vol = s["Close"], s["Adj Close"], s["Volume"]
            fila["ret_close"] = close.iloc[i] / close.iloc[i - 1] - 1
            fila["ret_adj_nuevo"] = adj.iloc[i] / adj.iloc[i - 1] - 1
            fila["dif_close"] = fila["ret_adj_nuevo"] - fila["ret_close"]
            rel = adj / close
            fila["salto_ajuste"] = rel.iloc[i] / rel.iloc[i - 1] - 1
            previo = vol.iloc[max(0, i - VENTANA_VOL):i]
            med = float(previo.median()) if len(previo) else np.nan
            fila["vol_dia"] = float(vol.iloc[i])
            fila["vol_mediana_20"] = med
            if np.isfinite(med) and med > 0:
                fila["vol_ratio"] = fila["vol_dia"] / med
            else:
                flags.append("SIN_VOL")
            if abs(fila["salto_ajuste"]) > UMBRAL_AJUSTE:
                flags.append("AJUSTE")
            if abs(fila["dif_close"]) > UMBRAL_DIF:
                flags.append("DIF_CLOSE")
            if np.isfinite(fila["vol_ratio"]) and fila["vol_ratio"] < UMBRAL_VOL:
                flags.append("POCO_VOL")
            if abs(fila["ret_adj_nuevo"] - ev.ret) > UMBRAL_DERIVA:
                flags.append("DERIVA")
        fila["flags"] = " ".join(flags)
        filas.append(fila)
    return pd.DataFrame(filas)


def descargar(tickers: list) -> dict:
    """Descarga Close, Adj Close y Volume. Un ticker que falla devuelve una columna
    entera de NaN sin lanzar error, asi que se detecta por eso y se reintenta una vez."""
    import yfinance as yf
    datos, pendientes = {}, list(tickers)
    for intento in (1, 2):
        if not pendientes:
            break
        print(f"Descargando {len(pendientes)} tickers (intento {intento})...")
        d = yf.download(pendientes, start=START, end=END, auto_adjust=False,
                        progress=False, group_by="ticker", threads=False)
        for t in list(pendientes):
            try:
                s = d[t][["Close", "Adj Close", "Volume"]].dropna(subset=["Adj Close"])
            except KeyError:
                continue
            if len(s):
                datos[t] = s
                pendientes.remove(t)
    if pendientes:
        sys.exit(f"No se pudo descargar: {pendientes}")
    return datos


def leer_eventos() -> pd.DataFrame:
    partes = []
    for nombre, ruta in LISTADOS:
        if not ruta.exists():
            sys.exit(f"Falta {ruta}. Ejecuta antes script_extremos.py")
        df = pd.read_csv(ruta, usecols=["Date", "ticker", "ret"], parse_dates=["Date"])
        df.insert(0, "listado", nombre)
        partes.append(df)
    return pd.concat(partes, ignore_index=True)


def main():
    eventos = leer_eventos()
    tickers = sorted(eventos["ticker"].unique())
    datos = descargar(tickers)

    res = verificar(eventos[["Date", "ticker", "ret"]], datos)
    res.insert(0, "listado", eventos["listado"].to_numpy())
    res = res.sort_values(["Date", "ticker"]).reset_index(drop=True)
    res.to_csv(SALIDA, index=False, float_format="%.6g", date_format="%Y-%m-%d")

    marcados = res[res["flags"] != ""]
    log = {
        "generado_utc": datetime.now(timezone.utc).isoformat(),
        "entradas_sha256": {r.name: sha256_fichero(r) for _, r in LISTADOS},
        "umbrales": {"ajuste": UMBRAL_AJUSTE, "dif_close": UMBRAL_DIF,
                     "vol_ratio_min": UMBRAL_VOL, "deriva": UMBRAL_DERIVA,
                     "ventana_vol": VENTANA_VOL},
        "n_eventos": int(len(res)),
        "n_marcados": int(len(marcados)),
        "marcas": {f: int(res["flags"].str.contains(f).sum())
                   for f in ("AJUSTE", "DIF_CLOSE", "POCO_VOL", "SIN_VOL", "SIN_FECHA", "DERIVA")},
        "vol_ratio": {"minimo": float(res["vol_ratio"].min()),
                      "mediana": float(res["vol_ratio"].median())},
        "versiones": {"pandas": pd.__version__},
    }
    LOG.write_text(json.dumps(log, indent=2, ensure_ascii=False))

    print("\n--- Verificacion tecnica de eventos ---")
    print(f"Eventos: {len(res)}   Marcados: {len(marcados)}")
    print("Marcas:", log["marcas"])
    print(f"vol_ratio: minimo {log['vol_ratio']['minimo']:.1f}   mediana {log['vol_ratio']['mediana']:.1f}")
    if len(marcados):
        cols = ["listado", "Date", "ticker", "ret", "ret_close", "salto_ajuste", "vol_ratio", "flags"]
        with pd.option_context("display.width", 200, "display.max_rows", 200):
            print("\nEventos marcados:")
            print(marcados[cols].assign(Date=marcados["Date"].dt.strftime("%Y-%m-%d")).round(3).to_string(index=False))
    print(f"\nEscrito en: {REVIEW_DIR}")


if __name__ == "__main__":
    main()
