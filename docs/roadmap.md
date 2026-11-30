# Hoja de ruta de Tessera

Fuente: spec 008 (`specs/008-AYTHER-tessera-parity` del monorrepo) y su plan. Completa DA-1 a DA-8 y los enlaces (TP-010.1).

## Estado al 2026-11-30

El [MVP inicial](../specs/001-mvp-core/acceptance-report.md) obtuvo aceptación
técnica el 2026-10-20. Esta hoja de ruta describe la ampliación 0.2 y sus
puertas de paridad e integración. El núcleo propio se distribuye en los
candidatos `v0.2.0-rc` (`v0.2.0-rc.11`, ABI 1.2, CLI localizada en `en`/`es`);
no hay versión estable ([política de versiones](../SECURITY.md)).

- **Puertas cerradas:** **G1** (2026-11-09), **G2** (2026-11-12), **G3**
  (2026-11-16) y **G7** (2026-11-30, por pedido `TP-701.1..5`), incluyendo la
  adopción de Tessera como proveedor por defecto en instalaciones nuevas de Lab y
  Play CE y la retirada de la etiqueta «Experimental».
- **Puertas abiertas / parciales:** **G4** (Mega-CD), **G5** (cartuchos
  especiales) y **G6** (Master System, Game Gear, SG-1000 y Sega Pico).
  - En **`v0.2.0-rc.11`**, `windows-release` compila con
    `TESSERA_BUILD_MEGADRIVE=ON` y `TESSERA_BUILD_SMS=OFF`, por lo que
    distribuye **`megadrive`**, **`megacd`**, **`pico`**,
    **`synthetic.minimal`** y **`synthetic.complete`**, mientras
    **`mastersystem`**, **`gamegear`** y **`sg1000`** permanecen desactivados.
  - **Alcance permitido para próximos candidatos `v0.2.0-rc`:** antes de
    completar su validación diferencial comercial contra `gpgx`, los candidatos
    `v0.2.0-rc.*` pueden incluir únicamente `megadrive`, `megacd`, `pico`
    (`TESSERA_BUILD_MEGADRIVE=ON`) y los sintéticos (`synthetic.minimal`,
    `synthetic.complete`), manteniendo `TESSERA_BUILD_SMS=OFF` hasta cerrar
    **G6**, y sin incluir `clownmdemu`.
- **Defectos diferidos:**
  - **Corte del stream DAC en frontera de frame** (*Phantasy Star IV* tramos
    0–600 y *Gunstar Heroes* tramos 1800–2400): registrado en
    [excepciones de paridad](parity-exceptions.md) («Defectos abiertos») y
    diferido al cierre de G2 (2026-11-12) hacia la línea de microtemporización
    post-G2/G3.
  - **Frame 315 de *Golden Axe*** (1 sprite residual `SEGA - S.png` en `gpgx`
    frente a 0 en Tessera): aceptado como diferencia conocida y benigna al
    cierre de G3 (2026-11-16).

## Matriz fechada de puertas (actualizada al 2026-11-30)

| Puerta | Estado | Fecha | Acta (monorrepo) | Commit | Paquete | Ejecución / verificación |
|---|---|---|---|---|---|---|
| **G0** | Lista fijada (prerrequisitos previos a G1) | 2026-11-03 | `specs/008-AYTHER-tessera-parity/evidence/g0/approval.md` | — | — | Sesión del 2026-11-03 («TP-017 aprobados»); prerrequisitos consolidados antes de G1 |
| **G1** | **Cerrada** | 2026-11-09 | `specs/008-AYTHER-tessera-parity/evidence/g1/approval.md` | `4c60965` (`feat/g0-foundations`) | `v0.2.0-rc.2` (SHA-256 `4a6f5ec...`) | `windows-md-dev` 1653/1653, `windows-clown-reference` 57/57, `windows-release` 46/46, `2026-11-09-diffbench.json` (7/7 `identical`), `2026-11-09-perf.json` (35/35) |
| **G2** | **Cerrada** (con 2 defectos diferidos) | 2026-11-12 | `specs/008-AYTHER-tessera-parity/evidence/g2/approval.md` | `4ae22b7` (`feat/g0-foundations`) | `v0.2.0-rc.8` (SHA-256 `9742e33...`) | CI `43290948509` en verde; `windows-md-dev` 1684/1684; Engine 256/257 (`-j 4`); `parity_bench check` 289 ROMs (`undeclared=0`); `2026-11-12-cross-packs.json` (`equal: true`) |
| **G3** | **Cerrada** | 2026-11-16 | `specs/008-AYTHER-tessera-parity/evidence/g3/approval.md` | Engine `2f04a02` (PR #59), Runtime `00e6f9f` (PR #69), Lab `70937a6` (PR #37), Play CE `a98c8bf` (PR #1) | Engine `v0.1.0-rc.25` / `native-v0.1.0-rc.25`, Runtime `v0.1.0-beta.17` | `2026-11-16-golden-axe.json` (4/4 sentidos en Runtime, 3188/3189 en `parity_bench`), `2026-11-13-perf.json` (47/47), `parity_compare_test.py` (17/17) |
| **G4** | **Abierta / parcial** (`TP-401.9` y `TP-401.10` pendientes) | 2026-11-30 | `specs/008-AYTHER-tessera-parity/evidence/g4/approval.md` | `11ff04b` / `025ba13` | `v0.2.0-rc.11` (`megacd` incluido) | Pruebas unitarias/contrato `20/20` en verde; pendiente campaña diferencial comercial contra `gpgx` con `AYTHER_CORPUS_DIR` / `AYTHER_MCD_BIOS_PATH` |
| **G5** | **Abierta / parcial** (`TP-501.7` y `TP-501.8` pendientes) | 2026-11-30 | `specs/008-AYTHER-tessera-parity/evidence/g5/approval.md` | `025ba13` | `v0.2.0-rc.11` (`megadrive`) | `unit.md_special_cart` y sintéticos `7/7` en verde; pendiente campaña diferencial comercial contra `gpgx` en `AYTHER_CORPUS_DIR` |
| **G6** | **Abierta / parcial** (`TESSERA_BUILD_SMS=OFF` en release; `TP-601.6` y `TP-602.2` pendientes) | 2026-11-30 | `specs/008-AYTHER-tessera-parity/evidence/g6/approval.md`, `tp-602-pico-approval.md` | `3750f88` / `025ba13` | `v0.2.0-rc.11` (`pico` incluido; SMS/GG/SG-1000 desactivados) | SMS/GG/SG-1000 evaluados con desfase de 1 frame; Pico verificado en sintéticos (`12/12`), pendiente campaña comercial contra `gpgx` |
| **G7** | **Cerrada por pedido** (`TP-701.1..5`) | 2026-11-30 | `specs/008-AYTHER-tessera-parity/evidence/g7/approval.md` | `025ba13` | `v0.2.0-rc.11` | `11/11` pruebas en Tessera + `audio_equalizer_tests` (`2/2`) y `runtime_options_tests` (`241/241`) en Runtime |

## Estado de los productos (comprobado al 2026-11-30)

| Repositorio | `origin/main` (último PR fusionado) | Locks relevantes | Última release | CI en `main` |
|---|---|---|---|---|
| **AYTHER-Tessera** | `025ba13` (PR #13, 2026-11-30) | ABI `1.2` (`tessera_session_config_build_v1`) | `v0.2.0-rc.11` (`Pre-release`) | `CI` `46523914624`, `Native release` `46523937754` (`success`) |
| **AYTHER-Engine** | `e5e228b` (PR #68, 2026-11-29) | `dependencies/tessera.lock.json` -> `v0.2.0-rc.9` (`d29385a`) | `v0.1.0-rc.31` y `native-v0.1.0-rc.31` (`Pre-release`) | `CI` `46450055934`, `Runtime integration` `46264579476` (`success`) |
| **AYTHER-Runtime** | `75c530b` (PR #77, 2026-11-29) | Locks Engine -> `v0.1.0-rc.31` / `native-v0.1.0-rc.31`; `tessera.native-mvp.lock.json` -> `v0.2.0-rc.10` (`3750f88`) | `v0.1.0-beta.21` | `CI` `46453543612`, `QA` `46455699576` (`success`) |
| **AYTHER-Lab** | `14f9336` (PR #44, 2026-11-25) | `tools/dependencies-lock.json` -> Engine `v0.1.0-rc.25`, Runtime `v0.1.0-beta.17` | `0.1.0-beta.2` (2026-10-09) | `Lab repository checks` `45707907110` (`failure` por BOM en `tests/integration/recovery_kill_e2e.ps1`) |
| **AYTHER-Play-CE** | `5daec36` (PR #6, 2026-11-20) | `tools/runtime-lock.json` -> `v0.1.0-beta.21`; `Cargo.toml` -> `ayther_core` `v0.1.0-rc.19` | `v0.1.0-beta.2` (2026-11-20) | `Scheduled` `46144539151` (`success`) |

## Decisiones de alcance
- DA-1: núcleo propio con paridad con gpgx; Lab, Runtime y Play CE lo incluyen.
- DA-2: toda la observación de la ABI 1.10, salvo los canales de supresión (PQ-1).
- DA-3: licencia MPL-2.0; ClownMDEmu queda como referencia local no distribuida.
- DA-4: híbrido permisivo: Moira (MIT), chips `z80.h` (zlib) y ymfm (BSD-3); VDP, bus, I/O y PSG propios.
- DA-5: las tomas quedan ligadas al emulador que las grabó y declaran su procedencia; los packs `.ay` no se vuelven a hornear al cambiar de núcleo.
- DA-6: Lab y Play CE pueden usar Tessera o un core externo; la opción se elige en Ajustes generales.
- DA-7: la identidad de los elementos es la misma en ambos núcleos, así que los packs son portables entre ellos.
- DA-8: gpgx es el referente y la base de comparación; es el único core externo por ahora.

## Enlaces
- Spec y plan: `specs/008-AYTHER-tessera-parity/spec.md` y `plan.md` del monorrepo (locales, no están en este repositorio).
- Política de sala limpia: [clean-room-policy.md](clean-room-policy.md) y su [registro](clean-room-register.md).
- Contrato de observación: [observation-contract.md](observation-contract.md); excepciones de paridad: [parity-exceptions.md](parity-exceptions.md).
- Savestate propio: [savestate-v1.md](savestate-v1.md); línea base de rendimiento: [performance-baseline.md](performance-baseline.md).

## Fases y puertas
| Fase | Contenido | Puerta | Estado |
|---|---|---|---|
| 0 | Fundaciones: política de sala limpia, banco diferencial, contratos | G0 | Lista aprobada (2026-11-03) |
| 1 | Mega Drive de cartucho con paridad de framebuffer y escrituras de audio | G1 | Cerrada (2026-11-09) |
| 2 | Paridad de observación y coste de la observación | G2 | Cerrada (2026-11-12) |
| 3 | Integración en Engine, Lab y Runtime; Tessera por defecto | G3 | Cerrada (2026-11-16) |
| 4 a 7 | Más sistemas y extensiones; la fase 6 ya incorporó Master System, Game Gear y SG-1000 | G4 a G7 | G6 abierta (`TESSERA_BUILD_SMS=OFF` en release) |
