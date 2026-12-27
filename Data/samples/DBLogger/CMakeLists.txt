poco_add_executable(DBLogger src/DBLogger.cpp)
target_link_libraries(DBLogger PUBLIC Poco::Util Poco::DataSQLite)
poco_sample_files(DBLogger DBLogger.properties)
