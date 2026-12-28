poco_add_executable(Text src/Text.cpp)
target_link_libraries(Text PUBLIC Poco::PDF)
poco_sample_files(Text DejaVuLGCSans.ttf)
