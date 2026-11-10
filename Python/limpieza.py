"""
Paso 1: universo del S&P 500 (componentes actuales).
Snapshot de la composicion: 2026-10-06  (ancla del survivorship bias).
"""

import io
import pandas as pd
import requests

URL = "https://en.wikipedia.org/wiki/List_of_S%26P_500_companies"
SALIDA = "sp500_universe.csv"

# Wikipedia a veces devuelve 403 al user-agent por defecto de pandas, asi que
# bajamos el HTML con un User-Agent de navegador y se lo pasamos a read_html.
headers = {"User-Agent": "Mozilla/5.0"}
html = requests.get(URL, headers=headers, timeout=30).text

# read_html devuelve una lista de tablas. La primera es la de componentes actuales.
df = pd.read_html(io.StringIO(html))[0]

# Los nombres de columna de Wikipedia varian con el tiempo (la fecha ha sido
# "Date added" y "Date first added"), asi que los elegimos de forma flexible.
def primera_que_exista(candidatas):
    return next((c for c in candidatas if c in df.columns), None)

col_symbol   = primera_que_exista(["Symbol"])
col_security = primera_que_exista(["Security"])
col_sector   = primera_que_exista(["GICS Sector"])
col_subind   = primera_que_exista(["GICS Sub-Industry", "GICS Sub Industry"])
col_date     = primera_que_exista(["Date added", "Date first added"])

universo = pd.DataFrame({
    "symbol":            df[col_symbol],
    "security":          df[col_security],
    "gics_sector":       df[col_sector],
    "gics_sub_industry": df[col_subind] if col_subind else None,
    "date_added":        df[col_date] if col_date else None,
})

# Normalizacion critica: Yahoo usa guion donde Wikipedia usa punto.
# BRK.B -> BRK-B, BF.B -> BF-B. regex=False para reemplazar el punto literal,
# si no, "." en regex es "cualquier caracter" y rompe todos los simbolos.
universo["symbol"] = universo["symbol"].str.strip().str.replace(".", "-", regex=False)

universo.to_csv(SALIDA, index=False)

# Comprobacion rapida en pantalla.
print(f"Tickers: {len(universo)}")
print("Sectores:", sorted(universo["gics_sector"].dropna().unique()))
print("Spot-check (deben aparecer BRK-B y BF-B):")
print(universo[universo["symbol"].isin(["BRK-B", "BF-B"])])