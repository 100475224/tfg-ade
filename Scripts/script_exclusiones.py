"""
Paso 5: exclusion de tickers con datos defectuosos.

Lee la lista manual data/review/exclusiones.csv (ticker, motivo, fuente) y quita esas
columnas de data/clean/prices.csv. No toca ninguna otra celda: las columnas que se
quedan se copian tal cual, sin reformatear los numeros.

Tambien quita esos tickers de data/clean/coverage.csv (la tabla de cobertura por
ticker), para que la carpeta clean/ describa solo el universo final.

Es reejecutable. La primera vez congela el prices.csv y el coverage.csv originales en
data/raw/ (con el sufijo _antes_exclusiones) y a partir de ahi siempre lee de esas
copias, de modo que ejecutarlo dos veces da el mismo resultado.

Escribe:
  data/clean/prices.csv                      sin los tickers excluidos
  data/clean/coverage.csv                    sin los tickers excluidos (si existe)
  data/clean/exclusiones_log.json            informe para la metodologia
  data/raw/prices_antes_exclusiones.csv      original congelado (solo la primera vez)
  data/raw/coverage_antes_exclusiones.csv    idem para la cobertura

No toca benchmark.csv, riskfree.csv ni nada de data/raw/ salvo esas dos copias: no
dependen del universo o son el registro de la descarga original.
Despues de ejecutarlo hay que volver a lanzar script_extremos.py, porque cambia el
sha256 de prices.csv.
"""

import hashlib
import io
import json
import shutil
import sys
from datetime import datetime, timezone
from pathlib import Path

import pandas as pd

SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
DATA_DIR   = BASE_DIR / "data"
RAW_DIR    = DATA_DIR / "raw"
CLEAN_DIR  = DATA_DIR / "clean"
REVIEW_DIR = DATA_DIR / "review"

PRECIOS      = CLEAN_DIR / "prices.csv"
ORIGINAL     = RAW_DIR / "prices_antes_exclusiones.csv"
COBERTURA    = CLEAN_DIR / "coverage.csv"
COB_ORIGINAL = RAW_DIR / "coverage_antes_exclusiones.csv"
LISTA        = REVIEW_DIR / "exclusiones.csv"
LOG          = CLEAN_DIR / "exclusiones_log.json"
COLUMNAS     = ("ticker", "motivo", "fuente")
NO_EXCLUIBLE = {"Date", "SPY"}   # el calendario y el benchmark no se tocan


def sha256(contenido: bytes) -> str:
    return hashlib.sha256(contenido).hexdigest()


def leer_lista() -> pd.DataFrame:
    """Lee exclusiones.csv. Acepta coma o punto y coma y UTF-8 con o sin BOM."""
    if not LISTA.exists():
        sys.exit(f"Falta {LISTA}. Crea el fichero con las columnas {', '.join(COLUMNAS)}.")
    texto = LISTA.read_bytes().decode("utf-8-sig")
    df = pd.read_csv(io.StringIO(texto), sep=None, engine="python", dtype=str,
                     keep_default_na=False)
    df.columns = df.columns.str.strip()
    faltan = [c for c in COLUMNAS if c not in df.columns]
    if faltan:
        sys.exit(f"{LISTA.name} no tiene las columnas {faltan}. Columnas leidas: {list(df.columns)}")
    df = df.apply(lambda col: col.str.strip())
    df = df[~(df == "").all(axis=1)].reset_index(drop=True)   # filas vacias de Excel
    if df["ticker"].eq("").any():
        sys.exit(f"{LISTA.name} tiene filas sin ticker.")
    sin_fuente = df.loc[df["motivo"].eq("") | df["fuente"].eq(""), "ticker"].tolist()
    if sin_fuente:
        sys.exit(f"Cada exclusion necesita motivo y fuente. Les falta a: {sin_fuente}")
    duplicados = df.loc[df["ticker"].duplicated(), "ticker"].tolist()
    if duplicados:
        sys.exit(f"Tickers repetidos en {LISTA.name}: {duplicados}")
    prohibidos = sorted(set(df["ticker"]) & NO_EXCLUIBLE)
    if prohibidos:
        sys.exit(f"No se pueden excluir estas columnas: {prohibidos}")
    return df


def quitar_columnas(texto: str, excluir: set[str]) -> tuple[str, list[str], int]:
    """Quita columnas por nombre trabajando sobre el texto, para no reformatear nada.
    Devuelve (texto nuevo, tickers que quedan, numero de filas de datos)."""
    lineas = texto.splitlines()
    if not lineas:
        sys.exit("prices.csv esta vacio.")
    cabecera = lineas[0].split(",")
    if cabecera[0] != "Date":
        sys.exit(f"prices.csv no empieza por Date. Primera columna: {cabecera[0]!r}")
    ausentes = sorted(excluir - set(cabecera))
    if ausentes:
        sys.exit(f"Tickers de la lista que no estan en prices.csv (revisa errores de escritura): {ausentes}")
    quedan = [i for i, nombre in enumerate(cabecera) if nombre not in excluir]
    salida = []
    for n, linea in enumerate(lineas, start=1):
        campos = linea.split(",")
        if len(campos) != len(cabecera):
            sys.exit(f"prices.csv linea {n}: {len(campos)} campos y la cabecera {len(cabecera)}.")
        salida.append(",".join(campos[i] for i in quedan))
    tickers = [cabecera[i] for i in quedan][1:]
    return "\n".join(salida) + "\n", tickers, len(lineas) - 1


def filtrar_cobertura(excluir: set[str]) -> dict | None:
    """Quita los tickers excluidos de coverage.csv sin reformatear el resto.
    Devuelve un resumen para el informe, o None si no hay tabla de cobertura."""
    if not COBERTURA.exists() and not COB_ORIGINAL.exists():
        print("Aviso: no hay coverage.csv, no se filtra la cobertura.")
        return None
    if not COB_ORIGINAL.exists():
        shutil.copyfile(COBERTURA, COB_ORIGINAL)
        print(f"Cobertura original congelada en {COB_ORIGINAL}")
    texto = COB_ORIGINAL.read_bytes().decode("utf-8-sig")
    primera = texto.splitlines()[0] if texto else ""
    sep = ";" if primera.count(";") > primera.count(",") else ","
    df = pd.read_csv(io.StringIO(texto), sep=sep, dtype=str, keep_default_na=False)
    # La columna de tickers es la primera que contiene todos los excluidos.
    col = next((c for c in df.columns if excluir <= set(df[c].str.strip())), None)
    if col is None:
        print("Aviso: no encuentro en coverage.csv una columna con todos los tickers "
              "excluidos. Lo dejo sin tocar, revisalo a mano.")
        return None
    quedan = df[~df[col].str.strip().isin(excluir)]
    # La cabecera se copia literal: pandas renombraria una primera columna sin nombre.
    cuerpo = quedan.to_csv(index=False, header=False, sep=sep, lineterminator="\n")
    COBERTURA.write_bytes((primera + "\n" + cuerpo).encode("utf-8"))
    return {"columna_tickers": col, "filas_antes": len(df), "filas_despues": len(quedan)}


def main():
    RAW_DIR.mkdir(parents=True, exist_ok=True)
    lista = leer_lista()
    excluir = set(lista["ticker"])

    # --- 1. Original congelado: la primera vez se copia, despues se reutiliza ---
    if not ORIGINAL.exists():
        if not PRECIOS.exists():
            sys.exit(f"No existe {PRECIOS}.")
        shutil.copyfile(PRECIOS, ORIGINAL)
        print(f"Original congelado en {ORIGINAL}")
    else:
        print(f"Usando el original congelado: {ORIGINAL}")
    bytes_original = ORIGINAL.read_bytes()
    texto = bytes_original.decode("utf-8")
    n_antes = len(texto.splitlines()[0].split(",")) - 1

    # --- 2. Quitar columnas ----------------------------------------------------
    nuevo, tickers, n_filas = quitar_columnas(texto, excluir)
    bytes_nuevo = nuevo.encode("utf-8")
    PRECIOS.write_bytes(bytes_nuevo)
    cobertura = filtrar_cobertura(excluir)

    # --- 3. Informe -------------------------------------------------------------
    log = {
        "generado_utc": datetime.now(timezone.utc).isoformat(),
        "original": "data/raw/prices_antes_exclusiones.csv",
        "original_sha256": sha256(bytes_original),
        "prices_sha256": sha256(bytes_nuevo),
        "n_tickers_antes": n_antes,
        "n_tickers_despues": len(tickers),
        "n_filas": n_filas,
        "cobertura": cobertura,
        "excluidos": lista.to_dict(orient="records"),
        "politica": "se quita la columna entera; el resto del fichero no se modifica",
    }
    LOG.write_text(json.dumps(log, indent=2, ensure_ascii=False))

    print("\n--- Exclusiones ---")
    print(f"Tickers: {n_antes} -> {len(tickers)}   Filas de datos: {n_filas}")
    if cobertura:
        print(f"coverage.csv: {cobertura['filas_antes']} -> {cobertura['filas_despues']} filas")
    for fila in lista.itertuples():
        print(f"  {fila.ticker:6s} {fila.motivo}")
    print(f"\nEscrito en: {CLEAN_DIR}")
    print("Vuelve a ejecutar script_extremos.py: cambia el sha256 de prices.csv.")


if __name__ == "__main__":
    main()
