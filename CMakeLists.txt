cmake_minimum_required(VERSION 3.16)
project(GameBoyParallaxOpenGL LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Contorno para caminhos com acentos (ex.: "Área de Trabalho" no OneDrive).
#
# O g++ do MinGW nao consegue ABRIR um arquivo cujo caminho absoluto tenha
# caracteres fora do ASCII (a pagina de codigo do Windows aqui e 1252, nao
# UTF-8). Isso faz o "cmake build" do VSCode falhar com "No such file or
# directory" ao compilar.
#
# Solucao: quando o caminho do projeto tem acentos, usamos um "launcher" de
# compilacao (um script do proprio cmake, que entende Unicode). Antes de
# chamar o g++, ele troca o caminho ABSOLUTO do .cpp por um caminho RELATIVO
# a pasta de build. Como os acentos ficam todos no prefixo comum, o caminho
# relativo (ex.: ../src/game_iso.cpp) e 100% ASCII e o g++ consegue abrir.
# ---------------------------------------------------------------------------
string(REGEX MATCH "[^ -~]" _NON_ASCII "${CMAKE_SOURCE_DIR}")
if (WIN32 AND _NON_ASCII AND NOT MSVC)
    # O proprio script do launcher precisa estar num caminho ASCII, senao o
    # mingw32-make tambem nao consegue passa-lo ao cmake. %LOCALAPPDATA% serve.
    set(_WRAP_DIR "$ENV{LOCALAPPDATA}/gbcompg")
    file(MAKE_DIRECTORY "${_WRAP_DIR}")
    set(_WRAP "${_WRAP_DIR}/compile_wrap.cmake")
    file(WRITE "${_WRAP}" [=[
# Uso: cmake -DWRAP_BASE=<build> -P compile_wrap.cmake -- <compilador> <args...>
# Converte o .cpp de caminho absoluto (com acentos) para relativo a WRAP_BASE.
set(cmd "")
set(after FALSE)
math(EXPR _last "${CMAKE_ARGC} - 1")
foreach(i RANGE 0 ${_last})
    set(a "${CMAKE_ARGV${i}}")
    if (after)
        if (a MATCHES "\\.(cpp|cc|cxx|c)$" AND IS_ABSOLUTE "${a}")
            file(RELATIVE_PATH a "${WRAP_BASE}" "${a}")
        endif()
        list(APPEND cmd "${a}")
    elseif (a STREQUAL "--")
        set(after TRUE)
    endif()
endforeach()
execute_process(COMMAND ${cmd} RESULT_VARIABLE _rc)
if (NOT _rc EQUAL 0)
    message(FATAL_ERROR "Falha na compilacao (codigo ${_rc})")
endif()
]=])
    set(CMAKE_CXX_COMPILER_LAUNCHER
        "${CMAKE_COMMAND}" "-DWRAP_BASE=${CMAKE_BINARY_DIR}" "-P" "${_WRAP}" "--")
    message(STATUS "Caminho com acentos detectado: usando launcher para o g++ abrir os fontes.")
endif()

find_package(OpenGL REQUIRED)
find_package(GLEW REQUIRED)
find_package(glfw3 CONFIG QUIET)

add_executable(trabalho_final_gb
    src/game_iso.cpp
    src/stb_image.cpp
)

if (TARGET glfw)
    set(GLFW_TARGET glfw)
elseif (TARGET glfw3)
    set(GLFW_TARGET glfw3)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLFW3 REQUIRED IMPORTED_TARGET glfw3)
    set(GLFW_TARGET PkgConfig::GLFW3)
endif()

target_link_libraries(trabalho_final_gb
    PRIVATE
    OpenGL::GL
    GLEW::GLEW
    ${GLFW_TARGET}
)

if (MSVC)
    # /W4 apenas no nosso codigo; stb_image.cpp e legado e gera muitos avisos.
    target_compile_options(trabalho_final_gb PRIVATE /W4)
    set_source_files_properties(src/stb_image.cpp PROPERTIES COMPILE_OPTIONS "/W0")
else()
    target_compile_options(trabalho_final_gb PRIVATE -Wall -Wextra -pedantic)
    set_source_files_properties(src/stb_image.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()

# Copia a pasta assets/ para junto do executavel apos o build.
# Usa caminho RELATIVO (ASCII) para funcionar mesmo quando o caminho
# absoluto tem acentos (o comando roda a partir da pasta de build).
file(RELATIVE_PATH _ASSETS_REL "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/assets")
add_custom_command(TARGET trabalho_final_gb POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${_ASSETS_REL}" "assets"
)
