"""
Paso 5: revision de rentabilidades extremas (solo informe, no corrige nada).

Genera dos listados en data/review/ con el contexto necesario para decidir a mano
si cada movimiento es real o un error de datos:
  - extremos.csv: dias en que una accion se mueve mas de un +-40 % (fijado en el diseno).
  - extremos_split_fraccionario.csv: comprobacion secundaria. Dias bajo el umbral cuyo
    ratio P_dia / P_ant esta cerca de 2/3, la huella de un split 3:2 sin ajustar
    (-33,3 %). No cambia el umbral ni la politica de no corregir.
No escribe nada en data/clean/: el motor nunca lee esta salida.

Los veredictos se apuntan a mano en data/review/veredictos.csv, un fichero que este
script nunca escribe. Columnas: Date, ticker, veredicto (real o error), motivo, fuente.
Si existe, el script lo compara con los eventos actuales y avisa de lo que falta.
"""

import hashlib
import io
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

# --- Rutas relativas al propio script, como en el resto del pipeline -------
SCRIPT_DIR = Path(__file__).resolve().parent
BASE_DIR   = SCRIPT_DIR.parent
DATA_DIR   = BASE_DIR / "data"
CLEAN_DIR  = DATA_DIR / "clean"
REVIEW_DIR = DATA_DIR / "review"   # fuera de clean/: no es entrada del motor

# --- Parametros ------------------------------------------------------------
BENCHMARK  = "SPY"
UMBRAL     = 0.40   # se marca si |ret| > UMBRAL (comparacion estricta, fijado en el diseno)
TOL_VUELTA = 0.05   # salto y vuelta si |P_sig / P_ant - 1| < TOL_VUELTA
TOL_SPLIT  = 0.02   # distancia RELATIVA de P_dia / P_ant a un ratio de split

# Lista explicita de ratios de split, una por sentido, solo con los que se dan de
# verdad en el universo. La etiqueta solo sirve para priorizar la revision: la
# deteccion depende unicamente del umbral, asi que un ratio que no este aqui
# sigue saliendo en extremos.csv, solo que sin etiqueta. Con todos los enteros
# de 2 a 20 las bandas de +-2 % cubririan mas de la mitad del rango alto y la
# etiqueta dejaria de distinguir nada.
#
# Splits directos k:1 sin ajustar (el precio cae a 1/k). Casos reales del universo.
# Los marcados con (*) estan pendientes de verificar en fuente primaria antes de
# citarlos en el TFG.
#   2: muy frecuentes | 3: Tesla 2022 (*) | 4: Apple 2020 (*) | 5: Tesla 2020 (*)
#   7: Apple 2014 (*) | 10: NVIDIA 2024 (*) | 20: Amazon y Alphabet 2022 (*)
#   50: Chipotle jun 2024 (*)
SPLITS_DIRECTOS = (2, 3, 4, 5, 7, 10, 20, 50)
# Splits inversos 1:k sin ajustar (el precio sube a k veces).
#   8: General Electric, 2 ago 2021 (8-K de la SEC)
#   10: Citigroup, 9 may 2011 (CNN, nota de la empresa)
#   20: AIG, 2009 (*)
SPLITS_INVERSOS = (8, 10, 20)
RATIOS_SPLIT = {**{f"1/{k}": 1 / k for k in SPLITS_DIRECTOS},
                **{str(k): float(k) for k in SPLITS_INVERSOS}}
# Comprobacion secundaria: ratios que quedan BAJO el umbral. Solo el 3:2 (-33,3 %).
# Otros fraccionarios (4:3 da -25 %, 5:4 da -20 %) darian demasiado ruido y quedan
# declarados como no cubiertos.
RATIOS_FRACCIONARIOS = {"2/3": 2 / 3}

VEREDICTOS_VALIDOS = {"real", "error"}
N_TOP = 10


def sha256_fichero(ruta: Path) -> str:
    return hashlib.sha256(ruta.read_bytes()).hexdigest()


def parsear_fechas(texto: pd.Series, origen: str) -> pd.Series:
    """Misma funcion que en script_riskfree.py: fechas YYYY-MM-DD estrictas."""
    try:
        fechas = pd.to_datetime(texto, format="%Y-%m-%d")
    except ValueError as e:
        sys.exit(f"Fecha con formato inesperado en {origen} (se espera YYYY-MM-DD): {str(e).splitlines()[0]}")
    if fechas.isna().any():   # una celda de fecha vacia pasa a NaT sin protestar
        sys.exit(f"{origen} tiene {int(fechas.isna().sum())} fechas vacias.")
    return fechas


def leer_csv_ancho(ruta: Path) -> pd.DataFrame:
    """Lee un CSV del contrato (Date + columnas numericas) con las mismas garantias
    que el resto del pipeline. Solo la celda vacia es sin-dato."""
    if not ruta.exists():
        sys.exit(f"No encuentro {ruta}. Ejecuta antes script_limpieza.py.")

    # keep_default_na=False: textos como "NA" o "null" NO pasan a NaN en silencio.
    # Si aparece texto en una columna de precios, esa columna deja de ser numerica.
    df = pd.read_csv(ruta, dtype={"Date": str}, keep_default_na=False, na_values=[""])
    if "Date" not in df.columns:
        sys.exit(f"{ruta.name} no tiene columna Date.")

    no_numericas = [c for c in df.columns
                    if c != "Date" and not pd.api.types.is_numeric_dtype(df[c])]
    if no_numericas:
        c = no_numericas[0]
        malos = df[c][pd.to_numeric(df[c], errors="coerce").isna() & df[c].notna()]
        sys.exit(f"{ruta.name}: {len(no_numericas)} columnas con texto no numerico. "
                 f"Ejemplo {c}: {list(malos.unique()[:5])}")

    fechas = parsear_fechas(df["Date"], ruta.name)
    if fechas.duplicated().any():
        sys.exit(f"{ruta.name} tiene fechas duplicadas.")
    if not fechas.is_monotonic_increasing:
        sys.exit(f"{ruta.name} no esta ordenado por fecha ascendente.")

    datos = df.drop(columns="Date").astype("float64")
    datos.index = pd.DatetimeIndex(fechas, name="Date")

    # Un precio <= 0 o infinito rompe el calculo del rendimiento: se para.
    valores = datos.to_numpy()
    malos = np.isinf(valores) | (valores <= 0)   # con NaN ambas dan False: los sin-dato no cuentan
    if malos.any():
        filas, cols = np.nonzero(malos)
        ejemplos = [f"{datos.columns[j]} {datos.index[i].date()}={valores[i, j]}"
                    for i, j in zip(filas[:5], cols[:5])]
        sys.exit(f"{ruta.name}: {int(malos.sum())} precios <= 0 o infinitos. Ejemplos: {ejemplos}")
    return datos


def etiqueta_ratio(ratio: float, ratios: dict) -> str:
    """Devuelve el ratio de split al que se parece P_dia / P_ant, o "" si ninguno."""
    for nombre, k in ratios.items():
        if abs(ratio / k - 1) < TOL_SPLIT:
            return nombre
    return ""


def a_json(x):
    """NaN no es JSON valido: se escribe como null."""
    return None if isinstance(x, float) and np.isnan(x) else x


def contar_huecos_interiores(P: np.ndarray, tickers) -> tuple[int, list[str]]:
    """Celdas vacias ENTRE el primer y el ultimo precio de cada ticker."""
    total, afectados = 0, []
    for j in range(P.shape[1]):
        con_dato = np.flatnonzero(~np.isnan(P[:, j]))
        if con_dato.size == 0:
            continue
        huecos = int(con_dato[-1] - con_dato[0] + 1 - con_dato.size)
        if huecos:
            total += huecos
            afectados.append(str(tickers[j]))
    return total, afectados


def tabla_eventos(fechas, tickers, P, R, ret_spy, marca, ratios, vecinos) -> pd.DataFrame:
    """Una fila por evento marcado, con el contexto para decidir a mano.
    `marca` es la mascara booleana (dias x tickers) de los eventos de ESTA tabla.
    `vecinos` es la mascara de TODOS los eventos (los dos listados), para que
    evento_vecino vea tambien al vecino que esta en el otro fichero."""
    n_dias = P.shape[0]
    i, j = np.nonzero(marca)     # i >= 1 siempre, porque la fila 0 no tiene rendimiento

    hay_sig = (i + 1) < n_dias               # el ultimo dia no tiene "siguiente"
    i_sig   = np.minimum(i + 1, n_dias - 1)  # indice seguro, se anula con hay_sig

    P_ant   = P[i - 1, j]
    P_dia   = P[i, j]
    P_sig   = np.where(hay_sig, P[i_sig, j], np.nan)
    ret_dia = R[i, j]
    ret_sig = np.where(hay_sig, R[i_sig, j], np.nan)
    vuelta  = P_sig / P_ant - 1
    etiqueta = np.array([etiqueta_ratio(r, ratios) for r in P_dia / P_ant], dtype=object)

    # Un dato erroneo de un dia genera DOS eventos seguidos (la ida y la vuelta).
    # Esta columna lo hace visible y evita contarlos como dos sucesos reales.
    vecino = vecinos[i - 1, j] | np.where(hay_sig, vecinos[i_sig, j], False)

    return pd.DataFrame({
        "Date":          fechas[i],
        "ticker":        tickers[j],
        "P_ant":         P_ant,
        "P_dia":         P_dia,
        "P_sig":         P_sig,
        "ret":           ret_dia,
        "ret_sig":       ret_sig,
        "vuelta":        vuelta,
        "flag_vuelta":   np.abs(vuelta) < TOL_VUELTA,   # NaN da False
        "ret_spy":       ret_spy[i],
        "cola_split":    etiqueta != "",
        "ratio_split":   etiqueta,
        "evento_vecino": vecino,
    }).sort_values(["Date", "ticker"], kind="stable").reset_index(drop=True)


def claves(tabla: pd.DataFrame) -> set:
    return set(zip(tabla["Date"].dt.strftime("%Y-%m-%d"), tabla["ticker"]))


def revisar_veredictos(claves_eventos: set) -> dict | None:
    """Compara veredictos.csv (apuntado a mano) con los eventos de esta ejecucion.
    Solo informa: nunca escribe en veredictos.csv."""
    ruta = REVIEW_DIR / "veredictos.csv"
    if not ruta.exists():
        return None
    # Excel en espanol guarda con BOM, separa con ";" y escribe fechas dd/mm/aaaa.
    # Se aceptan esas tres cosas de forma explicita, sin adivinar nada mas.
    try:
        texto = ruta.read_text(encoding="utf-8-sig")
    except UnicodeDecodeError:
        sys.exit(f"{ruta.name} no esta en UTF-8. En Excel, guardalo como 'CSV UTF-8'.")
    if not texto.strip():
        sys.exit(f"{ruta.name} esta vacio.")
    cabecera = texto.splitlines()[0]
    sep = ";" if ";" in cabecera and "," not in cabecera else ","
    v = pd.read_csv(io.StringIO(texto), sep=sep, dtype=str, keep_default_na=False)
    v.columns = v.columns.str.strip()
    faltan = {"Date", "ticker", "veredicto"} - set(v.columns)
    if faltan:
        sys.exit(f"{ruta.name} no tiene las columnas {sorted(faltan)}. Columnas leidas: {list(v.columns)}")

    # Excel suele dejar filas vacias al final (";;;;"). Se descartan las que no
    # tienen nada en ningun campo, para que no se lean como fechas invalidas.
    v = v.apply(lambda col: col.str.strip())
    v = v[~(v == "").all(axis=1)].reset_index(drop=True)

    # Fecha: YYYY-MM-DD o dd/mm/aaaa (Excel en espanol). Nunca mm/dd, que seria ambiguo.
    texto_fecha = v["Date"].str.strip()
    fechas = pd.to_datetime(texto_fecha, format="%Y-%m-%d", errors="coerce")
    fechas = fechas.fillna(pd.to_datetime(texto_fecha, format="%d/%m/%Y", errors="coerce"))
    if fechas.isna().any():
        malas = list(texto_fecha[fechas.isna()].unique()[:5])
        sys.exit(f"{ruta.name}: fechas no reconocidas {malas}. Usa YYYY-MM-DD o dd/mm/aaaa.")
    v["Date"] = fechas.dt.strftime("%Y-%m-%d")
    v["ticker"] = v["ticker"].str.strip()
    v["veredicto"] = v["veredicto"].str.strip().str.lower()

    claves_v = list(zip(v["Date"], v["ticker"]))
    if len(set(claves_v)) != len(claves_v):
        sys.exit(f"{ruta.name} tiene filas duplicadas para el mismo Date y ticker.")

    # Un evento solo esta revisado si su veredicto es valido. Una fila con el
    # veredicto vacio o mal escrito sigue contando como pendiente.
    validos = v["veredicto"].isin(VEREDICTOS_VALIDOS)
    claves_validas = set(zip(v.loc[validos, "Date"], v.loc[validos, "ticker"]))
    pendientes = sorted(claves_eventos - claves_validas)
    return {
        "n_veredictos": int(validos.sum()),
        "n_pendientes": int(len(pendientes)),
        "n_huerfanos": int(len(set(claves_v) - claves_eventos)),   # ya no son eventos: cambiaron los datos
        "n_veredicto_invalido": int((~validos).sum()),
        "pendientes_ejemplos": [f"{d} {t}" for d, t in pendientes[:5]],
    }


def main():
    REVIEW_DIR.mkdir(parents=True, exist_ok=True)
    ruta_precios = CLEAN_DIR / "prices.csv"
    ruta_bench   = CLEAN_DIR / "benchmark.csv"

    # --- 1. Lectura y comprobaciones ---------------------------------------
    precios = leer_csv_ancho(ruta_precios)
    bench   = leer_csv_ancho(ruta_bench)
    if BENCHMARK not in bench.columns:
        sys.exit(f"benchmark.csv no tiene columna {BENCHMARK}.")
    if not precios.index.equals(bench.index):
        sys.exit(f"Las fechas de prices.csv ({len(precios)}) y benchmark.csv "
                 f"({len(bench)}) no coinciden. Regenera ambos con script_limpieza.py.")

    # --- 2. Rendimientos diarios sin rellenar ------------------------------
    # Explicito y sin depender de la version de pandas (pct_change ha cambiado
    # su forma de tratar los NaN). Si falta P_t o P_{t-1}, sale NaN.
    ret = precios / precios.shift(1) - 1
    ret_spy = (bench[BENCHMARK] / bench[BENCHMARK].shift(1) - 1).to_numpy()

    P = precios.to_numpy()
    R = ret.to_numpy()
    n_dias = len(P)
    fechas  = precios.index
    tickers = precios.columns.to_numpy()

    n_huecos, tickers_con_huecos = contar_huecos_interiores(P, tickers)

    # --- 3. Deteccion principal (umbral del diseno) ------------------------
    marca = np.abs(R) > UMBRAL   # NaN > UMBRAL da False: los huecos nunca se marcan

    # --- 4. Comprobacion secundaria: split fraccionario bajo el umbral ------
    # Un split sin ajustar es un salto que NO revierte, igual que una caida real,
    # asi que solo la cercania del ratio lo delata. Hay que mirar si hubo split.
    ratio_dia = 1 + R            # = P_dia / P_ant
    banda = np.zeros_like(marca)
    with np.errstate(invalid="ignore"):
        for k in RATIOS_FRACCIONARIOS.values():
            banda |= np.abs(ratio_dia / k - 1) < TOL_SPLIT
    banda &= ~marca              # los que superan el umbral ya estan en extremos.csv
    todos = marca | banda
    eventos     = tabla_eventos(fechas, tickers, P, R, ret_spy, marca, RATIOS_SPLIT, todos)
    secundarios = tabla_eventos(fechas, tickers, P, R, ret_spy, banda, RATIOS_FRACCIONARIOS, todos)

    # --- 5. Exportar ------------------------------------------------------
    # Sin float_format: precision completa, sin redondear de mas.
    eventos.to_csv(REVIEW_DIR / "extremos.csv", index=False,
                   date_format="%Y-%m-%d", na_rep="")
    secundarios.to_csv(REVIEW_DIR / "extremos_split_fraccionario.csv", index=False,
                       date_format="%Y-%m-%d", na_rep="")

    veredictos = revisar_veredictos(claves(eventos) | claves(secundarios))

    prioritarios = eventos[eventos["flag_vuelta"] | eventos["cola_split"] | eventos["evento_vecino"]]
    anios = range(precios.index.min().year, precios.index.max().year + 1)
    por_anio = eventos["Date"].dt.year.value_counts()
    top = eventos.reindex(eventos["ret"].abs().sort_values(ascending=False).index).head(N_TOP)

    log = {
        "generado_utc": datetime.now(timezone.utc).isoformat(),
        "entradas": {
            "prices_csv_sha256":    sha256_fichero(ruta_precios),
            "benchmark_csv_sha256": sha256_fichero(ruta_bench),
        },
        "parametros": {
            "umbral": UMBRAL,
            "tol_vuelta": TOL_VUELTA,
            "tol_split_relativa": TOL_SPLIT,
            "ratios_split": list(RATIOS_SPLIT),
            "ratios_fraccionarios": list(RATIOS_FRACCIONARIOS),
        },
        "calendario": {
            "primera_fecha": str(precios.index.min().date()),
            "ultima_fecha":  str(precios.index.max().date()),
            "n_dias_trading": int(n_dias),
            "n_tickers": int(precios.shape[1]),
        },
        "n_rendimientos_calculados": int(np.isfinite(R).sum()),
        "n_huecos_interiores": n_huecos,
        "n_tickers_con_huecos_interiores": len(tickers_con_huecos),
        "tickers_con_huecos_interiores": tickers_con_huecos[:20],   # solo los 20 primeros
        "n_eventos": int(len(eventos)),
        "n_tickers_afectados": int(eventos["ticker"].nunique()),
        "n_flag_vuelta": int(eventos["flag_vuelta"].sum()),
        "n_cola_split": int(eventos["cola_split"].sum()),
        "n_con_evento_vecino": int(eventos["evento_vecino"].sum()),
        "n_split_fraccionario": int(len(secundarios)),
        "eventos_por_anio": {str(a): int(por_anio.get(a, 0)) for a in anios},
        "top_eventos": [
            {"fecha": str(f.Date.date()), "ticker": f.ticker,
             "ret": a_json(float(f.ret)), "vuelta": a_json(float(f.vuelta)),
             "ret_spy": a_json(float(f.ret_spy)),
             "flag_vuelta": bool(f.flag_vuelta), "ratio_split": f.ratio_split}
            for f in top.itertuples()
        ],
        "veredictos": veredictos,
        "politica": "solo informe; no modifica prices.csv; veredicto manual caso a caso en veredictos.csv",
    }
    (REVIEW_DIR / "extremos_log.json").write_text(json.dumps(log, indent=2, ensure_ascii=False))

    # --- 6. Resumen en consola -------------------------------------------
    print("--- Rentabilidades extremas ---")
    print(f"Calendario: {n_dias} dias, {precios.shape[1]} tickers")
    print(f"Rendimientos calculados: {log['n_rendimientos_calculados']:,}")
    print(f"Eventos |ret| > {UMBRAL:.0%}: {len(eventos)} en "
          f"{log['n_tickers_afectados']} tickers")
    por_anio_txt = ", ".join(f"{a}: {c}" for a, c in log["eventos_por_anio"].items() if c)
    print(f"Por ano: {por_anio_txt or 'ninguno'}")
    print(f"Con evento vecino (posible ida y vuelta o caida de varios dias): "
          f"{log['n_con_evento_vecino']}")
    print(f"Comprobacion secundaria (ratio cerca de 2/3, posible split 3:2 sin ajustar): "
          f"{len(secundarios)} casos")

    if n_huecos:
        print(f"\nAVISO: {n_huecos} huecos interiores en {len(tickers_con_huecos)} tickers "
              f"({tickers_con_huecos[:5]}). Los movimientos a traves de un hueco NO se examinan.")

    if not prioritarios.empty:
        print(f"\nAVISO: {len(prioritarios)} eventos con flag_vuelta, cola_split o evento_vecino. "
              "Mira estos primero:")
        cols = ["Date", "ticker", "ret", "ret_sig", "vuelta", "ratio_split", "ret_spy"]
        print(prioritarios[cols].to_string(index=False, float_format=lambda x: f"{x:.4f}"))

    if not top.empty:
        print(f"\nTop {len(top)} por |ret|:")
        cols = ["Date", "ticker", "ret", "vuelta", "ret_spy"]
        print(top[cols].to_string(index=False, float_format=lambda x: f"{x:.4f}"))

    if veredictos is None:
        print("\nNo hay veredictos.csv todavia. Apunta ahi tus veredictos "
              "(Date, ticker, veredicto, motivo, fuente), no en extremos.csv.")
    else:
        print(f"\nVeredictos: {veredictos['n_veredictos']} apuntados, "
              f"{veredictos['n_pendientes']} eventos pendientes, "
              f"{veredictos['n_huerfanos']} veredictos que ya no corresponden a ningun evento, "
              f"{veredictos['n_veredicto_invalido']} con veredicto distinto de real o error.")
        if veredictos["n_huerfanos"]:
            print("AVISO: hay veredictos huerfanos. Si no los has borrado tu, los datos de "
                  "entrada han cambiado desde la revision (compara el sha256 del log).")
    print(f"\nEscrito en: {REVIEW_DIR}")


if __name__ == "__main__":
    main()
