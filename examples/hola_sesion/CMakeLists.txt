cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

project(hola_sesion LANGUAGES C CXX)

find_package(Tessera 0.2 CONFIG REQUIRED)

add_executable(hola_sesion main.c)
set_target_properties(hola_sesion PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    LINKER_LANGUAGE CXX)
target_link_libraries(hola_sesion PRIVATE Tessera::core)
