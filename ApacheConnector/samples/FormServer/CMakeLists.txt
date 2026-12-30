add_library(FormServer MODULE src/FormServer.cpp)
target_link_libraries(FormServer PUBLIC Poco::Net)
