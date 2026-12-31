cmake_minimum_required(VERSION 3.21)
project(AnimationStationPlus LANGUAGES CXX)

set(APP_VERSION "0.1.0" CACHE STRING "Version shown in the program")
option(ASP_CHECKS "Build the automatic checks" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(MSVC)
  add_compile_options(/utf-8 /W3)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
else()
  add_compile_options(-Wall -Wextra)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg)

# Projects, posing, drawing and saving: no windows in here, the companion app will use it too.
file(GLOB CORE CONFIGURE_DEPENDS core/*.cpp core/*.h)
add_library(aspcore STATIC ${CORE})
target_include_directories(aspcore PUBLIC core)
target_link_libraries(aspcore PUBLIC Qt6::Core Qt6::Gui)

# The program, without its main(), so the checks can use it as well.
file(GLOB APP CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(FILTER APP EXCLUDE REGEX "src/main\\.cpp$")
add_library(aspapp OBJECT ${APP})
target_include_directories(aspapp PUBLIC src)
target_link_libraries(aspapp PUBLIC aspcore Qt6::Widgets Qt6::Svg)
if(WIN32)
  target_link_libraries(aspapp PUBLIC dwmapi)
endif()

add_executable(AnimationStationPlus WIN32 src/main.cpp resources/resources.qrc)
target_compile_definitions(AnimationStationPlus PRIVATE ASP_VERSION="${APP_VERSION}")
target_link_libraries(AnimationStationPlus PRIVATE aspapp)
if(WIN32)
  configure_file(resources/app.rc.in ${CMAKE_BINARY_DIR}/app.rc @ONLY)
  target_sources(AnimationStationPlus PRIVATE ${CMAKE_BINARY_DIR}/app.rc)
endif()

if(ASP_CHECKS)
  add_executable(aspcheck tests/aspcheck.cpp resources/resources.qrc)
  target_link_libraries(aspcheck PRIVATE aspapp)
endif()
