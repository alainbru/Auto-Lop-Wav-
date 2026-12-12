# AUTOLUP

Herramienta para detectar automaticamente los puntos de bucle de archivos WAV destinados a teclados, samplers y aplicaciones de audio.

AUTOLUP analiza la forma de onda, busca el periodo fundamental de la nota sostenida y calcula:

| Valor | Significado |
|---|---|
| `START POINT` | Inicio del audio. Normalmente se devuelve como `0`. |
| `LOOP START POINT` | Muestra donde debe comenzar la repeticion. |
| `END POINT` | Muestra donde termina el bucle y vuelve al inicio. |

Los valores se expresan en **muestras**, no en segundos.

## Como funciona

1. Convierte el WAV a una senal mono.
2. Detecta el periodo fundamental mediante autocorrelacion y refinamiento submuestral.
3. Identifica cruces por cero con pendiente positiva.
4. Compara segmentos de aproximadamente tres periodos.
5. Selecciona el candidato con mejor similitud entre el inicio y el final del bucle.

La busqueda binaria con `std::lower_bound` permite localizar rapidamente el cruce mas cercano a cada candidato.

## Contenido del proyecto

| Archivo | Descripcion |
|---|---|
| `buscar_loop.cpp` | Programa principal escrito en C++17. |
| `buscar_loop.exe` | Ejecutable ya compilado para Windows x86_64. |
| `auto.py` | Utilidad alternativa en Python con seleccion grafica de archivos. |
| `voicenl 036.wav` ... `041.wav` | Muestras WAV de ejemplo. |

## Requisitos

### Ejecutar el programa compilado

- Windows x86_64.
- El ejecutable y `libsndfile-1.dll` deben estar disponibles.
- Puedes colocar la DLL junto al `.exe` o agregar su carpeta a `PATH`.

### Compilar desde el codigo

Necesitas:

- Un compilador compatible con C++17.
- Libsndfile.
- `g++` con soporte para MSYS2/MinGW-w64.

Ejemplo para Windows:

```powershell
g++ -std=c++17 -O3 buscar_loop.cpp -o buscar_loop.exe -lsndfile
```

## Uso rapido

### Un archivo

Arrastra el WAV sobre `buscar_loop.exe` o ejecutalo desde PowerShell:

```powershell
.\buscar_loop.exe ".\voicenl 036.wav"
```

### Varios archivos

```powershell
.\buscar_loop.exe ".\voicenl 036.wav" ".\voicenl 038.wav" ".\voicenl 040.wav"
```

### Todos los WAV de la carpeta

```powershell
Get-ChildItem -Filter "*.wav" |
    ForEach-Object { & ".\buscar_loop.exe" $_.FullName }
```

## Ejemplo de salida

```text
======================================================
   VALORES EXACTOS PARA LA PANTALLA DE TU TECLADO
======================================================
ARCHIVO          : voicenl 036.wav (261.63 Hz)
START POINT      : 0
LOOP START POINT : 48210
END POINT        : 124560
SCORE            : 0.9412
------------------------------------------------------
```

- `SCORE` indica la calidad relativa del bucle encontrado.
- Un valor cercano a `1.0` suele representar mayor coincidencia entre las formas de onda.
- Si no se encuentra un bucle valido, el programa mostrara un aviso y continuara con el siguiente archivo.

## Interpretar los puntos

Supongamos esta salida:

```text
START POINT      : 0
LOOP START POINT : 48210
END POINT        : 124560
```

La reproduccion comienza en la muestra `0`, vuelve a la muestra `48210` al llegar a la muestra `124560` y continua repitiendo ese tramo.

## Utilidad Python

`auto.py` ofrece una interfaz grafica para seleccionar uno o varios archivos. Requiere Python, NumPy, SciPy y SoundFile.

```powershell
python auto.py
```

Se abre un selector de archivos y los resultados se muestran en la consola.

## Integracion en otros programas

- **Uso directo en C++:** Puedes reutilizar las funciones `detectar_periodo_fundamental`, `encontrar_cruces_por_cero` y `buscar_loop_teclado` dentro de tu propio proyecto.
- **Llamada desde otros lenguajes o scripts:** Puedes ejecutar `buscar_loop.exe` pasando las rutas de los archivos `.wav` como argumentos y leer la salida estandar desde Python, C#, Node.js u otra herramienta.

## Distribucion

Al compartir el ejecutable en Windows:

1. Incluye `buscar_loop.exe`.
2. Incluye `libsndfile-1.dll` si no esta disponible en el equipo.
3. Conserva los archivos WAV o distribuye rutas accesibles al ejecutar el programa.
