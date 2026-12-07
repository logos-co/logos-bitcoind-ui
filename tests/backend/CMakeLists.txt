cmake_minimum_required(VERSION 3.16)
project(BitcoindBackendTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core RemoteObjects Test)

# The backend's own source, built against fakes of the SDK the builder generates (fakes/).
add_executable(deliver_test
    deliver_test.cpp
    ../../src/BitcoindBackend.h
    ../../src/BitcoindBackend.cpp)
qt6_add_repc_sources(deliver_test ../../src/BitcoindBackend.rep)
# fakes/ first: it stands in for the generated logos_sdk.h. The binary dir has the repc header.
target_include_directories(deliver_test BEFORE PRIVATE fakes ../../src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(deliver_test PRIVATE Qt6::Core Qt6::RemoteObjects Qt6::Test)
