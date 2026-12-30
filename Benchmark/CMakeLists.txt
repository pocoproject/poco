#
# CMakeLists.txt
#
# CMake build configuration for Poco Benchmark application
#
# Copyright (c) 2024, Applied Informatics Software Engineering GmbH.
# and Contributors.
#
# SPDX-License-Identifier:	BSL-1.0
#

# Sources
set(SRCS
	src/BenchmarkApp.cpp
	src/ChecksumBench.cpp
	src/RegularExpressionBench.cpp
	src/PatternFormatterBench.cpp
	src/LoggerBench.cpp
	src/NotificationQueueBench.cpp
	src/VarBench.cpp
)

# Headers
file(GLOB_RECURSE HDRS_G "include/*.h")

poco_add_executable(Benchmark ${SRCS} ${HDRS_G})

target_link_libraries(Benchmark
	PUBLIC
		Poco::Foundation
		Poco::Util
		benchmark::benchmark
)

target_include_directories(Benchmark
	PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/include
		${CMAKE_CURRENT_SOURCE_DIR}/src
		# ChecksumBench measures each CRC and Adler-32 implementation through the private headers CRC.h and Adler32.h
		${PROJECT_SOURCE_DIR}/Foundation/src
)

if(TARGET Poco::MongoDB)
	target_sources(Benchmark
		PRIVATE
			src/BSONBench.cpp
			src/BSONBenchData.cpp
			src/BSONBenchData.h
	)
	target_link_libraries(Benchmark PRIVATE Poco::MongoDB)
endif()

# BSONCoreBench encodes, parses and reads the documents of BSONBenchData, so that its results compare with BSONBench
# BSONBuilderBench measures the literals, the in-place callables and extract() of the BSON library against hand-written Writer calls
if(TARGET Poco::BSON AND TARGET Poco::MongoDB)
	target_sources(Benchmark PRIVATE src/BSONCoreBench.cpp src/BSONBuilderBench.cpp)
	target_link_libraries(Benchmark PRIVATE Poco::BSON)
endif()
