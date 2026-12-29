# What the agents run after every trial: pictures of both eyes in, one line of JSON out.
add_library(lab_judge STATIC blocks.cpp command.cpp eyes.cpp json.cpp pair.cpp picture.cpp png.cpp same.cpp sharp.cpp turned.cpp verdict.cpp)
target_include_directories(lab_judge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lab_judge PUBLIC windowscodecs ole32)

add_executable(judge judge.cpp)
target_link_libraries(judge PRIVATE lab_judge)

add_executable(judge_tests judge_tests.cpp same_tests.cpp sharp_tests.cpp turned_tests.cpp command_tests.cpp)
target_link_libraries(judge_tests PRIVATE lab_judge)
add_test(NAME judge COMMAND judge_tests $<TARGET_FILE:judge>)
test_build(judge unit judge_tests judge)
set_tests_properties(judge PROPERTIES TIMEOUT 300)
