cmake_minimum_required(VERSION 3.18)
project(pathfinder_rover LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)

# Everything that runs without a rover attached.
add_library(rover_core STATIC
  src/drive/drive_controller.cpp
  src/drive/mixer.cpp
  src/net/control_server.cpp
  src/net/motor_feed.cpp
  src/net/socket_util.cpp
  src/protocol/gamepad_protocol.cpp
)
target_include_directories(rover_core PUBLIC src)

# The camera program's logic: no sockets, no camera.
find_path(TURBOJPEG_INCLUDE_DIR turbojpeg.h REQUIRED)
find_library(TURBOJPEG_LIBRARY turbojpeg REQUIRED)
add_library(video_core STATIC
  src/video/exposure.cpp
  src/video/jpeg_encoder.cpp
  src/video/recorder.cpp
  src/video/video_protocol.cpp
)
target_include_directories(video_core PUBLIC src ${TURBOJPEG_INCLUDE_DIR})
find_package(Threads REQUIRED)
target_link_libraries(video_core PUBLIC ${TURBOJPEG_LIBRARY} Threads::Threads)

# The camera program's network side.
add_library(camera_core STATIC
  src/net/video_server.cpp
)
target_link_libraries(camera_core PUBLIC rover_core video_core)

add_executable(pathfinder-rover src/main.cpp)
target_link_libraries(pathfinder-rover PRIVATE rover_core)

# Without lgpio (on a Mac, say) the program still builds, for --simulate only.
find_path(LGPIO_INCLUDE_DIR lgpio.h)
find_library(LGPIO_LIBRARY lgpio)
if(LGPIO_INCLUDE_DIR AND LGPIO_LIBRARY)
  target_sources(pathfinder-rover PRIVATE src/hardware/lgpio_motors.cpp)
  target_include_directories(pathfinder-rover PRIVATE ${LGPIO_INCLUDE_DIR})
  target_link_libraries(pathfinder-rover PRIVATE ${LGPIO_LIBRARY})
  target_compile_definitions(pathfinder-rover PRIVATE ROVER_HAS_LGPIO)
else()
  message(WARNING "lgpio not found: building for --simulate only (on the Pi: sudo apt install liblgpio-dev)")
endif()

# The camera program needs libcamera 0.5 or newer, so it is built on the Pi only.
find_package(PkgConfig)
if(PkgConfig_FOUND)
  pkg_check_modules(LIBCAMERA IMPORTED_TARGET libcamera>=0.5)
endif()
if(LIBCAMERA_FOUND)
  add_executable(pathfinder-camera src/camera_main.cpp src/camera/libcamera_source.cpp)
  target_link_libraries(pathfinder-camera PRIVATE camera_core PkgConfig::LIBCAMERA)
else()
  message(STATUS "libcamera 0.5 or newer not found: not building pathfinder-camera (on the Pi: sudo apt install libcamera-dev)")
endif()

include(GNUInstallDirs)
install(TARGETS pathfinder-rover RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(TARGET pathfinder-camera)
  install(TARGETS pathfinder-camera RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

option(ROVER_BUILD_TESTS "Build the tests" ON)
if(ROVER_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
