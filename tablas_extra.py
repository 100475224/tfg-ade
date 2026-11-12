"""Tablas adicionales del TFG a partir de los datos y resultados oficiales.
A. Acciones excluidas por datos defectuosos, con el problema y la fuente.
B. Robustez a la fecha de los datos: replica (descarga del 10-11-2026) frente al TFG.
C. Universo por sector GICS.
Salida en resultados/oficial/informe/tablas_extra/ (separador ";", coma decimal, UTF-8 con BOM).
"""
from pathlib import Path
import pandas as pd

OUT = Path("resultados/oficial/informe/tablas_extra")
OUT.mkdir(parents=True, exist_ok=True)
SECTOR = {"Communication Services": "Servicios de comunicación", "Consumer Discretionary": "Consumo discrecional",
          "Consumer Staples": "Consumo básico", "Energy": "Energía", "Financials": "Finanzas",
          "Health Care": "Salud", "Industrials": "Industria", "Information Technology": "Tecnologías de la información",
          "Materials": "Materiales", "Real Estate": "Inmobiliario", "Utilities": "Suministros públicos"}

def num(x, d=2, pct=False):
    return f"{x * 100:.{d}f} %".replace(".", ",") if pct else f"{x:.{d}f}".replace(".", ",")

def save(df, name, nota):
    df.to_csv(OUT / name, sep=";", index=False, encoding="utf-8-sig")
    print(f"\n=== {name} ===\n{df.to_string(index=False)}\n{nota}")

uni = pd.read_csv("congelado/sp500_universe_2026-10-06.csv").set_index("symbol")

# A. Exclusiones
PROBLEMA = {
    "TKO": "Ticker reciclado: la serie anterior a su salida a bolsa (septiembre de 2023) es de otro valor",
    "SW": "Ticker reciclado: serie sin volumen ni variación de precio antes de su salida a bolsa (julio de 2024)",
    "FERG": "Serie ilíquida anterior a su cotización en la NYSE (marzo de 2021)",
    "AMCR": "Serie ilíquida anterior a su cotización en la NYSE (junio de 2019)",
    "DHR": "Doble ajuste de la escisión de Fortive (julio de 2016), que deflacta un 36 % el histórico anterior",
    "EXPE": "Ajuste incompleto de la escisión de TripAdvisor (diciembre de 2011): caída del 33,6 % sin pérdida económica",
    "JCI": "Factor de split falso que deforma el histórico anterior a julio de 2007",
}
exc = pd.read_csv("data/review/exclusiones.csv").set_index("ticker")
A = pd.DataFrame([{"Ticker": t, "Empresa": uni.loc[t, "security"], "Sector": SECTOR[uni.loc[t, "gics_sector"]],
                   "Problema detectado": PROBLEMA[t], "Fuente": exc.loc[t, "fuente"]} for t in PROBLEMA])
save(A, "tA_exclusiones.csv", "Fuente: elaboración propia con datos de Yahoo Finance y las fuentes indicadas.")

# B. Robustez a la fecha de los datos
def full(path):
    m = pd.read_csv(path)
    m = m[m.scenario == "main"]
    out = {}
    for arm, cost in [("Control", 10), ("Momentum", 10), ("SPY", 0), ("Crossover", 10)]:
        q = m[(m.arm == arm) & (m.cost_bp == cost)]
        out[arm] = q[q.n == q.n.max()].iloc[0]
    return out
tfg, rep = full("resultados/oficial/metrics.csv"), full("resultados/replica/metrics.csv")
NOMBRE = {"Control": "Control equiponderada", "Momentum": "Momentum", "SPY": "SPY", "Crossover": "Cruce de medias"}
rows = []
for arm in NOMBRE:
    a, b = tfg[arm], rep[arm]
    spy = arm == "SPY"
    rows.append({"Cartera": NOMBRE[arm],
                 "Rentabilidad anual TFG": num(a.cagr, pct=True), "Rentabilidad anual réplica": num(b.cagr, pct=True),
                 "Sharpe TFG": num(a.sharpe), "Sharpe réplica": num(b.sharpe),
                 "Alfa (t) TFG": "n.a." if spy else f"{num(a.alpha, pct=True)} ({num(a.alpha_t)})",
                 "Alfa (t) réplica": "n.a." if spy else f"{num(b.alpha, pct=True)} ({num(b.alpha_t)})",
                 "Pérdida máxima TFG": num(a.max_drawdown, pct=True), "Pérdida máxima réplica": num(b.max_drawdown, pct=True)})
save(pd.DataFrame(rows), "tB_robustez_fecha_datos.csv",
     "Escenario principal, 2008-2024, 10 pb por lado (SPY sin coste). TFG: lista del 6-10-2026 y descarga del 13-10-2026, 492 acciones. "
     "Réplica: lista y descarga del 10-11-2026, 491 acciones. Fuente: elaboración propia con datos de Yahoo Finance, Wikipedia y FRED.")

# C. Universo por sector
tick = pd.read_csv("data/clean/prices.csv", nrows=0).columns.drop("Date")
cov = pd.read_csv("data/clean/coverage.csv").set_index("symbol")
d = pd.DataFrame({"sector": [SECTOR[uni.loc[t, "gics_sector"]] for t in tick],
                  "desde_2005": [cov.loc[t, "first_date"] == "2005-01-03" for t in tick]})
g = d.groupby("sector").agg(n=("sector", "size"), desde_2005=("desde_2005", "sum")).sort_values("n", ascending=False)
C = pd.DataFrame({"Sector GICS": g.index, "Acciones": g.n.values, "Peso en el universo": [num(x, 1, True) for x in g.n / g.n.sum()],
                  "Cotizan desde enero de 2005": g.desde_2005.values})
C.loc[len(C)] = ["Total", g.n.sum(), "100,0 %", g.desde_2005.sum()]
save(C, "tC_universo_por_sector.csv", "Fuente: elaboración propia con datos de Wikipedia (lista del S&P 500 a 6-10-2026) y Yahoo Finance.")

# D. Verificacion independiente del motor (salidas de verificacion/check_*.py sobre los datos oficiales)
import re

V = Path("resultados/oficial/verificacion")
SUP = str.maketrans("-0123456789", "⁻⁰¹²³⁴⁵⁶⁷⁸⁹")

def secciones(nombre):
    partes = re.split(r"^=== (.+?) ===$", (V / nombre).read_text(), flags=re.M)
    return {partes[i]: partes[i + 1] for i in range(1, len(partes), 2)}

def bloque(secs, inicio):
    return next(v for k, v in secs.items() if k.startswith(inicio))

def maxdif(txt):
    vals = [abs(float(x)) for x in re.findall(r"diferencia\s+(-?[\d.]+e[-+]?\d+)", txt)]
    vals += [float(x) for x in re.findall(r"diferencia diaria maxima[^0-9]*([\d.]+e[-+]?\d+)", txt)]
    mant, exp = f"{max(vals):.1e}".split("e")
    return f"{mant.replace('.', ',')} × 10{str(int(exp)).translate(SUP)}"

def elecciones(txt):
    return f"{17 - int(re.search(r'elecciones distintas: (\d+)', txt).group(1))} de 17"

s13, s4, s5 = secciones("check_1_3.txt"), secciones("check_4.txt"), secciones("check_5.txt")
sw = pd.read_csv("resultados/oficial/metrics.csv")
sw = sw[(sw.scenario == "sweep") & (sw.cost_bp == 10)]
sw = sw[sw.n == sw.n.max()]
ma = sw[sw.astype(str).apply(lambda c: c.str.contains("MA(10,100)", regex=False)).any(axis=1)].iloc[0]
filas = [
    ("SPY", "Rentabilidad diaria y medidas desde los precios", tfg["SPY"], maxdif(bloque(s13, "1.")), "n.a."),
    ("Cartera de control", "Elegibilidad, pesos, deriva, costes y liquidez", tfg["Control"], maxdif(bloque(s4, "4a")), "n.a."),
    ("Cruce de medias MA(10,100) fijo", "Señal de medias y parte fija por acción", ma, maxdif(bloque(s4, "4b")), "n.a."),
    ("Cruce de medias (walk-forward)", "Elección anual de parámetros y curva encadenada", tfg["Crossover"],
     maxdif(bloque(s5, "Crossover")), elecciones(bloque(s5, "Crossover"))),
    ("Momentum (walk-forward)", "Ranking, tercio superior, elección anual y curva", tfg["Momentum"],
     maxdif(bloque(s5, "Momentum")), elecciones(bloque(s5, "Momentum"))),
]
D = pd.DataFrame([{"Cartera reconstruida": a, "Qué se comprueba": b, "Rentabilidad anual": num(r.cagr, pct=True),
                   "Sharpe": num(r.sharpe), "Diferencia máxima con el motor": d, "Elecciones de parámetros iguales": e}
                  for a, b, r, d, e in filas])
save(D, "tD_verificacion.csv",
     "Reconstrucción independiente en Python de las carteras del motor en C++, 2008-2024, 10 pb por lado (SPY sin coste). "
     "La diferencia máxima es la mayor discrepancia en la rentabilidad diaria o en las medidas. Fuente: elaboración propia.")
