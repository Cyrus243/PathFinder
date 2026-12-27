include(FetchContent)
FetchContent_Declare(doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG v2.5.3
  GIT_SHALLOW ON
)
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(doctest)

add_executable(rover_tests
  main.cpp
  control_server_test.cpp
  motor_feed_test.cpp
  drive_controller_test.cpp
  exposure_test.cpp
  gamepad_protocol_test.cpp
  jpeg_encoder_test.cpp
  mixer_test.cpp
  recorder_test.cpp
  stall_watch_test.cpp
  video_server_test.cpp
  video_protocol_test.cpp
)
target_link_libraries(rover_tests PRIVATE camera_core doctest::doctest)

# Checks the wiring against a fake lgpio, so only the header is needed.
if(LGPIO_INCLUDE_DIR)
  target_sources(rover_tests PRIVATE
    lgpio_motors_test.cpp
    ${PROJECT_SOURCE_DIR}/src/hardware/lgpio_motors.cpp
  )
  target_include_directories(rover_tests PRIVATE ${LGPIO_INCLUDE_DIR})
endif()

add_test(NAME rover_tests COMMAND rover_tests)
