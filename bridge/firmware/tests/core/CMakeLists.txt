cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridge_core_test)

target_include_directories(app PRIVATE ../../src ../../../protocol)
target_sources(app PRIVATE src/main.c ../../src/proto.c ../../src/guard.c)
