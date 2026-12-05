"""Construye el Excel base de los cálculos del TFG (TFG_Excel_calculos.xlsx).

Uso, desde la raíz del repositorio:
    python3 excel/build_xlsx.py . excel/tablas_memoria TFG_Excel_calculos.xlsx

Entradas: curves.csv, metrics.csv, exceptions.csv, rsp_cifras.json del motor y los datos limpios
(benchmark.csv, rsp.csv, riskfree.csv). Todas las medidas se escriben como fórmulas de Excel.
"""
import json
import sys
from pathlib import Path

import pandas as pd
from openpyxl import Workbook
from openpyxl.comments import Comment
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter as L
from openpyxl.workbook.defined_name import DefinedName

REPO = Path(sys.argv[1])
TABLES = Path(sys.argv[2])
OUT = Path(sys.argv[3])
INS = Path(sys.argv[4]) if len(sys.argv) > 4 else Path(__file__).resolve().parent / "insumos"
RES = REPO / "resultados/oficial"
DATA = REPO / "data/clean"
COST = 10

FONT = "Arial"
F_BASE = Font(name=FONT, size=10)
F_IN = Font(name=FONT, size=10, color="0000FF")
F_BOLD = Font(name=FONT, size=10, bold=True)
F_TITLE = Font(name=FONT, size=13, bold=True)
F_NOTE = Font(name=FONT, size=9, italic=True, color="555555")
FILL_H = PatternFill("solid", fgColor="D9E1F2")
FILL_SEC = PatternFill("solid", fgColor="F2F2F2")
THIN = Side(style="thin", color="BFBFBF")
BOX = Border(bottom=THIN)
PCT, PCT1, RAT, DATE, INT = "0.00%", "0.0%", "0.00", "dd/mm/yyyy", "#,##0"

# ---------------------------------------------------------------- datos de entrada
curves = pd.read_csv(RES / "curves.csv", parse_dates=["date"])
metrics = pd.read_csv(RES / "metrics.csv")
exc = pd.read_csv(RES / "exceptions.csv")
cifras = json.load(open(RES / "rsp/rsp_cifras.json"))
bench = pd.read_csv(DATA / "benchmark.csv", parse_dates=["Date"], index_col="Date")["SPY"]
rspp = pd.read_csv(DATA / "rsp.csv", parse_dates=["Date"], index_col="Date")["RSP"]
rate = pd.read_csv(DATA / "riskfree.csv", parse_dates=["Date"], index_col="Date")["DTB3"]
umb_py = pd.read_csv(INS / "umbrales_var_control_spy.csv")
expo = pd.read_csv(INS / "exposicion_cruce.csv", parse_dates=["Date"], index_col="Date")["exposicion"]
rot = pd.read_csv(INS / "rotacion.csv", index_col="arm")["rotacion_anual"]


def curve(scen, arm, cost):
    q = curves[(curves.scenario == scen) & (curves.arm == arm) & (curves.cost_bp == cost)]
    return q.set_index("date").net_return.sort_index()


main = {a: curve("main", a, COST) for a in ["Crossover", "Momentum", "Control"]}
main["SPY"] = curve("main", "SPY", 0)
dates = main["SPY"].index
N = len(dates)
FIRST, LAST = 2, N + 1          # filas de datos en Datos y Calculos
for s in main.values():
    assert s.index.equals(dates)


def tfg_table(name):
    return pd.read_csv(TABLES / name, sep=";", dtype=str, keep_default_na=False)


def es(x):
    """Número de la memoria (coma decimal, punto de miles, signo menos tipográfico) a float."""
    x = x.strip().replace("−", "-").replace(".", "").replace(",", ".")
    return float(x)


wb = Workbook()


def style_ws(ws):
    ws.sheet_view.showGridLines = False


def put(ws, ref, value, font=F_BASE, fmt=None, fill=None, bold=False, align=None, comment=None):
    c = ws[ref]
    c.value = value
    c.font = Font(name=FONT, size=font.size, bold=bold or font.bold, italic=font.italic, color=font.color)
    if fmt:
        c.number_format = fmt
    if fill:
        c.fill = fill
    if align:
        c.alignment = align
    if comment:
        c.comment = Comment(comment, "TFG")
    return c


def header(ws, row, col, labels, widths=None):
    for i, lab in enumerate(labels):
        c = put(ws, f"{L(col + i)}{row}", lab, F_BOLD, fill=FILL_H,
                align=Alignment(wrap_text=True, vertical="center", horizontal="center"))
    if widths:
        for i, w in enumerate(widths):
            ws.column_dimensions[L(col + i)].width = w


def title(ws, text, note=None):
    put(ws, "A1", text, F_TITLE)
    if note:
        put(ws, "A2", note, F_NOTE)


# ---------------------------------------------------------------- Léeme (se rellena al final)
readme = wb.active
readme.title = "Leeme"

# ---------------------------------------------------------------- Parámetros
par = wb.create_sheet("Parametros")
style_ws(par)
title(par, "Parámetros comunes")
rows = [("Sesiones por año", 252, "Convención del motor (config.hpp) para anualizar."),
        ("Coste de transacción de las estrategias (pb por lado)", COST, "Escenario principal de la memoria. Solo informativo: las rentabilidades de Datos ya lo incluyen."),
        ("Nivel de confianza bajo del VaR", 0.95, "Tablas 9 y 10."),
        ("Nivel de confianza alto del VaR", 0.99, "Tablas 9, 10 y A.6."),
        ("Inversión de referencia de la prueba de estrés (dólares)", 100000, "Tabla 13."),
        ("Días por mes para contar meses", "=365.25/12", "Duración media de un mes, para la Tabla 12.")]
header(par, 4, 1, ["Parámetro", "Valor", "Nota"], [52, 12, 90])
for i, (a, v, n) in enumerate(rows):
    r = 5 + i
    put(par, f"A{r}", a)
    put(par, f"B{r}", v, F_IN if not str(v).startswith("=") else F_BASE)
    put(par, f"C{r}", n, F_NOTE)
for nm, ref in [("DIAS", "$B$5"), ("CONF_BAJA", "$B$7"), ("CONF_ALTA", "$B$8"), ("INVERSION", "$B$9"),
                ("DIAS_MES", "$B$10")]:
    wb.defined_names[nm] = DefinedName(nm, attr_text=f"Parametros!{ref}")
par["B7"].number_format = "0%"
par["B8"].number_format = "0%"
par["B9"].number_format = INT
par["B10"].number_format = "0.00"

# ---------------------------------------------------------------- Datos
ds = wb.create_sheet("Datos")
style_ws(ds)
heads = ["Fecha", "Año", "Precio SPY (ajustado)", "Precio RSP (ajustado)", "DTB3 bruto (%)", "DTB3 usado (%)",
         "Libre de riesgo diario", "Rentab. SPY", "Rentab. RSP", "Rentab. cruce de medias", "Rentab. momentum",
         "Rentab. control", "Régimen de mercado"]
header(ds, 1, 1, heads, [11, 6, 11, 11, 9, 9, 11, 11, 11, 11, 11, 11, 10])
ds.row_dimensions[1].height = 42
ds.freeze_panes = "B2"
COLS = {"Fecha": "A", "Año": "B", "rf": "G", "SPY": "H", "RSP": "I", "Crossover": "J", "Momentum": "K",
        "Control": "L", "Reg": "M"}
spy_p, rsp_p, dtb = bench.loc[dates], rspp.loc[dates], rate.loc[dates]
cr, mo, co = main["Crossover"].values, main["Momentum"].values, main["Control"].values
for i, d in enumerate(dates):
    r = FIRST + i
    ds.cell(r, 1, d.to_pydatetime()).number_format = DATE
    ds.cell(r, 2, f"=YEAR(A{r})")
    ds.cell(r, 3, float(spy_p.iloc[i])).font = F_IN
    ds.cell(r, 4, float(rsp_p.iloc[i])).font = F_IN
    v = dtb.iloc[i]
    if pd.notna(v):
        ds.cell(r, 5, float(v)).font = F_IN
    if r == FIRST:
        ds.cell(r, 6, f"=E{r}")
        for col in (7, 8, 9):
            ds.cell(r, col, 0).font = F_IN
    else:
        ds.cell(r, 6, f'=IF(E{r}="",F{r-1},E{r})')
        ds.cell(r, 7, f"=(1+F{r-1}/100)^(1/DIAS)-1")
        ds.cell(r, 8, f"=C{r}/C{r-1}-1")
        ds.cell(r, 9, f"=D{r}/D{r-1}-1")
    for col, arr in ((10, cr), (11, mo), (12, co)):
        ds.cell(r, col, float(arr[i])).font = F_IN
    ds.cell(r, 13, f'=IF(COUNTIFS(Tramos!$A$6:$A$11,"Bajista",Tramos!$D$6:$D$11,"<="&A{r},'
                   f'Tramos!$E$6:$E$11,">="&A{r})>0,"Bajista","Alcista")')
    for col in range(7, 13):
        ds.cell(r, col).number_format = "0.0000%"
    for col in (3, 4):
        ds.cell(r, col).number_format = "0.0000"
ds["G2"].comment = Comment("El primer día de la serie la rentabilidad de SPY y RSP y el tipo libre de riesgo valen 0, "
                           "igual que en el motor (no hay día anterior dentro del periodo).", "TFG")
ds["F2"].comment = Comment("DTB3 vacío en festivos de la Reserva Federal: se arrastra el último dato publicado.", "TFG")
ds["J1"].comment = Comment(f"Rentabilidad diaria neta de la cartera calculada por el motor en C++ (curves.csv, escenario "
                           f"principal, {COST} pb por lado). La construcción de la cartera no se repite en Excel.", "TFG")


def rng(col, sheet="Datos", a=FIRST, b=LAST):
    return f"{sheet}!${col}${a}:${col}${b}"


DATE_R = rng("A")
YEAR_R = rng("B")
REG_R = rng("M")
RF_R = rng("G")

# ---------------------------------------------------------------- Calculos
ca = wb.create_sheet("Calculos")
style_ws(ca)
ca.freeze_panes = "B3"
put(ca, "A1", "Columnas auxiliares por cartera: logaritmo, exceso sobre el libre de riesgo, diferencia con SPY y curva de caída", F_BOLD)
header(ca, 2, 1, ["Fecha"], [11])
ARMS = ["Crossover", "Momentum", "Control", "RSP", "SPY"]
NAME = {"Crossover": "Cruce de medias", "Momentum": "Momentum", "Control": "Control", "RSP": "RSP", "SPY": "SPY"}
CC = {}   # columnas auxiliares por cartera
col = 2
for a in ARMS:
    keys = ["ln", "ex"] + (["act"] if a != "SPY" else []) + ["W", "P", "DD", "PD"]
    CC[a] = {}
    for k in keys:
        CC[a][k] = L(col)
        col += 1
labels = {"ln": "ln(1+r)", "ex": "Exceso sobre libre de riesgo", "act": "Diferencia con SPY", "W": "Valor (inicio 1)",
          "P": "Máximo previo", "DD": "Caída desde el máximo", "PD": "Fecha del máximo"}
for a in ARMS:
    for k, c in CC[a].items():
        put(ca, f"{c}2", f"{NAME[a]}: {labels[k]}", F_BOLD, fill=FILL_H,
            align=Alignment(wrap_text=True, horizontal="center", vertical="center"))
        ca.column_dimensions[c].width = 12
ca.row_dimensions[2].height = 54
# Calculos usa las mismas filas que Datos para que los rangos coincidan (fila 2 = primera sesión).
# Por eso la cabecera está en la fila 2 y el título en la 1: los datos empiezan en la fila 2 en ambas hojas.
# Se sobrescribe la cabecera: Calculos empieza en la fila 3. Para mantener las filas alineadas se desplaza todo una fila.
OFF = 1   # Calculos fila = Datos fila + 1
CFIRST, CLAST = FIRST + OFF, LAST + OFF
for i in range(N):
    dr, r = FIRST + i, FIRST + i + OFF
    ca.cell(r, 1, f"=Datos!A{dr}").number_format = DATE
    for a in ARMS:
        R = f"Datos!{COLS[a]}{dr}"
        c = CC[a]
        ca[f"{c['ln']}{r}"] = f"=LN(1+{R})"
        ca[f"{c['ex']}{r}"] = f"={R}-Datos!G{dr}"
        if "act" in c:
            ca[f"{c['act']}{r}"] = f"={R}-Datos!H{dr}"
        if i == 0:
            ca[f"{c['W']}{r}"] = f"=1+{R}"
            ca[f"{c['P']}{r}"] = f"=MAX(1,{c['W']}{r})"
            ca[f"{c['PD']}{r}"] = f"=A{r}"
        else:
            ca[f"{c['W']}{r}"] = f"={c['W']}{r-1}*(1+{R})"
            ca[f"{c['P']}{r}"] = f"=MAX({c['P']}{r-1},{c['W']}{r})"
            ca[f"{c['PD']}{r}"] = f"=IF({c['W']}{r}>{c['P']}{r-1},A{r},{c['PD']}{r-1})"
        ca[f"{c['DD']}{r}"] = f"={c['W']}{r}/{c['P']}{r}-1"
        for k in ("ln", "ex", "act", "DD"):
            if k in c:
                ca[f"{c[k]}{r}"].number_format = "0.0000%"
        ca[f"{c['W']}{r}"].number_format = "0.0000"
        ca[f"{c['P']}{r}"].number_format = "0.0000"
        ca[f"{c['PD']}{r}"].number_format = DATE
ca["A1"].comment = Comment("La curva de valor empieza en 1 antes de la primera sesión, como en el motor. "
                           "Si dos caídas empatan, cuenta la primera.", "TFG")


def crng(a, k):
    return f"Calculos!${CC[a][k]}${CFIRST}:${CC[a][k]}${CLAST}"


def drng(a):
    return rng(COLS[a])


# ---------------------------------------------------------------- bloque CAPM con Newey-West
MAXLAG = 12


def capm_block(ws, top, left, label, ysheet, ycol, xsheet, xcol, a, b):
    """Regresión del exceso de la cartera (y) sobre el de SPY (x) con covarianza de Newey-West (Bartlett).

    Devuelve un dict con las celdas de alfa diaria, beta, R², t del alfa y retardos.
    """
    c0 = L(left)
    c1, c2, c3, c4 = L(left + 1), L(left + 2), L(left + 3), L(left + 4)
    Y = f"{ysheet}!${ycol}${a}:${ycol}${b}"
    X = f"{xsheet}!${xcol}${a}:${xcol}${b}"
    put(ws, f"{c0}{top}", label, F_BOLD, fill=FILL_SEC)
    for cc in (c1, c2, c3, c4):
        ws[f"{cc}{top}"].fill = FILL_SEC
    items = [("Sesiones (n)", f"=COUNT({Y})", INT),
             ("Suma de x", f"=SUM({X})", "0.000000"),
             ("Suma de x²", f"=SUMSQ({X})", "0.000000"),
             ("Alfa diaria (a)", f"=INTERCEPT({Y},{X})", "0.0000000"),
             ("Beta (b)", f"=SLOPE({Y},{X})", "0.0000"),
             ("R²", f"=RSQ({Y},{X})", "0.0000"),
             ("Retardos de Newey-West (L)", None, "0"),
             ("Determinante de X'X", None, "0.000000"),
             ("(X'X)⁻¹ [1,1]", None, "0.000000"),
             ("(X'X)⁻¹ [1,2]", None, "0.000000"),
             ("(X'X)⁻¹ [2,2]", None, "0.000000")]
    cell = {}
    for i, (lab, f, fmt) in enumerate(items):
        r = top + 1 + i
        put(ws, f"{c0}{r}", lab)
        cell[lab] = f"${c1}${r}"
    n, sx, sxx = cell["Sesiones (n)"], cell["Suma de x"], cell["Suma de x²"]
    al, be = cell["Alfa diaria (a)"], cell["Beta (b)"]
    det = cell["Determinante de X'X"]
    forms = {"Retardos de Newey-West (L)": f"=INT(4*({n}/100)^(2/9))",
             "Determinante de X'X": f"={n}*{sxx}-{sx}^2",
             "(X'X)⁻¹ [1,1]": f"={sxx}/{det}",
             "(X'X)⁻¹ [1,2]": f"=-{sx}/{det}",
             "(X'X)⁻¹ [2,2]": f"={n}/{det}"}
    for i, (lab, f, fmt) in enumerate(items):
        r = top + 1 + i
        put(ws, f"{c1}{r}", f if f else forms[lab], fmt=fmt)
    Lc = cell["Retardos de Newey-West (L)"]
    r0 = top + 1 + len(items) + 1
    header(ws, r0, left, ["Retardo l", "Peso de Bartlett", "Término S[1,1]", "Término S[1,2]", "Término S[2,2]"])
    for l in range(0, MAXLAG + 1):
        r = r0 + 1 + l
        put(ws, f"{c0}{r}", l, fmt="0")
        if l == 0:
            put(ws, f"{c1}{r}", 1, fmt="0.000")
            u = f"({Y}-{al}-{be}*{X})"
            put(ws, f"{c2}{r}", f"=SUMPRODUCT({u}^2)", fmt="0.000E+00")
            put(ws, f"{c3}{r}", f"=SUMPRODUCT({u}^2*{X})", fmt="0.000E+00")
            put(ws, f"{c4}{r}", f"=SUMPRODUCT(({u}*{X})^2)", fmt="0.000E+00")
        else:
            Yt = f"{ysheet}!${ycol}${a + l}:${ycol}${b}"
            Xt = f"{xsheet}!${xcol}${a + l}:${xcol}${b}"
            Yl = f"{ysheet}!${ycol}${a}:${ycol}${b - l}"
            Xl = f"{xsheet}!${xcol}${a}:${xcol}${b - l}"
            ut, ul = f"({Yt}-{al}-{be}*{Xt})", f"({Yl}-{al}-{be}*{Xl})"
            put(ws, f"{c1}{r}", f"=IF({c0}{r}<={Lc},1-{c0}{r}/({Lc}+1),0)", fmt="0.000")
            put(ws, f"{c2}{r}", f"=2*SUMPRODUCT({ut}*{ul})", fmt="0.000E+00")
            put(ws, f"{c3}{r}", f"=SUMPRODUCT({ut}*{ul}*({Xt}+{Xl}))", fmt="0.000E+00")
            put(ws, f"{c4}{r}", f"=2*SUMPRODUCT({ut}*{Xt}*{ul}*{Xl})", fmt="0.000E+00")
    rl0, rl1 = r0 + 1, r0 + 1 + MAXLAG
    w = f"${c1}${rl0}:${c1}${rl1}"
    r = rl1 + 2
    out = {}
    A00, A01, A11 = cell["(X'X)⁻¹ [1,1]"], cell["(X'X)⁻¹ [1,2]"], cell["(X'X)⁻¹ [2,2]"]
    fin = [("S[1,1]", f"=SUMPRODUCT({w},${c2}${rl0}:${c2}${rl1})", "0.000E+00"),
           ("S[1,2]", f"=SUMPRODUCT({w},${c3}${rl0}:${c3}${rl1})", "0.000E+00"),
           ("S[2,2]", f"=SUMPRODUCT({w},${c4}${rl0}:${c4}${rl1})", "0.000E+00")]
    for i, (lab, f, fmt) in enumerate(fin):
        put(ws, f"{c0}{r + i}", lab)
        put(ws, f"{c1}{r + i}", f, fmt=fmt)
        out[lab] = f"${c1}${r + i}"
    S00, S01, S11 = out["S[1,1]"], out["S[1,2]"], out["S[2,2]"]
    more = [("Varianza del alfa diaria", f"={A00}^2*{S00}+2*{A00}*{A01}*{S01}+{A01}^2*{S11}", "0.000E+00"),
            ("Varianza de la beta", f"={A01}^2*{S00}+2*{A01}*{A11}*{S01}+{A11}^2*{S11}", "0.000E+00")]
    r2 = r + len(fin)
    for i, (lab, f, fmt) in enumerate(more):
        put(ws, f"{c0}{r2 + i}", lab)
        put(ws, f"{c1}{r2 + i}", f, fmt=fmt)
        out[lab] = f"${c1}${r2 + i}"
    r3 = r2 + len(more)
    res = [("Alfa de Jensen anual", f"={al}*DIAS", PCT),
           ("t del alfa", f"={al}/SQRT({out['Varianza del alfa diaria']})", RAT),
           ("t de la beta", f"={be}/SQRT({out['Varianza de la beta']})", RAT)]
    for i, (lab, f, fmt) in enumerate(res):
        put(ws, f"{c0}{r3 + i}", lab, F_BOLD)
        put(ws, f"{c1}{r3 + i}", f, fmt=fmt, bold=True)
        out[lab] = f"${c1}${r3 + i}"
    out.update(alpha_d=al, beta=be, r2=cell["R²"], lags=Lc, n=n)
    ws.column_dimensions[c0].width = 26
    for cc in (c1, c2, c3, c4):
        ws.column_dimensions[cc].width = 13
    return out


cp = wb.create_sheet("CAPM")
style_ws(cp)
title(cp, "Alfa de Jensen y beta: regresión del exceso de cada cartera sobre el de SPY con errores de Newey-West",
      "y = exceso diario de la cartera, x = exceso diario de SPY. u = y − a − b·x. "
      "S suma los términos de cada retardo con su peso de Bartlett. Var = (X'X)⁻¹ S (X'X)⁻¹.")
CAPM = {}
for j, a in enumerate(["Crossover", "Momentum", "Control", "RSP"]):
    CAPM[a] = capm_block(cp, 4, 1 + 6 * j, NAME[a], "Calculos", CC[a]["ex"], "Calculos", CC["SPY"]["ex"],
                         CFIRST, CLAST)

# ---------------------------------------------------------------- Principales (Tabla 4)
pr = wb.create_sheet("T4_Principales")
style_ws(pr)
title(pr, f"Tabla 4. Rendimiento y riesgo fuera de muestra, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "Todas las cifras se calculan con fórmulas sobre las hojas Datos, Calculos y CAPM.")
order = ["Crossover", "Momentum", "Control", "RSP", "SPY"]
header(pr, 4, 1, ["Medida"] + [NAME[a] for a in order], [30, 15, 15, 15, 15, 15])
meas = ["Sesiones", "Rentabilidad anualizada", "Volatilidad", "Ratio de Sharpe", "Alfa de Jensen",
        "Estadístico t del alfa", "Beta", "R²", "Tracking error", "Ratio de información", "Pérdida máxima",
        "Rentabilidad acumulada"]
fmts = [INT, PCT, PCT, RAT, PCT, RAT, RAT, RAT, PCT, RAT, PCT, PCT1]
P4 = {}
for i, mname in enumerate(meas):
    r = 5 + i
    put(pr, f"A{r}", mname)
    for j, a in enumerate(order):
        c = L(2 + j)
        R, Ln, Ex = drng(a), crng(a, "ln"), crng(a, "ex")
        f = {"Sesiones": f"=COUNT({R})",
             "Rentabilidad anualizada": f"=EXP(SUM({Ln})*DIAS/{c}$5)-1",
             "Volatilidad": f"=STDEV({R})*SQRT(DIAS)",
             "Ratio de Sharpe": f"=AVERAGE({Ex})*DIAS/(STDEV({Ex})*SQRT(DIAS))",
             "Pérdida máxima": f"=MIN({crng(a, 'DD')})",
             "Rentabilidad acumulada": f"=EXP(SUM({Ln}))-1"}.get(mname)
        if a != "SPY":
            Act = crng(a, "act")
            cap = CAPM[a]
            f = f or {"Alfa de Jensen": f"=CAPM!{cap['Alfa de Jensen anual']}",
                      "Estadístico t del alfa": f"=CAPM!{cap['t del alfa']}",
                      "Beta": f"=CAPM!{cap['beta']}",
                      "R²": f"=CAPM!{cap['r2']}",
                      "Tracking error": f"=STDEV({Act})*SQRT(DIAS)",
                      "Ratio de información": f"=AVERAGE({Act})*DIAS/{c}{5 + meas.index('Tracking error')}"}[mname]
        if f is None:
            put(pr, f"{c}{r}", "No aplica", align=Alignment(horizontal="right"))
        else:
            put(pr, f"{c}{r}", f, fmt=fmts[i])
        P4[(a, mname)] = f"T4_Principales!${c}${r}"

# valores publicados y del motor
t4 = tfg_table("t_ch4_principales.csv").set_index("Medida")
pubmap = {"Rentabilidad anualizada": ("Rentabilidad anualizada (%)", 100, 4),
          "Volatilidad": ("Volatilidad (%)", 100, 4), "Ratio de Sharpe": ("Ratio de Sharpe", 1, 2),
          "Alfa de Jensen": ("Alfa de Jensen anualizado (%)", 100, 4), "Estadístico t del alfa": ("Estadístico *t* del alfa", 1, 2),
          "Beta": ("Beta", 1, 2), "R²": ("R²", 1, 2), "Tracking error": ("Tracking error (%)", 100, 4),
          "Ratio de información": ("Ratio de información", 1, 2), "Pérdida máxima": ("Pérdida máxima (%)", 100, 4),
          "Rentabilidad acumulada": ("Rentabilidad acumulada (%)", 100, 3)}
colmap = {"Crossover": "Cruce de medias", "Momentum": "Momentum", "Control": "Control", "RSP": "RSP", "SPY": "SPY"}
engkey = {"Rentabilidad anualizada": "cagr", "Volatilidad": "volatility", "Ratio de Sharpe": "sharpe",
          "Alfa de Jensen": "alpha", "Estadístico t del alfa": "alpha_t", "Beta": "beta", "R²": "r2",
          "Tracking error": "tracking_error", "Ratio de información": "information_ratio",
          "Pérdida máxima": "max_drawdown"}


def eng(a, k):
    if a == "RSP":
        return cifras["medidas"]["RSP"][k]
    cost = 0 if a == "SPY" else COST
    row = metrics[(metrics.scenario == "main") & (metrics.arm == a) & (metrics.cost_bp == cost) & (metrics.scope == "full")]
    return float(row.iloc[0][k])


base = 5 + len(meas) + 2
put(pr, f"A{base}", "Comprobación con la memoria (Tabla 4)", F_BOLD)
header(pr, base + 1, 1, ["Valor publicado en la memoria"] + [NAME[a] for a in order])
header(pr, base + 1, 8, ["¿Coincide al redondear?"] + [NAME[a] for a in order], [None] * 0)
pr.column_dimensions["H"].width = 24
for c in "IJKLM":
    pr.column_dimensions[c].width = 12
for i, mname in enumerate(meas[1:]):
    r = base + 2 + i
    put(pr, f"A{r}", mname)
    put(pr, f"H{r}", mname)
    lab, scale, d = pubmap[mname]
    for j, a in enumerate(order):
        txt = t4.loc[lab, colmap[a]]
        c, cc = L(2 + j), L(9 + j)
        if txt == "No aplica":
            put(pr, f"{c}{r}", "No aplica", align=Alignment(horizontal="right"))
            put(pr, f"{cc}{r}", "", align=Alignment(horizontal="center"))
            continue
        put(pr, f"{c}{r}", es(txt) / scale, F_IN, fmt=fmts[meas.index(mname)])
        put(pr, f"{cc}{r}", f'=IF(ABS(ROUND({P4[(a, mname)]},{d})-{c}{r})<1E-9,"Sí","No")',
            align=Alignment(horizontal="center"))
base2 = base + 2 + len(meas) + 1
put(pr, f"A{base2}", "Comprobación con el motor en C++ (metrics.csv, precisión completa)", F_BOLD)
header(pr, base2 + 1, 1, ["Valor del motor"] + [NAME[a] for a in order])
header(pr, base2 + 1, 8, ["Diferencia Excel menos motor"] + [NAME[a] for a in order])
for i, mname in enumerate([m for m in meas if m in engkey]):
    r = base2 + 2 + i
    put(pr, f"A{r}", mname)
    put(pr, f"H{r}", mname)
    for j, a in enumerate(order):
        c, cc = L(2 + j), L(9 + j)
        if a == "SPY" and engkey[mname] in ("alpha", "alpha_t", "beta", "r2", "tracking_error", "information_ratio"):
            put(pr, f"{c}{r}", "No aplica", align=Alignment(horizontal="right"))
            continue
        put(pr, f"{c}{r}", eng(a, engkey[mname]), F_IN, fmt="0.000000000")
        put(pr, f"{cc}{r}", f"={P4[(a, mname)]}-{c}{r}", fmt="0.0E+00")
ENG_RANGE = f"T4_Principales!$I${base2 + 2}:$M${base2 + 11}"
put(pr, f"A{base2 + 13}", "RSP procede de rsp.py, que aplica las mismas fórmulas que el motor. El alfa de SPY sobre sí mismo no tiene sentido y no se usa.", F_NOTE)

# rotación y exposición (filas nuevas de la Tabla 4): vienen de la reimplementación en Python (insumos_python.py)
xs = wb.create_sheet("Exposicion")
style_ws(xs)
header(xs, 1, 1, ["Fecha", "Exposición a bolsa del cruce de medias"], [11, 18])
xs.row_dimensions[1].height = 42
xs.freeze_panes = "A2"
for i, (d, v) in enumerate(expo.items()):
    xs.cell(2 + i, 1, d.to_pydatetime()).number_format = DATE
    c = xs.cell(2 + i, 2, float(v)); c.font = F_IN; c.number_format = "0.0%"
xs["B1"].comment = Comment("Parte de la cartera invertida en acciones cada día (1 − liquidez), de la reimplementación en Python "
                           "del repositorio (insumos_python.py, a partir de verificacion/check_5.py).", "TFG")
XR = f"Exposicion!$B$2:$B${1 + len(expo)}"
rx = base2 + 15
put(pr, f"A{rx}", "Rotación y exposición a bolsa (filas finales de la Tabla 4)", F_BOLD)
header(pr, rx + 1, 1, ["Medida", "Cruce de medias", "Momentum", "Control", "Publicado: cruce", "Publicado: momentum",
                       "Publicado: control", "¿Coincide?"])
pr.row_dimensions[rx + 1].height = 30
put(pr, f"A{rx + 2}", "Rotación anual (veces)")
for j, a in enumerate(["Crossover", "Momentum", "Control"]):
    put(pr, f"{L(2 + j)}{rx + 2}", float(rot[a]), F_IN, fmt="0.00")
    put(pr, f"{L(5 + j)}{rx + 2}", es(t4.loc["Rotación anual (veces)", colmap[a]]), F_IN, fmt="0.0")
put(pr, f"H{rx + 2}", f'=IF(AND(ABS(ROUND(B{rx + 2},1)-E{rx + 2})<1E-9,ABS(ROUND(C{rx + 2},1)-F{rx + 2})<1E-9,'
                      f'ABS(ROUND(D{rx + 2},1)-G{rx + 2})<1E-9),"Sí","No")', align=Alignment(horizontal="center"))
pr[f"B{rx + 2}"].comment = Comment("Compras más ventas de cada año en proporción al valor de la cartera, media de 2008-2024. "
                                   "Copiado de insumos_python.py: Excel no tiene los pesos de cada acción.", "TFG")
put(pr, f"A{rx + 3}", "Exposición media a bolsa")
put(pr, f"B{rx + 3}", f"=AVERAGE({XR})", fmt="0.0%")
put(pr, f"C{rx + 3}", 1, fmt="0%")
put(pr, f"D{rx + 3}", 1, fmt="0%")
put(pr, f"E{rx + 3}", es(t4.loc["Exposición media a bolsa (%)", "Cruce de medias"]) / 100, F_IN, fmt="0%")
put(pr, f"H{rx + 3}", f'=IF(ABS(ROUND(B{rx + 3},2)-E{rx + 3})<1E-9,"Sí","No")', align=Alignment(horizontal="center"))
put(pr, f"A{rx + 4}", "Exposición mínima y máxima del cruce")
put(pr, f"B{rx + 4}", f"=MIN({XR})", fmt="0%")
put(pr, f"C{rx + 4}", f"=MAX({XR})", fmt="0%")
put(pr, f"A{rx + 5}", "El momentum y el control están siempre invertidos del todo. RSP y SPY no rotan: se mantienen sin operar.", F_NOTE)

# ---------------------------------------------------------------- Años (Figura 3)
an = wb.create_sheet("Anios")
style_ws(an)
title(an, "Rentabilidad de cada año natural y diferencia con SPY (Figura 3)",
      "Rentabilidad compuesta del año = exp(suma de ln(1+r) del año) − 1.")
yrs = list(range(dates[0].year, dates[-1].year + 1))
header(an, 4, 1, ["Año", "Sesiones"] + [NAME[a] for a in order] + [f"{NAME[a]} menos SPY" for a in order[:4]],
       [8, 10] + [13] * 9)
an.row_dimensions[4].height = 30
AY = {}
for i, y in enumerate(yrs):
    r = 5 + i
    put(an, f"A{r}", y, fmt="0")
    put(an, f"B{r}", f"=COUNTIF({YEAR_R},A{r})", fmt=INT)
    for j, a in enumerate(order):
        c = L(3 + j)
        put(an, f"{c}{r}", f"=EXP(SUMIFS({crng(a, 'ln')},{YEAR_R.replace('Datos!', 'Datos!')},$A{r}))-1", fmt=PCT)
    for j, a in enumerate(order[:4]):
        c = L(8 + j)
        put(an, f"{c}{r}", f"={L(3 + j)}{r}-$G{r}", fmt=PCT)
for j, a in enumerate(order):
    AY[a] = f"Anios!${L(3 + j)}$5:${L(3 + j)}${4 + len(yrs)}"
rt = 5 + len(yrs)
put(an, f"A{rt}", "Total", F_BOLD)
put(an, f"B{rt}", f"=SUM(B5:B{rt - 1})", fmt=INT, bold=True)
put(an, f"A{rt + 1}", "Años en que gana a SPY", F_BOLD)
for j, a in enumerate(order[:4]):
    c = L(8 + j)
    put(an, f"{c}{rt + 1}", f'=COUNTIF({c}5:{c}{rt - 1},">0")', fmt="0", bold=True)
# Los SUMIFS de años necesitan que Calculos y Datos tengan el mismo número de filas: ln está desplazado una fila.

# ---------------------------------------------------------------- Diferencias (Tabla 5)
df_ = wb.create_sheet("T5_Diferencias")
style_ws(df_)
title(df_, f"Tabla 5. Contraste de la diferencia de rentabilidad entre carteras, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "Diferencia de rentabilidad anualizada y t de Newey-West de la diferencia diaria (fórmulas). "
      "El intervalo del bootstrap por bloques (5.000 réplicas de 21 sesiones) se calcula en Python y se copia.")
pairs = [("Momentum", "SPY"), ("Crossover", "SPY"), ("Control", "SPY"), ("RSP", "SPY"),
         ("Momentum", "Control"), ("Crossover", "Control"), ("Control", "RSP"), ("Momentum", "Crossover")]
_t5 = tfg_table("t_ch4_diferencias.csv")
_lab = {"Crossover": "Cruce", "Momentum": "Momentum", "Control": "Control", "RSP": "RSP", "SPY": "SPY"}
for _i, (_a, _b) in enumerate(pairs):
    _c = _t5.iloc[_i]["Comparación"]
    assert _c.startswith(_lab[_a]) and _c.split()[-1] in (_lab[_b], _lab[_b].lower(), "cruce" if _b == "Crossover" else _lab[_b]), (_c, _a, _b)
plabel = {"Crossover": "Cruce", "Momentum": "Momentum", "Control": "Control", "RSP": "RSP", "SPY": "SPY"}
header(df_, 4, 1, ["Comparación", "Diferencia (pp)", "t de Newey-West", "IC 95 %: inferior (pp)",
                   "IC 95 %: superior (pp)", "Réplicas positivas", "Significativa", "Años en que gana"],
       [30, 12, 12, 13, 13, 12, 12, 12])
df_.row_dimensions[4].height = 30
boot = {(q["a"], q["b"]): q for q in cifras["contrastes"]}
NWr0 = 27
for i, (a, b) in enumerate(pairs):
    r = 5 + i
    put(df_, f"A{r}", tfg_table("t_ch4_diferencias.csv").iloc[i]["Comparación"])
    put(df_, f"B{r}", f"={P4[(a, 'Rentabilidad anualizada')]}-{P4[(b, 'Rentabilidad anualizada')]}", fmt=PCT)
    put(df_, f"C{r}", f"=$S${NWr0 + 2 + i}", fmt=RAT)
    q = boot[(a, b)]
    put(df_, f"D{r}", q["lo"], F_IN, fmt="0.0%")
    put(df_, f"E{r}", q["hi"], F_IN, fmt="0.0%")
    put(df_, f"F{r}", q["p"], F_IN, fmt="0%")
    put(df_, f"G{r}", f'=IF(AND(D{r}<=0,E{r}>=0),"No","Sí")', align=Alignment(horizontal="center"))
    put(df_, f"H{r}", f'=SUMPRODUCT(--({AY[a]}>{AY[b]}))&" de "&COUNT({AY[a]})', align=Alignment(horizontal="center"))
for c in "DEF":
    df_[f"{c}5"].comment = Comment("Bootstrap por bloques circulares de 21 sesiones, 5.000 réplicas, semilla fija "
                                   "(generar_resultados.py y rsp.py). Valor copiado: Excel no repite el remuestreo.", "TFG")
# comprobación
t5 = tfg_table("t_ch4_diferencias.csv")
rc = 5 + len(pairs) + 1
put(df_, f"A{rc}", "Comprobación con la memoria", F_BOLD)
header(df_, rc + 1, 1, ["Comparación", "Diferencia publicada (pp)", "t publicado", "¿Coincide la diferencia?",
                        "¿Coincide el t?", "¿Coincide el IC?"])
df_.row_dimensions[rc + 1].height = 30
for i, (a, b) in enumerate(pairs):
    r = rc + 2 + i
    row = t5.iloc[i]
    lo, hi = [es(x) for x in row["IC al 95 % (pp)"].split(" a ")]
    put(df_, f"A{r}", row["Comparación"])
    put(df_, f"B{r}", es(row["Diferencia (pp)"]) / 100, F_IN, fmt=PCT)
    put(df_, f"C{r}", es(row["*t* de Newey‑West"]), F_IN, fmt=RAT)
    put(df_, f"D{r}", f'=IF(ABS(ROUND(B{5 + i},4)-B{r})<1E-9,"Sí","No")', align=Alignment(horizontal="center"))
    put(df_, f"E{r}", f'=IF(ABS(ROUND(C{5 + i},2)-C{r})<1E-9,"Sí","No")', align=Alignment(horizontal="center"))
    put(df_, f"F{r}", f'=IF(AND(ABS(ROUND(D{5 + i},3)-{lo / 100})<1E-9,ABS(ROUND(E{5 + i},3)-{hi / 100})<1E-9),"Sí","No")',
        align=Alignment(horizontal="center"))
# bloque Newey-West de la media de la diferencia
put(df_, f"A{NWr0}", "t de Newey-West de la diferencia diaria d = r(A) − r(B): t = media / √(S/n), con S = (c₀ + 2·Σ w_l·c_l) / n", F_BOLD)
header(df_, NWr0 + 1, 1, ["Comparación", "Sesiones (n)", "Media diaria", "Retardos (L)", "c₀"] +
       [f"c{l}" for l in range(1, MAXLAG + 1)] + ["S", "t"])
for c in range(2, 6 + MAXLAG + 2):
    df_.column_dimensions[L(c)].width = max(df_.column_dimensions[L(c)].width or 0, 12)
for i, (a, b) in enumerate(pairs):
    r = NWr0 + 2 + i
    ca_, cb_ = COLS[a], COLS[b]
    RA, RB = rng(ca_), rng(cb_)
    put(df_, f"A{r}", f"{NAME[a]} menos {NAME[b]}")
    put(df_, f"B{r}", f"=COUNT({RA})", fmt=INT)
    put(df_, f"C{r}", f"=(SUM({RA})-SUM({RB}))/B{r}", fmt="0.000E+00")
    put(df_, f"D{r}", f"=INT(4*(B{r}/100)^(2/9))", fmt="0")
    put(df_, f"E{r}", f"=SUMPRODUCT(({RA}-{RB}-$C{r})^2)", fmt="0.000E+00")
    for l in range(1, MAXLAG + 1):
        At, Bt = rng(ca_, a=FIRST + l), rng(cb_, a=FIRST + l)
        Al, Bl = rng(ca_, b=LAST - l), rng(cb_, b=LAST - l)
        put(df_, f"{L(5 + l)}{r}", f"=SUMPRODUCT(({At}-{Bt}-$C{r})*({Al}-{Bl}-$C{r}))", fmt="0.000E+00")
    lagh = f"$F${NWr0 + 1}:${L(5 + MAXLAG)}${NWr0 + 1}"
    cs = f"F{r}:{L(5 + MAXLAG)}{r}"
    # pesos de Bartlett 1 − l/(L+1) para l ≤ L, a partir del número de retardo de la cabecera
    wts = "(COLUMN(" + cs + ")-COLUMN($E$1)<=$D" + str(r) + ")*(1-(COLUMN(" + cs + ")-COLUMN($E$1))/($D" + str(r) + "+1))"
    put(df_, f"{L(6 + MAXLAG)}{r}", f"=(E{r}+2*SUMPRODUCT({wts},{cs}))/B{r}", fmt="0.000E+00")
    put(df_, f"{L(7 + MAXLAG)}{r}", f"=C{r}/SQRT({L(6 + MAXLAG)}{r}/B{r})", fmt=RAT)
assert L(7 + MAXLAG) == "S"

# ---------------------------------------------------------------- Tramos (Tabla 6 y regímenes)
tr = wb.create_sheet("Tramos")
style_ws(tr)
title(tr, f"Tabla 6. Rentabilidad acumulada por tramo de mercado, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "Tramos bajistas: caídas de SPY de más del 20 % desde su máximo. Las fechas son las que fija el motor. "
      "El primer tramo bajista empezó en octubre de 2007, pero el periodo de estudio arranca el 2 de enero de 2008.")
header(tr, 5, 1, ["Tipo", "Tramo (fechas de SPY)", "Escenario de estrés", "Primera sesión", "Última sesión", "Sesiones",
                  "Cruce de medias", "Momentum", "Control", "SPY"], [10, 26, 22, 12, 12, 10, 13, 13, 13, 13])
tr.row_dimensions[5].height = 30
segs = metrics[(metrics.scenario == "main") & (metrics.arm == "Control") & (metrics.cost_bp == COST) &
               (metrics.scope.isin(["bear", "bull"]))]
scen = {"2007-10-09": "Crisis financiera", "2020-02-19": "Desplome del covid", "2022-01-03": "Subida de tipos de 2022"}
t6 = tfg_table("t_ch4_tramos.csv")
TR_ARMS = ["Crossover", "Momentum", "Control", "SPY"]
for i, (_, s) in enumerate(segs.iterrows()):
    r = 6 + i
    st, en = s.label.split("/")
    tipo = "Bajista" if s.scope == "bear" else "Alcista"
    put(tr, f"A{r}", tipo)
    put(tr, f"B{r}", t6.iloc[i]["Tramo"].split(", ")[1])
    put(tr, f"C{r}", scen.get(st, "") if tipo == "Bajista" else "")
    put(tr, f"D{r}", pd.Timestamp(s.first_date).to_pydatetime(), F_IN, fmt=DATE)
    put(tr, f"E{r}", pd.Timestamp(s.last_date).to_pydatetime(), F_IN, fmt=DATE)
    put(tr, f"F{r}", f'=COUNTIFS({DATE_R},">="&D{r},{DATE_R},"<="&E{r})', fmt=INT)
    for j, a in enumerate(TR_ARMS):
        c = L(7 + j)
        ln_ = crng(a, "ln")
        cd = f"Calculos!$A${CFIRST}:$A${CLAST}"
        put(tr, f"{c}{r}", f'=EXP(SUMIFS({ln_},{cd},">="&$D{r},{cd},"<="&$E{r}))-1', fmt=PCT1)
put(tr, "D6", tr["D6"].value, F_IN, fmt=DATE,
    comment="Fecha recortada al inicio del periodo de estudio. El tramo de SPY empezó el 09/10/2007.")
# comprobación tabla 6
rc = 6 + len(segs) + 1
put(tr, f"A{rc}", "Comprobación con la memoria (Tabla 6)", F_BOLD)
header(tr, rc + 1, 1, ["Tipo", "Tramo", "", "", "", "Sesiones publicadas"] + [f"Publicado: {NAME[a]}" for a in TR_ARMS] +
       ["¿Coincide todo?"])
tr.column_dimensions["K"].width = 12
tr.row_dimensions[rc + 1].height = 30
for i in range(len(segs)):
    r, rs = rc + 2 + i, 6 + i
    row = t6.iloc[i]
    put(tr, f"A{r}", f"=A{rs}")
    put(tr, f"B{r}", f"=B{rs}")
    put(tr, f"F{r}", es(row["Sesiones"]), F_IN, fmt=INT)
    pubs = [row["Cruce de medias"], row["Momentum"], row["Control"], row["SPY"]]
    for j, v in enumerate(pubs):
        put(tr, f"{L(7 + j)}{r}", es(v) / 100, F_IN, fmt=PCT1)
    checks = [f"F{rs}=F{r}"] + [f"ABS(ROUND({L(7 + j)}{rs},3)-{L(7 + j)}{r})<1E-9" for j in range(4)]
    put(tr, f"K{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))
# regímenes
rg = rc + 2 + len(segs) + 2
put(tr, f"A{rg}", "Rendimiento por régimen: los días de todos los tramos de cada tipo se juntan en una sola serie (sección 4.4)", F_BOLD)
header(tr, rg + 1, 1, ["Régimen", "Medida", "", "", "", "Sesiones"] + [NAME[a] for a in TR_ARMS])
REG = {}
pub_reg = {}
for _, row in t6.iterrows():
    if "en conjunto" in row["Tramo"]:
        reg_ = "Alcista" if row["Tramo"].startswith("Alcistas") else "Bajista"
        pub_reg[(reg_, "Rentabilidad anualizada (%)")] = ([row[NAME[a] if a != "Crossover" else "Cruce de medias"] for a in TR_ARMS],
                                                          es(row["Sesiones"]))
assert len(pub_reg) == 2
r = rg + 2
for reg in ["Alcista", "Bajista"]:
    for mname, fmt in [("Rentabilidad anualizada (%)", PCT1), ("Volatilidad (%)", PCT1), ("Ratio de Sharpe", RAT)]:
        put(tr, f"A{r}", reg)
        put(tr, f"B{r}", mname.replace(" (%)", ""))
        put(tr, f"F{r}", f'=COUNTIF({REG_R},"{reg}")', fmt=INT)
        for j, a in enumerate(TR_ARMS):
            c = L(7 + j)
            R, Ex = drng(a), crng(a, "ex")
            cond = f'({REG_R}="{reg}")'
            n = f"$F{r}"
            if mname.startswith("Rentabilidad"):
                f = f'=EXP(SUMPRODUCT({cond}*{crng(a, "ln")})*DIAS/{n})-1'
            elif mname.startswith("Volatilidad"):
                f = f"=SQRT((SUMPRODUCT({cond}*{R}^2)-SUMPRODUCT({cond}*{R})^2/{n})/({n}-1))*SQRT(DIAS)"
            else:
                f = (f"=(SUMPRODUCT({cond}*{Ex})/{n})*DIAS/(SQRT((SUMPRODUCT({cond}*{Ex}^2)-SUMPRODUCT({cond}*{Ex})^2/{n})"
                     f"/({n}-1))*SQRT(DIAS))")
            put(tr, f"{c}{r}", f, fmt=fmt)
        REG[(reg, mname)] = r
        r += 1
rp = r + 1
put(tr, f"A{rp}", "Comprobación con la memoria (filas «en conjunto» de la Tabla 6)", F_BOLD)
header(tr, rp + 1, 1, ["Régimen", "Medida", "", "", "", "Sesiones publicadas"] + [f"Publicado: {NAME[a]}" for a in TR_ARMS] + ["¿Coincide?"])
tr.row_dimensions[rp + 1].height = 30
r = rp + 2
for (reg, mname), (vals, ses) in pub_reg.items():
    rs = REG[(reg, mname)]
    put(tr, f"A{r}", reg)
    put(tr, f"B{r}", mname.replace(" (%)", ""))
    put(tr, f"F{r}", ses, F_IN, fmt=INT)
    pct = "(%)" in mname
    checks = [f"F{rs}=F{r}"]
    for j, v in enumerate(vals):
        put(tr, f"{L(7 + j)}{r}", es(v) / (100 if pct else 1), F_IN, fmt=PCT1 if pct else RAT)
        checks.append(f"ABS(ROUND({L(7 + j)}{rs},{3 if pct else 2})-{L(7 + j)}{r})<1E-9")
    put(tr, f"K{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))
    r += 1

# ---------------------------------------------------------------- Ventanas (Tabla 8)
d11 = wb.create_sheet("Datos_2011")
style_ws(d11)
roll_arms = [("Crossover anchored", "Cruce de medias (ventana creciente)"), ("Crossover rolling", "Cruce de medias (ventana móvil)"),
             ("Momentum anchored", "Momentum (ventana creciente)"), ("Momentum rolling", "Momentum (ventana móvil)"),
             ("Control", "Control"), ("SPY", "SPY")]
rser = {a: curve("rolling", a, 0 if a == "SPY" else COST) for a, _ in roll_arms}
rd = rser["SPY"].index
N2 = len(rd)
F2, L2 = 2, N2 + 1
header(d11, 1, 1, ["Fecha", "Libre de riesgo diario"] + [f"Rentab. {lab}" for _, lab in roll_arms] +
       [f"Exceso {lab}" for _, lab in roll_arms], [11, 11] + [12] * 12)
d11.row_dimensions[1].height = 54
d11.freeze_panes = "B2"
for i, d in enumerate(rd):
    r = F2 + i
    d11.cell(r, 1, d.to_pydatetime()).number_format = DATE
    if i == 0:
        d11.cell(r, 2, 0).font = F_IN
    else:
        d11.cell(r, 2, f"=INDEX({RF_R},MATCH(A{r},{DATE_R},0))")
    d11.cell(r, 2).number_format = "0.0000%"
    for j, (a, _) in enumerate(roll_arms):
        c = d11.cell(r, 3 + j, float(rser[a].iloc[i]))
        c.font = F_IN
        c.number_format = "0.0000%"
        e = d11.cell(r, 9 + j, f"={L(3 + j)}{r}-$B{r}")
        e.number_format = "0.0000%"
d11["C1"].comment = Comment(f"Rentabilidades del motor en C++ para el escenario de ventana móvil 2011-2024 (curves.csv, "
                            f"{COST} pb por lado). Las dos selecciones parten de liquidez en enero de 2011.", "TFG")
d11["B2"].comment = Comment("Primer día de la serie: tipo libre de riesgo 0, como en el motor.", "TFG")

ve = wb.create_sheet("T8_Ventanas")
style_ws(ve)
title(ve, f"Tabla 8. Ventana creciente frente a ventana móvil de cinco años, 2011-2024, con costes de {COST} pb por lado")
header(ve, 4, 1, ["Cartera y ventana", "Rentabilidad anualizada", "Ratio de Sharpe", "Alfa de Jensen",
                  "Estadístico t del alfa"], [36, 14, 12, 12, 12])
ve.row_dimensions[4].height = 30
cap8 = {}
for j, (a, lab) in enumerate(roll_arms[:5]):
    cap8[a] = capm_block(ve, 30, 1 + 6 * j, lab, "Datos_2011", L(9 + j), "Datos_2011", L(14), F2, L2)
put(ve, "A28", "Regresiones de Newey-West de cada cartera (mismo método que la hoja CAPM)", F_BOLD)
for j, (a, lab) in enumerate(roll_arms):
    r = 5 + j
    R = f"Datos_2011!${L(3 + j)}${F2}:${L(3 + j)}${L2}"
    Ex = f"Datos_2011!${L(9 + j)}${F2}:${L(9 + j)}${L2}"
    put(ve, f"A{r}", lab)
    put(ve, f"B{r}", f"=EXP(SUMPRODUCT(LN(1+{R}))*DIAS/COUNT({R}))-1", fmt=PCT)
    put(ve, f"C{r}", f"=AVERAGE({Ex})*DIAS/(STDEV({Ex})*SQRT(DIAS))", fmt=RAT)
    if a == "SPY":
        put(ve, f"D{r}", "No aplica", align=Alignment(horizontal="right"))
        put(ve, f"E{r}", "No aplica", align=Alignment(horizontal="right"))
    else:
        put(ve, f"D{r}", f"={cap8[a]['Alfa de Jensen anual']}", fmt=PCT)
        put(ve, f"E{r}", f"={cap8[a]['t del alfa']}", fmt=RAT)
t8 = tfg_table("t_ch4_ventanas.csv")
rc = 13
put(ve, f"A{rc}", "Comprobación con la memoria (Tabla 8)", F_BOLD)
header(ve, rc + 1, 1, ["Cartera y ventana", "Publicado: rentabilidad", "Publicado: Sharpe", "Publicado: alfa",
                       "Publicado: t", "¿Coincide?"])
ve.column_dimensions["F"].width = 12
ve.row_dimensions[rc + 1].height = 30
for j in range(len(roll_arms)):
    r, rs = rc + 2 + j, 5 + j
    row = t8.iloc[j]
    put(ve, f"A{r}", row["Cartera y ventana"])
    put(ve, f"B{r}", es(row["Rentabilidad anualizada (%)"]) / 100, F_IN, fmt=PCT)
    put(ve, f"C{r}", es(row["Ratio de Sharpe"]), F_IN, fmt=RAT)
    checks = [f"ABS(ROUND(B{rs},4)-B{r})<1E-9", f"ABS(ROUND(C{rs},2)-C{r})<1E-9"]
    if row["Alfa de Jensen (%)"] != "No aplica":
        put(ve, f"D{r}", es(row["Alfa de Jensen (%)"]) / 100, F_IN, fmt=PCT)
        put(ve, f"E{r}", es(row["Estadístico *t* del alfa"]), F_IN, fmt=RAT)
        checks += [f"ABS(ROUND(D{rs},4)-D{r})<1E-9", f"ABS(ROUND(E{rs},2)-E{r})<1E-9"]
    put(ve, f"F{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))

# ---------------------------------------------------------------- VaR (Tabla 9)
vr = wb.create_sheet("T9_VaR")
style_ws(vr)
title(vr, f"Tabla 9. Valor en riesgo diario de todo el periodo, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "Histórico: la k-ésima peor rentabilidad diaria, con k = n·(1 − confianza) redondeado hacia arriba. "
      "Paramétrico (normal): z·desviación típica − media.")
header(vr, 4, 1, ["Cartera", "Sesiones", "Histórico 95 %", "Histórico 99 %", "Paramétrico 95 %", "Paramétrico 99 %"],
       [22, 10, 13, 13, 13, 13])
VAR_ARMS = ["Crossover", "Momentum", "Control", "SPY", "RSP"]
VARC = {}
for i, a in enumerate(VAR_ARMS):
    r = 5 + i
    R = drng(a)
    put(vr, f"A{r}", NAME[a] + (" (no está en la tabla)" if a == "RSP" else ""))
    put(vr, f"B{r}", f"=COUNT({R})", fmt=INT)
    for j, (meth, conf) in enumerate([("h", "CONF_BAJA"), ("h", "CONF_ALTA"), ("p", "CONF_BAJA"), ("p", "CONF_ALTA")]):
        c = L(3 + j)
        if meth == "h":
            f = f"=-SMALL({R},MAX(1,ROUNDUP($B{r}*(1-{conf})-1E-9,0)))"
        else:
            f = f"=NORMSINV({conf})*STDEV({R})-AVERAGE({R})"
        put(vr, f"{c}{r}", f, fmt=PCT)
        VARC[(a, j)] = f"T9_VaR!${c}${r}"
t9 = tfg_table("t_ch4_var.csv")
rc = 12
put(vr, f"A{rc}", "Comprobación con la memoria (Tabla 9)", F_BOLD)
header(vr, rc + 1, 1, ["Cartera", "", "Publicado: histórico 95 %", "Publicado: histórico 99 %", "Publicado: paramétrico 95 %",
                       "Publicado: paramétrico 99 %", "¿Coincide?"])
vr.column_dimensions["G"].width = 12
vr.row_dimensions[rc + 1].height = 30
for i in range(4):
    r, rs = rc + 2 + i, 5 + i
    row = t9.iloc[i]
    put(vr, f"A{r}", row["Cartera"])
    vals = [row["Histórico 95 %"], row["Histórico 99 %"], row["Paramétrico 95 %"], row["Paramétrico 99 %"]]
    for j, v in enumerate(vals):
        put(vr, f"{L(3 + j)}{r}", es(v) / 100, F_IN, fmt=PCT)
    checks = [f"ABS(ROUND({L(3 + j)}{rs},4)-{L(3 + j)}{r})<1E-9" for j in range(4)]
    put(vr, f"G{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))

# ---------------------------------------------------------------- Excepciones (Tabla 10 y A.6)
ex = wb.create_sheet("T10_Excepciones")
style_ws(ex)
title(ex, f"Tablas 10 y A.6. Excepciones del VaR fuera de muestra, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "El umbral de cada año se estima con la historia de la cartera desde el 3 de enero de 2006 hasta el año anterior y se copia: "
      "el del cruce y el momentum lo escribe el motor y el del control y SPY, la reimplementación en Python con la misma regla. "
      "Excel cuenta los días del año con una pérdida mayor que el umbral y calcula el contraste z.")
EXC_ARMS = ["Crossover", "Momentum", "Control", "SPY"]
combos = [(a, m, c) for a in EXC_ARMS for m in ["historical", "parametric"] for c in [0.95, 0.99]]
mes = {"historical": "histórico", "parametric": "paramétrico"}
NC = len(combos)
SC = L(2 + NC)                      # columna de sesiones
put(ex, "A4", "Umbral del VaR de cada año (motor para el cruce y el momentum, Python para el control y SPY)", F_BOLD)
header(ex, 5, 1, ["Año"] + [f"{NAME[a]}, {mes[m]} {int(c * 100)} %" for a, m, c in combos], [8] + [13] * NC)
ex.row_dimensions[5].height = 42
ee = exc[(exc.scenario == "main") & (exc.cost_bp == COST)]
for i, y in enumerate(yrs):
    r = 6 + i
    put(ex, f"A{r}", y, fmt="0")
    for j, (a, m, c) in enumerate(combos):
        src = ee if a in ("Crossover", "Momentum") else umb_py
        q = src[(src.arm == a) & (src.method == m) & (src.year == y) & ((src.confidence - c).abs() < 1e-9)]
        assert len(q) == 1, (a, m, c, y)
        put(ex, f"{L(2 + j)}{r}", float(q["var"].iloc[0]), F_IN, fmt="0.000%")
ex[f"{L(2 + combos.index(('Control', 'historical', 0.95)))}5"].comment = Comment(
    "Umbrales del control y de SPY: insumos_python.py, con la reimplementación en Python del repositorio. El script comprueba "
    "antes que con esa misma regla reproduce exactamente los umbrales del momentum que escribe el motor.", "TFG")
r1 = 6 + len(yrs) + 1
put(ex, f"A{r1}", "Excepciones de cada año: días con una pérdida mayor que el umbral", F_BOLD)
header(ex, r1 + 1, 1, ["Año"] + [f"{NAME[a]}, {mes[m]} {int(c * 100)} %" for a, m, c in combos] + ["Sesiones"])
ex.row_dimensions[r1 + 1].height = 42
ex.column_dimensions[SC].width = 10
for i, y in enumerate(yrs):
    r, ru = r1 + 2 + i, 6 + i
    put(ex, f"A{r}", y, fmt="0")
    for j, (a, m, c) in enumerate(combos):
        put(ex, f"{L(2 + j)}{r}", f"=SUMPRODUCT(({YEAR_R}=$A{r})*({drng(a)}<-{L(2 + j)}{ru}))", fmt="0")
    put(ex, f"{SC}{r}", f"=COUNTIF({YEAR_R},A{r})", fmt=INT)
rt = r1 + 2 + len(yrs)
put(ex, f"A{rt}", "Total", F_BOLD)
put(ex, f"A{rt + 1}", "Esperadas", F_BOLD)
put(ex, f"A{rt + 2}", "z", F_BOLD)
put(ex, f"{SC}{rt}", f"=SUM({SC}{r1 + 2}:{SC}{rt - 1})", fmt=INT, bold=True)
for j, (a, m, c) in enumerate(combos):
    cl = L(2 + j)
    conf = "CONF_BAJA" if c == 0.95 else "CONF_ALTA"
    put(ex, f"{cl}{rt}", f"=SUM({cl}{r1 + 2}:{cl}{rt - 1})", fmt="0", bold=True)
    put(ex, f"{cl}{rt + 1}", f"=${SC}${rt}*(1-{conf})", fmt="0.0")
    put(ex, f"{cl}{rt + 2}", f"=({cl}{rt}-{cl}{rt + 1})/SQRT(${SC}${rt}*(1-{conf})*{conf})", fmt=RAT)
put(ex, f"A{rt + 3}", "Un z mayor que 2 indica que el VaR se queda corto.", F_NOTE)
# comprobación con la Tabla 10
rc = rt + 5
put(ex, f"A{rc}", "Comprobación con la memoria", F_BOLD)
t10 = tfg_table("t_ch4_excepciones.csv")
header(ex, rc + 1, 1, ["Tabla 10", "Publicado: excepciones", "Publicado: z", "¿Coincide?"])
ex.row_dimensions[rc + 1].height = 30
r = rc + 2
conf_now = None
byname = {"Cruce de medias": "Crossover", "Momentum": "Momentum", "Control": "Control", "SPY": "SPY"}
for _, row in t10.iterrows():
    if row["Cartera"].startswith("*"):
        conf_now = 0.95 if "95" in row["Cartera"] else 0.99
        continue
    a = byname[row["Cartera"]]
    for m, kx, kz in [("historical", "Histórico: excepciones", "Histórico: *z*"),
                      ("parametric", "Paramétrico: excepciones", "Paramétrico: *z*")]:
        cl = L(2 + combos.index((a, m, conf_now)))
        put(ex, f"A{r}", f"{NAME[a]}, {mes[m]} {int(conf_now * 100)} %")
        put(ex, f"B{r}", int(es(row[kx])), F_IN, fmt="0")
        put(ex, f"C{r}", es(row[kz]), F_IN, fmt=RAT)
        put(ex, f"D{r}", f'=IF(AND({cl}{rt}=B{r},ABS(ROUND({cl}{rt + 2},2)-C{r})<1E-9),"Sí","No")',
            align=Alignment(horizontal="center"))
        r += 1
# comprobación con la Tabla A.6 (99 %)
ta6 = tfg_table("t_anexo_a6.csv")
a6cols = [("Sesiones", None), ("Cruce (H)", ("Crossover", "historical")), ("Momentum (H)", ("Momentum", "historical")),
          ("Control (H)", ("Control", "historical")), ("SPY (H)", ("SPY", "historical")),
          ("Cruce (P)", ("Crossover", "parametric")), ("Momentum (P)", ("Momentum", "parametric"))]
assert list(ta6.columns) == ["Año"] + [k for k, _ in a6cols], list(ta6.columns)
r += 1
header(ex, r, 1, ["Tabla A.6 (99 %)"] + [f"Publicado: {k}" for k, _ in a6cols] + ["¿Coincide?"])
ex.row_dimensions[r].height = 42
r += 1
for i, row in ta6.iterrows():
    rr = r1 + 2 + i if row["Año"] != "Total" else rt
    put(ex, f"A{r}", row["Año"] if row["Año"] == "Total" else int(row["Año"]), fmt="0")
    checks = []
    for j, (k, am) in enumerate(a6cols):
        put(ex, f"{L(2 + j)}{r}", int(es(row[k])), F_IN, fmt="0")
        cl = SC if am is None else L(2 + combos.index((am[0], am[1], 0.99)))
        checks.append(f"{cl}{rr}={L(2 + j)}{r}")
    put(ex, f"{L(2 + len(a6cols))}{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))
    r += 1

# ---------------------------------------------------------------- Caídas y estrés (Tablas 12 y 13)
cd = wb.create_sheet("T12_T13_Caidas")
style_ws(cd)
title(cd, f"Tabla 12. Pérdida máxima y tiempo de recuperación, ventana creciente 2008-2024, con costes de {COST} pb por lado",
      "La caída se mide desde el máximo previo de la curva de valor (hoja Calculos). La recuperación es el primer día "
      "en que la curva vuelve al máximo. Los meses son días naturales entre 365,25/12.")
header(cd, 4, 1, ["Cartera", "Pérdida máxima", "Fila del mínimo", "Máximo previo", "Mínimo", "Recuperación",
                  "Meses de caída", "Meses hasta recuperar", "Meses en total"], [22, 12, 10, 12, 12, 12, 11, 13, 11])
cd.row_dimensions[4].height = 30
DD_ARMS = ["Crossover", "Momentum", "Control", "SPY", "RSP"]
cdates = f"Calculos!$A${CFIRST}:$A${CLAST}"
for i, a in enumerate(DD_ARMS):
    r = 5 + i
    DD = crng(a, "DD")
    put(cd, f"A{r}", NAME[a] + (" (no está en la tabla)" if a == "RSP" else ""))
    put(cd, f"B{r}", f"=MIN({DD})", fmt=PCT)
    put(cd, f"C{r}", f"=MATCH(B{r},{DD},0)", fmt="0")
    put(cd, f"D{r}", f"=INDEX({crng(a, 'PD')},C{r})", fmt=DATE)
    put(cd, f"E{r}", f"=INDEX({cdates},C{r})", fmt=DATE)
    dcol = CC[a]["DD"]
    put(cd, f"F{r}", f'=IFERROR(INDEX({cdates},C{r}-1+MATCH(0,INDEX({DD},C{r}):Calculos!${dcol}${CLAST},0)),"Sin recuperar")',
        fmt=DATE)
    put(cd, f"G{r}", f"=ROUND((E{r}-D{r})/DIAS_MES,0)", fmt="0")
    put(cd, f"H{r}", f'=IF(ISNUMBER(F{r}),ROUND((F{r}-E{r})/DIAS_MES,0),"")', fmt="0")
    put(cd, f"I{r}", f'=IF(ISNUMBER(F{r}),ROUND((F{r}-D{r})/DIAS_MES,0),"")', fmt="0")
t12 = tfg_table("t_ch6_caidas.csv")
rc = 11
put(cd, f"A{rc}", "Comprobación con la memoria (Tabla 12)", F_BOLD)
header(cd, rc + 1, 1, ["Cartera", "Publicado: pérdida", "", "Publicado: máximo", "Publicado: mínimo",
                       "Publicado: recuperación", "Publicado: meses de caída", "Publicado: meses hasta recuperar",
                       "Publicado: meses en total", "¿Coincide?"])
cd.column_dimensions["J"].width = 12
cd.row_dimensions[rc + 1].height = 42
for i in range(4):
    r, rs = rc + 2 + i, 5 + i
    row = t12.iloc[i]
    put(cd, f"A{r}", row["Cartera"])
    put(cd, f"B{r}", es(row["Pérdida máxima (%)"]) / 100, F_IN, fmt=PCT)
    for c, k in (("D", "Máximo previo"), ("E", "Mínimo"), ("F", "Recuperación")):
        put(cd, f"{c}{r}", pd.to_datetime(row[k], dayfirst=True).to_pydatetime(), F_IN, fmt=DATE)
    put(cd, f"G{r}", int(row["Meses de caída"]), F_IN, fmt="0")
    put(cd, f"H{r}", int(row["Meses hasta recuperar"]), F_IN, fmt="0")
    put(cd, f"I{r}", int(row["Meses en total"]), F_IN, fmt="0")
    checks = [f"ABS(ROUND(B{rs},4)-B{r})<1E-9"] + [f"{c}{rs}={c}{r}" for c in "DEFGHI"]
    put(cd, f"J{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))

re_ = 19
put(cd, f"A{re_}", "Tabla 13. Pérdida en las dos crisis frente al VaR diario al 99 % escalado a su duración", F_TITLE)
put(cd, f"A{re_ + 1}", "Pérdida: tramo bajista de la hoja Tramos. VaR escalado = VaR diario al 99 % de la Tabla 9 (redondeado a dos "
                       "decimales, como en la memoria) multiplicado por la raíz del número de sesiones del tramo.", F_NOTE)
header(cd, re_ + 3, 1, ["Cartera", "VaR diario al 99 %", "Crisis financiera: pérdida", "Crisis financiera: VaR escalado",
                        "Covid: pérdida", "Covid: VaR escalado"])
cd.row_dimensions[re_ + 3].height = 42
bear_rows = [6 + i for i, (_, s) in enumerate(segs.iterrows()) if s.scope == "bear"]
crisis_row, covid_row = bear_rows[0], bear_rows[1]
assert tr[f"C{crisis_row}"].value == "Crisis financiera" and tr[f"C{covid_row}"].value == "Desplome del covid"
for i, a in enumerate(TR_ARMS):
    r = re_ + 4 + i
    tc = L(7 + TR_ARMS.index(a))
    put(cd, f"A{r}", NAME[a])
    put(cd, f"B{r}", f"=ROUND({VARC[(a, 1)]},4)", fmt=PCT)
    put(cd, f"C{r}", f"=-Tramos!${tc}${crisis_row}", fmt=PCT1)
    put(cd, f"D{r}", f"=B{r}*SQRT(Tramos!$F${crisis_row})", fmt=PCT1)
    put(cd, f"E{r}", f"=-Tramos!${tc}${covid_row}", fmt=PCT1)
    put(cd, f"F{r}", f"=B{r}*SQRT(Tramos!$F${covid_row})", fmt=PCT1)
t13 = tfg_table("t_ch6_estres.csv")
rc = re_ + 9
put(cd, f"A{rc}", "Comprobación con la memoria (Tabla 13)", F_BOLD)
k13 = ["VaR diario al 99 % (%)", "Crisis financiera: pérdida (%)", "Crisis financiera: VaR escalado (%)",
       "Covid: pérdida (%)", "Covid: VaR escalado (%)"]
assert list(t13.columns) == ["Cartera"] + k13, list(t13.columns)
header(cd, rc + 1, 1, ["Cartera"] + [f"Publicado: {k.replace(' (%)', '')}" for k in k13] + ["¿Coincide?"])
cd.row_dimensions[rc + 1].height = 42
for i in range(4):
    r, rs = rc + 2 + i, re_ + 4 + i
    row = t13.iloc[i]
    put(cd, f"A{r}", row["Cartera"])
    checks = []
    for j, k in enumerate(k13):
        c = L(2 + j)
        d = 4 if j == 0 else 3
        put(cd, f"{c}{r}", es(row[k]) / 100, F_IN, fmt=PCT if j == 0 else PCT1)
        checks.append(f"ABS(ROUND({c}{rs},{d})-{c}{r})<1E-9")
    put(cd, f"G{r}", f'=IF(AND({",".join(checks)}),"Sí","No")', align=Alignment(horizontal="center"))

# ---------------------------------------------------------------- Resumen de comprobaciones
import re
rs_ = wb.create_sheet("Comprobacion", 1)
style_ws(rs_)
title(rs_, "Resumen: ¿coinciden las cifras de Excel con las de la memoria?",
      "Cada hoja de tabla compara sus fórmulas con el valor publicado, redondeado igual que en la memoria. "
      "T4_Principales compara además con el motor a precisión completa.")
header(rs_, 4, 1, ["Hoja", "Qué reproduce", "Comprobaciones", "Coinciden", "Resultado"], [20, 70, 14, 12, 12])
what = {"T4_Principales": "Tabla 4: rentabilidad, volatilidad, Sharpe, alfa, beta, R², tracking error, pérdida máxima, rotación y exposición",
        "T5_Diferencias": "Tabla 5: diferencias de rentabilidad, t de Newey-West e intervalos del bootstrap",
        "Tramos": "Tabla 6: tramos de mercado y filas «en conjunto» (sección 4.4)",
        "T8_Ventanas": "Tabla 8: ventana creciente frente a ventana móvil, 2011-2024",
        "T9_VaR": "Tabla 9: VaR histórico y paramétrico al 95 % y al 99 %",
        "T10_Excepciones": "Tablas 10 y A.6: excepciones del VaR fuera de muestra (cruce, momentum, control y SPY)",
        "T12_T13_Caidas": "Tablas 12 y 13: pérdida máxima, recuperación y pérdida en las crisis frente al VaR escalado"}
r = 5
for sh, txt in what.items():
    ws = wb[sh]
    cells = [c for row in ws.iter_rows() for c in row
             if isinstance(c.value, str) and c.value.startswith("=IF(") and c.value.endswith('"Sí","No")')]
    bycol = {}
    for c in cells:
        bycol.setdefault(c.column_letter, []).append(c.row)
    parts = []
    for col, rows_ in bycol.items():
        rows_.sort()
        start = prev = rows_[0]
        for x in rows_[1:] + [None]:
            if x is not None and x == prev + 1:
                prev = x
                continue
            parts.append(f"{sh}!${col}${start}:${col}${prev}")
            if x is not None:
                start = prev = x
    put(rs_, f"A{r}", sh)
    put(rs_, f"B{r}", txt)
    put(rs_, f"C{r}", len(cells), fmt="0")
    put(rs_, f"D{r}", "=" + "+".join(f'COUNTIF({p},"Sí")' for p in parts), fmt="0")
    put(rs_, f"E{r}", f'=IF(D{r}=C{r},"Todo coincide","Revisar")', bold=True, align=Alignment(horizontal="center"))
    r += 1
put(rs_, f"A{r}", "Total", F_BOLD)
put(rs_, f"C{r}", f"=SUM(C5:C{r-1})", fmt="0", bold=True)
put(rs_, f"D{r}", f"=SUM(D5:D{r-1})", fmt="0", bold=True)
put(rs_, f"E{r}", f'=IF(D{r}=C{r},"Todo coincide","Revisar")', bold=True, align=Alignment(horizontal="center"))
put(rs_, f"A{r+2}", "Diferencia máxima con el motor en C++ (Tabla 4, valor absoluto)", F_BOLD)
put(rs_, f"D{r+2}", f"=MAX(MAX({ENG_RANGE}),-MIN({ENG_RANGE}))", fmt="0.0E+00", bold=True)

# ---------------------------------------------------------------- Léeme
from leeme import LEEME
ws = readme
style_ws(ws)
ws.column_dimensions["A"].width = 24
ws.column_dimensions["B"].width = 110
put(ws, "A1", "Excel base de los cálculos del TFG", F_TITLE)
put(ws, "A2", "Evaluación empírica de estrategias de inversión sistemáticas. Lucas Vallejo, UC3M, curso 2026-2027.", F_NOTE)
r = 4
for kind, a, b in LEEME:
    if kind == "h":
        put(ws, f"A{r}", a, F_BOLD, fill=FILL_H)
        ws[f"B{r}"].fill = FILL_H
    else:
        put(ws, f"A{r}", a, F_BOLD if a else F_BASE, align=Alignment(vertical="top"))
        put(ws, f"B{r}", b, align=Alignment(wrap_text=True, vertical="top"))
        if b == "azul":
            ws[f"B{r}"].font = F_IN
    r += 1
wb.move_sheet("Parametros", offset=-(len(wb.sheetnames) - 3))
wb.active = 0
wb.calculation.fullCalcOnLoad = True   # Excel calcula todas las fórmulas al abrir el archivo
wb.save(OUT)
print("guardado", OUT, "filas", N, N2)
