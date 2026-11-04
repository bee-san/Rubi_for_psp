set(RUBI_VITA ${CMAKE_SOURCE_DIR}/third_party/Rubi_for_vita)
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

find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME checkers COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_checkers.py)
add_test(NAME package COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tests/test_package.py)
