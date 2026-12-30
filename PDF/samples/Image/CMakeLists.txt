poco_add_executable(Image src/Image.cpp)
target_link_libraries(Image PUBLIC Poco::PDF)
poco_sample_files(Image logo.png)
