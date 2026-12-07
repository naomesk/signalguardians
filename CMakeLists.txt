# ==========================================================================
# PriorityLink - CMakeLists.txt
# Cross-platform build: Linux/macOS (FreeRTOS POSIX port) and Windows
# (FreeRTOS MSVC-MingW port, works with Visual Studio and MinGW-w64).
#
#   Linux / macOS / WSL :  cmake -S . -B build && cmake --build build && ctest --test-dir build
#   Windows (MinGW-w64) :  cmake -S . -B build -G "MinGW Makefiles"
#                          cmake --build build && ctest --test-dir build
#   Windows (Visual Studio 2022):
#                          cmake -S . -B build
#                          cmake --build build --config Release
#                          ctest --test-dir build -C Release
# ==========================================================================
cmake_minimum_required(VERSION 3.16)
project(prioritylink C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(FREERTOS ${CMAKE_CURRENT_SOURCE_DIR}/freertos-kernel)

set(APP_SRC
    src/main.c
    src/queues.c
    src/security.c
    src/senders.c
    src/receiver.c
    src/retry.c
    src/logger.c
    src/msg.c
    src/hooks.c
)

set(KERNEL_SRC
    ${FREERTOS}/tasks.c
    ${FREERTOS}/queue.c
    ${FREERTOS}/list.c
    ${FREERTOS}/portable/MemMang/heap_4.c
)

if(WIN32)
    set(PORT ${FREERTOS}/portable/MSVC-MingW)
    list(APPEND KERNEL_SRC ${PORT}/port.c)
else()
    set(PORT ${FREERTOS}/portable/ThirdParty/GCC/Posix)
    list(APPEND KERNEL_SRC
        ${PORT}/port.c
        ${PORT}/utils/wait_for_event.c
    )
endif()

set(INCLUDES
    include
    src
    ${FREERTOS}/include
    ${PORT}
)

# ---- The application ----------------------------------------------------
add_executable(prioritylink ${APP_SRC} ${KERNEL_SRC})
target_include_directories(prioritylink PRIVATE ${INCLUDES})

if(MSVC)
    target_compile_definitions(prioritylink PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(prioritylink PRIVATE /W3)
    # winmm: multimedia timer used by the port; ws2_32: winsock2 ordering fix.
    target_link_libraries(prioritylink PRIVATE winmm ws2_32)
else()
    target_compile_options(prioritylink PRIVATE
        -Wall -Wextra -pedantic -O2 -g -pthread)
    if(NOT WIN32)
        target_compile_definitions(prioritylink PRIVATE _POSIX_C_SOURCE=200809L)
        target_link_libraries(prioritylink PRIVATE pthread)
    endif()
endif()

# ---- Security unit test: pure PC code, no kernel -------------------------
add_executable(test_security
    test/test_security.c
    src/security.c
    src/msg.c
)
target_include_directories(test_security PRIVATE include src)

if(NOT MSVC)
    target_compile_options(test_security PRIVATE -Wall -Wextra -pedantic)
    if(NOT WIN32)
        target_compile_definitions(test_security PRIVATE _POSIX_C_SOURCE=200809L)
    endif()
endif()

# ---- Queue unit test (M2): queue module alone on the real kernel ---------
add_executable(test_queue test/test_queue.c src/queues.c src/hooks.c ${KERNEL_SRC})
target_include_directories(test_queue PRIVATE ${INCLUDES})
if(MSVC)
    target_compile_definitions(test_queue PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(test_queue PRIVATE winmm ws2_32)
else()
    target_compile_options(test_queue PRIVATE -Wall -Wextra -pedantic -O2 -g -pthread)
    if(NOT WIN32)
        target_compile_definitions(test_queue PRIVATE _POSIX_C_SOURCE=200809L)
        target_link_libraries(test_queue PRIVATE pthread)
    endif()
endif()

# ---- Retry unit test (M6): retry task alone (queue/logger stubbed) on the real kernel ---------
add_executable(test_retry test/test_retry.c src/retry.c src/security.c src/msg.c src/hooks.c ${KERNEL_SRC})
target_include_directories(test_retry PRIVATE ${INCLUDES})
if(MSVC)
    target_compile_definitions(test_retry PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(test_retry PRIVATE winmm ws2_32)
else()
    target_compile_options(test_retry PRIVATE -Wall -Wextra -pedantic -O2 -g -pthread)
    if(NOT WIN32)
        target_compile_definitions(test_retry PRIVATE _POSIX_C_SOURCE=200809L)
        target_link_libraries(test_retry PRIVATE pthread)
    endif()
endif()

# ---- Test suite (ctest) ---------------------------------------------------
enable_testing()

add_test(NAME unit_security COMMAND test_security)
add_test(NAME unit_queue COMMAND test_queue)
add_test(NAME unit_retry COMMAND test_retry)
add_test(NAME integration_default
         COMMAND prioritylink --flood-interval-ms 1 --log ${CMAKE_CURRENT_BINARY_DIR}/run_default.log)
add_test(NAME integration_clean
         COMMAND prioritylink --fail-percent 0 --flood-interval-ms 1 --log ${CMAKE_CURRENT_BINARY_DIR}/run_clean.log)
add_test(NAME integration_allfail
         COMMAND prioritylink --fail-percent 100 --flood 12 --system 3 --log ${CMAKE_CURRENT_BINARY_DIR}/run_allfail.log)

set_tests_properties(unit_security        PROPERTIES TIMEOUT 60)
set_tests_properties(unit_queue           PROPERTIES TIMEOUT 60)
set_tests_properties(unit_retry           PROPERTIES TIMEOUT 60)
set_tests_properties(integration_default  PROPERTIES TIMEOUT 120)
set_tests_properties(integration_clean    PROPERTIES TIMEOUT 120)
set_tests_properties(integration_allfail  PROPERTIES TIMEOUT 120)
