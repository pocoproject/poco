poco_add_executable(BSON-document-fuzzer DocumentFuzz.cpp)
target_link_libraries(BSON-document-fuzzer PUBLIC Poco::BSON)
set_target_properties(BSON-document-fuzzer PROPERTIES LINK_FLAGS $ENV{LIB_FUZZING_ENGINE})

poco_add_executable(BSON-decimal128-fuzzer Decimal128Fuzz.cpp)
target_link_libraries(BSON-decimal128-fuzzer PUBLIC Poco::BSON)
set_target_properties(BSON-decimal128-fuzzer PROPERTIES LINK_FLAGS $ENV{LIB_FUZZING_ENGINE})

poco_add_executable(BSON-literal-parser-fuzzer LiteralParserFuzz.cpp)
target_link_libraries(BSON-literal-parser-fuzzer PUBLIC Poco::BSON)
set_target_properties(BSON-literal-parser-fuzzer PROPERTIES LINK_FLAGS $ENV{LIB_FUZZING_ENGINE})

poco_add_executable(BSON-dynamic-value-fuzzer DynamicValueFuzz.cpp)
target_link_libraries(BSON-dynamic-value-fuzzer PUBLIC Poco::BSON)
set_target_properties(BSON-dynamic-value-fuzzer PROPERTIES LINK_FLAGS $ENV{LIB_FUZZING_ENGINE})
