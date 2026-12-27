poco_add_executable(hmacsha256 src/hmacsha256.cpp)
target_link_libraries(hmacsha256 PUBLIC Poco::Foundation)
