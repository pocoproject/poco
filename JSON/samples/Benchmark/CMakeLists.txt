poco_add_executable(sample-json-benchmark src/Benchmark.cpp)
target_link_libraries(sample-json-benchmark PUBLIC Poco::JSON)
poco_sample_files(sample-json-benchmark input.big.json)
