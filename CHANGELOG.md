# Registro de cambios

## 0.2.0-rc.11

> Note: From this version onward, changelog entries are written in English.

### Added
- **CLI localization:** User-facing CLI messages are now localized with `en` as the default language and `es` available via `--lang` or `TESSERA_LANG`.
- **JSON report v2:** `schema_version` bumped to `2`, adding `lang` and stable `message_id` fields to all CLI reports.

### Changed
- **API diagnostics (`tessera_status_format_v1`):** Status labels and cancellation fragments are now technical diagnostics in English, including the previously missing `TESSERA_BIOS_MISSING` and `TESSERA_BIOS_INVALID` labels (ABI 1.2 unchanged).
- **CMake package:** `TESSERA_RUNTIME_TARGET_MISSING` error message in `TesseraConfig.cmake` is now in English.

## 0.2.0-rc.10

### Añadido
- **API C / ABI 1.2:** `TESSERA_ABI_MINOR` sube a `2`, `tessera_api_query_v1`
  negocia hasta `1.2` y se añade `tessera_session_config_build_v1` junto a
  `tessera_session_config_info_v1` para construir la configuración TLV canónica
  aceptada por `tessera_session_create_v1`.
- **CLI:** nuevo subcomando `tessera config build --backend <id> --out <archivo> [--initial-memory <archivo>]`
  con tabla de memoria por defecto, informe JSON y escritura atómica de `--out`.
  `demo` sustituye `demo_config` por el helper público.
- **Ejemplo:** `examples/hola_sesion` en C11 contra el paquete instalado, con
  modo sintético (`16×16` PPM P6) y modo ROM de Mega Drive, verificado en CI
  mediante `example.hola_sesion`.

### Cambiado
- **Fase 6 excluida de la release (`TESSERA_BUILD_SMS`):** nueva opción CMake
  `TESSERA_BUILD_SMS` (`OFF` por defecto y en `windows-release`; `ON` en los
  presets de desarrollo). Los candidatos `v0.2.0-rc.10` solo publican
  `megadrive`, `synthetic.minimal` y `synthetic.complete`, comprobado en
  `native-release.yml`.
- **Estado de la línea 0.2:** la fase 5A permanece activa con G5 abierto y sin
  banco diferencial de los cartuchos especiales.
