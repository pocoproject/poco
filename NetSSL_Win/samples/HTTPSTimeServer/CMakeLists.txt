poco_add_executable(HTTPSTimeServer-win src/HTTPSTimeServer.cpp)
target_link_libraries(HTTPSTimeServer-win PUBLIC Poco::NetSSLWin Poco::Util)
poco_sample_files(HTTPSTimeServer-win HTTPSTimeServer-win.properties HTTPSTimeServer.pfx)
