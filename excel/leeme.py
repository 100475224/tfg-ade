LEEME = [
    ("h", "Qué es este archivo", ""),
    ("t", "", "Reúne los datos diarios del estudio y recalcula con fórmulas de Excel las cifras principales de la memoria. "
              "Cada hoja de tabla termina con una comprobación que compara su resultado con el valor publicado. "
              "La hoja Comprobacion resume todas."),
    ("t", "", "El periodo es del 2 de enero de 2008 al 31 de diciembre de 2024 (4.279 sesiones). "
              "Las estrategias pagan 10 pb por lado, el escenario principal de la memoria."),
    ("h", "Qué hace el motor y qué hace Excel", ""),
    ("t", "Motor en C++", "Construye las carteras: elegibilidad de las 492 acciones, señales del cruce de medias y del momentum, "
                          "elección anual de parámetros (walk-forward), pesos, deriva, costes y liquidez. Su resultado es la "
                          "rentabilidad diaria neta de cada cartera (curves.csv). Repetir esa construcción en Excel exigiría "
                          "los precios diarios de 492 acciones y no aportaría nada nuevo, porque el anexo A.2 ya la reconstruye "
                          "de forma independiente en Python."),
    ("t", "Excel", "Parte de esas rentabilidades diarias y de los precios de SPY y RSP y del tipo libre de riesgo. "
                   "Calcula con fórmulas todas las medidas: rentabilidad anualizada, volatilidad, Sharpe, alfa y beta con "
                   "errores de Newey-West, tracking error, ratio de información, pérdida máxima y recuperación, rentabilidad "
                   "por año y por tramo de mercado, VaR, excepciones y pruebas de estrés."),
    ("t", "Lo que se copia", "Algunas cifras no se recalculan en Excel y se copian del código: el intervalo del bootstrap por bloques "
                             "de la Tabla 5 (5.000 remuestreos, en Python) y el umbral del VaR de cada año de la Tabla 10, "
                             "que se estima con la historia de cada cartera anterior a ese año."),
    ("t", "", "El motor escribe los umbrales del cruce y del momentum. Los del control y SPY, la exposición diaria a bolsa del cruce "
              "y la rotación anual de la Tabla 4 los calcula insumos_python.py con la reimplementación en Python del repositorio "
              "(verificacion/check_4.py y check_5.py). Antes de escribirlos, el script comprueba que con la misma regla reproduce "
              "exactamente los umbrales del momentum que escribe el motor."),
    ("h", "Hojas", ""),
    ("t", "Comprobacion", "Resumen de las comprobaciones de todas las hojas."),
    ("t", "Parametros", "Sesiones por año (252), niveles de confianza del VaR y otros valores comunes."),
    ("t", "Datos", "Serie diaria: fecha, precios ajustados de SPY y RSP, tipo DTB3, tipo libre de riesgo diario, "
                   "rentabilidades de las cinco carteras y régimen de mercado."),
    ("t", "Calculos", "Columnas auxiliares de cada cartera: ln(1+r), exceso sobre el libre de riesgo, diferencia con SPY "
                      "y curva de caída desde el máximo."),
    ("t", "CAPM", "Regresión del exceso de cada cartera sobre el de SPY, paso a paso, con la matriz de Newey-West."),
    ("t", "T4_Principales", "Tabla 4 del capítulo 4, con la rotación y la exposición a bolsa."),
    ("t", "Exposicion", "Exposición diaria a bolsa del cruce de medias, de la que sale su exposición media de la Tabla 4."),
    ("t", "T5_Diferencias", "Tabla 5: diferencias entre carteras, t de Newey-West y años en que gana cada una."),
    ("t", "Anios", "Rentabilidad de cada año natural y diferencia con SPY (Figura 3)."),
    ("t", "Tramos", "Tabla 6, con las filas que juntan todos los tramos alcistas y todos los bajistas (sección 4.4)."),
    ("t", "Datos_2011", "Serie diaria del escenario de ventana móvil, 2011-2024."),
    ("t", "T8_Ventanas", "Tabla 8: ventana creciente frente a ventana móvil."),
    ("t", "T9_VaR", "Tabla 9: VaR diario de todo el periodo."),
    ("t", "T10_Excepciones", "Tablas 10 y A.6: excepciones del VaR fuera de muestra del cruce, el momentum, el control y SPY, por año y en total."),
    ("t", "T12_T13_Caidas", "Tablas 12 y 13 del capítulo 6: pérdida máxima, recuperación y pérdida en las dos crisis frente al VaR escalado."),
    ("h", "Convenciones de cálculo (las del motor)", ""),
    ("t", "Anualización", "252 sesiones por año. Rentabilidad anualizada = exp(Σ ln(1+r) · 252 / n) − 1. "
                          "Volatilidad = desviación típica muestral · √252."),
    ("t", "Libre de riesgo", "Letra del Tesoro a tres meses (DTB3). El tipo de cada día usa el dato del día anterior: "
                             "(1 + DTB3/100)^(1/252) − 1. En los festivos sin dato se arrastra el último publicado."),
    ("t", "Primer día", "El primer día de la serie la rentabilidad de SPY y RSP y el tipo libre de riesgo valen 0, como en el motor."),
    ("t", "Ratio de Sharpe", "Media del exceso diario · 252 entre su desviación típica · √252."),
    ("t", "Alfa y beta", "Mínimos cuadrados del exceso de la cartera sobre el de SPY. Alfa anual = alfa diaria · 252. "
                         "Errores de Newey-West con pesos de Bartlett y L = entero de 4·(n/100)^(2/9) retardos (9 en 2008-2024)."),
    ("t", "Pérdida máxima", "La curva de valor empieza en 1. Caída = valor / máximo previo − 1. Si dos caídas empatan, cuenta la primera. "
                            "La recuperación es el primer día en que la curva vuelve a su máximo."),
    ("t", "VaR", "Histórico: la k-ésima peor rentabilidad, con k = n · (1 − confianza) redondeado hacia arriba. "
                 "Paramétrico: z · desviación típica − media, con la normal estándar."),
    ("h", "Colores", ""),
    ("t", "Texto azul", "azul"),
    ("t", "", "Datos de entrada: precios, tipos, rentabilidades del motor y valores publicados en la memoria. Todo lo demás son fórmulas."),
    ("h", "Fuentes", ""),
    ("t", "Precios de SPY y RSP", "Yahoo Finance, precio de cierre ajustado (data/clean/benchmark.csv y rsp.csv del repositorio)."),
    ("t", "Tipo libre de riesgo", "Reserva Federal de St. Louis (FRED), serie DTB3 (data/clean/riskfree.csv)."),
    ("t", "Carteras", "Motor del TFG en C++, resultados/oficial/curves.csv, metrics.csv y exceptions.csv."),
    ("t", "Bootstrap y RSP", "generar_resultados.py y rsp.py del repositorio (resultados/oficial/rsp/rsp_cifras.json)."),
    ("t", "Rotación, exposición y umbrales", "excel/insumos_python.py del repositorio, que escribe sus resultados en excel/insumos."),
]
