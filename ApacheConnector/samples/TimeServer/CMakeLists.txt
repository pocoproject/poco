add_library(TimeServer-apache MODULE src/TimeServer.cpp)
target_link_libraries(TimeServer-apache PUBLIC Poco::Net)
