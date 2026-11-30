# AYTHER Tessera

Núcleo abierto de emulación multisistema para ejecución determinista,
observabilidad estructurada y sustitución gráfica en ejecución.

**Estado al 2026-11-30:** el MVP nativo de Windows x64 y Mega Drive obtuvo
[aceptación técnica](specs/001-mvp-core/acceptance-report.md) el 2026-10-20.
En la línea `v0.2.0-rc` del núcleo propio, las puertas **G1** (2026-11-09),
**G2** (2026-11-12) y **G3** (2026-11-16) están **cerradas**, con Tessera
activado por defecto en instalaciones nuevas de Lab y Play CE. La puerta **G2**
cerró con dos defectos de identidad de audio diferidos a microtemporización
post-G2/G3 (*Gunstar Heroes* y *Phantasy Star IV*, corte del stream DAC en
frontera de frame, registrados en [excepciones de paridad](docs/parity-exceptions.md)),
y **G3** aceptó la diferencia benigna del frame 315 de *Golden Axe*. Las puertas
**G4** (Mega-CD), **G5** (cartuchos especiales) y **G6** (SMS/GG/SG-1000 y Sega
Pico) mantienen pendiente su validación diferencial comercial contra `gpgx`.

- **Alcance distribuido en `v0.2.0-rc.11` (ABI 1.2, CLI en `en`/`es`):** el
  paquete `windows-release` compila con `TESSERA_BUILD_MEGADRIVE=ON` y
  `TESSERA_BUILD_SMS=OFF`, por lo que incluye **`megadrive`**, **`megacd`**
  (Mega-CD), **`pico`** (Sega Pico), **`synthetic.minimal`** y
  **`synthetic.complete`**. Los backends de **Master System (`mastersystem`)**,
  **Game Gear (`gamegear`)** y **SG-1000 (`sg1000`)** están desactivados hasta
  cerrar **G6**.
- **Criterio para próximos candidatos `v0.2.0-rc`:** antes de completar su
  validación diferencial comercial contra `gpgx`, los candidatos `v0.2.0-rc.*`
  pueden incluir únicamente los backends propios compilados bajo
  `TESSERA_BUILD_MEGADRIVE=ON` (`megadrive`, `megacd`, `pico`) y los sintéticos
  (`synthetic.minimal`, `synthetic.complete`), manteniendo `TESSERA_BUILD_SMS=OFF`
  (`mastersystem`, `gamegear`, `sg1000` excluidos) hasta cerrar **G6**, y sin
  `clownmdemu`.

La línea 0.2 sigue en candidatos `v0.2.0-rc` y no tiene versión estable; la
matriz fechada de puertas, locks y productos está en la [hoja de ruta](docs/roadmap.md).

El MVP utilizó ClownMDEmu tras compararlo con ares. Las
[fases 0](docs/phase-0-results.md), [1](docs/phase-1-results.md),
[2](docs/phase-2-results.md), [3](docs/phase-3-results.md),
[4](docs/phase-4-progress.md) y [5](docs/phase-5-progress.md) conservan la
evidencia de ese hito. El backend ClownMDEmu permanece solo como referencia
local y no forma parte del producto distribuido.

**Núcleo Mega Drive propio (spec 008, línea 0.2).** El backend de producto
de Mega Drive es `megadrive`, un núcleo propio escrito en sala limpia y
contrastado contra Genesis Plus GX como caja negra: 68000 (Moira), Z80 (floooh/chips),
YM2612 (ymfm), PSG, VDP con FIFO y DMA, mandos de tres y seis botones, SRAM y la
API de observación 1.1. Se compila por defecto (`TESSERA_BUILD_MEGADRIVE=ON`) y
es el que se elige para contenido Mega Drive cuando no se pide un backend por id.
Las [excepciones de paridad](docs/parity-exceptions.md) aprobadas y el
[contrato de observación](docs/observation-contract.md) documentan lo que
difiere del oráculo y por qué.

## Alcance y arquitectura aprobados

El MVP inicial cubrió Windows x64 y Mega Drive. Tessera detecta el sistema y
despacha su implementación mediante una API C nativa, utilizable sin interfaz
gráfica. La ruta MVP validada conecta Tessera con Engine y Runtime, conservando
identificación de recursos, paquetes `.ay` y composición HD. La fase 6 añadió
backends nativos de Master System, Game Gear y SG-1000; su alcance y validación
son distintos de los criterios de aceptación del MVP inicial.

La ruta nativa no requiere libretro. Observación y presentación deben conservar
el estado emulado y las salidas originales; el respaldo utiliza el vídeo original.
Otros sistemas, editor nuevo y sustitución sonora quedan fuera del MVP.
Los backends añadidos después del MVP requieren su propia validación; la
sustitución sonora sigue fuera de ese alcance.

El MVP demostró replay de 3.000 frames, restauración entre procesos, capturas
coherentes, sustitución gráfica real y presentación mediante Runtime. El
[informe de aceptación](specs/001-mvp-core/acceptance-report.md) identifica
las pruebas FX-01, FX-02 y FX-03 y sus límites de medición.

## Compilación y validación local

Se requiere Windows x64 con Visual Studio/MSVC v145 14.51 o posterior, SDK Windows,
LLVM `clang-cl` 22 o posterior (la STL de MSVC 14.52 rechaza Clang anterior a 22;
CI instala LLVM 22.1.8 con `tools/install_pinned_llvm.ps1`), CMake y Ninja. Los presets y el wrapper usan `clang-cl` con ABI
MSVC y CRT `/MD`; el wrapper configura el entorno x64 y comprueba
una caché de dependencias fijadas por hash. Desde la raíz, con la caché disponible:

```powershell
./tools/bootstrap-dependencies.ps1 -Offline
./tools/check.ps1 -Preset windows-dev -Jobs 1
```

Ese preset construye lo que se distribuye, con el núcleo `megadrive` y sin
ClownMDEmu, y ejecuta sus pruebas unitarias y de contrato. El banco diferencial
contra gpgx usa `windows-md-dev`. Para comparar con ClownMDEmu se usa el árbol de
referencia, que requiere preparar las fuentes fijadas del backend con
`./tools/bootstrap-backends.ps1` y no es instalable; allí cada prueba
`integration.megadrive_*` corre con `megadrive` y, con el sufijo `_clown`, con
ClownMDEmu:

```powershell
./tools/check.ps1 -Preset windows-clown-reference -Jobs 1
```

Estos comandos ejecutan unidad, contratos C/C++, CLI y replay sintético.
Las descargas requieren `-Download` explícito. La [guía de validación](specs/001-mvp-core/quickstart.md)
incluye diagnósticos, SDK Engine y probes. Mantener una compilación activa;
los candidatos se construyen con un trabajo para limitar memoria.

```powershell
./build/windows-dev/src/tessera.exe backend list
./build/windows-dev/src/tessera.exe demo --backend synthetic.complete --scenario action --frames 3000 --observer two-readers
```

## Ejemplo en C (`examples/hola_sesion`)

El ejemplo [hola_sesion](examples/hola_sesion/main.c) en C11 consume el paquete
instalado de Tessera mediante `find_package(Tessera 0.2 CONFIG REQUIRED)`,
construye la configuración de sesión con `tessera_session_config_build_v1`,
avanza 300 frames y exporta el último frame original en formato PPM P6.

```powershell
# 1. Instalar el paquete compilado en un prefijo local
cmake --install build/windows-dev --prefix C:\temp\tessera-pkg

# 2. Configurar y compilar el ejemplo desde un directorio limpio
cmake -S examples/hola_sesion -B C:\temp\hola-build -G Ninja `
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH=C:\temp\tessera-pkg
cmake --build C:\temp\hola-build

# 3. Modo sintético (sin argumentos -> hola_sesion.ppm, 16x16)
C:\temp\hola-build\hola_sesion.exe
# api 1.2
# backend=synthetic.complete frame=16x16 out=hola_sesion.ppm

# 4. Modo ROM (Mega Drive -> salida.ppm, 320x224)
C:\temp\hola-build\hola_sesion.exe ruta\a\rom.md C:\temp\salida.ppm
# api 1.2
# backend=megadrive frame=320x224 out=C:\temp\salida.ppm
```

La [hoja de ruta](docs/roadmap.md) resume las decisiones de alcance, las fases y las puertas.
La [guía de CLI](docs/cli.md) describe trazas, generación de fixtures e informes.
Mega Drive se reconoce por bytes y se abre con `megadrive`; ClownMDEmu, en el
árbol de referencia, solo se elige por su id.

## Documentación del MVP

- [Constitución](docs/constitution.md), [especificación](specs/001-mvp-core/spec.md)
  y [plan técnico](specs/001-mvp-core/plan.md).
- [Contrato ABI C 1.0](specs/001-mvp-core/contracts/native-api.md),
  [encabezado público](include/tessera/tessera.h)
  y [tareas](specs/001-mvp-core/tasks.md).
- [Entorno comprobado](docs/development-environment.md),
  [evaluación de candidatos](docs/backend-selection.md) y
  [resultados y límites](docs/phase-0-results.md).

## Licencias y contribuciones

El código y la documentación originales de Tessera se ofrecen bajo
[MPL-2.0](LICENSE), la misma licencia que Engine, Runtime y Play CE. Los
paquetes `v0.1.0-mvp.1` y `v0.1.0-mvp.2` se publicaron antes del cambio y
conservan MIT para el código propio.
Los componentes externos conservan sus licencias y obligaciones: consultar el
[inventario](legal/DEPENDENCIES.csv) y los
[avisos de terceros](legal/THIRD_PARTY_NOTICES.md).

ClownMDEmu, clown68000 y clownz80 (AGPL-3.0) ya no forman parte de lo que se
instala ni se publica: el backend Mega Drive basado en ellos es una referencia
local para el banco diferencial. Se compila solo con
`-DTESSERA_BUILD_CLOWN_REFERENCE=ON` (preset `windows-clown-reference`), en un
árbol separado que no se puede instalar, y ningún artefacto distribuido contiene
código AGPL. Los candidatos de la línea 0.2 incluyen el núcleo propio `megadrive`,
compilado con Moira (MIT), el Z80 de floooh/chips (Zlib) e ymfm (BSD-3-Clause),
cuyas licencias viajan en `share/tessera/licenses/`.

No incorporar código restringido de Genesis Plus GX sin permisos adicionales
suficientes. La disponibilidad de fuentes no concede por sí sola derechos
comerciales. Juegos, BIOS, audio y gráficos tienen derechos independientes;
los fixtures públicos deben ser propios o contar con autorización explícita.

Las contribuciones deben incluir validación reproducible y procedencia del
material aportado, conforme a la constitución del proyecto.
