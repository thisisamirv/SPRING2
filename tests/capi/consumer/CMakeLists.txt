cmake_minimum_required(VERSION 3.15)
project(spring2_consumer C)

# Verifies an installed libspring2 package: find_package(), the imported
# target spring2::spring2, its include path and the shared library itself.
find_package(spring2 0.1 CONFIG REQUIRED)

add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE spring2::spring2)
