#!/usr/bin/env python3
"""Tablas y figuras del capítulo de resultados a partir de los CSV del motor `tfg`.

Uso:
    python3 generar_resultados.py <carpeta_resultados> <carpeta_salida> [--coste-base 10]

Entrada (carpeta del motor): metrics.csv, var.csv, exceptions.csv, exceptions_pooled.csv,
choices.csv, breakevens.csv. Opcional: curves.csv (scenario,arm,cost_bp,date,net_return),
que activa las curvas de valor y las caídas.

Salida:
    tablas/tNN_*.csv   Tablas ya formateadas (coma decimal, separador ";", UTF-8 con BOM, abren
                       directamente en Excel en español).
    figuras/figNN_*.png  Figuras a 300 ppp, de 15 cm de ancho (el ancho útil de la plantilla).
    leyendas.txt       Título y fuente propuestos para cada tabla y figura.

Dependencias: pandas, numpy y matplotlib.
Convenciones: las rentabilidades de los CSV son fracciones (0,08 = 8 %). La rentabilidad anualizada
(CAGR) de un tramo corto no es interpretable, así que en los tramos de régimen se usa la
rentabilidad acumulada (1 + CAGR)^(n/252) - 1.
"""
import argparse
import sys
from pathlib import Path

import matplotlib
import matplotlib.ticker

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402
from matplotlib.legend_handler import HandlerTuple  # noqa: E402
from matplotlib.ticker import FuncFormatter  # noqa: E402

DAYS = 252
ARMS = ["Crossover", "Momentum", "Control", "SPY"]
NAMES = {"Crossover": "Cruce de medias", "Momentum": "Momentum", "Control": "Control equiponderada",
         "SPY": "SPY"}
# Paleta categórica validada (azul, naranja, verde) y gris para el índice. Además cada cartera
# lleva su propio trazo y marcador, para que se distingan también en blanco y negro.
COLOR = {"Crossover": "#2a78d6", "Momentum": "#eb6834", "Control": "#1baf7a", "SPY": "#3b3a37"}
STYLE = {"Crossover": "-", "Momentum": "--", "Control": "-.", "SPY": ":"}
MARK = {"Crossover": "o", "Momentum": "s", "Control": "^", "SPY": "D"}
SCENARIO_LABEL = {"main": "Anchored 2008-2024", "rolling": "2011-2024", "skip_month": "Con salto"}
SOURCE = "Fuente: elaboración propia con datos de Yahoo Finance y FRED."


# ------------------------------------------------------------------------------ formato
def num(x, d=2):
    """Número con coma decimal y punto de millares. Vacío o NaN se escribe n.d."""
    if x is None or (isinstance(x, float) and np.isnan(x)) or pd.isna(x):
        return "n.d."
    return f"{x:,.{d}f}".replace(",", "§").replace(".", ",").replace("§", ".")


def pct(x, d=2):
    return num(100.0 * x, d) if not pd.isna(x) else "n.d."


def date_es(iso):
    y, m, d = str(iso).split("-")
    return f"{d}/{m}/{y}"


def cum(row):
    """Rentabilidad acumulada del tramo a partir del CAGR y el número de sesiones."""
    return (1.0 + row["cagr"]) ** (row["n"] / DAYS) - 1.0


# ------------------------------------------------------------------------------ lectura
def load(folder):
    folder = Path(folder)
    required = ["metrics", "choices", "breakevens"]
    optional = ["var", "exceptions", "exceptions_pooled"]
    missing = [n for n in required if not (folder / f"{n}.csv").exists()]
    if missing:
        sys.exit(f"Faltan ficheros en {folder}: " + ", ".join(f"{n}.csv" for n in missing))
    data = {}
    for n in required + optional:
        path = folder / f"{n}.csv"
        if path.exists():
            data[n] = pd.read_csv(path)
            if "confidence" in data[n]:
                data[n]["confidence"] = data[n]["confidence"].round(4)
        else:
            data[n] = None
            print(f"No está {n}.csv: se omiten las salidas que dependen de él")
    curves = folder / "curves.csv"
    data["curves"] = pd.read_csv(curves, parse_dates=["date"]) if curves.exists() else None
    return data


def pick(m, scenario, arm, cost, scope="full", label=None):
    if arm == "SPY":
        cost = 0
    q = m[(m.scenario == scenario) & (m.arm == arm) & np.isclose(m.cost_bp, cost) & (m.scope == scope)]
    if label is not None:
        q = q[q.label.astype(str) == str(label)]
    if len(q) != 1:
        raise KeyError(f"se esperaba una fila para {scenario}/{arm}/{cost}/{scope}/{label} y hay {len(q)}")
    return q.iloc[0]


# ------------------------------------------------------------------------------ tablas
class Out:
    def __init__(self, folder):
        self.tables = Path(folder) / "tablas"
        self.figures = Path(folder) / "figuras"
        self.tables.mkdir(parents=True, exist_ok=True)
        self.figures.mkdir(parents=True, exist_ok=True)
        for old in list(self.tables.glob("t[0-9][0-9]_*.csv")) + list(self.figures.glob("fig[0-9][0-9]_*.png")):
            old.unlink()  # evita restos de ejecuciones anteriores con otra numeración
        self.captions = []
        self.n_table = 0
        self.n_fig = 0

    def table(self, df, slug, title, note=None):
        self.n_table += 1
        name = f"t{self.n_table:02d}_{slug}.csv"
        df.to_csv(self.tables / name, sep=";", index=False, encoding="utf-8-sig")
        self.captions.append(f"Tabla {self.n_table}. {title}\n{note + ' ' if note else ''}{SOURCE}\n[{name}]")

    def figure(self, fig, slug, title, note=None):
        self.n_fig += 1
        name = f"fig{self.n_fig:02d}_{slug}.png"
        fig.savefig(self.figures / name, dpi=300, bbox_inches="tight", facecolor="white")
        plt.close(fig)
        self.captions.append(f"Figura {self.n_fig}. {title}\n{note + ' ' if note else ''}{SOURCE}\n[{name}]")

    def write_captions(self):
        (Path(self.tables).parent / "leyendas.txt").write_text("\n\n".join(self.captions) + "\n", encoding="utf-8")


def perf_row(label, r, spy=False):
    blank = "—"
    return {
        "Cartera": label,
        "Rentab. anualizada (%)": pct(r.cagr),
        "Volatilidad (%)": pct(r.volatility),
        "Sharpe": num(r.sharpe),
        "Alfa de Jensen (%)": blank if spy else pct(r.alpha),
        "t del alfa": blank if spy else num(r.alpha_t),
        "Beta": blank if spy else num(r.beta),
        "R²": blank if spy else num(r.r2),
        "Tracking error (%)": blank if spy else pct(r.tracking_error),
        "Ratio de información": blank if spy else num(r.information_ratio),
        "Pérdida máxima (%)": pct(r.max_drawdown),
        "Rentab. acumulada (%)": pct(cum(r), 1),
    }


def t_principal(m, out, cost):
    rows = [perf_row(NAMES[a], pick(m, "main", a, cost), a == "SPY") for a in ARMS]
    out.table(pd.DataFrame(rows), "resultados_principales",
              f"Rendimiento y riesgo fuera de muestra, anchored 2008-2024, con costes de {cost} pb por lado.",
              "El alfa y la beta son frente a SPY, con errores de Newey-West en el estadístico t.")


def t_costes(m, out, costs):
    rows = []
    for a in ARMS:
        for key, label, d in (("cagr", "Rentab. anualizada (%)", 2), ("sharpe", "Sharpe", 2)):
            row = {"Cartera": NAMES[a], "Medida": label}
            for c in costs:
                v = pick(m, "main", a, c)[key]
                row[f"{c} pb"] = pct(v) if key == "cagr" else num(v, d)
            rows.append(row)
    out.table(pd.DataFrame(rows), "sensibilidad_coste",
              "Sensibilidad a los costes de transacción, anchored 2008-2024.",
              "SPY no paga costes. En las estrategias cada nivel de coste repite la selección de parámetros.")


def breakeven_text(row):
    s = row.status
    if s == "crosses":
        return f"{num(row.cost_bp, 1)} pb"
    if s == "always_above":
        return "más de 50 pb"
    if s == "always_below":
        return "no supera ni sin costes"
    return "n.d."


def arm_es(arm):
    return (arm.replace("Crossover", "Cruce de medias").replace("anchored", "(anchored)")
            .replace("rolling", "(rolling)").replace("skip", "con salto").replace("  ", " "))


def t_umbral(b, out):
    rows = []
    for (scenario, arm), g in b.groupby(["scenario", "arm"], sort=False):
        row = {"Escenario": SCENARIO_LABEL.get(scenario, scenario), "Cartera": arm_es(arm)}
        for _, r in g.iterrows():
            row[f"{'Rentabilidad' if r.measure == 'cagr' else 'Sharpe'} frente a {NAMES[r.versus] if r.versus != 'SPY' else 'SPY'}"] = breakeven_text(r)
        rows.append(row)
    out.table(pd.DataFrame(rows), "umbral_coste",
              "Coste por lado al que la ventaja de cada estrategia se anula.",
              "Se interpola linealmente entre los cinco niveles probados. Más de 50 pb significa que sigue por encima en todos.")


def t_anual(m, out, cost):
    years = sorted(m[(m.scenario == "main") & (m.scope == "year")].label.astype(int).unique())
    rows, wins = [], {a: 0 for a in ARMS}
    for y in years:
        vals = {a: pick(m, "main", a, cost, "year", y).cagr for a in ARMS}
        rows.append({"Año": str(y), **{NAMES[a]: pct(vals[a], 1) for a in ARMS}})
        for a in ARMS[:3]:
            wins[a] += vals[a] > vals["SPY"]
    rows.append({"Año": "Años que supera a SPY", **{NAMES[a]: str(wins[a]) for a in ARMS[:3]}, NAMES["SPY"]: "—"})
    out.table(pd.DataFrame(rows), "por_anio",
              f"Rentabilidad de cada año natural (%), anchored 2008-2024, con costes de {cost} pb por lado.")


def regime_label(row):
    a, b = str(row.label).split("/")
    return f"{date_es(a)} a {date_es(b)}"


def t_regimenes(m, out, cost):
    segs = m[(m.scenario == "main") & (m.arm == "Control") & np.isclose(m.cost_bp, cost) &
             m.scope.isin(["bull", "bear"])].sort_values("first_date")
    rows = []
    for _, s in segs.iterrows():
        kind = "Bajista" if s.scope == "bear" else "Alcista"
        tag = " *" if s.clipped == 1 else ""
        row = {"Tramo": f"{kind}, {regime_label(s)}{tag}", "Sesiones": str(int(s.n))}
        for a in ARMS:
            row[NAMES[a]] = pct(cum(pick(m, "main", a, cost, s.scope, s.label)), 1)
        rows.append(row)
    out.table(pd.DataFrame(rows), "regimenes_episodios",
              f"Rentabilidad acumulada (%) por tramo de mercado, con costes de {cost} pb por lado.",
              "Los mercados bajistas son caídas de SPY de más del 20 %. * El primer episodio empieza el 9 de octubre de 2007 y se recorta al inicio del periodo evaluado.")
    rows = []
    for scope, name in (("bull_all", "Todos los tramos alcistas"), ("bear_all", "Todos los tramos bajistas")):
        for a in ARMS:
            r = pick(m, "main", a, cost, scope, "all")
            # Con un exceso de rentabilidad negativo el Sharpe se invierte: menos volatilidad lo empeora.
            sharpe = num(r.sharpe) if scope == "bull_all" else "n.a."
            rows.append({"Régimen": name, "Cartera": NAMES[a], "Sesiones": str(int(r.n)),
                         "Rentab. anualizada (%)": pct(r.cagr, 1), "Volatilidad (%)": pct(r.volatility, 1),
                         "Sharpe": sharpe})
    out.table(pd.DataFrame(rows), "regimenes_agregados",
              f"Rentabilidad y riesgo por régimen de mercado, con costes de {cost} pb por lado.",
              "Los días de cada régimen se pegan en una sola serie. La anualización de tramos bajistas cortos es solo comparativa. "
              "En los tramos bajistas no se informa el Sharpe (n.a.), porque con un exceso de rentabilidad negativo "
              "menos volatilidad empeora el ratio y un valor mayor no indica una cartera mejor. "
              "La pérdida máxima no se informa en los agregados, porque pega episodios separados.")


def t_rolling(m, out, cost):
    rows = []
    for arm in ("Crossover anchored", "Crossover rolling", "Momentum anchored", "Momentum rolling", "Control", "SPY"):
        r = pick(m, "rolling", arm, cost)
        label = (arm.replace("Crossover", "Cruce de medias").replace("anchored", "(anchored)")
                 .replace("rolling", "(rolling 5 años)")) if arm not in ("Control", "SPY") else NAMES[arm]
        rows.append({"Cartera": label, "Rentab. anualizada (%)": pct(r.cagr), "Volatilidad (%)": pct(r.volatility),
                     "Sharpe": num(r.sharpe), "Alfa de Jensen (%)": "—" if arm == "SPY" else pct(r.alpha),
                     "t del alfa": "—" if arm == "SPY" else num(r.alpha_t),
                     "Pérdida máxima (%)": pct(r.max_drawdown)})
    out.table(pd.DataFrame(rows), "rolling_vs_anchored",
              f"Selección con ventana rolling de 5 años frente a anchored, 2011-2024, con costes de {cost} pb por lado.",
              "Las dos selecciones parten de liquidez en 2011 y pagan el mismo coste de entrada.")


def t_salto(m, out, cost):
    rows = []
    for scenario, arm, label in (("main", "Momentum", "Momentum (formación base)"),
                                 ("skip_month", "Momentum skip", "Momentum con salto de un mes")):
        r = pick(m, scenario, arm, cost)
        rows.append({"Variante": label, "Rentab. anualizada (%)": pct(r.cagr), "Volatilidad (%)": pct(r.volatility),
                     "Sharpe": num(r.sharpe), "Alfa de Jensen (%)": pct(r.alpha), "t del alfa": num(r.alpha_t),
                     "Pérdida máxima (%)": pct(r.max_drawdown)})
    out.table(pd.DataFrame(rows), "momentum_salto",
              f"Robustez del momentum al salto del último mes, anchored 2008-2024, con costes de {cost} pb por lado.")


def sweep_rows(m, cost):
    s = m[(m.scenario == "sweep") & (m.scope == "full") & np.isclose(m.cost_bp, cost)]
    return s


def t_barrido(m, out, cost):
    s = sweep_rows(m, cost)
    rows = []
    for family, prefix, wf in (("Cruce de medias", "MA(", "Crossover"), ("Momentum", "MOM(", "Momentum")):
        part = s[s.arm.str.startswith(prefix)].sort_values("sharpe", ascending=False)
        for _, r in part.iterrows():
            rows.append({"Estrategia": family, "Combinación": r.arm, "Rentab. anualizada (%)": pct(r.cagr),
                         "Sharpe": num(r.sharpe), "Pérdida máxima (%)": pct(r.max_drawdown)})
        w = pick(m, "main", wf, cost)
        rows.append({"Estrategia": family, "Combinación": "Walk-forward", "Rentab. anualizada (%)": pct(w.cagr),
                     "Sharpe": num(w.sharpe), "Pérdida máxima (%)": pct(w.max_drawdown)})
    out.table(pd.DataFrame(rows), "barrido_rejilla",
              f"Resultado de cada combinación de parámetros con parámetros fijos, 2008-2024, con costes de {cost} pb por lado.",
              "Ordenadas por Sharpe. La última fila de cada bloque es la estrategia con selección walk-forward.")


def t_var(v, out, cost):
    rows = []
    for a in ARMS:
        row = {"Cartera": NAMES[a]}
        for method, mname in (("historical", "Histórico"), ("parametric", "Paramétrico")):
            for c in (0.95, 0.99):
                q = v[(v.scenario == "main") & (v.arm == a) & np.isclose(v.cost_bp, 0 if a == "SPY" else cost) &
                      (v.method == method) & np.isclose(v.confidence, c)]
                row[f"{mname} {int(c * 100)} %"] = pct(q.iloc[0]["var"], 2)
        rows.append(row)
    out.table(pd.DataFrame(rows), "var_periodo",
              f"Valor en riesgo diario (%) de todo el periodo 2008-2024, con costes de {cost} pb por lado.",
              "Pérdida diaria que no se supera con la confianza indicada.")


def t_excepciones(p, out, cost):
    rows = []
    for scenario, arms in (("main", ["Crossover", "Momentum"]),
                           ("rolling", ["Crossover anchored", "Crossover rolling", "Momentum anchored", "Momentum rolling"]),
                           ("skip_month", ["Momentum skip"])):
        for arm in arms:
            row = {"Escenario": SCENARIO_LABEL[scenario], "Cartera": arm_es(arm)}
            for method, mname in (("historical", "Histórico"), ("parametric", "Paramétrico")):
                for c in (0.95, 0.99):
                    q = p[(p.scenario == scenario) & (p.arm == arm) & np.isclose(p.cost_bp, cost) &
                          (p.method == method) & np.isclose(p.confidence, c)]
                    r = q.iloc[0]
                    flag = " *" if r.understates_risk == 1 else ""
                    row[f"{mname} {int(c * 100)} %"] = f"{int(r.exceptions)} / {num(r.expected, 1)} (z = {num(r.z)}){flag}"
            rows.append(row)
    out.table(pd.DataFrame(rows), "excepciones_var",
              f"Excepciones del VaR fuera de muestra (observadas / esperadas), con costes de {cost} pb por lado.",
              "Cada año el VaR se estima con la ventana in-sample de la combinación elegida. * El z supera 2: el VaR infravalora el riesgo.")


def t_elecciones(c, out, cost):
    s = c[np.isclose(c.cost_bp, cost)]
    cols = [("main", "Crossover", "Cruce de medias"), ("main", "Momentum", "Momentum")]
    years = sorted(s[s.scenario == "main"].year.unique())
    rows = []
    for y in years:
        row = {"Año": str(y)}
        for scenario, arm, name in cols:
            q = s[(s.scenario == scenario) & (s.arm == arm) & (s.year == y)]
            row[name] = q.iloc[0].label + (" †" if q.iloc[0].by_mean == 1 else "")
        rows.append(row)
    out.table(pd.DataFrame(rows), "parametros_elegidos",
              f"Combinación elegida cada año por el walk-forward anchored, con costes de {cost} pb por lado.",
              "† Elegida por rentabilidad media neta, la regla de reserva cuando el criterio del Sharpe no discrimina.")
    rows = []
    for (scenario, arm), g in s.groupby(["scenario", "arm"], sort=False):
        g = g.sort_values("year")
        counts = g.label.value_counts()
        rows.append({"Escenario": SCENARIO_LABEL[scenario], "Cartera": arm_es(arm), "Años": str(len(g)),
                     "Cambios de combinación": str(int((g.label != g.label.shift()).sum() - 1)),
                     "Combinaciones distintas": str(g.label.nunique()),
                     "Más frecuente": f"{counts.index[0]} ({counts.iloc[0]} años)"})
    out.table(pd.DataFrame(rows), "estabilidad_parametros",
              f"Estabilidad de la selección de parámetros, con costes de {cost} pb por lado.")


# ------------------------------------------------------------------------------ figuras
def setup_style():
    plt.rcParams.update({
        "font.family": "serif",
        "font.serif": ["Times New Roman", "Liberation Serif", "Nimbus Roman", "DejaVu Serif"],
        "font.size": 9, "axes.labelsize": 9, "legend.fontsize": 8, "xtick.labelsize": 8, "ytick.labelsize": 8,
        "axes.spines.top": False, "axes.spines.right": False, "axes.linewidth": 0.6,
        "axes.edgecolor": "#52514e", "axes.grid": True, "grid.color": "#e4e3df", "grid.linewidth": 0.5,
        "axes.axisbelow": True, "lines.linewidth": 1.4, "savefig.facecolor": "white",
    })


def comma_axis(ax, which="y", d=0):
    fmt = FuncFormatter(lambda v, _: num(v, d))
    (ax.yaxis if which == "y" else ax.xaxis).set_major_formatter(fmt)


def legend_below(fig, ax, ncol=4):
    h, l = ax.get_legend_handles_labels()
    fig.legend(h, l, loc="lower center", ncol=ncol, frameon=False, bbox_to_anchor=(0.5, -0.02))


def f_anual(m, out, cost):
    """Barras de la diferencia anual con SPY: por encima de cero, la cartera gana a SPY ese año."""
    years = sorted(m[(m.scenario == "main") & (m.scope == "year")].label.astype(int).unique())
    spy = [pick(m, "main", "SPY", cost, "year", yr).cagr for yr in years]
    fig, ax = plt.subplots(figsize=(5.9, 3.0))
    width = 0.27
    x = np.array(years)
    for i, a in enumerate(ARMS[:3]):
        d = [100 * (pick(m, "main", a, cost, "year", yr).cagr - s) for yr, s in zip(years, spy)]
        ax.bar(x + (i - 1) * width, d, width * 0.9, color=COLOR[a], label=NAMES[a],
               hatch={"Crossover": "", "Momentum": "//", "Control": ".."}[a], edgecolor="white", linewidth=0.4)
    ax.axhline(0, color="#52514e", lw=0.6)
    ax.set_ylabel("Diferencia con SPY (puntos)")
    comma_axis(ax)
    ax.set_xticks(years[::2])
    ax.grid(axis="x", visible=False)
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    legend_below(fig, ax, ncol=3)
    out.figure(fig, "diferencia_anual_spy",
               f"Diferencia entre la rentabilidad de cada año natural y la de SPY, anchored 2008-2024, con costes de {cost} pb por lado.",
               "Una barra por encima de cero indica que la cartera supera a SPY ese año.")


def f_costes(m, out, costs):
    fig, axes = plt.subplots(1, 2, figsize=(5.9, 2.9))
    for ax, key, label, scale in ((axes[0], "cagr", "Rentabilidad anualizada (%)", 100), (axes[1], "sharpe", "Ratio de Sharpe", 1)):
        for a in ARMS:
            y = [scale * pick(m, "main", a, c)[key] for c in costs]
            ax.plot(costs, y, STYLE[a], color=COLOR[a], marker=MARK[a], ms=3.5, label=NAMES[a])
        ax.set_xlabel("Coste por lado (pb)")
        ax.set_ylabel(label)
        ax.set_xticks(costs)
        comma_axis(ax, d=1 if key == "cagr" else 2)
    fig.tight_layout(rect=(0, 0.1, 1, 1))
    legend_below(fig, axes[0])
    out.figure(fig, "sensibilidad_coste", "Rentabilidad y Sharpe según el coste de transacción, anchored 2008-2024.",
               "SPY no paga costes. Cada nivel de coste repite la selección de parámetros.")


def f_regimenes(m, out, cost):
    segs = m[(m.scenario == "main") & (m.arm == "Control") & np.isclose(m.cost_bp, cost) &
             (m.scope == "bear")].sort_values("first_date")
    if segs.empty:
        return
    fig, ax = plt.subplots(figsize=(5.9, 3.1))
    width = 0.19
    x = np.arange(len(segs))
    for i, a in enumerate(ARMS):
        vals = [100 * cum(pick(m, "main", a, cost, "bear", s.label)) for _, s in segs.iterrows()]
        bars = ax.bar(x + (i - 1.5) * width, vals, width * 0.88, color=COLOR[a], label=NAMES[a],
                      hatch={"Crossover": "", "Momentum": "//", "Control": "..", "SPY": "xx"}[a],
                      edgecolor="white", linewidth=0.5)
        for b, v in zip(bars, vals):
            ax.text(b.get_x() + b.get_width() / 2, v - 1.5, num(v, 0), ha="center", va="top", fontsize=6.5)
    ax.axhline(0, color="#52514e", lw=0.6)
    ax.set_xticks(x)
    ax.set_xticklabels([regime_label(s).replace(" a ", "\na ") + (" *" if s.clipped == 1 else "") for _, s in segs.iterrows()])
    ax.set_ylabel("Rentabilidad acumulada (%)")
    ax.set_ylim(ax.get_ylim()[0] - 6, 3)
    comma_axis(ax)
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    legend_below(fig, ax)
    out.figure(fig, "mercados_bajistas", f"Rentabilidad acumulada en cada mercado bajista, con costes de {cost} pb por lado.",
               "* El primer episodio se recorta al inicio del periodo evaluado.")


def f_barrido(m, out, cost):
    s = sweep_rows(m, cost)
    fig, axes = plt.subplots(1, 2, figsize=(5.9, 3.4), sharex=True)
    spy = pick(m, "main", "SPY", cost).sharpe
    ctl = pick(m, "main", "Control", cost).sharpe
    for ax, (prefix, wf, title) in zip(axes, (("MA(", "Crossover", "Cruce de medias"), ("MOM(", "Momentum", "Momentum"))):
        part = s[s.arm.str.startswith(prefix)].sort_values("sharpe")
        y = np.arange(len(part))
        ax.scatter(part.sharpe, y, color=COLOR[wf], s=22, zorder=3)
        ax.set_yticks(y)
        ax.set_yticklabels(part.arm, fontsize=7)
        w = pick(m, "main", wf, cost).sharpe
        ax.axvline(w, color=COLOR[wf], lw=1.1, ls="--")
        ax.axvline(spy, color=COLOR["SPY"], lw=1.0, ls=":")
        ax.axvline(ctl, color=COLOR["Control"], lw=1.0, ls="-.")
        ax.set_title(title, fontsize=9)
        ax.set_xlabel("Ratio de Sharpe")
        comma_axis(ax, "x", 2)
        ax.grid(axis="y", visible=False)
    handles = [plt.Line2D([], [], color="#52514e", marker="o", ls="", ms=4, label="Combinación fija"),
               plt.Line2D([], [], color="#52514e", ls="--", label="Walk-forward"),
               plt.Line2D([], [], color=COLOR["SPY"], ls=":", label="SPY"),
               plt.Line2D([], [], color=COLOR["Control"], ls="-.", label="Control equiponderada")]
    fig.tight_layout(rect=(0, 0.09, 1, 1))
    fig.legend(handles=handles, loc="lower center", ncol=4, frameon=False, bbox_to_anchor=(0.5, -0.02))
    out.figure(fig, "barrido_rejilla", f"Sharpe de cada combinación de parámetros fija, 2008-2024, con costes de {cost} pb por lado.")


def f_elecciones(m, c, out, cost):
    s = c[np.isclose(c.cost_bp, cost)]
    order = m[m.scenario == "sweep"].arm.drop_duplicates().tolist()
    fig, axes = plt.subplots(1, 2, figsize=(5.9, 3.2))
    for ax, (prefix, arm, rolling, title) in zip(axes, (("MA(", "Crossover", "Crossover rolling", "Cruce de medias"),
                                                      ("MOM(", "Momentum", "Momentum rolling", "Momentum"))):
        labels = [l for l in order if l.startswith(prefix)]
        pos = {l: i for i, l in enumerate(labels)}
        a = s[(s.scenario == "main") & (s.arm == arm)].sort_values("year")
        r = s[(s.scenario == "rolling") & (s.arm == rolling)].sort_values("year")
        ax.scatter(a.year, [pos[l] for l in a.label], s=42, facecolors="none", edgecolors=COLOR[arm], linewidths=1.2,
                   label="Anchored", zorder=3)
        ax.scatter(r.year, [pos[l] for l in r.label], s=12, color="#3b3a37", marker="s", label="Rolling 5 años", zorder=4)
        ax.set_yticks(range(len(labels)))
        ax.set_yticklabels(labels, fontsize=6.5)
        ax.set_title(title, fontsize=9)
        ax.set_xticks(range(2008, 2025, 4))
        ax.set_ylim(-0.6, len(labels) - 0.4)
    h, l = axes[0].get_legend_handles_labels()
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    fig.legend(h, l, loc="lower center", ncol=2, frameon=False, bbox_to_anchor=(0.5, -0.02))
    out.figure(fig, "parametros_elegidos", f"Combinación elegida cada año, con costes de {cost} pb por lado.",
               "El rolling solo existe desde 2011, el primer año con 5 años de histórico in-sample.")


def f_excepciones(p, out, cost):
    arms = ["Crossover", "Momentum"]
    groups = [("historical", 0.95, "Histórico\n95 %"), ("historical", 0.99, "Histórico\n99 %"),
              ("parametric", 0.95, "Paramétrico\n95 %"), ("parametric", 0.99, "Paramétrico\n99 %")]
    fig, ax = plt.subplots(figsize=(5.9, 3.0))
    width = 0.34
    x = np.arange(len(groups))
    exp = [p[(p.scenario == "main") & (p.arm == "Crossover") & np.isclose(p.cost_bp, cost) & (p.method == m_) &
             np.isclose(p.confidence, c_)].iloc[0].expected for m_, c_, _ in groups]
    labels = []
    for i, a in enumerate(arms):
        vals = []
        for method, conf, _ in groups:
            q = p[(p.scenario == "main") & (p.arm == a) & np.isclose(p.cost_bp, cost) & (p.method == method) &
                  np.isclose(p.confidence, conf)].iloc[0]
            vals.append(q)
        bars = ax.bar(x + (i - 0.5) * width, [v.exceptions for v in vals], width * 0.9, color=COLOR[a],
                      hatch="" if a == "Crossover" else "//", edgecolor="white", linewidth=0.5, label=NAMES[a])
        labels += [(b.get_x() + b.get_width() / 2, max(v.exceptions, e), v.z) for b, v, e in zip(bars, vals, exp)]
    ax.scatter(x, exp, marker="_", s=700, color="black", linewidths=1.6, zorder=5, label="Esperadas")
    top = max(max(exp), max(l[1] for l in labels)) * 1.15
    ax.set_ylim(0, top)
    # La etiqueta va por encima de lo más alto, la barra o la marca de las esperadas, para que no se pisen.
    for xb, yb, z in labels:
        ax.text(xb, yb + 0.02 * top, f"z = {num(z, 2)}", ha="center", va="bottom", fontsize=6.5)
    ax.set_xticks(x)
    ax.set_xticklabels([g[2] for g in groups])
    ax.set_ylabel(f"Excepciones ({num(vals[0].n, 0)} sesiones)")
    comma_axis(ax)
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    h, l = ax.get_legend_handles_labels()
    fig.legend(h, l, loc="lower center", ncol=3, frameon=False, bbox_to_anchor=(0.5, -0.02), handlelength=1.6, scatterpoints=1, markerscale=0.35)
    out.figure(fig, "excepciones_var", f"Excepciones del VaR fuera de muestra frente a las esperadas, con costes de {cost} pb por lado.",
               "Sobre cada barra, el estadístico z del contraste binomial. Un z mayor que 2 indica que el VaR infravalora el riesgo.")


def exc_year(e, cost, arm, method, conf):
    q = e[(e.scenario == "main") & (e.arm == arm) & np.isclose(e.cost_bp, cost) & (e.method == method) &
          np.isclose(e.confidence, conf)].sort_values("year")
    return q.set_index("year")


def t_exc_anual(e, out, cost):
    cols = [("historical", "Histórico"), ("parametric", "Paramétrico")]
    base = exc_year(e, cost, "Crossover", "historical", 0.99)
    rows = []
    for y in base.index:
        row = {"Año": str(y), "Sesiones": str(int(base.loc[y, "n"])), "Esperadas": num(base.loc[y, "expected"], 1)}
        for method, mname in cols:
            for arm in ("Crossover", "Momentum"):
                v = exc_year(e, cost, arm, method, 0.99).loc[y]
                row[f"{NAMES[arm]}, {mname}"] = str(int(v.exceptions))
        rows.append(row)
    tot = {"Año": "Total", "Sesiones": str(int(base.n.sum())), "Esperadas": num(base.expected.sum(), 1)}
    for method, mname in cols:
        for arm in ("Crossover", "Momentum"):
            tot[f"{NAMES[arm]}, {mname}"] = str(int(exc_year(e, cost, arm, method, 0.99).exceptions.sum()))
    rows.append(tot)
    out.table(pd.DataFrame(rows), "excepciones_por_anio",
              f"Excepciones del VaR al 99 % en cada año, anchored 2008-2024, con costes de {cost} pb por lado.",
              "Las excepciones se concentran en 2008 y 2020.")


def f_exc_anual(e, out, cost):
    fig, axes = plt.subplots(1, 2, figsize=(5.9, 3.0), sharey=True)
    for ax, (method, title) in zip(axes, (("historical", "VaR histórico 99 %"), ("parametric", "VaR paramétrico 99 %"))):
        base = exc_year(e, cost, "Crossover", method, 0.99)
        years = base.index.to_numpy()
        width = 0.4
        for i, arm in enumerate(("Crossover", "Momentum")):
            v = exc_year(e, cost, arm, method, 0.99).exceptions.to_numpy()
            ax.bar(years + (i - 0.5) * width, v, width * 0.9, color=COLOR[arm], hatch="" if i == 0 else "//",
                   edgecolor="white", linewidth=0.4, label=NAMES[arm])
        ax.axhline(base.expected.mean(), color="black", lw=1.1, label="Esperadas (unas 2,5 al año)")
        ax.set_title(title, fontsize=9)
        ax.set_xticks(years[::4])
        ax.grid(axis="x", visible=False)
    axes[0].set_ylabel("Excepciones en el año")
    h, l = axes[0].get_legend_handles_labels()
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    fig.legend(h, l, loc="lower center", ncol=3, frameon=False, bbox_to_anchor=(0.5, -0.02))
    out.figure(fig, "excepciones_por_anio", f"Excepciones anuales del VaR al 99 %, con costes de {cost} pb por lado.",
               "La línea negra marca las excepciones esperadas cada año.")


PAIRS = [("Momentum", "SPY"), ("Momentum", "Control"), ("Crossover", "SPY"), ("Crossover", "Control"),
         ("Control", "SPY"), ("Momentum", "Crossover")]
BOOT_REPS, BOOT_BLOCK, BOOT_SEED = 5000, 21, 20261102


def nw_mean_t(x, lags):
    """Media de una serie y su estadístico t con errores de Newey-West (pesos de Bartlett)."""
    x = np.asarray(x, dtype=float)
    n = len(x)
    u = x - x.mean()
    s = u @ u / n
    for l in range(1, lags + 1):
        s += 2.0 * (1.0 - l / (lags + 1.0)) * (u[l:] @ u[:-l]) / n
    return x.mean(), x.mean() / np.sqrt(s / n)


def cagr_of(x):
    return np.exp(np.log1p(x).sum() * DAYS / len(x)) - 1.0


def paired_returns(curves, cost):
    r = curves_for(curves, "main", cost)
    return r


def pair_tests(r, lags):
    """Para cada par: diferencia de CAGR, t de Newey-West de la diferencia diaria y bootstrap por bloques."""
    rng = np.random.default_rng(BOOT_SEED)
    n = len(r)
    nb = int(np.ceil(n / BOOT_BLOCK))
    arr = {a: r[a].to_numpy() for a in r}
    draws = []
    for _ in range(BOOT_REPS):
        start = rng.integers(0, n, nb)
        draws.append(((start[:, None] + np.arange(BOOT_BLOCK)) % n).ravel()[:n])
    years = r.index.year
    annual = (1 + r).groupby(years).prod() - 1
    rows = []
    for a, b in PAIRS:
        diff = cagr_of(arr[a]) - cagr_of(arr[b])
        boot = np.array([cagr_of(arr[a][i]) - cagr_of(arr[b][i]) for i in draws])
        _, t = nw_mean_t(arr[a] - arr[b], lags)
        rows.append({"a": a, "b": b, "diff": diff, "t": t, "lo": np.percentile(boot, 2.5), "hi": np.percentile(boot, 97.5),
                     "p": float(np.mean(boot > 0)), "wins": int((annual[a] > annual[b]).sum()), "years": len(annual)})
    return rows


def t_pruebas(rows, out, cost):
    table = []
    for q in rows:
        sig = "sí" if (q["lo"] > 0 or q["hi"] < 0) else "no"
        table.append({"Comparación": f"{NAMES[q['a']]} menos {NAMES[q['b']]}",
                      "Diferencia de rentab. anualizada (pt)": num(100 * q["diff"], 2),
                      "t de Newey-West": num(q["t"]),
                      "IC 95 % bootstrap (pt)": f"[{num(100 * q['lo'], 1)}; {num(100 * q['hi'], 1)}]",
                      "Réplicas con diferencia positiva (%)": num(100 * q["p"], 0),
                      "Años en que gana": f"{q['wins']} de {q['years']}",
                      "IC excluye 0": sig})
    out.table(pd.DataFrame(table), "pruebas_diferencias",
              f"Contraste de la diferencia de rentabilidad entre carteras, anchored 2008-2024, con costes de {cost} pb por lado.",
              f"El t usa la diferencia diaria de rentabilidad con errores de Newey-West. El intervalo sale de un bootstrap por bloques "
              f"circulares de {BOOT_BLOCK} sesiones con {BOOT_REPS:,} réplicas".replace(",", ".") +
              ". No usa el tipo libre de riesgo, que se cancela en la diferencia.")


def f_pruebas(rows, out, cost):
    fig, ax = plt.subplots(figsize=(5.9, 3.0))
    labels = [f"{NAMES[q['a']]} menos {NAMES[q['b']]}" for q in rows][::-1]
    y = np.arange(len(rows))
    d = np.array([100 * q["diff"] for q in rows])[::-1]
    lo = np.array([100 * q["lo"] for q in rows])[::-1]
    hi = np.array([100 * q["hi"] for q in rows])[::-1]
    # Significativa si el intervalo no contiene el cero, el mismo criterio que la columna "IC excluye 0" de la tabla.
    sig = [(q["lo"] > 0 or q["hi"] < 0) for q in rows][::-1]
    dark, light = "#3b3a37", "#a3a29d"
    for yi, di, l_, h_, s in zip(y, d, lo, hi, sig):
        c = dark if s else light
        ax.hlines(yi, l_, h_, color=c, lw=1.6 if s else 1.2)
        ax.scatter(di, yi, s=28, zorder=3, facecolors=c if s else "white", edgecolors=c, linewidths=1.2)
    ax.axvline(0, color="#52514e", lw=0.8, ls="--")
    ax.set_yticks(y)
    ax.set_yticklabels(labels, fontsize=7.5)
    ax.set_xlabel("Diferencia de rentabilidad anualizada (puntos)")
    comma_axis(ax, "x", 0)
    ax.grid(axis="y", visible=False)
    handles = [plt.Line2D([], [], color=dark, lw=1.6, marker="o", ms=5, label="IC al 95 % excluye el 0 (significativa)"),
               plt.Line2D([], [], color=light, lw=1.2, marker="o", ms=5, mfc="white", label="IC al 95 % incluye el 0")]
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    fig.legend(handles=handles, loc="lower center", ncol=2, frameon=False, bbox_to_anchor=(0.5, -0.02))
    out.figure(fig, "pruebas_diferencias", f"Diferencia de rentabilidad anualizada entre carteras con su intervalo de confianza al 95 %, con costes de {cost} pb por lado.",
               "El punto es la diferencia de CAGR y la barra el intervalo del bootstrap por bloques. "
               "En oscuro, las diferencias significativas.")


def curves_for(curves, scenario, cost):
    rows = {}
    for a in ARMS:
        c = 0 if a == "SPY" else cost
        q = curves[(curves.scenario == scenario) & (curves.arm == a) & np.isclose(curves.cost_bp, c)].sort_values("date")
        if q.empty:
            return None
        rows[a] = q.set_index("date").net_return
    return pd.DataFrame(rows)


BEAR_COLOR, BEAR_ALPHA, BEAR_LABEL = "#e4e3df", 0.7, "Mercado bajista de SPY"


def shade_bears(ax, m, cost):
    segs = m[(m.scenario == "main") & (m.arm == "Control") & np.isclose(m.cost_bp, cost) & (m.scope == "bear")]
    for _, s in segs.iterrows():
        ax.axvspan(pd.Timestamp(s.first_date), pd.Timestamp(s.last_date), color=BEAR_COLOR, alpha=BEAR_ALPHA, lw=0, zorder=0)


def bear_patch():
    """Muestra de la leyenda para las zonas de mercado bajista, con el mismo color que las bandas."""
    return plt.Rectangle((0, 0), 1, 1, facecolor=BEAR_COLOR, alpha=BEAR_ALPHA, edgecolor="#b5b4ae", lw=0.4)


def f_curvas(m, curves, out, cost):
    r = curves_for(curves, "main", cost)
    if r is None:
        print("curves.csv no tiene las carteras de main, se omiten las curvas")
        return
    eq = 100 * (1 + r).cumprod()
    start = eq.index[0] - pd.Timedelta(days=1)
    eq.loc[start] = 100.0
    eq = eq.sort_index()
    fig, ax = plt.subplots(figsize=(5.9, 3.1))
    shade_bears(ax, m, cost)
    for a in ARMS:
        ax.plot(eq.index, eq[a], STYLE[a], color=COLOR[a], label=NAMES[a], lw=1.3)
    ax.set_yscale("log")
    ticks = [t for t in (50, 100, 200, 400, 800, 1600) if eq.min().min() * 0.8 < t < eq.max().max() * 1.2]
    ax.set_yticks(ticks)
    ax.yaxis.set_minor_locator(matplotlib.ticker.NullLocator())
    ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _: num(v, 0)))
    ax.set_ylabel("Valor (inicio = 100, escala log.)")
    h, l = ax.get_legend_handles_labels()
    fig.tight_layout(rect=(0, 0.12, 1, 1))
    fig.legend(h + [bear_patch()], l + [BEAR_LABEL], loc="lower center", ncol=3, frameon=False,
               bbox_to_anchor=(0.5, -0.02))
    out.figure(fig, "curvas_de_valor", f"Evolución del valor de cada cartera fuera de muestra, con costes de {cost} pb por lado.",
               "Las zonas grises son los mercados bajistas de SPY.")
    dd = 100 * (eq / eq.cummax() - 1)
    fig, axes = plt.subplots(3, 1, figsize=(5.9, 5.4), sharex=True, sharey=True)
    for ax, a in zip(axes, ARMS[:3]):
        shade_bears(ax, m, cost)
        ax.plot(dd.index, dd["SPY"], ":", color=COLOR["SPY"], lw=0.9)
        ax.fill_between(dd.index, dd[a], 0, color=COLOR[a], alpha=0.45, lw=0)
        ax.plot(dd.index, dd[a], STYLE[a] if a != "Crossover" else "-", color=COLOR[a], lw=0.9)
        ax.set_title(NAMES[a], fontsize=9, loc="left")
        ax.set_ylabel("Caída (%)")
        comma_axis(ax)
    # La muestra de "cartera" lleva los tres colores de los paneles, para no confundirla con el gris de las bandas.
    cartera = tuple(plt.Rectangle((0, 0), 1, 1, color=COLOR[a], alpha=0.45, lw=0) for a in ARMS[:3])
    handles = [cartera, plt.Line2D([], [], color=COLOR["SPY"], ls=":", lw=1.2), bear_patch()]
    fig.tight_layout(rect=(0, 0.05, 1, 1))
    fig.legend(handles, ["Caída de la cartera de cada panel", "SPY (referencia)", BEAR_LABEL], loc="lower center",
               ncol=3, frameon=False, bbox_to_anchor=(0.5, -0.01), handlelength=2.6,
               handler_map={tuple: HandlerTuple(ndivide=None, pad=0)})
    out.figure(fig, "caidas", f"Caída de cada cartera respecto a su máximo previo, con costes de {cost} pb por lado.",
               "Las zonas grises son los mercados bajistas de SPY.")


def check_curves(m, curves, cost):
    """Las curvas deben reproducir la rentabilidad acumulada y la pérdida máxima de metrics.csv."""
    bad = 0
    for a in ARMS:
        c = 0 if a == "SPY" else cost
        q = curves[(curves.scenario == "main") & (curves.arm == a) & np.isclose(curves.cost_bp, c)].sort_values("date")
        if q.empty:
            continue
        eq = np.concatenate([[1.0], np.cumprod(1.0 + q.net_return.to_numpy())])
        r = pick(m, "main", a, cost)
        cum_c, dd_c = eq[-1] - 1.0, (eq / np.maximum.accumulate(eq) - 1.0).min()
        ok = abs(cum_c - cum(r)) < 1e-6 and abs(dd_c - r.max_drawdown) < 1e-6 and len(q) == int(r.n)
        if not ok:
            bad += 1
            print(f"AVISO: las curvas de {a} no coinciden con metrics.csv: acumulada {cum_c:.6f} frente a {cum(r):.6f}, "
                  f"pérdida máxima {dd_c:.6f} frente a {r.max_drawdown:.6f}, sesiones {len(q)} frente a {int(r.n)}")
    print("Comprobación de las curvas frente a metrics.csv: " + ("correcta" if bad == 0 else f"{bad} carteras no coinciden"))


# ------------------------------------------------------------------------------ principal
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("resultados")
    ap.add_argument("salida")
    ap.add_argument("--coste-base", type=int, default=10)
    args = ap.parse_args()

    d = load(args.resultados)
    m, cost = d["metrics"], args.coste_base
    costs = sorted(c for c in m[(m.scenario == "main") & (m.arm == "Crossover") & (m.scope == "full")].cost_bp.unique())
    out = Out(args.salida)
    setup_style()

    curves = d["curves"]
    rets = curves_for(curves, "main", cost) if curves is not None else None
    tests = None
    if curves is not None:
        check_curves(m, curves, cost)
        if rets is not None:
            tests = pair_tests(rets, int(pick(m, "main", "Momentum", cost).nw_lags))
    else:
        print("No hay curves.csv: se omiten las curvas de valor, las caídas y los contrastes entre carteras.")

    # Orden de lectura del capítulo: de lo general (curvas y resultados) a lo específico (riesgo y parámetros).
    t_principal(m, out, cost)
    if tests:
        t_pruebas(tests, out, cost)
    t_costes(m, out, costs)
    t_umbral(d["breakevens"], out)
    t_anual(m, out, cost)
    t_regimenes(m, out, cost)
    t_rolling(m, out, cost)
    t_salto(m, out, cost)
    t_barrido(m, out, cost)
    t_elecciones(d["choices"], out, cost)
    if d["var"] is not None:
        t_var(d["var"], out, cost)
    if d["exceptions_pooled"] is not None:
        t_excepciones(d["exceptions_pooled"], out, cost)
    if d["exceptions"] is not None:
        t_exc_anual(d["exceptions"], out, cost)

    if curves is not None and rets is not None:
        f_curvas(m, curves, out, cost)
    f_anual(m, out, cost)
    if tests:
        f_pruebas(tests, out, cost)
    f_costes(m, out, costs)
    f_regimenes(m, out, cost)
    f_barrido(m, out, cost)
    f_elecciones(m, d["choices"], out, cost)
    if d["exceptions_pooled"] is not None:
        f_excepciones(d["exceptions_pooled"], out, cost)
    if d["exceptions"] is not None:
        f_exc_anual(d["exceptions"], out, cost)

    out.write_captions()
    print(f"{out.n_table} tablas en {out.tables} y {out.n_fig} figuras en {out.figures}")


if __name__ == "__main__":
    main()
