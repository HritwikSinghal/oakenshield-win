# customizations: unattended MAS activation launcher.
cmake_minimum_required(VERSION 3.16)
project(customizations C)

# An empty CMAKE_BUILD_TYPE would build unoptimized.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_executable(customizations customizations.c)
set_target_properties(customizations PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED YES)
