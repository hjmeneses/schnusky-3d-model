# Schnusky 3D Model for OBS

*English below.*

Fuente para OBS Studio con un **globo terráqueo 3D que gira y se acerca al pasar de una escena a otra**, como la transición Transformación de PowerPoint. Pones la misma fuente en varias escenas, guardas una pose en cada una y, al cambiar de escena, el globo viaja de una pose a la otra.

<img src="images/movimiento.jpg" alt="Cuatro cuadros del cambio de escena: el globo gira desde África hasta quedar cerca de México" width="900">

- **Una pose por escena:** longitud, latitud, inclinación, tamaño, posición y giro continuo.
- **Se mueve desde que empieza la transición**, no cuando termina. Puede durar lo que tú digas o lo mismo que la transición de OBS.
- **Se puede interrumpir:** si cambias de escena a medio camino, sigue desde donde va, sin saltos.
- **Vueltas de más** antes de llegar, si quieres que el viaje se note.
- **Luz, noche y atmósfera** ajustables, sobre fondo transparente. Encima acepta cualquier filtro de OBS.
- **Cambia el mapa** por cualquier imagen de 2:1: la Luna, Marte o un planeta inventado.

<img src="images/escenas.jpg" alt="El mismo globo en tres escenas: completo, cerca de México y pequeño en una esquina" width="900">

**Estado:** en desarrollo (0.1.0, sin versión publicada). Por ahora el único modelo es el globo; los modelos `.glb` son el siguiente paso. Lo que se ha probado y lo que falta está en [TESTING.md](TESTING.md).

## Cómo se usa

1. En la primera escena: **+** en Fuentes → **Modelo 3D Schnusky**.
2. En las demás escenas agrega **la misma fuente** (**+** → *Añadir existente*, o copiar y *Pegar (referencia)*). Si la duplicas, serán dos globos distintos y no habrá movimiento entre ellos.
3. Abre Propiedades, acomoda el globo y presiona **Guardar pose para esta escena**. Cambia de escena y repite.

Conviene saber:

- Una escena **sin pose guardada** deja el globo como estaba.
- En **modo estudio** los botones guardan la pose de la escena en vista previa. Como es una sola fuente, lo que muevas al acomodarla también se ve en el programa.
- **Cancelar** en Propiedades deshace también las poses guardadas desde que abriste la ventana, y **Predeterminados** borra todas.
- Si el globo no se estaba viendo en la escena anterior, aparece ya en su pose.

## Ajustes

- **Pose:** longitud, latitud, inclinación, tamaño (más de 100 % se sale del cuadro y se ve de cerca), posición y giro continuo en grados por segundo.
- **Movimiento entre escenas:** duración propia o la de la transición, segundos y vueltas de más. Con un corte, que no dura nada, se usan los segundos.
- **Apariencia:** mapa, dirección de la luz, oscuridad de la noche, atmósfera y su color.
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

## Transparencia y uso de IA

El código, los shaders, las pruebas y la documentación de este plugin se escribieron con asistentes de programación de IA, bajo la dirección del autor. Qué se ha probado, en qué sistema y qué no, está en [TESTING.md](TESTING.md).

---

## English

An OBS Studio source with a **3D globe that spins and zooms as you go from one scene to another**, like PowerPoint's Morph transition. Put the same source in several scenes, save a pose in each one, and the globe travels from one pose to the next when you switch.

<img src="images/movimiento.jpg" alt="Four frames of a scene change: the globe turns from Africa until it is close to Mexico" width="900">

- **One pose per scene:** longitude, latitude, tilt, size, position and continuous spin.
- **It moves from the start of the transition**, not after it ends. It can take as long as you say or exactly as long as the OBS transition.
- **It can be interrupted:** switch scenes halfway and it carries on from where it is, without jumps.
- **Extra turns** before arriving, if you want the trip to be noticed.
- Adjustable **light, night and atmosphere** over a transparent background. Any OBS filter works on top.
- **Swap the map** for any 2:1 image: the Moon, Mars or a planet of your own.

<img src="images/escenas.jpg" alt="The same globe in three scenes: whole, close to Mexico, and small in a corner" width="900">

**Status:** in development (0.1.0, no release yet). The globe is the only model for now; `.glb` models are the next step. What has and has not been tested is in [TESTING.md](TESTING.md).

### How to use it

1. In the first scene: **+** under Sources → **Schnusky 3D Model**.
2. In the other scenes add **the same source** (**+** → *Add Existing*, or copy and *Paste (Reference)*). If you duplicate it you get two separate globes and nothing moves between them.
3. Open Properties, arrange the globe and press **Save pose for this scene**. Switch scenes and repeat.

Good to know:

- A scene **without a saved pose** leaves the globe as it was.
- In **studio mode** the buttons save the pose of the preview scene. It is a single source, so whatever you move while arranging it also shows on program.
- **Cancel** in Properties also undoes the poses saved since you opened the window, and **Defaults** deletes them all.
- If the globe was not visible in the previous scene, it appears already in its pose.

### Settings

- **Pose:** longitude, latitude, tilt, size (above 100 % it leaves the frame and you see it up close), position, and continuous spin in degrees per second.
- **Movement between scenes:** its own duration or the transition's, seconds, and extra turns. With a cut, which has no length, the seconds are used.
- **Look:** map, light direction, night darkness, atmosphere and its color.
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

### Development Transparency & AI Disclosure

The code, shaders, tests and documentation of this plugin were written with AI coding assistants under the author's direction. What has been tested, on which system, and what has not, is in [TESTING.md](TESTING.md).

## License

GPL-2.0, like the OBS plugin template it is based on.
