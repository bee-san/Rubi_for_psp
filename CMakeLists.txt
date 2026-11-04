# Host build: the platform-neutral code of Rubi for PSP and its tests (docs/design.md §14).
#   cmake -S . -B build/host-gcc -DCMAKE_C_COMPILER=gcc -DRUBI_SANITIZE=ON && cmake --build build/host-gcc -j8
#   ctest --test-dir build/host-gcc -j8 --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(rubi_for_psp_host C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
option(RUBI_SANITIZE "Build with ASan and UBSan" ON)
add_compile_options(-Wall -Wextra -Werror -Wno-unused-parameter)
if(RUBI_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
  # Some hosts (Amazon Linux's gcc 11) keep the sanitizer runtimes only in the compiler's own directory, and
  # without their soname link: link each by its soname in the build tree, and run the tests from there.
  set(RUBI_SANRT ${CMAKE_BINARY_DIR}/sanitizer-runtime)
  file(MAKE_DIRECTORY ${RUBI_SANRT})
  foreach(lib asan ubsan)
    execute_process(COMMAND ${CMAKE_C_COMPILER} -print-file-name=lib${lib}.so OUTPUT_VARIABLE so
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(IS_ABSOLUTE "${so}" AND EXISTS "${so}")
      get_filename_component(real "${so}" REALPATH)
      execute_process(COMMAND readelf -d "${real}" OUTPUT_VARIABLE dyn ERROR_QUIET)
      if(dyn MATCHES "Library soname: \\[([^]]+)\\]")
        file(CREATE_LINK "${real}" "${RUBI_SANRT}/${CMAKE_MATCH_1}" SYMBOLIC)
      endif()
    endif()
  endforeach()
  add_link_options(-Wl,-rpath,${RUBI_SANRT})
endif()
enable_testing()
add_subdirectory(host)
