cmake_minimum_required(VERSION 3.12)
project(tile_manager CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenCV REQUIRED)

add_library(tile_manager src/tile_manager.cpp)
target_include_directories(tile_manager PUBLIC include ${OpenCV_INCLUDE_DIRS})
target_link_libraries(tile_manager PUBLIC ${OpenCV_LIBS})

add_executable(tile_demo src/main.cpp)
target_link_libraries(tile_demo PRIVATE tile_manager)
