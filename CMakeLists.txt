cmake_minimum_required(VERSION 3.24)
project(local-rtmp VERSION 1.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OBSAndroidPlugin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

add_library(local-rtmp MODULE
  android-abi-note.cpp
  src/local-rtmp-plugin.cpp
  third_party/rtmp-cpp/src/rtmp_server.cpp
)

target_include_directories(local-rtmp PRIVATE
  src
  third_party/rtmp-cpp/include
)

obs_android_configure_qt_plugin(local-rtmp)
target_link_libraries(local-rtmp PRIVATE Qt6::Network)
