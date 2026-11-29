# Hoja de ruta de Tessera

Fuente: spec 008 (`specs/008-AYTHER-tessera-parity` del monorrepo) y su plan. Completa DA-1 a DA-8 y los enlaces (TP-010.1).

## Estado al 2026-11-29

El [MVP inicial](../specs/001-mvp-core/acceptance-report.md) obtuvo aceptación
técnica el 2026-10-20. Esta hoja de ruta describe la ampliación 0.2 y sus
puertas de paridad e integración. El núcleo Mega Drive propio se distribuye en
los candidatos `v0.2.0-rc` (`v0.2.0-rc.10`, ABI 1.2); no hay versión estable
([política de versiones](../SECURITY.md)).

- **Puertas cerradas:** **G1** (2026-11-09), **G2** (2026-11-12) y **G3**
  (2026-11-16), incluyendo la adopción de Tessera como proveedor por defecto en
  instalaciones nuevas de Lab y Play CE y la retirada de la etiqueta
  «Experimental».
- **Puerta abierta:** **G6** (Master System, Game Gear y SG-1000). El código de
  la fase 6 está fusionado en `main`, pero `windows-release` compila con
  `TESSERA_BUILD_SMS=OFF` hasta cerrar G6.
- **Defectos diferidos:**
  - **Corte del stream DAC en frontera de frame** (*Phantasy Star IV* tramos
    0–600 y *Gunstar Heroes* tramos 1800–2400): registrado en
    [excepciones de paridad](parity-exceptions.md) («Defectos abiertos») y
    diferido al cierre de G2 (2026-11-12) hacia la línea de microtemporización
    post-G2/G3.
  - **Frame 315 de *Golden Axe*** (1 sprite residual `SEGA - S.png` en `gpgx`
    frente a 0 en Tessera): aceptado como diferencia conocida y benigna al
    cierre de G3 (2026-11-16).

## Matriz fechada de puertas (actualizada al 2026-11-29)

| Puerta | Estado | Fecha | Acta (monorrepo) | Commit | Paquete | Ejecución / verificación |
|---|---|---|---|---|---|---|
| **G0** | Lista fijada (prerrequisitos previos a G1) | 2026-11-03 | `specs/008-AYTHER-tessera-parity/evidence/g0/approval.md` | — | — | Sesión del 2026-11-03 («TP-017 aprobados»); prerrequisitos consolidados antes de G1 |
| **G1** | **Cerrada** | 2026-11-09 | `specs/008-AYTHER-tessera-parity/evidence/g1/approval.md` | `4c60965` (`feat/g0-foundations`) | `v0.2.0-rc.2` (SHA-256 `4a6f5ec...`) | `windows-md-dev` 1653/1653, `windows-clown-reference` 57/57, `windows-release` 46/46, `2026-11-09-diffbench.json` (7/7 `identical`), `2026-11-09-perf.json` (35/35) |
| **G2** | **Cerrada** (con 2 defectos diferidos) | 2026-11-12 | `specs/008-AYTHER-tessera-parity/evidence/g2/approval.md` | `4ae22b7` (`feat/g0-foundations`) | `v0.2.0-rc.8` (SHA-256 `9742e33...`) | CI `43290948509` en verde; `windows-md-dev` 1684/1684; Engine 256/257 (`-j 4`); `parity_bench check` 289 ROMs (`undeclared=0`); `2026-11-12-cross-packs.json` (`equal: true`) |
| **G3** | **Cerrada** | 2026-11-16 | `specs/008-AYTHER-tessera-parity/evidence/g3/approval.md` | Engine `2f04a02` (PR #59), Runtime `00e6f9f` (PR #69), Lab `70937a6` (PR #37), Play CE `a98c8bf` (PR #1) | Engine `v0.1.0-rc.25` / `native-v0.1.0-rc.25`, Runtime `v0.1.0-beta.17` | `2026-11-16-golden-axe.json` (4/4 sentidos en Runtime, 3188/3189 en `parity_bench`), `2026-11-13-perf.json` (47/47), `parity_compare_test.py` (17/17) |
| **G4–G5** | Pendientes / Fase 5A activa en `megadrive` | — | — | `54d4763` (PR #5 Tessera) | `v0.2.0-rc.10` | `unit.md_special_cart` activo en `megadrive`; sin banco diferencial completo (G5 abierto) |
| **G6** | **Abierta** (`TESSERA_BUILD_SMS=OFF` en release) | 2026-11-29 | Pendiente (`evidence/g6/approval.md`) | `3750f88` (PR #7 Tessera) | `v0.2.0-rc.10` (SMS/GG/SG-1000 excluidos del build release) | Código fusionado en Tessera (`3750f88`), Engine (`c9f80aa`, PR #67) y Runtime (`20108e1`, PR #76); pendiente de cierre de paridad G6 |
| **G7** | Pendiente | — | — | — | — | Planificada tras G6 |

## Estado de los productos (comprobado al 2026-11-29)

| Repositorio | `origin/main` (último PR fusionado) | Locks relevantes | Última release | CI en `main` |
|---|---|---|---|---|
| **AYTHER-Tessera** | `3750f88` (PR #7, 2026-11-28) | ABI `1.2` (`tessera_session_config_build_v1`) | `v0.2.0-rc.10` (`Pre-release`) | `CI` `46194629113` (`success`) |
| **AYTHER-Engine** | `e5e228b` (PR #68, 2026-11-29) | `dependencies/tessera.lock.json` -> `v0.2.0-rc.10` (`3750f88`) | `v0.1.0-rc.31` y `native-v0.1.0-rc.31` (`Pre-release`) | `CI` `46260680290`, `CodeQL` `46260680818`, `Runtime integration` `46264579476` (`success`) |
| **AYTHER-Runtime** | `75c530b` (PR #77, 2026-11-29) | Locks Engine -> `v0.1.0-rc.31` / `native-v0.1.0-rc.31`; `tessera.native-mvp.lock.json` -> `v0.2.0-rc.10` | `v0.1.0-beta.21` (2026-11-20, previa a PR #77) | `CI` `46299093443`, `QA` `46299093454`, `CodeQL` `46299093651` (`success`) |
| **AYTHER-Lab** | `14f9336` (PR #44, 2026-11-25) | `tools/dependencies-lock.json` -> Engine `v0.1.0-rc.25`, Runtime `v0.1.0-beta.17` | `0.1.0-beta.2` (2026-10-09) | `Lab repository checks` `45707907110` (`failure` por BOM en `tests/integration/recovery_kill_e2e.ps1`) |
| **AYTHER-Play-CE** | `5daec36` (PR #6, 2026-11-20) | `tools/runtime-lock.json` -> `v0.1.0-beta.21`; `Cargo.toml` -> `ayther_core` `v0.1.0-rc.19` | `v0.1.0-beta.2` (2026-11-20) | `CodeQL` `46144539151` (`success`) |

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
