cmake_minimum_required(VERSION 3.10)
project(68k-nkcemu VERSION 1.0.0)

if (MSVC)
    # warning level 4
    add_compile_options(/W4)
else()
    # additional warnings
    # -std=c11 must not be used: it hides POSIX (clock_gettime, CLOCK_REALTIME); CMAKE_C_STANDARD 11 yields gnu11
    add_compile_options(-O3)
endif()

set(CMAKE_C_STANDARD 11)
set (CMAKE_CXX_STANDARD 11)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake/sdl2)

find_package(SDL2 REQUIRED)
find_package(SDL2_image REQUIRED)
find_package(SDL2_ttf REQUIRED)

include_directories(${SDL2_INCLUDE_DIRS})
include_directories(${SDL2_IMAGE_INCLUDE_DIR})

add_subdirectory(ayumi)
list(APPEND EXTRA_LIBS Ayumi)
list(APPEND EXTRA_INCLUDES "${PROJECT_SOURCE_DIR}/ayumi")

add_subdirectory(Musashi)
list(APPEND EXTRA_LIBS musashi)
list(APPEND EXTRA_INCLUDES "${PROJECT_SOURCE_DIR}/Musashi" )

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
#target_link_libraries(${PROJECT_NAME} PRIVATE Threads::Threads)

if ( APPLE )
        set(HOMEBREW_PREFIX "/opt/homebrew"
                CACHE PATH "Path to Homebrew installation")
        include_directories( ${HOMEBREW_PREFIX}/include )
        link_directories(${HOMEBREW_PREFIX}/lib)
endif ()

# GDP color extension (Tang Nano GDP936X: 4bpp + CLUT); replaces the COL256 card
option(NKC_GDP_COLOR "Build with GDP color extension instead of COL256" ON)
if(NKC_GDP_COLOR)
        add_definitions(-DGDP_COLOR)   # add_compile_definitions() needs CMake 3.12
        set(COLOR_SOURCES gdp_color.c)
else()
        set(COLOR_SOURCES col256.c)
endif()
set(NKC_CORE_SOURCES
                      nkcgui.c
                      gui_button.c
                      gui_file.c
                      gui_group.c
                      util.c
                      directory.c
                      config.c
                      log.c
                      bankboot.c
                      gdp64.c
                      ${COLOR_SOURCES}
                      key.c
                      cas.c
                      ioe.c
                      centronics.c
                      flo2.c
                      crc.c
                      promer.c
                      sound.c
                      uhr.c
                      ser.c
                      ram_fifo.c
                      mouse.c
                      fpga_timer.c
                      sdcard.c)

add_executable(${PROJECT_NAME} 68k-nkcemu.c ${NKC_CORE_SOURCES} m68kconf.h)

target_link_libraries(${PROJECT_NAME} ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
if(MINGW)
        if(CMAKE_BUILD_TYPE MATCHES Debug)
                message("DEBUG BUILD")
                target_link_libraries(${PROJECT_NAME} ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        else()
                message("RELEASE BUILD ${CMAKE_BUILD_TYPE}")
                target_link_libraries(${PROJECT_NAME} ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -mwindows -lm Threads::Threads)
        endif()
endif()
option(NKC_BUILD_TESTS "Build the unit tests and the GDP regression tests (ctest)" OFF)
# Allowed differing pixels vs. FPGA reference: the color build matches exactly,
# the mono build differs in pixels drawn with background colors / color XOR
if(NKC_GDP_COLOR)
        set(NKC_GDP_TB_DUMP1_MAXDIFF 0)
else()
        set(NKC_GDP_TB_DUMP1_MAXDIFF 170)   # 168: background colors incl. the gap columns, color XOR
endif()
set(NKC_GDP_TB_DUMP1_CLUT_MAXDIFF 0)
if(NKC_BUILD_TESTS)
        enable_testing()
        add_executable(ioaddr_test tests/ioaddr_test.c)
        target_include_directories(ioaddr_test PRIVATE ${PROJECT_SOURCE_DIR})
        add_test(NAME ioaddr_test COMMAND ioaddr_test)

        # CPU bus accesses to IO ports: emulator core without its main()
        add_executable(nkc_io_test tests/nkc_io_test.c tests/nkc_io_wrap.c ${NKC_CORE_SOURCES})
        target_include_directories(nkc_io_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(nkc_io_test ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        add_test(NAME nkc_io_test COMMAND nkc_io_test)

        add_executable(nkc_mem_test tests/nkc_mem_test.c tests/nkc_io_wrap.c ${NKC_CORE_SOURCES})
        target_include_directories(nkc_mem_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(nkc_mem_test ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        add_test(NAME nkc_mem_test COMMAND nkc_mem_test)

        add_executable(key_test tests/key_test.c tests/nkc_io_wrap.c ${NKC_CORE_SOURCES})
        target_include_directories(key_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(key_test ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        add_test(NAME key_test COMMAND key_test)

        add_executable(nkc_timer_irq_test tests/nkc_timer_irq_test.c tests/nkc_io_wrap.c ${NKC_CORE_SOURCES})
        target_include_directories(nkc_timer_irq_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(nkc_timer_irq_test ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        add_test(NAME nkc_timer_irq_test COMMAND nkc_timer_irq_test)
        add_test(NAME nkc_vsync_nmi_test COMMAND nkc_timer_irq_test nmi)
        add_executable(ser_irq_test tests/ser_irq_test.c tests/nkc_io_wrap.c ${NKC_CORE_SOURCES})
        target_include_directories(ser_irq_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(ser_irq_test ${EXTRA_LIBS} ${SDL2_LIBRARIES} yaml SDL2::Image SDL2::TTF -lm Threads::Threads)
        add_test(NAME ser_irq_test COMMAND ser_irq_test)

        add_executable(config_save_test tests/config_save_test.c config.c log.c)
        target_include_directories(config_save_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(config_save_test yaml)
        add_test(NAME config_save_test COMMAND config_save_test)
        add_executable(fpga_timer_test tests/fpga_timer_test.c fpga_timer.c)
        target_include_directories(fpga_timer_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        add_test(NAME fpga_timer_test COMMAND fpga_timer_test)
        add_executable(sd_test tests/sd_test.c sdcard.c log.c)
        target_include_directories(sd_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        add_test(NAME sd_test COMMAND sd_test)
        find_program(PYTHON3_EXECUTABLE NAMES python3 python)
        if(PYTHON3_EXECUTABLE)
                add_test(NAME sdshrink_test COMMAND ${PYTHON3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/sdshrink_test.py)
        endif()

        add_executable(gdp_color_test tests/gdp_color_test.c gdp_color.c)
        target_include_directories(gdp_color_test PRIVATE ${PROJECT_SOURCE_DIR})
        add_test(NAME gdp_color_test COMMAND gdp_color_test)

        add_executable(gdp_replay tests/gdp_replay.c gdp64.c log.c ${COLOR_SOURCES})
        target_include_directories(gdp_replay PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(gdp_replay ${SDL2_LIBRARIES} SDL2::Image SDL2::TTF -lm)

        add_executable(gdp_page_test tests/gdp_page_test.c gdp64.c log.c ${COLOR_SOURCES})
        target_include_directories(gdp_page_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(gdp_page_test ${SDL2_LIBRARIES} SDL2::Image SDL2::TTF -lm)
        add_test(NAME gdp_page_test COMMAND gdp_page_test)

        add_executable(mouse_test tests/mouse_test.c mouse.c gdp64.c log.c ${COLOR_SOURCES})
        target_include_directories(mouse_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(mouse_test ${SDL2_LIBRARIES} SDL2::Image SDL2::TTF -lm)
        add_test(NAME mouse_test COMMAND mouse_test)

        add_executable(gdp_char_test tests/gdp_char_test.c gdp64.c log.c ${COLOR_SOURCES})
        target_include_directories(gdp_char_test PRIVATE ${PROJECT_SOURCE_DIR} ${EXTRA_INCLUDES})
        target_link_libraries(gdp_char_test ${SDL2_LIBRARIES} SDL2::Image SDL2::TTF -lm)
        add_test(NAME gdp_char_test COMMAND gdp_char_test)
        # Mono emulator vs. 16-color reference: compare lit/unlit pixels only
        add_test(NAME gdp_tb_dump1
                COMMAND gdp_replay -r ${PROJECT_SOURCE_DIR}/reference_images/gdp_page0.png
                        -o gdp_tb_dump1.png -d gdp_tb_dump1_diff.png
                        -t ${NKC_GDP_TB_DUMP1_MAXDIFF}
                        ${PROJECT_SOURCE_DIR}/tests/gdp/gdp_tb_dump1.stim)
        if(NKC_GDP_COLOR)
                # Color index (nearest default CLUT color) vs. FPGA reference
                add_test(NAME gdp_tb_dump1_clut
                        COMMAND gdp_replay -m clut -r ${PROJECT_SOURCE_DIR}/reference_images/gdp_page0.png
                                -o gdp_tb_dump1_clut.png -d gdp_tb_dump1_clut_diff.png
                                -t ${NKC_GDP_TB_DUMP1_CLUT_MAXDIFF}
                                ${PROJECT_SOURCE_DIR}/tests/gdp/gdp_tb_dump1.stim)
        else()
                # Regression: output must stay identical to the frozen emulator output
                add_test(NAME gdp_tb_dump1_mono_regression
                        COMMAND gdp_replay -m rgb -r ${PROJECT_SOURCE_DIR}/tests/gdp/gdp_tb_dump1_mono.png
                                ${PROJECT_SOURCE_DIR}/tests/gdp/gdp_tb_dump1.stim)
        endif()
endif()

if(WIN32)
add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/resources
        ${PROJECT_BINARY_DIR}/resources
        COMMENT "Copying resources into binary directory")
else()
        # link instead of copying: disk images are shared with the source directory
        add_custom_command(TARGET 68k-nkcemu POST_BUILD
                COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR}/resources
                        -DDST=${PROJECT_BINARY_DIR}/resources
                        -P ${PROJECT_SOURCE_DIR}/cmake/link_resources.cmake
                COMMENT "Linking resources into binary directory")
endif()

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config.yaml
        ${PROJECT_BINARY_DIR}/config.yaml
        COMMENT "Copying configuration file")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config_43.yaml
        ${PROJECT_BINARY_DIR}/config_43.yaml
        COMMENT "Copying configuration file sample 4.3")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config_622.yaml
        ${PROJECT_BINARY_DIR}/config_622.yaml
        COMMENT "Copying configuration file sample 6.22")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config_701.yaml
        ${PROJECT_BINARY_DIR}/config_701.yaml
        COMMENT "Copying configuration file sample 7.01")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config_710.yaml
        ${PROJECT_BINARY_DIR}/config_710.yaml
        COMMENT "Copying configuration file sample 7.10")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/config_68000.yaml
        ${PROJECT_BINARY_DIR}/config_68000.yaml
        COMMENT "Copying configuration file sample 68000")

add_custom_command(TARGET 68k-nkcemu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/list.lst
        ${PROJECT_BINARY_DIR}/list.lst
        COMMENT "Copying empty listing file")

