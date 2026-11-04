set(RUBI_VITA ${CMAKE_SOURCE_DIR}/third_party/Rubi_for_vita)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_library(rubi_core STATIC
  ${CMAKE_SOURCE_DIR}/core/ledger.c
  ${CMAKE_SOURCE_DIR}/core/fmt.c
  ${CMAKE_SOURCE_DIR}/core/discid.c
  ${CMAKE_SOURCE_DIR}/core/paths.c
  ${CMAKE_SOURCE_DIR}/core/probe.c
  ${CMAKE_SOURCE_DIR}/core/bootrec.c
  ${CMAKE_SOURCE_DIR}/core/start.c
  ${CMAKE_SOURCE_DIR}/core/partition.c
  ${CMAKE_SOURCE_DIR}/core/dprobe.c
  ${CMAKE_SOURCE_DIR}/core/freeze.c
  ${CMAKE_SOURCE_DIR}/core/input.c
  ${CMAKE_SOURCE_DIR}/core/preflight.c
  ${CMAKE_SOURCE_DIR}/core/selftest.c
  ${CMAKE_SOURCE_DIR}/core/session.c
  ${CMAKE_SOURCE_DIR}/core/notes.c
  ${CMAKE_SOURCE_DIR}/core/frame.c
  ${RUBI_VITA}/core/boot_guard.c
  ${RUBI_VITA}/kernel/triggers.c)
target_include_directories(rubi_core PUBLIC ${CMAKE_SOURCE_DIR}/include ${RUBI_VITA}/core ${RUBI_VITA}/kernel)
# the UI module's platform-neutral parts
add_library(rubi_ui_core STATIC
  ${CMAKE_SOURCE_DIR}/ui/chord.c
  ${CMAKE_SOURCE_DIR}/ui/testpat.c
  ${CMAKE_SOURCE_DIR}/ui/font8.c
  ${CMAKE_SOURCE_DIR}/ui/clock.c)
target_include_directories(rubi_ui_core PUBLIC ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/ui)

foreach(t ledger fmt discid paths boot budget probe bootrec start partition dprobe freeze input preflight selftest ui)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} rubi_core rubi_ui_core)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()

add_test(NAME checkers COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_checkers.py)
add_test(NAME package COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_package.py)

# The dictionary and the readings (docs/design.md §8): Rubi for Vita's lookup and readings code from the submodule,
# unchanged, with ui/ and compat/ around it: the same files the UI module builds with psp-gcc (ui/dict.mk), the PSP's
# kernel file calls replaced by host/tests/fake_sceio.c. Built as the PSP build is: without VJO_HOST, through the
# compat/psp2common/types.h shim.
set(RUBI_DICT_CORE local_dict utf textjoin arena client textfilter entries styled sentence_reading furigana)
set(rubi_dict_srcs ${CMAKE_SOURCE_DIR}/ui/dict.c ${CMAKE_SOURCE_DIR}/ui/dict_io.c ${CMAKE_SOURCE_DIR}/ui/readings.c
                   ${CMAKE_SOURCE_DIR}/ui/dict_selftest.c ${CMAKE_SOURCE_DIR}/compat/libc_psp.c)
foreach(f ${RUBI_DICT_CORE})
  list(APPEND rubi_dict_srcs ${RUBI_VITA}/core/${f}.c)
endforeach()
add_library(rubi_dict STATIC ${rubi_dict_srcs} tests/fake_sceio.c)
target_include_directories(rubi_dict PUBLIC ${CMAKE_SOURCE_DIR}/ui ${CMAKE_SOURCE_DIR}/compat ${RUBI_VITA}/core
                                            ${RUBI_VITA}/include ${CMAKE_SOURCE_DIR}/include)
# Rubi for Vita's own host platform (pread), for the tests that compare its reads and results with ui/dict_io.c's.
add_library(rubi_vita_posix STATIC ${RUBI_VITA}/host/platform_posix.c)
target_include_directories(rubi_vita_posix PUBLIC ${RUBI_VITA}/host)
target_link_libraries(rubi_vita_posix rubi_dict)

# The test dictionaries: tiny Yomitan ZIPs through Rubi's converter, at build time (never committed), in a data
# directory's dict/ folder as the PSP has them (design §8).
set(RUBI_DICT_FIXTURE ${CMAKE_BINARY_DIR}/dict-fixture/)
add_custom_command(OUTPUT ${RUBI_DICT_FIXTURE}dict/plaintext.vjdict ${RUBI_DICT_FIXTURE}dict/vndb-names.vjdict
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/make_dict_fixture.py -o ${RUBI_DICT_FIXTURE}dict --check
  DEPENDS ${CMAKE_SOURCE_DIR}/tools/make_dict_fixture.py ${RUBI_VITA}/tools/convert_dictionary.py
  COMMENT "test dictionaries (tools/make_dict_fixture.py)")
add_custom_target(dict_fixture ALL DEPENDS ${RUBI_DICT_FIXTURE}dict/plaintext.vjdict
                                           ${RUBI_DICT_FIXTURE}dict/vndb-names.vjdict)

foreach(t dict readings)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} rubi_vita_posix rubi_dict)
  add_dependencies(test_${t} dict_fixture)
  add_test(NAME ${t} COMMAND test_${t} ${RUBI_DICT_FIXTURE} ${CMAKE_SOURCE_DIR}/tests/dict/cases.tsv)
endforeach()
add_executable(test_compat_libc tests/test_compat_libc.c)
target_link_libraries(test_compat_libc rubi_dict)
add_test(NAME compat_libc COMMAND test_compat_libc)

# Measurements with the real dictionaries (not a test: they are release assets, never in the repository):
# host/dict_tool.c, run by hand (docs/dictionary.md).
add_executable(rubi_dict_tool dict_tool.c)
target_link_libraries(rubi_dict_tool rubi_vita_posix rubi_dict)

# The overlay's libraries (ui/: renderer, fonts, layout, navigation, screens) with the Rubi for Vita text code they
# use, compiled from the submodule; and the synthetic test fonts tools/make_font.py writes into the build directory
# (the release fonts are never in the repository).
add_library(rubi_ui STATIC
  ${CMAKE_SOURCE_DIR}/ui/render.c
  ${CMAKE_SOURCE_DIR}/ui/font.c
  ${CMAKE_SOURCE_DIR}/ui/font_builtin.c
  ${CMAKE_SOURCE_DIR}/ui/layout.c
  ${CMAKE_SOURCE_DIR}/ui/nav.c
  ${CMAKE_SOURCE_DIR}/ui/boxdraw.c
  ${CMAKE_SOURCE_DIR}/ui/screens.c
  ${RUBI_VITA}/core/utf.c
  ${RUBI_VITA}/core/text_rows.c
  ${RUBI_VITA}/core/linebreak.c
  ${RUBI_VITA}/core/styled.c
  ${RUBI_VITA}/core/entries.c
  ${RUBI_VITA}/core/arena.c)
target_include_directories(rubi_ui PUBLIC ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/ui ${RUBI_VITA}/core)
target_link_libraries(rubi_ui PUBLIC rubi_core)
set(RUBI_TEST_FONTS ${CMAKE_BINARY_DIR}/fonts-test)
add_custom_command(OUTPUT ${RUBI_TEST_FONTS}/test_ja16.rfnt ${RUBI_TEST_FONTS}/test_ja12.rfnt
                          ${RUBI_TEST_FONTS}/test_latin.rfnt
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/make_font.py test --out ${RUBI_TEST_FONTS}
  DEPENDS ${CMAKE_SOURCE_DIR}/tools/make_font.py)
add_custom_target(rubi_test_fonts ALL DEPENDS ${RUBI_TEST_FONTS}/test_ja16.rfnt ${RUBI_TEST_FONTS}/test_ja12.rfnt
                                              ${RUBI_TEST_FONTS}/test_latin.rfnt)
foreach(t render font layout nav screens)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} rubi_ui rubi_core)
  target_compile_definitions(test_${t} PRIVATE RUBI_TEST_FONTS="${RUBI_TEST_FONTS}")
  add_dependencies(test_${t} rubi_test_fonts)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
# The sample overlay, written as PPM files into the build directory for review (never committed); with the test fonts
# here, with the release fonts by hand: overlay_sample build/fonts /tmp/overlay
add_executable(overlay_sample overlay_sample.c)
target_link_libraries(overlay_sample rubi_ui)
add_dependencies(overlay_sample rubi_test_fonts)
add_test(NAME overlay_sample COMMAND overlay_sample ${RUBI_TEST_FONTS} ${CMAKE_BINARY_DIR}/overlay_sample
         test_ja16.rfnt test_latin.rfnt)
add_test(NAME make_font COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_make_font.py)
add_test(NAME font8 COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_font8.py)
