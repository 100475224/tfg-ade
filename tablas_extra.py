"""Tablas adicionales del TFG a partir de los datos y resultados oficiales.
A. Acciones excluidas por datos defectuosos, con el problema y la fuente (Tabla A.1).
B. Robustez a la fecha de los datos: TFG frente a la réplica con la descarga del 10-11-2026 (Tabla 21).
C. Universo por sector GICS (Tabla 22).
D. Verificación independiente del motor (Tabla A.2).
Salida en resultados/oficial/informe/tablas_extra/ (separador ";", coma decimal, UTF-8 con BOM) y
leyendas en resultados/oficial/informe/leyendas_extra.txt. Mismo formato que las tablas de
generar_resultados.py: unidades en la cabecera, "—" donde la medida no aplica y carteras en el
orden cruce de medias, momentum, control y SPY.
"""
import re
from pathlib import Path

import pandas as pd

OUT = Path("resultados/oficial/informe/tablas_extra")
OUT.mkdir(parents=True, exist_ok=True)
SOURCE = "Fuente: elaboración propia con datos de Yahoo Finance y FRED."
SECTOR = {"Communication Services": "Servicios de comunicación", "Consumer Discretionary": "Consumo discrecional",
          "Consumer Staples": "Consumo básico", "Energy": "Energía", "Financials": "Finanzas",
          "Health Care": "Salud", "Industrials": "Industria", "Information Technology": "Tecnologías de la información",
          "Materials": "Materiales", "Real Estate": "Inmobiliario", "Utilities": "Suministros públicos"}
ARMS = [("Crossover", 10, "Cruce de medias"), ("Momentum", 10, "Momentum"),
        ("Control", 10, "Control equiponderada"), ("SPY", 0, "SPY")]
NA = "—"
captions = []


def num(x, d=2):
    """Número con coma decimal, como en las tablas del capítulo 4."""
    return f"{x:.{d}f}".replace(".", ",")


def pct(x, d=2):
    return num(100 * x, d)


def save(df, name, number, title, note):
    df.to_csv(OUT / name, sep=";", index=False, encoding="utf-8-sig")
    captions.append(f"Tabla {number}. {title}\n{note}\n[{name}]")
    print(f"\n=== {name} ===\n{df.to_string(index=False)}")


uni = pd.read_csv("congelado/sp500_universe_2026-10-06.csv").set_index("symbol")

# A. Exclusiones (Tabla A.1). La fuente va como cita corta y la referencia completa, en la lista de referencias.
PROBLEMA = {
    "TKO": "Ticker reciclado: la serie anterior a su salida a bolsa (septiembre de 2023) es de otro valor",
    "SW": "Ticker reciclado: serie sin volumen ni variación de precio antes de su salida a bolsa (julio de 2024)",
    "FERG": "Serie ilíquida anterior a su cotización en la NYSE (marzo de 2021)",
    "AMCR": "Serie ilíquida anterior a su cotización en la NYSE (junio de 2019)",
    "DHR": "Doble ajuste de la escisión de Fortive (julio de 2016), que deflacta un 36 % el histórico anterior",
    "EXPE": "Ajuste incompleto de la escisión de TripAdvisor (diciembre de 2011): caída del 33,6 % sin pérdida económica",
    "JCI": "Factor de split falso (inverso de 1 por 4 en julio de 2007) que deforma el histórico anterior. "
           "El único split de 2007 fue de 3 por 1, en octubre",
}
CITA = {"TKO": "Endeavor Group Holdings (2023)", "SW": "Smurfit Westrock (2024)", "FERG": "Ferguson (2021)",
        "AMCR": "Amcor (2019)", "DHR": "Danaher Corporation (2016)", "EXPE": "Expedia (2011)",
        "JCI": "Johnson Controls (2007)"}
A = pd.DataFrame([{"Ticker": t, "Empresa": uni.loc[t, "security"], "Sector": SECTOR[uni.loc[t, "gics_sector"]],
                   "Problema detectado": PROBLEMA[t], "Fuente": CITA[t]} for t in PROBLEMA])
save(A, "tA_exclusiones.csv", "A.1", "Acciones excluidas por datos defectuosos.",
     "Fuente: elaboración propia con datos de Yahoo Finance y las fuentes indicadas.")


# B. Robustez a la fecha de los datos (Tabla 21)
def full(path):
    m = pd.read_csv(path)
    m = m[m.scenario == "main"]
    out = {}
    for arm, cost, _ in ARMS:
        q = m[(m.arm == arm) & (m.cost_bp == cost)]
        out[arm] = q[q.n == q.n.max()].iloc[0]
    return out


tfg, rep = full("resultados/oficial/metrics.csv"), full("resultados/replica/metrics.csv")
rows = []
for arm, _, name in ARMS:
    for label, r in (("TFG", tfg[arm]), ("Réplica", rep[arm])):
        spy = arm == "SPY"
        rows.append({"Cartera": name, "Datos": label, "Rentab. anualizada (%)": pct(r.cagr), "Sharpe": num(r.sharpe),
                     "Alfa de Jensen (%)": NA if spy else pct(r.alpha), "t del alfa": NA if spy else num(r.alpha_t),
                     "Pérdida máxima (%)": pct(r.max_drawdown)})
save(pd.DataFrame(rows), "tB_robustez_fecha_datos.csv", "21",
     "Robustez a la fecha de los datos: resultados del TFG frente a la réplica, anchored 2008-2024, con costes de 10 pb por lado.",
     "TFG: lista del S&P 500 del 6 de octubre de 2026 y descarga del 13 de octubre, 492 acciones. Réplica: lista y descarga "
     "del 10 de noviembre de 2026, 491 acciones. SPY no paga costes. "
     "Fuente: elaboración propia con datos de Yahoo Finance, Wikipedia y FRED.")

# C. Universo por sector (Tabla 22)
tick = pd.read_csv("data/clean/prices.csv", nrows=0).columns.drop("Date")
cov = pd.read_csv("data/clean/coverage.csv").set_index("symbol")
d = pd.DataFrame({"sector": [SECTOR[uni.loc[t, "gics_sector"]] for t in tick],
                  "desde_2005": [cov.loc[t, "first_date"] == "2005-01-03" for t in tick]})
g = d.groupby("sector").agg(n=("sector", "size"), desde_2005=("desde_2005", "sum")).sort_values("n", ascending=False)
C = pd.DataFrame({"Sector GICS": g.index, "Acciones": g.n.values,
                  "Proporción de acciones (%)": [num(100 * x, 1) for x in g.n / g.n.sum()],
                  "Cotizan desde enero de 2005": g.desde_2005.values})
C.loc[len(C)] = ["Total", g.n.sum(), "100,0", g.desde_2005.sum()]
save(C, "tC_universo_por_sector.csv", "22", f"Universo de {g.n.sum()} acciones por sector GICS.",
     "La proporción es el número de acciones del sector sobre el total, no su peso en las carteras, que solo "
     "equiponderan las acciones elegibles en cada fecha. Fuente: elaboración propia con la lista de componentes del "
     "S&P 500 de Wikipedia del 6 de octubre de 2026 y datos de Yahoo Finance.")

# D. Verificación independiente del motor (Tabla A.2), a partir de las salidas de verificacion/check_*.py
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
    ("SPY", "Rentabilidad diaria y medidas desde los precios", tfg["SPY"], maxdif(bloque(s13, "1.")), NA),
    ("Control equiponderada", "Elegibilidad, pesos, deriva, costes y liquidez", tfg["Control"], maxdif(bloque(s4, "4a")), NA),
    ("Cruce de medias MA(10,100) fijo", "Señal de medias y parte fija por acción", ma, maxdif(bloque(s4, "4b")), NA),
    ("Cruce de medias (walk-forward)", "Elección anual de parámetros y curva encadenada", tfg["Crossover"],
     maxdif(bloque(s5, "Crossover")), elecciones(bloque(s5, "Crossover"))),
    ("Momentum (walk-forward)", "Ranking, tercio superior, elección anual y curva", tfg["Momentum"],
     maxdif(bloque(s5, "Momentum")), elecciones(bloque(s5, "Momentum"))),
]
D = pd.DataFrame([{"Cartera reconstruida": a, "Qué se comprueba": b, "Rentab. anualizada (%)": pct(r.cagr),
                   "Sharpe": num(r.sharpe), "Diferencia máxima con el motor": dif, "Elecciones de parámetros iguales": e}
                  for a, b, r, dif, e in filas])
save(D, "tD_verificacion.csv", "A.2",
     "Reconstrucción independiente en Python de los resultados del motor en C++, anchored 2008-2024, con costes de 10 pb por lado.",
     "La diferencia máxima es la mayor discrepancia en la rentabilidad diaria o en las medidas (rentabilidad, volatilidad, "
     "Sharpe y pérdida máxima). SPY no paga costes. Fuente: elaboración propia.")

(OUT.parent / "leyendas_extra.txt").write_text("\n\n".join(captions) + "\n", encoding="utf-8")
print(f"\n{len(captions)} tablas en {OUT} y sus leyendas en {OUT.parent / 'leyendas_extra.txt'}")
