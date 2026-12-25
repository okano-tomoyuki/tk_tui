cmake_minimum_required(VERSION 3.10)
project(tuitk VERSION 0.2.0 LANGUAGES C)

# 使い方は README.md を参照。

option(BUILD_SHARED_LIBS "Build tuitk as a shared library" OFF)
option(TUITK_BUILD_TESTS "Enable the test suite" ON)
option(TUITK_BUILD_EXAMPLES "Build the C example" ON)
option(TUITK_ENABLE_SANITIZERS "Build with AddressSanitizer/UndefinedBehaviorSanitizer" OFF)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# REQUIREDにすると、FindTCLはTkのヘッダ(tk.h)まで求める。tuitkはTkの代わりなので、Tclだけを確かめる。
find_package(TCL)
if(NOT TCL_LIBRARY OR NOT TCL_INCLUDE_PATH)
    message(FATAL_ERROR "The Tcl development files were not found (tcl-dev / mingw-w64-x86_64-tcl)")
endif()

# OS依存のコードはsrc/platformとsrc/backendに集約し、ここで選ぶ。
if(WIN32)
    set(TUITK_PLATFORM win32)
    set(TUITK_SCREEN console)
else()
    set(TUITK_PLATFORM posix)
    set(TUITK_SCREEN ansi)
endif()

add_library(tuitk
    src/tuitk_app.c
    src/tuitk_attach.c
    src/tuitk_graphics.c
    src/tuitk_bind.c
    src/tuitk_draw.c
    src/tuitk_event.c
    src/tuitk_geom.c
    src/tuitk_font.c
    src/tuitk_grid.c
    src/tuitk_image.c
    src/tuitk_imgfile.c
    src/tuitk_library.c
    src/tuitk_optdb.c
    src/tuitk_option.c
    src/tuitk_scroll.c
    src/tuitk_style.c
    src/tuitk_taskbar.c
    src/tuitk_text.c
    src/tuitk_web_page.c
    src/tuitk_wm.c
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
    src/backend/backend_${TUITK_SCREEN}.c
    src/backend/backend_headless.c
    src/backend/backend_web.c
    src/backend/vtin.c
    src/backend/vtout.c
    src/platform/platform_${TUITK_PLATFORM}.c
    src/platform/ipc_${TUITK_PLATFORM}.c
)
target_include_directories(tuitk
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${TCL_INCLUDE_PATH}
)
target_link_libraries(tuitk PUBLIC ${TCL_LIBRARY})
if(WIN32)
    target_link_libraries(tuitk PRIVATE advapi32)
else()
    target_link_libraries(tuitk PRIVATE m)
endif()
if(BUILD_SHARED_LIBS)
    target_compile_definitions(tuitk PRIVATE TUITK_BUILD_SHARED)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tuitk PRIVATE -pedantic -Wall -Wextra)
endif()
if(TUITK_ENABLE_SANITIZERS)
    target_compile_options(tuitk PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_libraries(tuitk PUBLIC -fsanitize=address,undefined)
endif()

add_executable(tuish app/tuish.c)
target_link_libraries(tuish PRIVATE tuitk)

if(TUITK_BUILD_EXAMPLES)
    add_executable(hello example/hello.c)
    target_link_libraries(hello PRIVATE tuitk)
endif()

if(TUITK_BUILD_TESTS)
    enable_testing()
    file(GLOB TUITK_TEST_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test/*.test")
    foreach(test_file ${TUITK_TEST_FILES})
        get_filename_component(test_name "${test_file}" NAME_WE)
        add_test(NAME ${test_name}
                 COMMAND tuish "${CMAKE_CURRENT_SOURCE_DIR}/test/all.tcl" ${test_name}.test)
        set_tests_properties(${test_name} PROPERTIES TIMEOUT 120
            ENVIRONMENT "TUITK_BACKEND=headless;TUITK_SIZE=80x24;TUITK_SNAPSHOT_OUT=${CMAKE_CURRENT_BINARY_DIR}/snapshots")
    endforeach()
endif()
