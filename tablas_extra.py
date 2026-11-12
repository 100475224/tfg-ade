"""Tablas adicionales del TFG a partir de los datos y resultados oficiales.
A. Acciones excluidas por datos defectuosos, con el problema y la fuente.
B. Robustez a la fecha de los datos: replica (descarga del 10-11-2026) frente al TFG.
C. Universo por sector GICS.
Salida en resultados/oficial/informe/tablas_extra/ (separador ";", coma decimal, UTF-8 con BOM).
"""
from pathlib import Path
import pandas as pd

ORIG = Path.home() / "Documents/UNIVERSIDAD/TFGs/TFG_ADE"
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

uni = pd.read_csv(ORIG / "Python/sp500_universe.csv").set_index("symbol")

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
