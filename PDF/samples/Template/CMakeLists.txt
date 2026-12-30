poco_add_executable(Template src/Template.cpp)
target_link_libraries(Template PUBLIC Poco::PDF)
poco_sample_files(Template Template.xml PocoLogo.png)
