"""
Paso 4: tipo libre de riesgo (DTB3 de FRED).
Descarga una sola vez la serie diaria del T-Bill a 3 meses (mercado secundario,
base de descuento bancario, % anual), congela el crudo con su fecha de descarga
y lo alinea al calendario de SPY. No rellena ningun hueco: los dias de trading
en que FRED no publica quedan como celda vacia, igual que en prices.csv.

Uso:
    python script_riskfree.py                 # usa el crudo congelado si existe
    python script_riskfree.py --redescargar   # fuerza una descarga nueva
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
import requests


def parsear_fechas(texto: pd.Series, origen: str) -> pd.Series:
    """Fechas YYYY-MM-DD estrictas. Si hay otro formato, sale con mensaje claro."""
    try:
        return pd.to_datetime(texto, format="%Y-%m-%d")
    except ValueError as e:
        sys.exit(f"Fecha con formato inesperado en {origen} (se espera YYYY-MM-DD): {str(e).splitlines()[0]}")

# --- Rutas relativas al propio script, como en el resto del pipeline -------
SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
DATA_DIR   = BASE_DIR / "data"
RAW_DIR    = DATA_DIR / "raw"
CLEAN_DIR  = DATA_DIR / "clean"

RAW_CSV      = RAW_DIR / "dtb3_raw.csv"
RAW_MANIFEST = RAW_DIR / "riskfree_manifest.json"   # no pisa el manifest.json de precios

# --- Parametros ------------------------------------------------------------
SERIE = "DTB3"
START = "2005-01-01"
END   = "2024-12-31"   # en FRED coed es INCLUSIVO (al reves que el end de yfinance)
URL   = "https://fred.stlouisfed.org/graph/fredgraph.csv"
RANGO_PLAUSIBLE = (-1.0, 20.0)   # % anual. Fuera de aqui se avisa, no se toca


def sha256(contenido: bytes) -> str:
    return hashlib.sha256(contenido).hexdigest()


def descargar() -> tuple[bytes, str]:
    """Baja el CSV de FRED y lo valida antes de guardarlo. Devuelve (bytes, url)."""
    params  = {"id": SERIE, "cosd": START, "coed": END}
    headers = None  # FRED cuelga las peticiones con User-Agent propio
    respuesta, ultimo_error = None, None
    for intento in (1, 2):   # reintento unico, como en la descarga de precios
        try:
            respuesta = requests.get(URL, params=params, headers=headers, timeout=30)
            respuesta.raise_for_status()
            break
        except requests.RequestException as e:
            ultimo_error, respuesta = e, None
            print(f"  Intento {intento} fallido: {e}")
    if respuesta is None:
        sys.exit(f"No se pudo descargar {SERIE} de FRED: {ultimo_error}")

    contenido = respuesta.content
    # FRED puede responder 200 con una pagina HTML (error, mantenimiento).
    # Se comprueba que la cabecera sea la de un CSV de la serie pedida.
    if not contenido.strip():
        sys.exit("FRED ha devuelto una respuesta vacia.")
    cabecera = contenido.lstrip().splitlines()[0]
    if cabecera.startswith(b"<") or SERIE.encode() not in cabecera:
        sys.exit(f"La respuesta no parece un CSV de {SERIE}. Cabecera: {cabecera[:80]!r}")

    return contenido, respuesta.url


def cargar_congelado() -> bytes:
    """Lee el crudo congelado y comprueba que no ha cambiado desde la descarga."""
    contenido = RAW_CSV.read_bytes()
    if RAW_MANIFEST.exists():
        esperado = json.loads(RAW_MANIFEST.read_text())["sha256"]
        if sha256(contenido) != esperado:
            sys.exit(f"{RAW_CSV.name} no coincide con el sha256 del manifiesto. "
                     "Alguien lo ha modificado: revisalo o usa --redescargar.")
    else:
        print(f"Aviso: no hay {RAW_MANIFEST.name}, no se puede verificar el crudo.")
    return contenido


def parsear(contenido: bytes) -> pd.Series:
    """Convierte el CSV de FRED en una Serie float indexada por fecha (NaN = sin dato)."""
    df = pd.read_csv(io.BytesIO(contenido), dtype=str, keep_default_na=False)
    if SERIE not in df.columns:
        sys.exit(f"El CSV no tiene columna {SERIE}. Columnas: {list(df.columns)}")

    # La columna de fecha se ha llamado "DATE" y "observation_date" segun la epoca.
    col_fecha = df.columns[0]
    fechas = parsear_fechas(df[col_fecha], RAW_CSV.name)

    # Sin-dato: FRED ha usado "." y tambien celda vacia. Ambos pasan a NaN.
    # Cualquier otro texto no numerico debe romper, no convertirse en NaN en silencio.
    texto = df[SERIE].str.strip()
    es_hueco = texto.isin([".", ""])
    numerico = pd.to_numeric(texto.where(~es_hueco), errors="coerce")
    basura = texto[numerico.isna() & ~es_hueco]
    if not basura.empty:
        sys.exit(f"Valores no numericos inesperados en {SERIE}: {list(basura.unique()[:10])}")

    serie = pd.Series(numerico.to_numpy(dtype="float64", na_value=np.nan),
                      index=pd.DatetimeIndex(fechas, name="Date"), name=SERIE)
    if serie.index.has_duplicates:
        sys.exit("Fechas duplicadas en el CSV de FRED.")
    serie = serie.sort_index()
    return serie.loc[START:END]   # filtro local por si FRED ignora cosd/coed


def leer_calendario() -> pd.DatetimeIndex:
    """Calendario de trading = fechas de benchmark.csv (las mismas de prices.csv)."""
    ruta = CLEAN_DIR / "benchmark.csv"
    if not ruta.exists():
        sys.exit("No encuentro data/clean/benchmark.csv. Ejecuta antes script_limpieza.py.")
    fechas = parsear_fechas(pd.read_csv(ruta, usecols=["Date"])["Date"], ruta.name)
    calendario = pd.DatetimeIndex(fechas, name="Date")

    # Comprobacion cruzada con el log de limpieza: deben ser los mismos dias.
    log_limpieza = CLEAN_DIR / "cleaning_log.json"
    if log_limpieza.exists():
        n_esperado = json.loads(log_limpieza.read_text())["calendario"]["n_dias_trading"]
        if len(calendario) != n_esperado:
            sys.exit(f"benchmark.csv tiene {len(calendario)} dias y cleaning_log.json "
                     f"dice {n_esperado}. Los ficheros limpios no son coherentes.")
    else:
        print("Aviso: no hay cleaning_log.json, no se puede verificar el numero de dias.")
    return calendario


def racha_maxima(mask: pd.Series) -> int:
    """Longitud del tramo mas largo de dias consecutivos sin dato."""
    if not mask.any():
        return 0
    return int(mask.astype(int).groupby((~mask).cumsum()).sum().max())


def main():
    parser = argparse.ArgumentParser(description="Tipo libre de riesgo DTB3 alineado a SPY.")
    parser.add_argument("--redescargar", action="store_true",
                        help="ignora el crudo congelado y descarga de nuevo de FRED")
    args = parser.parse_args()

    RAW_DIR.mkdir(parents=True, exist_ok=True)
    CLEAN_DIR.mkdir(parents=True, exist_ok=True)

    # --- 1. Crudo: congelado si existe, descarga si no --------------------
    if RAW_CSV.exists() and not args.redescargar:
        print(f"Usando crudo congelado: {RAW_CSV}")
        contenido = cargar_congelado()
        serie = parsear(contenido)
    else:
        print(f"Descargando {SERIE} de FRED ({START} a {END})...")
        contenido, url_final = descargar()
        serie = parsear(contenido)   # se valida ANTES de escribir nada en disco
        RAW_CSV.write_bytes(contenido)
        manifest = {
            "descargado_utc": datetime.now(timezone.utc).isoformat(),
            "fuente": "FRED, Federal Reserve Bank of St. Louis",
            "serie": SERIE,
            "descripcion": "3-Month Treasury Bill Secondary Market Rate, Discount Basis",
            "unidades": "% anual, base de descuento bancario, sin ajuste estacional",
            "url": url_final,
            "periodo": {"start": START, "end_inclusivo": END},
            "sha256": sha256(contenido),
            "n_bytes": len(contenido),
            "versiones": {
                "python": sys.version.split()[0],
                "pandas": pd.__version__,
                "requests": requests.__version__,
            },
            "rango_real": {
                "primera_fecha": str(serie.index.min().date()),
                "ultima_fecha": str(serie.index.max().date()),
                "n_filas": int(len(serie)),
                "n_sin_dato_en_origen": int(serie.isna().sum()),
            },
        }
        RAW_MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False))
        print(f"Crudo congelado en {RAW_CSV}")

    # --- 2. Alineacion al calendario de SPY ------------------------------
    calendario = leer_calendario()
    alineada = serie.reindex(calendario)
    sin_dato = alineada.isna()

    # Dias en que FRED publica pero la bolsa cerro: se pierden al alinear.
    fuera_calendario = serie.dropna().index.difference(calendario)

    validos = alineada.dropna()
    fuera_rango = validos[(validos < RANGO_PLAUSIBLE[0]) | (validos > RANGO_PLAUSIBLE[1])]

    # --- 3. Exportar ------------------------------------------------------
    # Sin float_format: se escribe el valor numerico de FRED con su representacion
    # mas corta (2.00 sale como 2.0). Es el mismo numero, solo cambia el texto. Celda vacia para el sin-dato, mismo contrato que prices.csv.
    alineada.to_frame(name=SERIE).to_csv(
        CLEAN_DIR / "riskfree.csv", index_label="Date",
        date_format="%Y-%m-%d", na_rep="")

    log = {
        "generado_utc": datetime.now(timezone.utc).isoformat(),
        "crudo_fuente": "data/raw/dtb3_raw.csv",
        "crudo_sha256": sha256(contenido),
        "serie": SERIE,
        "unidades": "% anual, base de descuento bancario, tal como publica FRED",
        "calendario": {
            "primera_fecha": str(calendario.min().date()),
            "ultima_fecha": str(calendario.max().date()),
            "n_dias_trading": int(len(calendario)),
        },
        "dias_con_dato": int((~sin_dato).sum()),
        "dias_sin_dato": int(sin_dato.sum()),
        "racha_maxima_sin_dato": racha_maxima(sin_dato),
        "primer_dia_sin_dato": bool(sin_dato.iloc[0]),   # si True, no hay valor previo
        "fechas_sin_dato": [str(d.date()) for d in calendario[sin_dato.to_numpy()]],
        "fechas_fred_fuera_calendario": [str(d.date()) for d in fuera_calendario],
        "estadisticos": {
            "min": float(validos.min()),
            "max": float(validos.max()),
            "media": round(float(validos.mean()), 4),
        },
        "valores_fuera_rango_plausible": {str(d.date()): float(v) for d, v in fuera_rango.items()},
        "politica_huecos": "sin relleno; sin-dato = celda vacia; decide el motor",
    }
    (CLEAN_DIR / "riskfree_log.json").write_text(json.dumps(log, indent=2, ensure_ascii=False))

    # --- 4. Resumen en consola -------------------------------------------
    print("\n--- Risk free ---")
    print(f"Dias de trading: {len(calendario)} "
          f"({log['calendario']['primera_fecha']} a {log['calendario']['ultima_fecha']})")
    print(f"Con dato: {log['dias_con_dato']}   Sin dato: {log['dias_sin_dato']}   "
          f"Racha maxima sin dato: {log['racha_maxima_sin_dato']} dias")
    print(f"Dias FRED fuera del calendario (descartados): {len(fuera_calendario)}")
    print(f"Rango: {log['estadisticos']['min']} a {log['estadisticos']['max']} "
          f"(media {log['estadisticos']['media']})")
    if log["primer_dia_sin_dato"]:
        print("AVISO: el primer dia del calendario no tiene dato. El motor no tendra "
              "valor previo que arrastrar.")
    if not fuera_rango.empty:
        print(f"AVISO: {len(fuera_rango)} valores fuera de {RANGO_PLAUSIBLE}. "
              "Revisalos en riskfree_log.json.")
    print(f"\nEscrito en: {CLEAN_DIR}")


if __name__ == "__main__":
    main()
