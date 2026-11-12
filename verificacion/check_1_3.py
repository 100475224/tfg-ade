"""Verificacion independiente del motor, comprobaciones 1 a 3.
1. SPY recalculado desde benchmark.csv frente al motor.
2. Rentabilidad del activo sin riesgo en el mismo periodo, frente a las carteras.
3. Senal del cruce de medias MA(10,100) calculada a mano para una accion y un mes.
"""
import numpy as np
import pandas as pd
import os
RES = os.environ.get("RES", "resultados/oficial")
DATA = os.environ.get("DATA", "data")

D = 252
spy = pd.read_csv(f"{DATA}/clean/benchmark.csv", parse_dates=["Date"], index_col="Date")["SPY"]
rate = pd.read_csv(f"{DATA}/clean/riskfree.csv", parse_dates=["Date"], index_col="Date")["DTB3"].ffill()
curves = pd.read_csv(f"{RES}/curves.csv", parse_dates=["date"])
m = pd.read_csv(f"{RES}/metrics.csv")

def full_row(arm, cost):
    q = m[(m.scenario == "main") & (m.arm == arm) & (m.cost_bp == cost)]
    return q[q.n == q.n.max()].iloc[0]

# --- 1. SPY ---
eng = curves[(curves.scenario == "main") & (curves.arm == "SPY") & (curves.cost_bp == 0)].set_index("date")["net_return"]
dates = eng.index
mine = spy.pct_change().reindex(dates)
mine.iloc[0] = 0.0  # la cartera nace al cierre del primer dia: rentabilidad cero
rf_d = ((1 + rate.shift(1) / 100) ** (1 / D) - 1).reindex(dates)
rf_d.iloc[0] = 0.0  # el tipo del dia t remunera de t a t+1
n = len(mine)
curve = np.concatenate([[1.0], (1 + mine).cumprod().values])
cagr = curve[-1] ** (D / n) - 1
vol = mine.std(ddof=1) * np.sqrt(D)
exc = mine - rf_d
sharpe = exc.mean() / exc.std(ddof=1) * np.sqrt(D)
mdd = (curve / np.maximum.accumulate(curve) - 1).min()
r = full_row("SPY", 0)
print("=== 1. SPY: calculo propio frente al motor ===")
print(f"periodo: {dates[0].date()} a {dates[-1].date()}, {n} sesiones (motor: {r.n})")
print(f"diferencia diaria maxima con la curva del motor: {np.abs(mine.values - eng.values).max():.2e}")
for name, a, b in [("rentabilidad anual", cagr, r.cagr), ("volatilidad", vol, r.volatility),
                   ("Sharpe", sharpe, r.sharpe), ("perdida maxima", mdd, r.max_drawdown)]:
    print(f"  {name:20s} propio {a: .6f}   motor {b: .6f}   diferencia {a - b: .1e}")

# --- 2. Activo sin riesgo ---
rf_curve = (1 + rf_d).prod()
print("\n=== 2. Activo sin riesgo (letras a 3 meses) en el mismo periodo ===")
print(f"  1.000 USD se convierten en {1000 * rf_curve:,.0f} USD, rentabilidad anual {rf_curve ** (D / n) - 1:.2%}")
for arm, cost in [("Control", 10), ("Momentum", 10), ("Crossover", 10), ("SPY", 0)]:
    row = full_row(arm, cost)
    print(f"  {arm:10s} rentabilidad anual {row.cagr:.2%}  ->  1.000 USD se convierten en {1000 * (1 + row.cagr) ** (row.n / D):,.0f} USD")

# --- 3. Cruce de medias a mano ---
p = pd.read_csv(f"{DATA}/clean/prices.csv", parse_dates=["Date"], index_col="Date")["AAPL"].dropna()
junio = p[(p.index.year == 2015) & (p.index.month == 6)]
d = junio.index[-1]
hist = p[:d]
ma10, ma100 = hist.iloc[-10:].mean(), hist.iloc[-100:].mean()
print(f"\n=== 3. Cruce de medias MA(10,100) para AAPL, decision del {d.date()} ===")
print(f"  media de las ultimas 10 sesiones:  {ma10:.4f}")
print(f"  media de las ultimas 100 sesiones: {ma100:.4f}")
print("  senal:", "COMPRA (la rapida esta por encima)" if ma10 > ma100 else "LIQUIDEZ (la rapida no supera a la lenta)")
out = f"{RES}/verificacion/aapl_ultimas_100_sesiones_2015-06.csv"
hist.iloc[-100:].rename("AdjClose").to_csv(out, sep=";", decimal=",")
print(f"  precios para comprobarlo en Excel: {out}")
