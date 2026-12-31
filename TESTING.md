# Pruebas / Testing

[Español](#español) · [English](#english)

---

## Español

Cómo se prueba **Schnusky 3D Model for OBS** antes de publicar una versión. Las herramientas y los detalles de cada revisión están en [Schnusky Plugin Tools](https://github.com/hjmeneses/schnusky-plugin-tools).

### 1. Mientras desarrollas
- Shaders: `check-shader.ps1 .` compila cada `.shader` / `.effect` del repo para Direct3D y OpenGL sin abrir OBS.
- Formato: clang-format 19.1.1 y gersemi, las mismas versiones que revisa el CI.
- Prueba visual en un OBS portátil aparte: copiar a mano la DLL y `data/`, y comprobar que la DLL sea del commit actual antes de reportar un bug. Nunca en el OBS de uso diario sin cerrarlo antes.

### 2. Antes de subir: gates
El hook `pre-push` corre `plugin-gates.ps1`; si algo falla, el push no sale (`git push --no-verify` para saltarlo).
- **CI y empaquetado:** el Ubuntu del build coincide con el que se empaqueta, `macos-26`, `AUTOMOC_COMPILER_PREDEFINES OFF` si usa Qt, scripts 100755 y `run-*` como symlinks, correo en `buildspec.json`, tags y versión, imágenes del README en git.
- **Shaders:** compilan en D3D y OpenGL, sin casts estilo C, nombres reservados ni `Sample()` en bucles de vueltas por píxel (lo rechaza el compilador de D3D; el gate dice si usar `SampleLevel` o `SampleGrad`).
- **Reglas de este repo** (`.gates.json`): ver abajo.

### 3. CI
Cada push compila Windows x64, macOS universal y Ubuntu 26.04, y revisa el formato. Si macOS sale *cancelled* sin pasos fallidos, es falta de runners de GitHub: relanzar con `gh run rerun <id> --failed`.

### 4. Prueba de humo en Linux
`plugin-smoke-wsl.ps1 .` baja el paquete de Ubuntu que el CI compiló para el commit actual, lo instala en un OBS 33 de WSL y revisa: cada filtro/fuente se registra, se crea y dibuja; OBS cierra solo en menos de 20 s; no agrega fugas de memoria.

### 5. macOS
Sin prueba en ejecución: solo compila en el CI. Revisar a mano en una Mac cuando cambie algo de interfaz o de gráficos.

### 6. Versión nueva
1. Subir `version` en `buildspec.json`.
2. Gates, CI en verde y prueba de humo en Linux.
3. Prueba visual en el OBS portátil.
4. Tag `X.Y.Z`: el CI crea el release con `.zip`, `.pkg`, `.deb` y el código fuente.
5. Notas bilingües en el release.

### Lo propio de este plugin
**Movimiento, sin OBS** (`tests/test-motion.c`):

```powershell
cmake -S tests -B build_tests
cmake --build build_tests --config Release
ctest --test-dir build_tests -C Release
```

**Escenas con libobs real y sin ventana** (`tests/render-scenes.c`, solo Windows): recorre tres escenas, guarda cuadros en `.ppm`, mide la tarjeta y falla si OBS registra algún aviso.

```powershell
cmake -S tests -B build_tests -DOBS_DEPS="$PWD\.deps"
cmake --build build_tests --config Release
$env:PATH = "C:\Program Files\obs-studio\bin\64bit;$env:PATH"
build_tests\Release\render-scenes.exe [-gl] "C:/Program Files/obs-studio" <dll> <carpeta data> <prefijo> [timing=1] [canvas=10] [hide=20] [model=<archivo.glb>] [wait=8] [output=1920x1080] [near=<lon>,<lat>,<tamaño>]
```

Los modelos con relieve se prueban también a 1080p y de cerca (`output=1920x1080 near=35,8,200`): en la 0.1.0 el relieve desaparecía al acercarse y a 1280x720 no se notaba.

**Archivos `.glb` dañados** (`tests/damage-models.c`, en Linux con el detector de errores de memoria): altera modelos al azar y comprueba que ninguno tumbe el lector. El comando está al principio del archivo.

**Prueba de humo:** fuente `schnusky_3d_model`. **Shaders revisados:** `data/effects/model.effect`.

**Estado al 2026-12-31 (0.1.0)**

Probado:
- Windows, libobs 33 sin ventana, D3D11 y OpenGL: fundido, corte, duración de la transición, vueltas de más, mapa de otro tamaño, imagen que no existe, 22 s oculto y de regreso. El cuadro de México, el que se queda quieto, es idéntico en D3D11 y OpenGL.
- Lienzos de 8 bits, 10 bits SDR y HDR.
- Costo del dibujo en una GTX 1650 Ti, en movimiento: 0.19 ms a 720p, 0.31 ms a 1080p y 0.56 ms a 4K. Quieto no se vuelve a dibujar.
- OBS 33 en Ubuntu 26.04 (WSL, pantalla virtual, sin tarjeta de video): botones de guardar y olvidar, Propiedades abierta, renombrar una escena, modo estudio y 12 cambios de escena seguidos.
- El globo, a mano, en OBS 33.1 beta para Windows.
- Modelos `.glb`, con los de prueba de Khronos: metal y rugosidad, relieve, transparencias, colores por vértice, esqueletos y orientación. D3D11 contra OpenGL y los tres lienzos: sin diferencias a la vista (5 niveles de 255 como mucho).
- Un ajedrez de 41 MB y 1.5 millones de triángulos: carga en 4 s sin detener el video y cuesta 1.6 ms a 720p. Un casco de 15 mil triángulos cuesta 0.22 ms.
- En el OBS de Ubuntu: archivos comprimidos, vacíos o que no son modelos, ruta con acentos, textura WebP, cambiar de archivo a media carga y borrar la fuente a media carga.
- Más de 30 mil archivos dañados al azar, sin cierres ni fugas.

Falta:
- Usar modelos `.glb` a mano en OBS para Windows.
- macOS.

Conocido:
- Si los ajustes de una fuente cambian mientras su ventana de Propiedades está abierta, y se borra la fuente sin cerrar esa ventana, OBS 33 aborta al cerrarse. Pasa igual con la fuente de color de OBS. Aquí cuenta también el cambio de escena, porque actualiza los deslizadores.
- Oculta 10 s, la fuente suelta sus texturas. En Direct3D el controlador puede conservar esa memoria para OBS, así que el Administrador de tareas no siempre baja.
---

## English

How **Schnusky 3D Model for OBS** is tested before a release. The tools and the details of each check live in [Schnusky Plugin Tools](https://github.com/hjmeneses/schnusky-plugin-tools).

### 1. While developing
- Shaders: `check-shader.ps1 .` compiles every `.shader` / `.effect` in the repo for Direct3D and OpenGL without opening OBS.
- Formatting: clang-format 19.1.1 and gersemi, the same versions CI checks.
- Visual test in a separate portable OBS: copy the DLL and `data/` by hand, and make sure the DLL is from the current commit before reporting a bug. Never in the everyday OBS without closing it first.

### 2. Before pushing: gates
The `pre-push` hook runs `plugin-gates.ps1`; if anything fails, the push is blocked (`git push --no-verify` to skip).
- **CI and packaging:** the build's Ubuntu matches the packaged one, `macos-26`, `AUTOMOC_COMPILER_PREDEFINES OFF` with Qt, scripts 100755 and `run-*` as symlinks, an email in `buildspec.json`, tags and version, README images tracked.
- **Shaders:** compile for D3D and OpenGL, with no C-style casts, reserved names or `Sample()` in loops whose iteration count varies per pixel (the D3D compiler rejects it; the gate says whether to use `SampleLevel` or `SampleGrad`).
- **This repo's rules** (`.gates.json`): see below.

### 3. CI
Every push builds Windows x64, macOS universal and Ubuntu 26.04, and checks formatting. If macOS ends *cancelled* with no failed step, GitHub ran out of runners: rerun with `gh run rerun <id> --failed`.

### 4. Linux smoke test
`plugin-smoke-wsl.ps1 .` downloads the Ubuntu package CI built for the current commit, installs it in a WSL OBS 33 and checks: every filter/source registers, can be created and draws; OBS quits on its own within 20 s; no extra memory leaks.

### 5. macOS
No runtime test: it only builds in CI. Check by hand on a Mac when UI or graphics code changes.

### 6. New release
1. Bump `version` in `buildspec.json`.
2. Gates, green CI and the Linux smoke test.
3. Visual test in the portable OBS.
4. Tag `X.Y.Z`: CI creates the release with `.zip`, `.pkg`, `.deb` and the source.
5. Bilingual release notes.

### Specific to this plugin
**Movement, without OBS** (`tests/test-motion.c`):

```powershell
cmake -S tests -B build_tests
cmake --build build_tests --config Release
ctest --test-dir build_tests -C Release
```

**Scenes with the real libobs and no window** (`tests/render-scenes.c`, Windows only): goes through three scenes, saves frames as `.ppm`, times the GPU and fails if OBS logs any warning.

```powershell
cmake -S tests -B build_tests -DOBS_DEPS="$PWD\.deps"
cmake --build build_tests --config Release
$env:PATH = "C:\Program Files\obs-studio\bin\64bit;$env:PATH"
build_tests\Release\render-scenes.exe [-gl] "C:/Program Files/obs-studio" <dll> <data folder> <prefix> [timing=1] [canvas=10] [hide=20] [model=<file.glb>] [wait=8] [output=1920x1080] [near=<lon>,<lat>,<size>]
```

Models with relief are also tested at 1080p and up close (`output=1920x1080 near=35,8,200`): in 0.1.0 relief vanished when zooming in, and it did not show at 1280x720.

**Damaged `.glb` files** (`tests/damage-models.c`, on Linux with the memory error checker): alters models at random and checks that none of them takes the reader down. The command is at the top of the file.

**Smoke test:** source `schnusky_3d_model`. **Shaders checked:** `data/effects/model.effect`.

**Status on 2026-12-31 (0.1.0)**

Tested:
- Windows, libobs 33 with no window, D3D11 and OpenGL: fade, cut, transition-length movement, extra turns, a map of another size, a missing image, 22 s hidden and back. The Mexico frame, the one that stays still, is identical in D3D11 and OpenGL.
- 8-bit, 10-bit SDR and HDR canvases.
- Drawing cost on a GTX 1650 Ti while moving: 0.19 ms at 720p, 0.31 ms at 1080p and 0.56 ms at 4K. When still, it is not redrawn.
- OBS 33 on Ubuntu 26.04 (WSL, virtual display, no GPU): save and forget buttons, Properties open, renaming a scene, studio mode and 12 scene changes in a row.
- The globe, by hand, in OBS 33.1 beta for Windows.
- `.glb` models, with Khronos's samples: metal and roughness, relief, transparency, vertex colors, skeletons and orientation. D3D11 against OpenGL and the three canvases: no visible difference (5 levels out of 255 at most).
- A 41 MB chess set with 1.5 million triangles: loads in 4 s without stalling the video and costs 1.6 ms at 720p. A helmet with 15 thousand triangles costs 0.22 ms.
- In OBS on Ubuntu: compressed files, empty ones and files that are not models, a path with accents, a WebP texture, switching files halfway through loading and deleting the source halfway through loading.
- Over 30 thousand randomly damaged files, with no crashes or leaks.

Not yet:
- Using `.glb` models by hand in OBS for Windows.
- macOS.

Known:
- If a source's settings change while its Properties window is open, and the source is deleted without closing that window, OBS 33 aborts on exit. OBS's own color source does the same. Here a scene change counts too, because it updates the sliders.
- After 10 s hidden the source frees its textures. With Direct3D the driver may keep that memory for OBS, so Task Manager does not always drop.
