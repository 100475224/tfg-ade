"""Verificacion independiente del motor, comprobacion 4.
Reprograma desde cero, en Python y sin usar el motor, la cartera de control y el cruce de
medias MA(10,100) con parametros fijos, de 2008 a 2024 con 10 pb por lado, y compara el
resultado con el del motor (curves.csv para el control, el barrido de metrics.csv para el cruce).
Reglas, tomadas del diseno: decision el ultimo dia habil de cada mes y ejecucion al cierre del
dia siguiente. Elegible si tiene precio el dia de decision y el ultimo dia habil de hace 12 meses.
Coste = c * suma |peso objetivo - peso derivado|. La liquidez rinde el tipo publicado la vispera.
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
ret = px / np.vstack([np.full(px.shape[1], np.nan), px[:-1]]) - 1   # NaN si falta hoy o ayer
rate = pd.read_csv(f"{DATA}/clean/riskfree.csv", parse_dates=["Date"], index_col="Date")["DTB3"].ffill()
rfd = ((1 + rate.shift(1) / 100) ** (1 / D) - 1).reindex(dates).to_numpy()

pos = pd.Series(np.arange(len(dates)), index=dates)
month_end = pos.groupby([dates.year, dates.month]).max().to_numpy()   # ultimo dia habil de cada mes
dec = [(i, int(t)) for i, t in enumerate(month_end) if t + 1 < len(dates)]  # con dia de ejecucion

def eligible(i, t):
    base = month_end[i - 12] if i >= 12 else 0
    return ~np.isnan(px[t]) & ~np.isnan(px[base])

def control(i, t):
    e = eligible(i, t)
    w = np.where(e, 1.0 / e.sum(), 0.0)
    return w, 0.0

def crossover(i, t, fast=10, slow=100):
    e = eligible(i, t)
    n = e.sum()
    w = np.zeros(px.shape[1])
    for a in np.flatnonzero(e):
        f = sum(px[t - fast + 1:t + 1, a].tolist()) / fast    # suma en orden, como el motor
        s = sum(px[t - slow + 1:t + 1, a].tolist()) / slow
        if f > s:
            w[a] = 1.0 / n
    return w, (n - (w > 0).sum()) / n

def simulate(rule):
    first = next(k for k, (i, t) in enumerate(dec) if dates[t + 1].year == 2008)
    exec_day = {t + 1: (i, t) for i, t in dec[first:]}
    d0, d1 = dec[first][1] + 1, len(dates) - 1
    w, cash = np.zeros(px.shape[1]), 1.0
    net = []
    for d in range(d0, d1 + 1):
        gross = 0.0
        if d > d0:
            r = np.where(w > 0, ret[d], 0.0)
            gross = cash * rfd[d] + float(np.dot(w, r))
            w = w * (1 + r) / (1 + gross)
            cash = cash * (1 + rfd[d]) / (1 + gross)
        turnover = 0.0
        if d in exec_day:
            tw, tc = rule(*exec_day[d])
            turnover = np.abs(tw - w).sum()
            w, cash = tw, tc
        net.append((1 + gross) * (1 - COST * turnover) - 1)
    rf = rfd[d0:d1 + 1].copy()
    rf[0] = 0.0
    return pd.Series(net, index=dates[d0:d1 + 1]), rf

def metrics(r, rf):
    curve = np.concatenate([[1.0], (1 + r).cumprod().to_numpy()])
    exc = r.to_numpy() - rf
    return {"rentabilidad anual": curve[-1] ** (D / len(r)) - 1,
            "volatilidad": r.std(ddof=1) * np.sqrt(D),
            "Sharpe": exc.mean() / exc.std(ddof=1) * np.sqrt(D),
            "perdida maxima": (curve / np.maximum.accumulate(curve) - 1).min()}

m = pd.read_csv(f"{RES}/metrics.csv")
curves = pd.read_csv(f"{RES}/curves.csv", parse_dates=["date"])
cols = {"rentabilidad anual": "cagr", "volatilidad": "volatility", "Sharpe": "sharpe", "perdida maxima": "max_drawdown"}

def compare(name, mine, rf, row, eng_curve=None):
    print(f"\n=== {name} ===")
    print(f"periodo: {mine.index[0].date()} a {mine.index[-1].date()}, {len(mine)} sesiones (motor: {row.n})")
    if eng_curve is not None:
        diff = np.abs(mine.to_numpy() - eng_curve.reindex(mine.index).to_numpy()).max()
        print(f"diferencia diaria maxima con la curva del motor: {diff:.2e}")
    for k, v in metrics(mine, rf).items():
        print(f"  {k:20s} propio {v: .6f}   motor {row[cols[k]]: .6f}   diferencia {v - row[cols[k]]: .1e}")

ctl, rf = simulate(control)
q = m[(m.scenario == "main") & (m.arm == "Control") & (m.cost_bp == 10)]
eng = curves[(curves.scenario == "main") & (curves.arm == "Control") & (curves.cost_bp == 10)].set_index("date")["net_return"]
compare("4a. Cartera de control, 10 pb", ctl, rf, q[q.n == q.n.max()].iloc[0], eng)

xo, rf = simulate(crossover)
q = m[(m.scenario == "sweep") & (m.cost_bp == 10)]
q = q[q.n == q.n.max()]
hit = q[q.astype(str).apply(lambda c: c.str.contains("MA(10,100)", regex=False)).any(axis=1)]
if len(hit):
    compare("4b. Cruce de medias MA(10,100) fijo, 10 pb", xo, rf, hit.iloc[0])
else:
    print("\nNo encuentro la fila MA(10,100) del barrido. Filas candidatas:")
    print(q[["scenario", "arm", "cost_bp", "scope", "label", "n", "cagr"]].to_string(index=False))
