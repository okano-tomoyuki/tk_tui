cmake_minimum_required(VERSION 3.10)
project(tktui VERSION 0.1.0 LANGUAGES C)

# 使い方は README.md を参照。

option(BUILD_SHARED_LIBS "Build tktui as a shared library" OFF)
option(TKTUI_BUILD_TESTS "Enable the test suite" ON)
option(TKTUI_BUILD_EXAMPLES "Build the C example" ON)
option(TKTUI_WITH_CURSES "Also build the curses backend (POSIX only)" OFF)
option(TKTUI_ENABLE_SANITIZERS "Build with AddressSanitizer/UndefinedBehaviorSanitizer" OFF)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(TCL REQUIRED)
if(NOT TCL_LIBRARY OR NOT TCL_INCLUDE_PATH)
    message(FATAL_ERROR "The Tcl development files were not found (tcl-dev / mingw-w64-x86_64-tcl)")
endif()

# OS依存のコードはsrc/platformとsrc/backendに集約し、ここで選ぶ。
if(WIN32)
    set(TKTUI_PLATFORM win32)
    set(TKTUI_SCREEN console)
else()
    set(TKTUI_PLATFORM posix)
    set(TKTUI_SCREEN ansi)
endif()
if(TKTUI_WITH_CURSES)
    set(CURSES_NEED_NCURSES TRUE)
    set(CURSES_NEED_WIDE TRUE)
    find_package(Curses REQUIRED)
endif()

add_library(tktui
    src/tktui_app.c
    src/tktui_bind.c
    src/tktui_draw.c
    src/tktui_event.c
    src/tktui_geom.c
    src/tktui_font.c
    src/tktui_grid.c
    src/tktui_image.c
    src/tktui_imgfile.c
    src/tktui_library.c
    src/tktui_optdb.c
    src/tktui_option.c
    src/tktui_scroll.c
    src/tktui_style.c
    src/tktui_text.c
    src/tktui_wm.c
    src/widgets/button.c
    src/widgets/canvas.c
    src/widgets/canvdraw.c
    src/widgets/canvgeom.c
    src/widgets/canvitem.c
    src/widgets/entry.c
    src/widgets/frame.c
    src/widgets/listbox.c
    src/widgets/menu.c
    src/widgets/notebook.c
    src/widgets/panedwindow.c
    src/widgets/progressbar.c
    src/widgets/scale.c
    src/widgets/scrollbar.c
    src/widgets/text.c
    src/widgets/treeview.c
    src/backend/backend_${TKTUI_SCREEN}.c
    src/backend/backend_headless.c
    src/backend/vtin.c
    src/backend/vtout.c
    src/platform/platform_${TKTUI_PLATFORM}.c
)
target_include_directories(tktui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${TCL_INCLUDE_PATH}
)
target_link_libraries(tktui PUBLIC ${TCL_LIBRARY})
if(NOT WIN32)
    target_link_libraries(tktui PRIVATE m)
endif()
if(TKTUI_WITH_CURSES)
    target_sources(tktui PRIVATE src/backend/backend_curses.c)
    target_compile_definitions(tktui PRIVATE TKTUI_WITH_CURSES)
    target_include_directories(tktui PRIVATE ${CURSES_INCLUDE_DIRS})
    target_link_libraries(tktui PRIVATE ${CURSES_LIBRARIES})
    if(EXISTS "${CURSES_INCLUDE_PATH}/ncursesw/curses.h")
        # ワイド文字版のヘッダがncursesw/の下にしか無い環境がある。
        target_compile_definitions(tktui PRIVATE TKTUI_NCURSESW_SUBDIR)
    endif()
endif()
if(BUILD_SHARED_LIBS)
    target_compile_definitions(tktui PRIVATE TKTUI_BUILD_SHARED)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tktui PRIVATE -pedantic -Wall -Wextra)
endif()
if(TKTUI_ENABLE_SANITIZERS)
    target_compile_options(tktui PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_libraries(tktui PUBLIC -fsanitize=address,undefined)
endif()

add_executable(tuish app/tuish.c)
target_link_libraries(tuish PRIVATE tktui)

if(TKTUI_BUILD_EXAMPLES)
    add_executable(hello example/hello.c)
    target_link_libraries(hello PRIVATE tktui)
endif()

if(TKTUI_BUILD_TESTS)
    enable_testing()
    file(GLOB TKTUI_TEST_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test/*.test")
    foreach(test_file ${TKTUI_TEST_FILES})
        get_filename_component(test_name "${test_file}" NAME_WE)
        add_test(NAME ${test_name}
                 COMMAND tuish "${CMAKE_CURRENT_SOURCE_DIR}/test/all.tcl" ${test_name}.test)
        set_tests_properties(${test_name} PROPERTIES TIMEOUT 120
            ENVIRONMENT "TKTUI_BACKEND=headless;TKTUI_SIZE=80x24")
    endforeach()
endif()
