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
  ${RUBI_VITA}/core/boot_guard.c)
target_include_directories(rubi_core PUBLIC ${CMAKE_SOURCE_DIR}/include ${RUBI_VITA}/core)

foreach(t ledger fmt discid paths boot budget probe bootrec start partition dprobe)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} rubi_core)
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
