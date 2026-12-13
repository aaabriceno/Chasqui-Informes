cmake_minimum_required(VERSION 3.20)
project(informes VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(INFORMES_BUILD_TESTS "Compilar las pruebas" ON)
option(INFORMES_SANITIZE "Activar AddressSanitizer + UBSan (solo GCC/Clang)" OFF)

find_package(Threads REQUIRED)

add_library(informes_core STATIC
    core/src/compiler.cpp
    core/src/expr.cpp
    core/src/latex.cpp
    core/src/stats.cpp
    core/src/units.cpp
    core/src/output_parser.cpp
    core/src/process.cpp
    core/src/hardware.cpp
    core/src/csv.cpp
    core/src/parametros.cpp
    core/src/barrido.cpp
    core/src/proyecto.cpp
    core/src/informe.cpp
    core/src/logos.cpp
)
target_include_directories(informes_core PUBLIC core/include)
# Librería JSON (un solo header, MIT). SYSTEM silencia sus avisos.
target_include_directories(informes_core SYSTEM PRIVATE third_party)
target_link_libraries(informes_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(informes_core PUBLIC advapi32)
endif()

# Avisos estrictos y endurecimiento básico.
function(informes_harden target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /GS /sdl)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow
                               -fstack-protector-strong)
        if(NOT WIN32)
            target_compile_definitions(${target} PRIVATE _FORTIFY_SOURCE=2)
        endif()
        if(INFORMES_SANITIZE)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
endfunction()
informes_harden(informes_core)

add_executable(informes cli/main.cpp)
target_link_libraries(informes PRIVATE informes_core)
informes_harden(informes)

# En MinGW enlazamos el runtime de forma estática: el .exe no depende de DLLs sueltas.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(informes PRIVATE -static -static-libgcc -static-libstdc++)
endif()

option(INFORMES_BUILD_GUI "Compilar la interfaz gráfica (requiere Qt 6)" ON)
if(INFORMES_BUILD_GUI)
    find_package(Qt6 COMPONENTS Widgets QUIET)
    if(Qt6_FOUND)
        add_library(informes_ventana STATIC gui/ventana.cpp)
        target_include_directories(informes_ventana PUBLIC gui)
        target_include_directories(informes_ventana SYSTEM PRIVATE third_party)
        target_link_libraries(informes_ventana PUBLIC informes_core Qt6::Widgets)
        informes_harden(informes_ventana)

        add_executable(informes-gui WIN32 gui/main.cpp)
        target_link_libraries(informes-gui PRIVATE informes_ventana)
        informes_harden(informes-gui)
    else()
        message(STATUS "Qt 6 no encontrado: no se compila la interfaz gráfica")
    endif()
endif()

if(INFORMES_BUILD_TESTS)
    enable_testing()
    add_executable(informes_tests tests/test_main.cpp)
    target_link_libraries(informes_tests PRIVATE informes_core)
    informes_harden(informes_tests)
    if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_link_options(informes_tests PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    add_test(NAME informes_tests COMMAND informes_tests)
    if(TARGET informes_ventana)
        add_executable(informes_tests_gui tests/test_gui.cpp)
        target_link_libraries(informes_tests_gui PRIVATE informes_ventana)
        informes_harden(informes_tests_gui)
        add_test(NAME informes_tests_gui COMMAND informes_tests_gui)
        set_tests_properties(informes_tests_gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
