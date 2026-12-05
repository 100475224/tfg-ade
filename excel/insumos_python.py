"""Calcula con la reimplementación en Python del repositorio (verificacion/check_4.py y check_5.py) las tres cifras
de la memoria que el motor en C++ no escribe en sus resultados y que el Excel copia:
  1. el umbral del VaR de cada año del control y de SPY (Tabla 10 y Tabla A.6), con la misma regla que usa el motor
     para las estrategias: historia desde el 3 de enero de 2006 hasta el año anterior;
  2. la exposición diaria a bolsa del cruce de medias (Tabla 4);
  3. la rotación anual del cruce de medias, del momentum y del control (Tabla 4).
Uso, desde la raíz del repositorio:  python3 excel/insumos_python.py excel/insumos
"""
import os, sys
import numpy as np, pandas as pd
from statistics import NormalDist
OUT = sys.argv[1]; os.makedirs(OUT, exist_ok=True)
V = "verificacion"
src5 = open(f"{V}/check_5.py").read().split("ch = pd.read_csv")[0]
src5 = src5.replace("        G.append(g)\n", "        G.append(g); CASH.append(cash)\n").replace(
    "w, cash, G, T = np.zeros(nA), 1.0, [], []", "w, cash, G, T = np.zeros(nA), 1.0, [], []\n    global CASH; CASH=[]")
exec(src5)
g = {}; exec(open(f"{V}/check_4.py").read().split("m = pd.read_csv")[0], g)
RES = os.environ.get("RES", "resultados/oficial")

# 1. umbrales del VaR del control y de SPY
def hvar(x, c):
    x = np.sort(np.asarray(x)); k = int(np.ceil(len(x) * (1 - c) - 1e-9)); return -x[k - 1]
def pvar(x, c):
    x = np.asarray(x); return NormalDist().inv_cdf(c) * x.std(ddof=1) - x.mean()
days, net, _, _ = sims["MOM(J=3,K=1)"]
ins_mom = pd.Series(net, index=days)
exc = pd.read_csv(f"{RES}/exceptions.csv")
e = exc[(exc.scenario == "main") & (exc.arm == "Momentum") & (exc.cost_bp == 10)]
bad = sum(abs((hvar if r.method == "historical" else pvar)(ins_mom[ins_mom.index.year < r.year], r.confidence) - r["var"]) > 1e-12
          for _, r in e.iterrows())
assert bad == 0, "los umbrales del momentum no coinciden con los del motor"
spy_px = pd.read_csv(f"{DATA}/clean/benchmark.csv", parse_dates=["Date"], index_col="Date").SPY
spy_in = spy_px.pct_change().loc[days[0]:]; spy_in.iloc[0] = 0.0
def ctrl(i, y):
    el = eligible(i, [t for (ii, t) in dec if ii == i][0]); return np.where(el, 1.0 / el.sum(), 0.0), 0.0
cd, cn, _, _ = run(ctrl, 2006); ctl_in = pd.Series(cn, index=cd)
rows = []
for arm, s in (("Control", ctl_in), ("SPY", spy_in)):
    for m, f in (("historical", hvar), ("parametric", pvar)):
        for c in (0.95, 0.99):
            for y in range(2008, 2025):
                rows.append((arm, m, c, y, f(s[s.index.year < y], c)))
pd.DataFrame(rows, columns=["arm", "method", "confidence", "year", "var"]).to_csv(f"{OUT}/umbrales_var_control_spy.csv", index=False)

# 2 y 3. exposición del cruce y rotación anual
rot = {}
for fam in ("Crossover", "Momentum"):
    d, n_, T, _ = run(lambda i, y, fam=fam: plans[mine[fam][y]][i], 2008)
    rot[fam] = T[1:].sum() / (len(T) / 252)
    if fam == "Crossover":
        pd.Series(1 - np.array(CASH), index=d, name="exposicion").to_csv(f"{OUT}/exposicion_cruce.csv", index_label="Date")
src4 = open(f"{V}/check_4.py").read().split("m = pd.read_csv")[0].replace("        net.append(", "        TT.append(turnover); net.append(")
g2 = {"TT": []}; exec(src4, g2); g2["simulate"](g2["control"])
TT = np.array(g2["TT"]); rot["Control"] = TT[1:].sum() / (len(TT) / 252)
pd.Series(rot, name="rotacion_anual").to_csv(f"{OUT}/rotacion.csv", index_label="arm")
print("hecho", rot)
