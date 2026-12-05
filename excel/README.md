# Excel base de los cálculos

Genera `TFG_Excel_calculos.xlsx`, que recalcula con fórmulas de Excel las cifras principales de la memoria a partir de las rentabilidades diarias del motor. Cada hoja termina con una comprobación frente al valor publicado y la hoja `Comprobacion` las resume.

| Archivo | Qué hace |
|---|---|
| `insumos_python.py` | Calcula con la reimplementación de `verificacion/` las tres cifras que el motor no escribe: el umbral anual del VaR del control y de SPY, la exposición diaria a bolsa del cruce de medias y la rotación anual. Antes comprueba que con la misma regla reproduce los umbrales del momentum que da el motor. |
| `build_xlsx.py` | Construye el Excel. |
| `leeme.py` | Texto de la hoja `Leeme`. |
| `tablas_memoria/` | Las tablas publicadas en la memoria, con las que se comparan los cálculos. |

## Uso

Requiere haber generado antes `data/` y `resultados/oficial/` (pasos 1 y 2 del `README.md` principal), haber ejecutado `rsp.py` (paso 4) y tener instalado `openpyxl` (`pip install openpyxl`). Desde la raíz del repositorio:

    python3 excel/insumos_python.py excel/insumos
    python3 excel/build_xlsx.py . excel/tablas_memoria TFG_Excel_calculos.xlsx

Excel calcula todas las fórmulas al abrir el archivo. La hoja `Comprobacion` debe mostrar «Todo coincide» en todas las filas.
