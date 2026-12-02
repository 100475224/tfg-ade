#!/usr/bin/env python3
"""RSP (S&P 500 equiponderado) frente a SPY y a las carteras del TFG.

RSP frente a SPY mide el efecto de equiponderar. Control frente a RSP mide el sesgo de
supervivencia (y las diferencias menores de rebalanceo y comisión del fondo).

Uso:
    python rsp.py [carpeta_resultados] [carpeta_datos_limpios]
    por defecto: resultados/oficial y data/clean

Entrada: curves.csv y metrics.csv del motor, benchmark.csv, riskfree.csv y rsp.csv
(Scripts/script_rsp.py). No toca el motor: RSP se trata igual que SPY, compra y
mantenimiento sobre Adj Close y sin costes de transacción (los del fondo ya están en el precio).

Las medidas se calculan con las mismas fórmulas que el motor (metrics.cpp y risk.cpp). Antes de
dar las de RSP, el script reproduce las de las cuatro carteras de metrics.csv y el contraste de
la Tabla 2 de generar_resultados.py, y se para si no coinciden.

Salida en <carpeta_resultados>/rsp/: tablas con el formato de las del capítulo 4 y
rsp_cifras.json con todas las cifras a precisión completa.
"""
import json
import sys
from pathlib import Path

import numpy as np
import pandas as pd

import generar_resultados as gr

COST = 10
DAYS = 252
TOL = 1e-9
gr.NAMES["RSP"] = "S&P 500 equiponderado (RSP)"
PAIRS_RSP = [("RSP", "SPY"), ("Control", "RSP"), ("Momentum", "RSP"), ("Crossover", "RSP")]
ORDER = ["Crossover", "Momentum", "Control", "RSP", "SPY"]


# ------------------------------------------------------------------ medidas (como el motor)
def nw_lags(n):
    return int(np.floor(4.0 * (n / 100.0) ** (2.0 / 9.0)))


def capm(r, b, rf):
    """Regresión del exceso de la cartera sobre el de SPY con covarianza de Newey-West (Bartlett)."""
    y, x = r - rf, b - rf
    n = len(y)
    xm, ym = x.mean(), y.mean()
    sxx = ((x - xm) ** 2).sum()
    sxy = ((x - xm) * (y - ym)).sum()
    syy = ((y - ym) ** 2).sum()
    beta = sxy / sxx
    alpha = ym - beta * xm
    u = y - alpha - beta * x
    L = nw_lags(n)
    s0, s1 = u, u * x
    S = np.array([[s0 @ s0, s0 @ s1], [s0 @ s1, s1 @ s1]])
    for l in range(1, L + 1):
        w = 1.0 - l / (L + 1.0)
        G = np.array([[s0[l:] @ s0[:-l], s0[l:] @ s1[:-l]], [s1[l:] @ s0[:-l], s1[l:] @ s1[:-l]]])
        S += w * (G + G.T)
    X = np.array([[n, x.sum()], [x.sum(), (x * x).sum()]])
    A = np.linalg.inv(X)
    V = A @ S @ A
    return {"alpha": alpha * DAYS, "alpha_t": alpha / np.sqrt(V[0, 0]), "beta": beta,
            "beta_t": beta / np.sqrt(V[1, 1]), "r2": 1.0 - (u @ u) / syy, "nw_lags": L}


def max_drawdown(r):
    curve = np.concatenate([[1.0], np.cumprod(1.0 + r)])
    return float((curve / np.maximum.accumulate(curve) - 1.0).min())


def metrics(r, b, rf):
    n = len(r)
    sd = lambda v: v.std(ddof=1) * np.sqrt(DAYS)
    ex, act = r - rf, r - b
    m = {"n": n, "cagr": np.prod(1.0 + r) ** (DAYS / n) - 1.0, "volatility": sd(r),
         "sharpe": ex.mean() * DAYS / sd(ex), "tracking_error": sd(act),
         "information_ratio": act.mean() * DAYS / sd(act) if act.std() > 0 else np.nan,
         "max_drawdown": max_drawdown(r)}
    m.update(capm(r, b, rf) if np.any(r != b) else {"alpha": 0.0, "alpha_t": np.nan, "beta": 1.0,
                                                     "beta_t": np.nan, "r2": 1.0, "nw_lags": nw_lags(n)})
    return m


def var_hist(r, c):
    k = max(1, int(np.ceil(len(r) * (1 - c) - 1e-9)))
    return -np.sort(r)[k - 1]


def var_param(r, c):
    from statistics import NormalDist
    return NormalDist().inv_cdf(c) * r.std(ddof=1) - r.mean()


# ------------------------------------------------------------------ datos
def load(res, data):
    curves = pd.read_csv(res / "curves.csv", parse_dates=["date"])
    r = gr.curves_for(curves, "main", COST)
    bench = pd.read_csv(data / "benchmark.csv", parse_dates=["Date"], index_col="Date")["SPY"]
    rate = pd.read_csv(data / "riskfree.csv", parse_dates=["Date"], index_col="Date")["DTB3"]
    rsp = pd.read_csv(data / "rsp.csv", parse_dates=["Date"], index_col="Date")["RSP"]
    if not (bench.index.equals(rate.index) and bench.index.equals(rsp.index)):
        sys.exit("benchmark.csv, riskfree.csv y rsp.csv no tienen las mismas fechas")
    # Tipo del día d-1 (o el último publicado) remunera de d-1 a d, como en data.cpp.
    rf = ((1.0 + rate.ffill().shift(1) / 100.0) ** (1.0 / DAYS) - 1.0)
    i0 = bench.index.get_loc(r.index[0])
    day = lambda s: s.iloc[i0:].copy()
    spy, rsp_r, rf = day(bench.pct_change()), day(rsp.pct_change()), day(rf)
    for s in (spy, rsp_r, rf):
        s.iloc[0] = 0.0   # el día 0 de la serie vale 0, como en benchmarks_for
    if not spy.index.equals(r.index):
        sys.exit("curves.csv y benchmark.csv no tienen las mismas sesiones")
    if rsp_r.isna().any():
        sys.exit(f"RSP tiene {int(rsp_r.isna().sum())} días sin rentabilidad entre 2008 y 2024")
    r["RSP"] = rsp_r
    return r, spy.to_numpy(), rf.to_numpy()


def check(name, got, want):
    bad = {k: (got[k], want[k]) for k in want if not (np.isnan(want[k]) or abs(got[k] - want[k]) <= TOL * max(1, abs(want[k])))}
    if bad:
        sys.exit(f"No se reproduce {name}: {bad}")


def main():
    res = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("resultados/oficial")
    data = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("data/clean")
    out = res / "rsp"
    out.mkdir(parents=True, exist_ok=True)
    r, b, rf = load(res, data)
    m = pd.read_csv(res / "metrics.csv")

    # 1. Comprobación: SPY sale de benchmark.csv igual que en el motor, y las medidas de las cuatro carteras
    if np.abs(r["SPY"].to_numpy() - b).max() > 1e-15:
        sys.exit("La rentabilidad de SPY de benchmark.csv no coincide con la de curves.csv")
    keys = ["cagr", "volatility", "sharpe", "alpha", "alpha_t", "beta", "r2", "tracking_error",
            "information_ratio", "max_drawdown"]
    full = {a: metrics(r[a].to_numpy(), b, rf) for a in ORDER}
    for a in gr.ARMS:
        row = gr.pick(m, "main", a, COST)
        want = {k: float(row[k]) for k in keys if not (a == "SPY" and k not in ("cagr", "volatility", "sharpe", "max_drawdown"))}
        check(f"{a} (periodo completo)", full[a], want)
    years = r.index.year
    for a in gr.ARMS:
        for y in sorted(set(years)):
            sel = (years == y)
            got = metrics(r[a].to_numpy()[sel], b[sel], rf[sel])
            check(f"{a} {y}", got, {"cagr": float(gr.pick(m, "main", a, COST, "year", y).cagr)})
    print("Comprobación: las medidas de las cuatro carteras (periodo completo y años) coinciden con metrics.csv")

    # 2. Contrastes: los seis de la Tabla 2 más los de RSP, con las mismas réplicas del bootstrap
    gr.PAIRS = gr.PAIRS + PAIRS_RSP
    tests = gr.pair_tests(r, nw_lags(len(r)))
    t02 = pd.read_csv(res / "informe/tablas/t02_pruebas_diferencias.csv", sep=";", encoding="utf-8-sig")
    for q, (_, row) in zip(tests[:6], t02.iterrows()):
        mine = (gr.num(100 * q["diff"]), gr.num(q["t"]), f"[{gr.num(100 * q['lo'], 1)}; {gr.num(100 * q['hi'], 1)}]")
        if mine != (row.iloc[1], row.iloc[2], row.iloc[3]):
            sys.exit(f"No se reproduce la Tabla 2 en {q['a']}-{q['b']}: {mine} frente a {tuple(row.iloc[1:4])}")
    print("Comprobación: los seis contrastes de la Tabla 2 coinciden (Control menos SPY: "
          f"{gr.num(100 * tests[4]['diff'])} pp, t de {gr.num(tests[4]['t'])})\n")

    # 3. Tablas
    rows = []
    for a in ORDER:
        rr = pd.Series(full[a])
        rr["n"] = len(r)
        rows.append(gr.perf_row(gr.NAMES[a], rr, a == "SPY"))
    pd.DataFrame(rows).to_csv(out / "rsp_principales.csv", sep=";", index=False, encoding="utf-8-sig")

    tabla_c = [{"Comparación": f"{gr.NAMES[q['a']]} menos {gr.NAMES[q['b']]}",
                "Diferencia de rentab. anualizada (pt)": gr.num(100 * q["diff"]),
                "t de Newey-West": gr.num(q["t"]),
                "IC 95 % bootstrap (pt)": f"[{gr.num(100 * q['lo'], 1)}; {gr.num(100 * q['hi'], 1)}]",
                "Réplicas con diferencia positiva (%)": gr.num(100 * q["p"], 0),
                "Años en que gana": f"{q['wins']} de {q['years']}",
                "IC excluye 0": "sí" if (q["lo"] > 0 or q["hi"] < 0) else "no"} for q in tests]
    pd.DataFrame(tabla_c).to_csv(out / "rsp_contrastes.csv", sep=";", index=False, encoding="utf-8-sig")

    annual = (1 + r).groupby(years).prod() - 1
    pd.DataFrame({gr.NAMES[a]: annual[a].map(lambda x: gr.pct(x, 2)) for a in ORDER}).rename_axis("Año").to_csv(
        out / "rsp_por_anio.csv", sep=";", encoding="utf-8-sig")

    segs = m[(m.scenario == "main") & (m.arm == "SPY") & m.scope.isin(["bear", "bull"])]
    tramos = []
    for _, s in segs.iterrows():
        sel = (r.index >= s.first_date) & (r.index <= s.last_date)
        p0, p1 = s.label.split("/")
        fila = {"Tramo": f"{'Bajista' if s.scope == 'bear' else 'Alcista'}, {gr.date_es(p0)} a {gr.date_es(p1)}"
                         + (" *" if s.clipped else ""), "Sesiones": int(sel.sum())}
        for a in ORDER:
            fila[gr.NAMES[a]] = gr.pct(np.prod(1 + r[a][sel]) - 1, 1)
        tramos.append(fila)
    pd.DataFrame(tramos).to_csv(out / "rsp_tramos.csv", sep=";", index=False, encoding="utf-8-sig")

    v = pd.read_csv(res / "var.csv")
    for a in gr.ARMS:   # el VaR se comprueba contra var.csv antes de darlo para RSP
        c = 0 if a == "SPY" else COST
        for meth, f in (("historical", var_hist), ("parametric", var_param)):
            for conf in (0.95, 0.99):
                want = v[(v.scenario == "main") & (v.arm == a) & np.isclose(v.cost_bp, c) & (v.method == meth) & np.isclose(v.confidence, conf)]["var"].iloc[0]
                if abs(f(r[a].to_numpy(), conf) - want) > 1e-9:
                    sys.exit(f"No se reproduce el VaR {meth} {conf} de {a}")
    var_rows = [{"Cartera": gr.NAMES[a], "Histórico 95 %": gr.pct(var_hist(r[a].to_numpy(), .95)),
                 "Histórico 99 %": gr.pct(var_hist(r[a].to_numpy(), .99)),
                 "Paramétrico 95 %": gr.pct(var_param(r[a].to_numpy(), .95)),
                 "Paramétrico 99 %": gr.pct(var_param(r[a].to_numpy(), .99))} for a in ORDER]
    pd.DataFrame(var_rows).to_csv(out / "rsp_var.csv", sep=";", index=False, encoding="utf-8-sig")

    cifras = {"medidas": {a: {k: float(x) for k, x in full[a].items()} for a in ORDER},
              "contrastes": [{k: (float(x) if isinstance(x, (float, np.floating)) else x) for k, x in q.items()} for q in tests],
              "anual": {a: {int(y): float(x) for y, x in annual[a].items()} for a in ORDER}}
    (out / "rsp_cifras.json").write_text(json.dumps(cifras, indent=2, ensure_ascii=False))

    # 4. Resumen en consola
    f = full["RSP"]
    print("RSP, 2008-2024 (sin costes de transacción, comisión del fondo en el precio)")
    print(f"  Rentabilidad anual {gr.pct(f['cagr'])} %  Volatilidad {gr.pct(f['volatility'])} %  Sharpe {gr.num(f['sharpe'])}")
    print(f"  Alfa {gr.pct(f['alpha'])} % (t {gr.num(f['alpha_t'])})  Beta {gr.num(f['beta'])}  R2 {gr.num(f['r2'])}")
    print(f"  Tracking error {gr.pct(f['tracking_error'])} %  Ratio de información {gr.num(f['information_ratio'])}")
    print(f"  Pérdida máxima {gr.pct(f['max_drawdown'])} %  Rentabilidad acumulada {gr.pct(np.prod(1 + r['RSP']) - 1, 1)} %")
    print(f"  Años en que gana a SPY: {int((annual['RSP'] > annual['SPY']).sum())} de {len(annual)}\n")
    print("Contrastes (diferencia de rentabilidad anualizada, t de Newey-West, IC 95 % bootstrap):")
    for q in tests[6:]:
        sig = "significativa" if (q["lo"] > 0 or q["hi"] < 0) else "no significativa"
        print(f"  {q['a']} menos {q['b']}: {gr.num(100 * q['diff'])} pp, t {gr.num(q['t'])}, "
              f"[{gr.num(100 * q['lo'], 1)}; {gr.num(100 * q['hi'], 1)}], gana {q['wins']} de {q['years']} años, {sig}")
    d1, d2 = tests[6]["diff"], tests[7]["diff"]
    print(f"\nReparto de la ventaja del control sobre SPY ({gr.num(100 * tests[4]['diff'])} pp):")
    print(f"  equiponderar (RSP menos SPY) {gr.num(100 * d1)} pp + supervivencia y resto (control menos RSP) {gr.num(100 * d2)} pp"
          f" = {gr.num(100 * (d1 + d2))} pp")
    print("\nTramos (rentabilidad acumulada, %):")
    print(pd.DataFrame(tramos)[["Tramo", gr.NAMES["SPY"], gr.NAMES["RSP"], gr.NAMES["Control"]]].to_string(index=False))
    print("\nVaR de RSP (%):", {k: x for k, x in var_rows[3].items() if k != "Cartera"})
    print(f"\nTablas y rsp_cifras.json en {out}")


if __name__ == "__main__":
    main()
