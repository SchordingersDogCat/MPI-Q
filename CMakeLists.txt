cmake_minimum_required(VERSION 3.16)
project(mpiq VERSION 3.2.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(MPIQ_BUILD_TESTS "Build MPI-Q tests" ON)
option(MPIQ_BUILD_QISKIT_AER "Build the optional Qiskit Aer simulator adapter" ON)
option(MPIQ_BUILD_EXAMPLES "Build MPI-Q examples" ON)
option(MPIQ_BUILD_BASELINES "Build the strict MPI-only comparison baselines" ON)
option(MPIQ_ENABLE_WERROR "Treat warnings as errors" OFF)
option(MPIQ_ENABLE_SANITIZERS "Build with AddressSanitizer and UBSan" OFF)

if(MPIQ_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(MPI REQUIRED COMPONENTS C)
find_package(Threads REQUIRED)

add_library(mpiq STATIC
    src/backend.c
    src/circuit.c
    src/collectives.c
    src/comm.c
    src/config.c
    src/error.c
    src/log.c
    src/mpiutil.c
    src/p2p.c
    src/runtime.c
    src/serialize.c
    src/task.c
    src/task_json.c
    src/waveform.c
    src/backends/sim_backend.c
    src/backends/mock_device_backend.c
    src/backends/device_stub.c
    src/sim/statevector.c
    src/third_party/cJSON.c
)
target_include_directories(mpiq
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
set_target_properties(mpiq PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(mpiq PUBLIC _GNU_SOURCE)
target_compile_options(mpiq PRIVATE -Wall -Wextra -Wpedantic)
if(MPIQ_ENABLE_WERROR)
    target_compile_options(mpiq PRIVATE -Werror)
endif()
if(MPIQ_ENABLE_SANITIZERS)
    target_compile_options(mpiq PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(mpiq PRIVATE -fsanitize=address,undefined)
endif()
target_link_libraries(mpiq PUBLIC MPI::MPI_C Threads::Threads ${CMAKE_DL_LIBS} m)

install(TARGETS mpiq ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
configure_file(mpiq.pc.in mpiq.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mpiq.pc DESTINATION lib/pkgconfig)

if(MPIQ_BUILD_EXAMPLES)
    foreach(example hello_sendrecv backend_switch vqe sampling mock_device_demo local_workload suite_sampling suite_vqe)
        add_executable(${example} examples/${example}.c)
        target_link_libraries(${example} PRIVATE mpiq)
        target_compile_options(${example} PRIVATE -Wall -Wextra)
        if(MPIQ_ENABLE_SANITIZERS)
            target_compile_options(${example} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${example} PRIVATE -fsanitize=address,undefined)
        endif()
    endforeach()
    foreach(bench bench_latency bench_collectives vqe_phase)
        add_executable(${bench} benchmarks/${bench}.c)
        target_link_libraries(${bench} PRIVATE mpiq)
        target_compile_options(${bench} PRIVATE -Wall -Wextra)
    endforeach()
endif()


if(MPIQ_BUILD_BASELINES)
    add_executable(raw_mpi_sampling baselines/raw_mpi_sampling.c)
    target_link_libraries(raw_mpi_sampling PRIVATE mpiq)
    target_compile_options(raw_mpi_sampling PRIVATE -Wall -Wextra)
endif()

if(MPIQ_BUILD_TESTS)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter)

    add_executable(test_core tests/test_core.c)
    target_link_libraries(test_core PRIVATE mpiq)
    add_test(NAME core COMMAND test_core)
    set_tests_properties(core PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

    add_executable(test_backend tests/test_backend.c)
    target_link_libraries(test_backend PRIVATE mpiq)
    add_test(NAME backend COMMAND test_backend)
    set_tests_properties(backend PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

    add_library(mpiq_test_device SHARED tests/plugin_device.c)
    target_link_libraries(mpiq_test_device PRIVATE mpiq)

    if(MPIQ_BUILD_QISKIT_AER)
        add_library(mpiq_qiskit_aer SHARED
            backends/qiskit_aer/qiskit_aer_plugin.c)
        target_include_directories(mpiq_qiskit_aer PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party)
        target_link_libraries(mpiq_qiskit_aer PRIVATE mpiq Threads::Threads)
        target_compile_definitions(mpiq_qiskit_aer PRIVATE _GNU_SOURCE)

        add_executable(test_qiskit_aer tests/test_qiskit_aer.c)
        target_link_libraries(test_qiskit_aer PRIVATE mpiq)
    endif()

    add_executable(test_errors tests/test_errors.c)
    target_link_libraries(test_errors PRIVATE mpiq)
    add_test(NAME errors COMMAND test_errors)
    set_tests_properties(errors PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

    add_executable(test_ghz tests/test_ghz.c)
    target_link_libraries(test_ghz PRIVATE mpiq)
    add_test(NAME ghz COMMAND test_ghz)

    add_executable(test_json tests/test_json.c)
    target_link_libraries(test_json PRIVATE mpiq)
    add_test(NAME json_export COMMAND test_json)

    add_executable(test_collectives tests/test_collectives.c)
    target_link_libraries(test_collectives PRIVATE mpiq)

    add_executable(test_embedding tests/test_embedding.c)
    target_link_libraries(test_embedding PRIVATE mpiq)

    add_executable(test_attach tests/test_attach.c)
    target_link_libraries(test_attach PRIVATE mpiq)

    function(mpiq_add_mpi_test name np config program)
        add_test(NAME ${name}
            COMMAND ${MPIEXEC_EXECUTABLE} ${MPIEXEC_NUMPROC_FLAG} ${np}
                    ${MPIEXEC_PREFLAGS} $<TARGET_FILE:${program}>
                    ${MPIEXEC_POSTFLAGS})
        set_tests_properties(${name} PROPERTIES
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            RUN_SERIAL TRUE
            TIMEOUT 300
            ENVIRONMENT "MPIQ_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/${config};OMPI_ALLOW_RUN_AS_ROOT=1;OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1;OMPI_MCA_btl=self,vader")
    endfunction()

    mpiq_add_mpi_test(collectives4 4 configs/world4_classical.json test_collectives)
    mpiq_add_mpi_test(collectives4_hybrid 4 configs/world4_hybrid.json test_collectives)
    mpiq_add_mpi_test(hello2 2 configs/world2_sim.json hello_sendrecv)
    mpiq_add_mpi_test(backend_switch_sim 2 configs/world2_sim.json backend_switch)
    mpiq_add_mpi_test(backend_switch_mock 2 configs/world2_mock.json backend_switch)
    mpiq_add_mpi_test(vqe_hybrid 4 configs/world4_hybrid.json vqe)
    mpiq_add_mpi_test(sampling_hybrid 4 configs/world4_hybrid.json sampling)
    mpiq_add_mpi_test(mock_device_demo 2 configs/world2_mock.json mock_device_demo)
    function(mpiq_add_mpi_shadow_test name np config workers program)
        add_test(NAME ${name}
            COMMAND ${MPIEXEC_EXECUTABLE} ${MPIEXEC_NUMPROC_FLAG} ${np}
                    ${MPIEXEC_PREFLAGS} $<TARGET_FILE:${program}>
                    ${MPIEXEC_POSTFLAGS})
        set_tests_properties(${name} PROPERTIES
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            RUN_SERIAL TRUE
            TIMEOUT 300
            ENVIRONMENT "MPIQ_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/${config};MPIQ_ACTIVE_WORKERS=${workers};OMPI_ALLOW_RUN_AS_ROOT=1;OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1;OMPI_MCA_btl=self,vader")
    endfunction()

    mpiq_add_mpi_test(embedding_mpi 4 configs/world2_sim.json test_embedding)
    mpiq_add_mpi_test(attach_mpi 2 configs/world2_sim.json test_attach)
    mpiq_add_mpi_shadow_test(sampling_shadow 4 configs/world4_hybrid.json 2 sampling)
    mpiq_add_mpi_shadow_test(vqe_shadow 4 configs/world4_hybrid.json 2 vqe)

    add_test(NAME device_plugin
        COMMAND ${MPIEXEC_EXECUTABLE} ${MPIEXEC_NUMPROC_FLAG} 2
                ${MPIEXEC_PREFLAGS} $<TARGET_FILE:backend_switch>
                ${MPIEXEC_POSTFLAGS})
    set_tests_properties(device_plugin PROPERTIES
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        RUN_SERIAL TRUE
        TIMEOUT 300
        ENVIRONMENT "MPIQ_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/configs/world2_device.json;MPIQ_DEVICE_PLUGIN=$<TARGET_FILE:mpiq_test_device>;OMPI_ALLOW_RUN_AS_ROOT=1;OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1;OMPI_MCA_btl=self,vader")
endif()
