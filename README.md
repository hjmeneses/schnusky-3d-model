# Schnusky 3D Model for OBS

*English below.*

Fuente para OBS Studio con un **globo terráqueo o un modelo 3D tuyo que gira y se acerca al pasar de una escena a otra**, como la transición Transformación de PowerPoint. Pones la misma fuente en varias escenas, guardas una pose en cada una y, al cambiar de escena, el modelo viaja de una pose a la otra.

<img src="images/movimiento.jpg" alt="Cuatro cuadros del cambio de escena: el globo gira desde África hasta quedar cerca de México" width="900">

- **Una pose por escena:** longitud, latitud, inclinación, tamaño, posición y giro continuo.
- **Se mueve desde que empieza la transición**, no cuando termina. Puede durar lo que tú digas o lo mismo que la transición de OBS.
- **Se puede interrumpir:** si cambias de escena a medio camino, sigue desde donde va, sin saltos.
- **Vueltas de más** antes de llegar, si quieres que el viaje se note.
- **Luz, noche y atmósfera** ajustables, sobre fondo transparente. Encima acepta cualquier filtro de OBS.
- **Cambia el mapa** por cualquier imagen de 2:1: la Luna, Marte o un planeta inventado.
- **O cambia el globo por un modelo `.glb`**, con sus materiales: metal, relieve, vidrio, partes que brillan y transparencias.

<img src="images/escenas.jpg" alt="El mismo globo en tres escenas: completo, cerca de México y pequeño en una esquina" width="900">

<img src="images/ajedrez.jpg" alt="Un tablero de ajedrez con piezas de mármol y vidrio en tres momentos del cambio de escena" width="900">

**Estado:** versión 0.1.1, compilada para OBS 33. Lo que se ha probado y lo que falta está en [TESTING.md](TESTING.md).

## Descarga e instalación

Descarga el último [release](https://github.com/hjmeneses/schnusky-3d-model/releases/latest) (requiere OBS 33):

- **Windows:** con OBS cerrado, descomprime el `.zip` en `C:\ProgramData\obs-studio\plugins`.
- **Ubuntu:** `sudo apt install ./schnusky-3d-model-<versión>-x86_64-linux-gnu.deb`.
- **macOS:** instala el `.pkg`. Solo se ha comprobado que compila.

## Cómo se usa

1. En la primera escena: **+** en Fuentes → **Modelo 3D Schnusky**.
2. En las demás escenas agrega **la misma fuente** (**+** → *Añadir existente*, o copiar y *Pegar (referencia)*). Si la duplicas, serán dos modelos distintos y no habrá movimiento entre ellos.
3. Abre Propiedades, acomoda el modelo y presiona **Guardar pose para esta escena**. Cambia de escena y repite.

Conviene saber:

- Una escena **sin pose guardada** deja el modelo como estaba.
- En **modo estudio** los botones guardan la pose de la escena en vista previa. Como es una sola fuente, lo que muevas al acomodarla también se ve en el programa.
- **Cancelar** en Propiedades deshace también las poses guardadas desde que abriste la ventana, y **Predeterminados** borra todas.
- Si el modelo no se estaba viendo en la escena anterior, aparece ya en su pose.

## Modelos .glb

El `.glb` es el formato 3D que exportan Blender, Sketchfab y casi todos los programas; trae la forma, los materiales y las texturas en un solo archivo. Elígelo en **Modelo (.glb)**, arriba en Propiedades. Si lo dejas vacío, vuelve el globo.

- El modelo se centra y se ajusta solo al tamaño de la fuente, sin importar en qué unidades venga.
- Se carga en segundo plano, sin detener el video.
- Las texturas de más de 2048 px se reducen a ese tamaño.
- **No se admite** la geometría comprimida con Draco o meshopt (Propiedades lo avisa), los `.gltf` con archivos sueltos ni las animaciones: un personaje sale en su postura inicial.
- El vidrio es una aproximación: deja ver lo que hay detrás, sin deformarlo.

## Ajustes

- **Modelo (.glb):** vacío muestra el globo.
- **Pose:** longitud, latitud, inclinación, tamaño (más de 100 % se sale del cuadro y se ve de cerca), posición y giro continuo en grados por segundo.
- **Movimiento entre escenas:** duración propia o la de la transición, segundos y vueltas de más. Con un corte, que no dura nada, se usan los segundos.
- **Apariencia:** dirección de la luz. En el globo, además, mapa, oscuridad de la noche, atmósfera y su color; en los modelos, fuerza de la luz y luz de alrededor.
- **Ancho y alto** de la fuente. Vienen del tamaño del lienzo.

## Compilar

Requiere CMake 3.28+ y Visual Studio 2022 con C++.

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64
cmake --install build_x64 --config RelWithDebInfo --prefix release
```

## Créditos

El mapa es *Blue Marble: Next Generation* (julio de 2004), de NASA Earth Observatory, reducido a 4096×2048. Ver [CREDITS.txt](data/maps/CREDITS.txt).

Los modelos se leen con [cgltf](https://github.com/jkuhlmann/cgltf) (MIT) y sus texturas con [stb_image](https://github.com/nothings/stb) (dominio público).

El ajedrez de la imagen es [A Beautiful Game](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/ABeautifulGame): modelo original de Moeen Sayed y Mujtaba Sayed (MaterialX Project), conversión a glTF de Ed Mackey ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)). No viene con el plugin.

## Transparencia y uso de IA

El código, los shaders, las pruebas y la documentación de este plugin se escribieron con asistentes de programación de IA, bajo la dirección del autor. Qué se ha probado, en qué sistema y qué no, está en [TESTING.md](TESTING.md).

---

## English

An OBS Studio source with a **globe, or a 3D model of your own, that spins and zooms as you go from one scene to another**, like PowerPoint's Morph transition. Put the same source in several scenes, save a pose in each one, and the model travels from one pose to the next when you switch.

<img src="images/movimiento.jpg" alt="Four frames of a scene change: the globe turns from Africa until it is close to Mexico" width="900">

- **One pose per scene:** longitude, latitude, tilt, size, position and continuous spin.
- **It moves from the start of the transition**, not after it ends. It can take as long as you say or exactly as long as the OBS transition.
- **It can be interrupted:** switch scenes halfway and it carries on from where it is, without jumps.
- **Extra turns** before arriving, if you want the trip to be noticed.
- Adjustable **light, night and atmosphere** over a transparent background. Any OBS filter works on top.
- **Swap the map** for any 2:1 image: the Moon, Mars or a planet of your own.
- **Or swap the globe for a `.glb` model**, with its materials: metal, relief, glass, glowing parts and transparency.

<img src="images/escenas.jpg" alt="The same globe in three scenes: whole, close to Mexico, and small in a corner" width="900">

<img src="images/ajedrez.jpg" alt="A chess board with marble and glass pieces at three moments of a scene change" width="900">

**Status:** version 0.1.1, built for OBS 33. What has and has not been tested is in [TESTING.md](TESTING.md).

### Download and install

Download the latest [release](https://github.com/hjmeneses/schnusky-3d-model/releases/latest) (requires OBS 33):

- **Windows:** with OBS closed, unzip the `.zip` into `C:\ProgramData\obs-studio\plugins`.
- **Ubuntu:** `sudo apt install ./schnusky-3d-model-<version>-x86_64-linux-gnu.deb`.
- **macOS:** install the `.pkg`. It has only been checked that it builds.

### How to use it

1. In the first scene: **+** under Sources → **Schnusky 3D Model**.
2. In the other scenes add **the same source** (**+** → *Add Existing*, or copy and *Paste (Reference)*). If you duplicate it you get two separate models and nothing moves between them.
3. Open Properties, arrange the model and press **Save pose for this scene**. Switch scenes and repeat.

Good to know:

- A scene **without a saved pose** leaves the model as it was.
- In **studio mode** the buttons save the pose of the preview scene. It is a single source, so whatever you move while arranging it also shows on program.
- **Cancel** in Properties also undoes the poses saved since you opened the window, and **Defaults** deletes them all.
- If the model was not visible in the previous scene, it appears already in its pose.

### .glb models

`.glb` is the 3D format that Blender, Sketchfab and most programs export; shape, materials and textures come in a single file. Choose it in **Model (.glb)**, at the top of Properties. Leave it empty to get the globe back.

- The model is centered and fitted to the source by itself, whatever units it was made in.
- It loads in the background, without stalling the video.
- Textures over 2048 px are reduced to that size.
- **Not supported:** geometry compressed with Draco or meshopt (Properties tells you), `.gltf` with loose files, and animations: a character shows in its initial posture.
- Glass is an approximation: it lets you see what is behind it, without bending it.

### Settings

- **Model (.glb):** empty shows the globe.
- **Pose:** longitude, latitude, tilt, size (above 100 % it leaves the frame and you see it up close), position, and continuous spin in degrees per second.
- **Movement between scenes:** its own duration or the transition's, seconds, and extra turns. With a cut, which has no length, the seconds are used.
- **Look:** light direction. The globe also has map, night darkness, atmosphere and its color; models have light strength and surrounding light.
- **Width and height** of the source. They default to the canvas size.

### Build

Requires CMake 3.28+ and Visual Studio 2022 with C++.

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64
cmake --install build_x64 --config RelWithDebInfo --prefix release
```

### Credits

The map is *Blue Marble: Next Generation* (July 2004) by NASA Earth Observatory, resized to 4096×2048. See [CREDITS.txt](data/maps/CREDITS.txt).

Models are read with [cgltf](https://github.com/jkuhlmann/cgltf) (MIT) and their textures with [stb_image](https://github.com/nothings/stb) (public domain).

The chess set in the picture is [A Beautiful Game](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/ABeautifulGame): original model by Moeen Sayed and Mujtaba Sayed (MaterialX Project), glTF conversion by Ed Mackey ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)). It does not come with the plugin.

### Development Transparency & AI Disclosure

The code, shaders, tests and documentation of this plugin were written with AI coding assistants under the author's direction. What has been tested, on which system, and what has not, is in [TESTING.md](TESTING.md).

## License

GPL-2.0, like the OBS plugin template it is based on.
