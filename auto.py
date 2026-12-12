import os
import numpy as np
import soundfile as sf
from scipy.signal import correlate, detrend
import tkinter as tk
from tkinter import filedialog

def detectar_periodo_fundamental(mono, sr, offset=0.5):
    """Detecta el periodo exacto de la nota sostenida en muestras."""
    check_len = int(sr * 0.5)
    start_check = int(len(mono) * offset)
    
    if len(mono) < start_check + check_len:
        start_check = 0
        check_len = min(len(mono), check_len)

    segmento = mono[start_check : start_check + check_len]
    segmento = detrend(segmento)
    
    corr = correlate(segmento, segmento, mode='full')
    corr = corr[len(corr)//2:]
    
    d = np.arange(check_len, 0, -1)
    corr = corr / d
    corr /= np.max(np.abs(corr))

    diffs = np.diff(corr)
    picos = np.where((diffs[:-1] > 0) & (diffs[1:] < 0))[0] + 1
    
    if len(picos) == 0:
        return None
    
    max_periodo_posible = sr // 30
    picos_validos = picos[picos < max_periodo_posible]
    
    if len(picos_validos) == 0:
        mejor_pico = picos[0]
    else:
        mejor_pico = picos_validos[np.argmax(corr[picos_validos])]

    if mejor_pico > 0 and mejor_pico < len(corr) - 1:
        y1, y2, y3 = corr[mejor_pico-1], corr[mejor_pico], corr[mejor_pico+1]
        refinamiento = (y1 - y3) / (2 * (y1 - 2*y2 + y3))
        return mejor_pico + refinamiento
    
    return float(mejor_pico)

def encontrar_cruces_por_cero(signal):
    """Retorna índices de cruce por cero con pendiente positiva."""
    return np.where((signal[:-1] <= 0) & (signal[1:] > 0))[0]

def buscar_loop_teclado(archivo_entrada, inicio_busqueda_perc=0.3, fin_busqueda_perc=0.9):
    """Calcula los tres parámetros principales requeridos por el teclado."""
    try:
        audio, sr = sf.read(archivo_entrada, always_2d=True)
    except Exception as e:
        print(f"❌ Error al abrir {os.path.basename(archivo_entrada)}: {e}")
        return None

    mono = np.mean(audio, axis=1)
    total_samples = len(mono)

    periodo_t0 = detectar_periodo_fundamental(mono, sr)
    if periodo_t0 is None or periodo_t0 < 2:
        return None

    cruces_positivos = encontrar_cruces_por_cero(mono)
    limite_s = int(total_samples * inicio_busqueda_perc)
    limite_e = int(total_samples * fin_busqueda_perc)
    
    cruces_validos = cruces_positivos[(cruces_positivos > limite_s) & (cruces_positivos < limite_e)]
    if len(cruces_validos) < 2:
        return None

    mejor_start = None
    mejor_end = None
    max_score = -float('inf')
    ventana_comparacion = int(periodo_t0 * 3)

    for s_cand in cruces_validos:
        if s_cand + ventana_comparacion > total_samples: 
            break
        seg_s = detrend(mono[s_cand : s_cand + ventana_comparacion])
        norm_s = np.linalg.norm(seg_s)
        if norm_s == 0: 
            continue

        for multiplo in range(1, 1000):
            longitud_ideal = multiplo * periodo_t0
            if longitud_ideal < sr * 0.5: 
                continue
            
            e_ideal = s_cand + longitud_ideal
            if e_ideal > limite_e: 
                break
            
            distancia_a_cruces = np.abs(cruces_positivos - e_ideal)
            idx_cruce_cercano = np.argmin(distancia_a_cruces)
            e_exacto = cruces_positivos[idx_cruce_cercano]
            
            if abs(e_exacto - e_ideal) > periodo_t0 * 0.1: 
                continue

            if e_exacto + ventana_comparacion > total_samples: 
                continue
            seg_e = detrend(mono[e_exacto : e_exacto + ventana_comparacion])
            norm_e = np.linalg.norm(seg_e)
            if norm_e == 0: 
                continue
            
            similitud = np.dot(seg_s, seg_e) / (norm_s * norm_e)
            score = similitud * (1.0 + (e_exacto - s_cand)/total_samples * 0.1)

            if score > max_score:
                max_score = score
                mejor_start = s_cand
                mejor_end = e_exacto

    if mejor_start is None:
        return None

    return {
        "archivo": os.path.basename(archivo_entrada),
        "start_point": 0,
        "loop_start_point": int(mejor_start),
        "end_point": int(mejor_end)
    }

# =============================================================
# EJECUCIÓN MULTI-ARCHIVO
# =============================================================
if __name__ == "__main__":
    root = tk.Tk()
    root.withdraw()
    root.attributes('-topmost', True)

    archivos = filedialog.askopenfilenames(
        title="Selecciona uno o varios archivos WAV",
        filetypes=[("Archivos Audio WAV", "*.wav")]
    )

    if not archivos:
        print("No seleccionaste ningún archivo.")
    else:
        print("\n" + "="*50)
        print("   VALORES EXACTOS PARA LA PANTALLA DE TU TECLADO")
        print("="*50)

        for archivo in archivos:
            res = buscar_loop_teclado(archivo)
            if res:
                print(f"ARCHIVO          : {res['archivo']}")
                print(f"START POINT      : {res['start_point']}")
                print(f"LOOP START POINT : {res['loop_start_point']}")
                print(f"END POINT        : {res['end_point']}")
                print("-" * 50)
            else:
                print(f"ARCHIVO          : {os.path.basename(archivo)}")
                print("❌ No se encontró un punto de bucle válido.")
                print("-" * 50)