cmake_minimum_required(VERSION 3.16)
project(smoke_detector C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Werror)

add_library(smoke_core core/src/detector.c core/src/tps8802.c core/src/sht40.c core/src/app.c)
target_include_directories(smoke_core PUBLIC core/include)

add_library(smoke_sim sim/sim_world.c sim/scenarios.c)
target_include_directories(smoke_sim PUBLIC sim)
target_link_libraries(smoke_sim PUBLIC smoke_core)

add_executable(test_all tests/test_all.c)
target_link_libraries(test_all smoke_sim m)

add_executable(smoke_sim_cli sim/sim_cli.c)
target_link_libraries(smoke_sim_cli smoke_sim m)

enable_testing()
add_test(NAME test_all COMMAND test_all)
