include(GNUInstallDirs)

# ClownMDEmu (AGPL-3.0) is a local oracle only: it is compiled solely when
# TESSERA_BUILD_CLOWN_REFERENCE is ON, in a separate build tree, and that build
# can never be installed or packaged. The distributed core has no Mega Drive
# backend until the own core replaces it (spec 008).
if(TESSERA_BUILD_CLOWN_REFERENCE)
    set(TESSERA_CLOWN_SOURCE "" CACHE PATH "Verified pinned ClownMDEmu source root")
    if(NOT TESSERA_CLOWN_SOURCE)
        set(TESSERA_CLOWN_SOURCE "${PROJECT_SOURCE_DIR}/third_party/backends/clownmdemu-core-88ef45a6585556e2247dd26b6c937d6b9fb4a12d/clownmdemu-core-88ef45a6585556e2247dd26b6c937d6b9fb4a12d")
    endif()
    if(NOT EXISTS "${TESSERA_CLOWN_SOURCE}/source/clownmdemu.c")
        message(FATAL_ERROR "CLOWN_SOURCE_REQUIRED: prepare the pinned source with tools/bootstrap-backends.ps1 before configuring.")
    endif()
    set(CC_USE_C99_INTEGERS ON CACHE BOOL "Use fixed C99 integers in ClownMDEmu" FORCE)
    include("${PROJECT_SOURCE_DIR}/cmake/ClownProvenance.cmake")
    tessera_prepare_clown_provenance("${TESSERA_CLOWN_SOURCE}" TESSERA_CLOWN_PRODUCT_SOURCE)
    add_subdirectory("${TESSERA_CLOWN_PRODUCT_SOURCE}" "${PROJECT_BINARY_DIR}/clown-product" EXCLUDE_FROM_ALL)
endif()

set(core_sources api/native_api.cpp api/status_labels.cpp backends/synthetic/synthetic_backend.cpp session/session.cpp
    session/presentation_transaction.cpp session/session_restore.cpp
    persistence/state_format.cpp persistence/state_store.cpp
    observation/snapshot_store.cpp observation/event_stream.cpp
    systems/system_detector.cpp systems/system_registry.cpp)
if(TESSERA_BUILD_CLOWN_REFERENCE)
    list(APPEND core_sources
        backends/megadrive/megadrive_backend.cpp backends/megadrive/megadrive_observation.cpp
        backends/megadrive/canonical_audio.cpp
        backends/megadrive/clown_state_codec.cpp)
endif()
if(TESSERA_BUILD_MEGADRIVE)
    list(APPEND core_sources md/md_backend.cpp md/cart.cpp md/special_cart.cpp md/svp.cpp md/pico.cpp md/bus.cpp md/tmss.cpp md/sram.cpp md/m68k.cpp md/z80.cpp md/ym.cpp md/psg.cpp md/vdp.cpp md/vdp_render.cpp md/system.cpp mcd/bios.cpp mcd/disc_image.cpp mcd/gate_array.cpp mcd/sub68k.cpp mcd/rf5c164.cpp mcd/cd_drive.cpp mcd/buram.cpp mcd/mcd_system.cpp mcd/mcd_backend.cpp)
    if(TESSERA_BUILD_SMS)
        list(APPEND core_sources sms/vdp_m4.cpp sms/ym2413.cpp sms/system.cpp sms/sms_backend.cpp)
    endif()
    include("${PROJECT_SOURCE_DIR}/cmake/Moira.cmake")
    tessera_add_moira()
    include("${PROJECT_SOURCE_DIR}/cmake/Z80.cmake")
    tessera_add_z80()
    include("${PROJECT_SOURCE_DIR}/cmake/Ymfm.cmake")
    tessera_add_ymfm()
endif()
add_library(tessera_core STATIC ${core_sources})
add_library(Tessera::core ALIAS tessera_core)
target_include_directories(tessera_core PUBLIC "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(tessera_core PRIVATE
    "$<BUILD_INTERFACE:Tessera::build_options>" "$<BUILD_INTERFACE:PicoSHA2::PicoSHA2>")
if(TESSERA_BUILD_CLOWN_REFERENCE)
    target_include_directories(tessera_core SYSTEM PRIVATE "${TESSERA_CLOWN_PRODUCT_SOURCE}/source")
    target_link_libraries(tessera_core PRIVATE "$<BUILD_INTERFACE:clownmdemu-core>")
    target_compile_definitions(tessera_core PUBLIC "$<BUILD_INTERFACE:TESSERA_CLOWN_REFERENCE=1>")
else()
    target_compile_definitions(tessera_core PUBLIC "$<BUILD_INTERFACE:TESSERA_CLOWN_REFERENCE=0>")
endif()
if(TESSERA_BUILD_MEGADRIVE)
    # Object libraries: their objects go into tessera_core itself, so the
    # installed static library needs no further targets (TP-112.1).
    target_link_libraries(tessera_core PUBLIC "$<BUILD_INTERFACE:Tessera::moira>" "$<BUILD_INTERFACE:Tessera::z80_chips>" "$<BUILD_INTERFACE:Tessera::ymfm>")
endif()
target_compile_definitions(tessera_core PUBLIC "$<BUILD_INTERFACE:TESSERA_MEGADRIVE=$<BOOL:${TESSERA_BUILD_MEGADRIVE}>>")
if(TESSERA_BUILD_MEGADRIVE AND TESSERA_BUILD_SMS)
    set_source_files_properties(systems/system_registry.cpp PROPERTIES COMPILE_DEFINITIONS "TESSERA_SMS=1")
else()
    set_source_files_properties(systems/system_registry.cpp PROPERTIES COMPILE_DEFINITIONS "TESSERA_SMS=0")
endif()
if(MSVC)
    target_compile_options(tessera_core PRIVATE /utf-8)
endif()

file(GLOB_RECURSE identity_sources CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/api/*.*"
    "${CMAKE_CURRENT_SOURCE_DIR}/domain/*.*" "${CMAKE_CURRENT_SOURCE_DIR}/systems/*.*"
    "${CMAKE_CURRENT_SOURCE_DIR}/session/*.*" "${CMAKE_CURRENT_SOURCE_DIR}/observation/*.*"
    "${CMAKE_CURRENT_SOURCE_DIR}/backends/*.*")
list(APPEND identity_sources "${CMAKE_CURRENT_LIST_FILE}" "${PROJECT_SOURCE_DIR}/CMakeLists.txt"
    "${PROJECT_SOURCE_DIR}/cmake/ClownProvenance.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/patches/clownmdemu-provenance.patch"
    "${PROJECT_SOURCE_DIR}/cmake/dependencies.lock.json" "${PROJECT_SOURCE_DIR}/cmake/Diagnostics.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraPackage.cmake" "${PROJECT_SOURCE_DIR}/cmake/TesseraConfig.cmake.in")
list(SORT identity_sources)
set(identity_manifest "C++20;C11;${CMAKE_CXX_COMPILER_ID};${CMAKE_CXX_COMPILER_VERSION};${CMAKE_CXX_COMPILER};${CMAKE_C_COMPILER_VERSION};${CMAKE_BUILD_TYPE};${CMAKE_MSVC_RUNTIME_LIBRARY};${CMAKE_SYSTEM_NAME};${CMAKE_SYSTEM_VERSION};${CMAKE_SIZEOF_VOID_P};${CMAKE_CXX_FLAGS};${CMAKE_C_FLAGS};${CMAKE_CXX_FLAGS_RELWITHDEBINFO};${CMAKE_CXX_FLAGS_RELEASE};${CMAKE_CXX_FLAGS_DEBUG};${CMAKE_C_FLAGS_RELWITHDEBINFO};${CMAKE_C_FLAGS_RELEASE};${CMAKE_C_FLAGS_DEBUG};diagnostics=${TESSERA_ENABLE_DIAGNOSTICS};$ENV{VCToolsVersion};$ENV{WindowsSDKVersion};/W4;/permissive-;/Zc:__cplusplus;/utf-8")
foreach(source IN LISTS identity_sources)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(SHA256 "${source}" source_hash)
    file(RELATIVE_PATH name "${PROJECT_SOURCE_DIR}" "${source}")
    string(APPEND identity_manifest ";${name}=${source_hash}")
endforeach()
string(SHA256 build_id "${identity_manifest}")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/build_identity.hpp"
    CONTENT "#pragma once\n#define TESSERA_CORE_BUILD_ID \"@build_id@\"\n#define TESSERA_PACKAGE_VERSION \"@PROJECT_VERSION@\"\n" @ONLY)

set(cli_messages_sources cli/messages/catalog.cpp cli/messages/compose.cpp cli/messages/language.cpp)
if(WIN32)
    list(APPEND cli_messages_sources cli/messages/language_win32.cpp)
endif()
add_library(tessera_cli_messages STATIC ${cli_messages_sources})
target_include_directories(tessera_cli_messages PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/cli>")
target_link_libraries(tessera_cli_messages PUBLIC "$<BUILD_INTERFACE:Tessera::build_options>")
if(MSVC)
    target_compile_options(tessera_cli_messages PRIVATE /utf-8)
endif()

if(WIN32) # the CLI uses wmain and the Windows console
add_executable(tessera_cli cli/main.cpp cli/replay_trace.cpp)
if(TESSERA_ALLOCATION_METRICS)
    target_sources(tessera_cli PRIVATE cli/allocation_metrics.cpp)
    target_compile_definitions(tessera_cli PRIVATE TESSERA_ALLOCATION_METRICS=1)
endif()
set_target_properties(tessera_cli PROPERTIES OUTPUT_NAME tessera)
target_link_libraries(tessera_cli PRIVATE Tessera::core tessera_cli_messages Tessera::build_options nlohmann_json::nlohmann_json PicoSHA2::PicoSHA2)
if(MSVC)
    target_compile_options(tessera_cli PRIVATE /utf-8)
endif()
target_compile_definitions(tessera_cli PRIVATE NOMINMAX)
tessera_copy_diagnostic_runtime(tessera_cli)
endif()

if(TESSERA_BUILD_CLOWN_REFERENCE)
    # A tree that links AGPL-3.0 components must never be installed or packaged.
    install(CODE "message(FATAL_ERROR \"CLOWN_REFERENCE_NOT_DISTRIBUTABLE: this tree links AGPL-3.0 ClownMDEmu for local differential testing; configure without TESSERA_BUILD_CLOWN_REFERENCE to install.\")")
elseif(WIN32) # the installable package is Windows x64 only for now
    include("${PROJECT_SOURCE_DIR}/cmake/TesseraPackage.cmake")
endif()
