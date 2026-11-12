"""Verificacion independiente del motor, comprobacion 5: el walk-forward completo.
Simula desde 2006 las 9 combinaciones del cruce de medias y las 8 del momentum con 10 pb,
elige cada ano de 2008 a 2024 la combinacion con mayor Sharpe neto dentro de la ventana anchored
(si el mejor Sharpe es negativo o no esta definido, la de mayor rentabilidad media neta; empates
por menor turnover de la ventana y luego por orden de la rejilla), compara las elecciones con
choices.csv y la curva encadenada 2008-2024 con curves.csv.
"""
import numpy as np
import pandas as pd
import os
RES = os.environ.get("RES", "resultados/oficial")
DATA = os.environ.get("DATA", "data")

D, COST = 252, 10 / 10000
P = pd.read_csv(f"{DATA}/clean/prices.csv", parse_dates=["Date"], index_col="Date")
dates = P.index
px = P.to_numpy()
nA = px.shape[1]
ret = px / np.vstack([np.full(nA, np.nan), px[:-1]]) - 1
rate = pd.read_csv(f"{DATA}/clean/riskfree.csv", parse_dates=["Date"], index_col="Date")["DTB3"].ffill()
rfd = ((1 + rate.shift(1) / 100) ** (1 / D) - 1).reindex(dates).to_numpy()
pos = pd.Series(np.arange(len(dates)), index=dates)
month_end = pos.groupby([dates.year, dates.month]).max().to_numpy()
dec = [(i, int(t)) for i, t in enumerate(month_end) if t + 1 < len(dates)]

def back(i, j):            # ultimo dia habil de hace j meses (el primer dato si no existe)
    return month_end[i - j] if i - j >= 0 else 0

def eligible(i, t):
    return ~np.isnan(px[t]) & ~np.isnan(px[back(i, 12)])

def crossover(i, t, F, L):
    e = eligible(i, t)
    n = e.sum()
    w = np.zeros(nA)
    if n == 0:
        return w, 1.0
    inv = e & (px[t - F + 1:t + 1].mean(axis=0) > px[t - L + 1:t + 1].mean(axis=0))
    w[inv] = 1.0 / n
    return w, (n - inv.sum()) / n

def momentum(i, t, J):
    e = eligible(i, t)
    start = back(i, J)
    idx = [a for a in np.flatnonzero(e) if not np.isnan(px[start, a])]
    score = {a: px[t, a] / px[start, a] - 1 for a in idx}
    top = len(idx) // 3
    w = np.zeros(nA)
    if top == 0:
        return w, 1.0
    chosen = sorted(idx, key=lambda a: -score[a])[:top]   # orden estable: empates por ticker
    w[chosen] = 1.0 / top
    return w, 0.0

GRID = [("Crossover", f"MA({f},{l})", (f, l)) for f in (10, 20, 50) for l in (100, 150, 200) if f < l] + \
       [("Momentum", f"MOM(J={j},K={k})", (j, k)) for j in (3, 6, 9, 12) for k in (1, 3)]

def plan(fam, prm):
    out = {}
    for i, t in dec:
        if fam == "Momentum" and prm[1] == 3 and dates[t].month % 3 != 0:
            out[i] = None          # K = 3: solo marzo, junio, septiembre y diciembre
        else:
            out[i] = crossover(i, t, *prm) if fam == "Crossover" else momentum(i, t, prm[0])
    return out

def run(target, year0):
    k0 = next(k for k, (i, t) in enumerate(dec) if dates[t + 1].year == year0)
    ex = {t + 1: i for i, t in dec[k0:]}
    d0 = dec[k0][1] + 1
    w, cash, G, T = np.zeros(nA), 1.0, [], []
    for d in range(d0, len(dates)):
        g = 0.0
        if d > d0:
            r = np.where(w > 0, ret[d], 0.0)
            g = cash * rfd[d] + float(w @ r)
            w = w * (1 + r) / (1 + g)
            cash = cash * (1 + rfd[d]) / (1 + g)
        to = 0.0
        if d in ex:
            tg = target(ex[d], dates[d].year)
            if tg is not None:
                to = np.abs(tg[0] - w).sum()
                w, cash = tg
        G.append(g)
        T.append(to)
    G, T = np.array(G), np.array(T)
    rf = rfd[d0:].copy()
    rf[0] = 0.0
    return dates[d0:], (1 + G) * (1 - COST * T) - 1, T, rf

print("Simulando las 17 combinaciones desde 2006...")
plans = {lab: plan(fam, prm) for fam, lab, prm in GRID}
sims = {lab: run(lambda i, y, lab=lab: plans[lab][i], 2006) for _, lab, _ in GRID}

def choose(fam, year):
    stats = []
    for g, (f, lab, _) in enumerate(GRID):
        if f != fam:
            continue
        days, net, T, rf = sims[lab]
        m = days.year < year
        exc = net[m] - rf[m]
        sd = exc.std(ddof=1)
        sh = exc.mean() / sd * np.sqrt(D) if sd > 0 else np.nan
        stats.append((lab, sh, net[m].mean(), T[m].sum(), g))
    defined = [s for s in stats if not np.isnan(s[1])]
    if defined and max(s[1] for s in defined) >= 0:
        return min(defined, key=lambda s: (-s[1], s[3], s[4]))[0]
    return min(stats, key=lambda s: (-s[2], s[3], s[4]))[0]

years = range(2008, 2025)
mine = {fam: {y: choose(fam, y) for y in years} for fam in ("Crossover", "Momentum")}

ch = pd.read_csv(f"{RES}/choices.csv")
print("\ncolumnas de choices.csv:", list(ch.columns))
q = ch.copy()
if "scenario" in q: q = q[q["scenario"] == "main"]
if "cost_bp" in q: q = q[q["cost_bp"] == 10]
ycol = next((c for c in q.columns if "year" in c.lower()), None)
lcol = next((c for c in q.columns if q[c].astype(str).str.contains(r"MA\(|MOM\(").any()), None)
curves = pd.read_csv(f"{RES}/curves.csv", parse_dates=["date"])

for fam in ("Crossover", "Momentum"):
    print(f"\n=== {fam}: eleccion de parametros, propia frente al motor ===")
    eng = {}
    if ycol and lcol:
        sub = q[q["arm"] == fam] if "arm" in q else q[q[lcol].astype(str).str.startswith("MA" if fam == "Crossover" else "MOM")]
        eng = {int(r[ycol]): str(r[lcol]) for _, r in sub.iterrows()}
    bad = 0
    for y in years:
        e = eng.get(y, "?")
        ok = e == "?" or e.startswith(mine[fam][y])
        bad += not ok
        print(f"  {y}: propio {mine[fam][y]:14s} motor {e:14s} {'' if ok else '<-- DISTINTA'}")
    print(f"  elecciones distintas: {bad}")

    target = lambda i, y, fam=fam: plans[mine[fam][y]][i]
    days, net, _, rf = run(target, 2008)
    engc = curves[(curves.scenario == "main") & (curves.arm == fam) & (curves.cost_bp == 10)].set_index("date")["net_return"]
    diff = np.abs(net - engc.reindex(days).to_numpy()).max()
    curve = np.concatenate([[1.0], np.cumprod(1 + net)])
    exc = net - rf
    print(f"  curva encadenada 2008-2024: {len(net)} sesiones, diferencia diaria maxima con el motor {diff:.2e}")
    print(f"  propio: rentabilidad anual {curve[-1] ** (D / len(net)) - 1:.6f}, Sharpe {exc.mean() / exc.std(ddof=1) * np.sqrt(D):.6f}")
