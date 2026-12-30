poco_add_executable(sha256 src/sha256.cpp)
target_link_libraries(sha256 PUBLIC Poco::Foundation)
