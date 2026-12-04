poco_add_executable(BSON-document-fuzzer DocumentFuzz.cpp)
target_link_libraries(BSON-document-fuzzer PUBLIC Poco::BSON)
set_target_properties(BSON-document-fuzzer PROPERTIES LINK_FLAGS $ENV{LIB_FUZZING_ENGINE})
