# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

poco_add_executable(BSON-testrunner ${TEST_SRCS})
if(ANDROID)
	add_test(
		NAME BSON
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:BSON-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME BSON
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMAND BSON-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
	set_tests_properties(BSON PROPERTIES ENVIRONMENT POCO_BASE=${PROJECT_SOURCE_DIR})
endif()

target_link_libraries(BSON-testrunner PUBLIC Poco::BSON CppUnit)

# Code that must not compile. A failed consteval call or static_assert is a hard error, so
# these are compiled here instead of in the test suite, next to controls that must compile.
# STATEMENTS form the body of a function that returns std::size_t; the optional PREFIX goes
# before the include of HEADER. The output is in English and without colour codes, so that the
# checks below find the errors.
function(bson_try_compile RESULT OUTPUT HEADER STATEMENTS PREFIX)
	set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
	foreach(VARIABLE LC_ALL VSLANG)
		if(DEFINED ENV{${VARIABLE}})
			set(SAVED_${VARIABLE} "$ENV{${VARIABLE}}")
		endif()
	endforeach()
	set(ENV{LC_ALL} C)
	set(ENV{VSLANG} 1033)
	try_compile(COMPILES
		SOURCE_FROM_CONTENT CompileCheck.cpp
			"${PREFIX}#include \"Poco/BSON/${HEADER}\"\nstd::size_t check()\n{\n\t${STATEMENTS}\n}\n"
		NO_CACHE
		CMAKE_FLAGS "-DINCLUDE_DIRECTORIES=${PROJECT_SOURCE_DIR}/Foundation/include;${PROJECT_SOURCE_DIR}/dependencies/tessil/include;${PROJECT_SOURCE_DIR}/BSON/include"
		CXX_STANDARD 20
		CXX_STANDARD_REQUIRED ON
		OUTPUT_VARIABLE COMPILE_OUTPUT
	)
	foreach(VARIABLE LC_ALL VSLANG)
		if(DEFINED SAVED_${VARIABLE})
			set(ENV{${VARIABLE}} "${SAVED_${VARIABLE}}")
		else()
			unset(ENV{${VARIABLE}})
		endif()
	endforeach()
	string(ASCII 27 ESCAPE)
	string(REGEX REPLACE "${ESCAPE}\\[[0-9;]*[mK]" "" COMPILE_OUTPUT "${COMPILE_OUTPUT}")
	set(${RESULT} ${COMPILES} PARENT_SCOPE)
	set(${OUTPUT} "${COMPILE_OUTPUT}" PARENT_SCOPE)
endfunction()

function(bson_check_compiles DESCRIPTION HEADER STATEMENTS EXPECTED)
	set(PREFIX "")
	if(ARGC GREATER 4)
		set(PREFIX "${ARGV4}\n")
	endif()
	bson_try_compile(COMPILES COMPILE_OUTPUT "${HEADER}" "${STATEMENTS}" "${PREFIX}")
	if(COMPILES AND NOT EXPECTED)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} compiles")
	elseif(NOT COMPILES AND EXPECTED)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} does not compile:\n${COMPILE_OUTPUT}")
	elseif(COMPILES)
		message(STATUS "BSON compile check: ${DESCRIPTION} compiles (expected)")
	else()
		message(STATUS "BSON compile check: ${DESCRIPTION} does not compile (expected)")
	endif()
endfunction()

# Code that must fail to compile with exactly one error, whose output matches the optional
# regular expression MESSAGE. Build tools that repeat the errors in a summary indent them and
# append the project name, which are removed before the errors are counted.
function(bson_check_single_error DESCRIPTION HEADER STATEMENTS)
	bson_try_compile(COMPILES COMPILE_OUTPUT "${HEADER}" "${STATEMENTS}" "")
	string(REGEX MATCHALL "[^\n]*: (fatal )?error[^\n]*" ERRORS "${COMPILE_OUTPUT}")
	list(TRANSFORM ERRORS STRIP)
	list(TRANSFORM ERRORS REPLACE " \\[[^]]*\\]$" "")
	list(REMOVE_DUPLICATES ERRORS)
	list(LENGTH ERRORS ERROR_COUNT)
	if(COMPILES)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} compiles")
	elseif(NOT ERROR_COUNT EQUAL 1)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} reports ${ERROR_COUNT} errors:\n${COMPILE_OUTPUT}")
	elseif(ARGC GREATER 3 AND NOT COMPILE_OUTPUT MATCHES "${ARGV3}")
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} does not report \"${ARGV3}\":\n${COMPILE_OUTPUT}")
	else()
		message(STATUS "BSON compile check: ${DESCRIPTION} reports one error (expected)")
	endif()
endfunction()

# Code that must fail to compile with a first error whose line matches the regular expression
# MESSAGE; the errors that follow it are not counted.
function(bson_check_first_error DESCRIPTION HEADER STATEMENTS MESSAGE)
	bson_try_compile(COMPILES COMPILE_OUTPUT "${HEADER}" "${STATEMENTS}" "")
	string(REGEX MATCH "[^\n]*: (fatal )?error[^\n]*" FIRST_ERROR "${COMPILE_OUTPUT}")
	if(COMPILES)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} compiles")
	elseif(NOT FIRST_ERROR MATCHES "${MESSAGE}")
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} does not report \"${MESSAGE}\" first:\n${COMPILE_OUTPUT}")
	else()
		message(STATUS "BSON compile check: ${DESCRIPTION} reports \"${MESSAGE}\" first (expected)")
	endif()
endfunction()

bson_check_compiles("a literal as a name" ElementName.h
	"const Poco::BSON::ElementName name(\"name\");\n\treturn name.view().size();" TRUE)
bson_check_compiles("a literal with an embedded null character as a name" ElementName.h
	"const Poco::BSON::ElementName name(\"a\\0b\");\n\treturn name.view().size();" FALSE)
bson_check_compiles("a constant array without a terminator as a name" ElementName.h
	"static constexpr char NAME[] = {'a', 'b'};\n\tconst Poco::BSON::ElementName name(NAME);\n\treturn name.view().size();" FALSE)
bson_check_compiles("a char array that is not a constant as a name" ElementName.h
	"char buffer[] = \"name\";\n\tconst Poco::BSON::ElementName name(buffer);\n\treturn name.view().size();" FALSE)

# WRITER_START makes a writer usable in STATEMENTS.
set(WRITER_START "Poco::BSON::Writer writer;\n\t")
bson_check_compiles("writeDocument() of an in-place callable with Builder.h only" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", 1); });" TRUE)
bson_check_compiles("add() with an embedded null character in the name" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\\0b\", 1); });" FALSE)
bson_check_compiles("add() with a char array that is not a constant as the name" Builder.h
	"${WRITER_START}char buffer[] = \"name\";\n\treturn Poco::BSON::writeDocument(writer, [&buffer](Poco::BSON::SubDocument& d) { d.add(buffer, 1); });" FALSE)
bson_check_compiles("add() with a character value" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", 'c'); });" FALSE)
bson_check_first_error("add() with a generic lambda as an in-place value" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"q\", [](auto& q) { q.add(\"a\", 1); }); });" "SubDocument& or SubArray&")
bson_check_compiles("SubArray::add() of when()" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", [](Poco::BSON::SubArray& array) { array.add(Poco::BSON::when(true, 1)); }); });" FALSE)
bson_check_first_error("add() with std::nullopt" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", std::nullopt); });" "write nullptr for null")
bson_check_compiles("lazy when() of an optional" Builder.h
	"[[maybe_unused]] const auto conditional = Poco::BSON::when(true, [] { return std::optional<Poco::BSON::DocumentView>(); });\n\treturn 0;" FALSE)
bson_check_compiles("lazy when() of when()" Builder.h
	"[[maybe_unused]] const auto conditional = Poco::BSON::when(true, [] { return Poco::BSON::when(true, Poco::BSON::DocumentView(std::span<const char>())); });\n\treturn 0;" FALSE)
bson_check_first_error("a value that is not a document source in writeDocument()" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, 5);" "IsDocumentSource")
bson_check_first_error("SubDocument::extend() of a value that is not a document source" Builder.h
	"${WRITER_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.extend(5); });" "IsDocumentSource")
bson_check_compiles("a mutable in-place callable and a mutable lazy when() in writeDocument()" Builder.h
	"${WRITER_START}int n = 0;\n\treturn Poco::BSON::writeDocument(writer, [n](Poco::BSON::SubDocument& d) mutable { d.add(\"a\", Poco::BSON::when(true, [n]() mutable { return ++n; })); });" TRUE)
bson_check_compiles("arrayOf() of a range that is a range only as non-const in SubArray::add()" Builder.h
	"${WRITER_START}const std::array values{1, 2};\n\treturn Poco::BSON::writeDocument(writer, [&values](Poco::BSON::SubDocument& d) { d.add(\"a\", [&values](Poco::BSON::SubArray& array) { array.add(Poco::BSON::arrayOf(values | std::views::filter([](int value) { return value > 0; }), [](int value) { return value; })); }); });" TRUE)
bson_check_compiles("ValueWriter::write() of a value" Builder.h
	"[[maybe_unused]] const auto write = [](Poco::BSON::ValueWriter& writer) { writer.write(1); };\n\treturn 0;" TRUE)
bson_check_compiles("ValueWriter::write() of an optional" Builder.h
	"[[maybe_unused]] const auto write = [](Poco::BSON::ValueWriter& writer) { writer.write(std::optional<int>(1)); };\n\treturn 0;" FALSE)

# Literals. LITERAL_START makes the literal operator usable in STATEMENTS.
set(LITERAL_START "using namespace Poco::BSON::Literals;\n\tPoco::BSON::Writer writer;\n\t")
bson_check_compiles("a literal with placeholders, wrappers and nested containers" Encode.h
	"${LITERAL_START}const int value = 1;\n\treturn Poco::BSON::writeDocument(writer, R\"({\"a\": ?, \"b\": [1, {\"c\": ?}], \"d\": {\"$oid\": \"0123456789abcdef01234567\"}})\"_bson(value, \"x\"));" TRUE)
bson_check_compiles("a literal and its UTF-8 form with the same text have one type" Encode.h
	"using namespace Poco::BSON::Literals;\n\tstatic_assert(std::is_same_v<decltype(R\"({\"a\": 1})\"_bson), decltype(u8R\"({\"a\": 1})\"_bson)>);\n\treturn 0;" TRUE)
bson_check_compiles("a literal member source in SubDocument::extend()" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.extend(R\"({\"a\": 1})\"_bson); });" TRUE)
string(REPEAT "x" 8192 LITERAL_TEXT)
bson_check_compiles("an 8 KB literal" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": \"${LITERAL_TEXT}\"})\"_bson);" TRUE)
# The outermost array is level 0; MAX_LITERAL_DEPTH (64) is the deepest level.
string(REPEAT "[" 65 LITERAL_OPEN)
string(REPEAT "]" 65 LITERAL_CLOSE)
bson_check_compiles("a literal with 64 levels below the outermost array" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", R\"(${LITERAL_OPEN}${LITERAL_CLOSE})\"_bson); });" TRUE)
bson_check_compiles("a literal with 65 levels below the outermost array" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", R\"([${LITERAL_OPEN}${LITERAL_CLOSE}])\"_bson); });" FALSE)
foreach(MALFORMED
		"structure: a trailing comma|{\"a\": 1,}"
		"strings: an unknown escape|{\"a\": \"\\q\"}"
		"names: a duplicate name|{\"a\": 1, \"a\": 2}"
		"numbers: an integer beyond Int64|{\"a\": 9223372036854775808}"
		"type wrappers: a malformed ObjectId|{\"a\": {\"$oid\": \"0123\"}}"
		"type wrappers: a placeholder in a wrapper|{\"a\": {\"$oid\": ?}}")
	string(REPLACE "|" ";" PARTS "${MALFORMED}")
	list(GET PARTS 0 GROUP)
	list(GET PARTS 1 TEXT)
	bson_check_compiles("a malformed literal, ${GROUP}" Encode.h
		"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"(${TEXT})\"_bson);" FALSE)
endforeach()
bson_check_single_error("a malformed literal in writeDocument()" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": 1,})\"_bson);")
bson_check_compiles("a literal with more arguments than placeholders" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson(1, 2));" FALSE)
bson_check_compiles("a literal with fewer arguments than placeholders" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?, \"b\": ?})\"_bson(1));" FALSE)
bson_check_single_error("std::nullopt in a placeholder" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson(std::nullopt));" "write nullptr for null")
bson_check_compiles("a character value in a placeholder" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson('c'));" FALSE)
bson_check_compiles("when() of a value in a placeholder" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson(Poco::BSON::when(true, 1)));" TRUE)
bson_check_compiles("when() of an optional in a placeholder" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson(Poco::BSON::when(true, std::optional<int>(1))));" FALSE)
bson_check_first_error("when() of a mutable lazy value in a placeholder, which reads it as const" Encode.h
	"${LITERAL_START}int n = 0;\n\treturn Poco::BSON::writeDocument(writer, R\"({\"a\": ?})\"_bson(Poco::BSON::when(true, [n]() mutable { return ++n; })));"
	"value placeholder.*does not satisfy IsValue")
bson_check_first_error("arrayOf() of a range that is a range only as non-const in a placeholder, which reads it as const" Encode.h
	"${LITERAL_START}const std::array values{1, 2};\n\treturn Poco::BSON::writeDocument(writer, R\"({\"a\": [?]})\"_bson(Poco::BSON::arrayOf(values | std::views::filter([](int value) { return value > 0; }), [](int value) { return value; })));"
	"value placeholder.*does not satisfy IsValue")
bson_check_compiles("a Literal of valid text made without the _bson operator" Literal.h
	"[[maybe_unused]] const auto literal = Poco::BSON::Literal<\"{\\\"a\\\": 1}\">{};\n\treturn 0;" TRUE)
bson_check_compiles("a Literal of malformed text made without the _bson operator" Literal.h
	"[[maybe_unused]] const auto literal = Poco::BSON::Literal<\"{\\\"a\\\": \">{};\n\treturn 0;" FALSE)
bson_check_compiles("an array literal in SubArray::extend()" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, [](Poco::BSON::SubDocument& d) { d.add(\"a\", [](Poco::BSON::SubArray& array) { array.extend(R\"([1, 2])\"_bson); }); });" FALSE)
bson_check_first_error("an array literal in writeDocument()" Encode.h
	"${LITERAL_START}return Poco::BSON::writeDocument(writer, R\"([1])\"_bson);" "IsDocumentSource")
bson_check_compiles("a range of document literals as an array value" Encode.h
	"${LITERAL_START}const int value = 1;\n\tconst std::array members{R\"({\"a\": ?})\"_bson(value)};\n\treturn Poco::BSON::writeDocument(writer, R\"({\"m\": ?})\"_bson(members));" TRUE)
bson_check_single_error("a range of document literals in a member placeholder" Encode.h
	"${LITERAL_START}const int value = 1;\n\tconst std::array members{R\"({\"a\": ?})\"_bson(value)};\n\treturn Poco::BSON::writeDocument(writer, R\"({?})\"_bson(members));"
	"range of pairs")

# Read patterns. PATTERN_START makes the literal operator, a view and targets usable in STATEMENTS.
set(PATTERN_START "using namespace Poco::BSON::Literals;\n\tconst Poco::BSON::DocumentView view{std::span<const char>()};\n\tint value = 0;\n\tint other = 0;\n\t")
bson_check_compiles("a read pattern with a nested pattern and member()" Decode.h
	"${PATTERN_START}std::optional<int> optional;\n\tPoco::BSON::extract(view, R\"({\"a\": ?, \"g\": {\"b\": ?, \"e\": {}}, ?})\"_bson(value, optional, Poco::BSON::member(\"c\", other)));\n\treturn 0;" TRUE)
# Each text has two placeholders.
foreach(NOT_A_PATTERN
		"a constant|{\"a\": ?, \"b\": 1, \"c\": ?}"
		"an array|{\"a\": ?, \"b\": [?]}"
		"a type wrapper|{\"a\": ?, \"b\": {\"$oid\": \"0123456789abcdef01234567\"}, \"c\": ?}")
	string(REPLACE "|" ";" PARTS "${NOT_A_PATTERN}")
	list(GET PARTS 0 PART)
	list(GET PARTS 1 TEXT)
	bson_check_single_error("${PART} in a read pattern" Decode.h
		"${PATTERN_START}Poco::BSON::extract(view, R\"(${TEXT})\"_bson(value, other));\n\treturn 0;" "NOT_A_READ_PATTERN")
endforeach()
bson_check_single_error("a duplicate name in a read pattern" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({\"a\": ?, \"a\": ?})\"_bson(value, other));\n\treturn 0;" "DUPLICATE_NAME")
bson_check_single_error("an rvalue target in a read pattern" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({\"a\": ?})\"_bson(1));\n\treturn 0;" "non-const lvalue")
bson_check_single_error("a malformed literal in extract()" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({\"a\": ?)\"_bson(value));\n\treturn 0;" "malformed BSON literal")
bson_check_single_error("a const target in a read pattern" Decode.h
	"${PATTERN_START}const int constant = 0;\n\tPoco::BSON::extract(view, R\"({\"a\": ?})\"_bson(constant));\n\treturn 0;" "non-const lvalue")
bson_check_single_error("a read pattern with more targets than placeholders" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({\"a\": ?})\"_bson(value, other));\n\treturn 0;" "number of ARGUMENTS")
bson_check_single_error("member() in a value placeholder of a read pattern" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({\"a\": ?})\"_bson(Poco::BSON::member(\"a\", value)));\n\treturn 0;" "value placeholder")
bson_check_single_error("a target in a member placeholder of a read pattern" Decode.h
	"${PATTERN_START}Poco::BSON::extract(view, R\"({?})\"_bson(value));\n\treturn 0;" "member placeholder")

# NOMINMAX: Foundation rejects the min() and max() macros.
if(WIN32)
	bson_check_compiles("Encode.h after windows.h with its macros" Encode.h
		"${LITERAL_START}const auto members = [](Poco::BSON::SubDocument& d) { d.add(\"a\", R\"({\"min\": {\"$minKey\": 1}, \"max\": {\"$maxKey\": 1}, \"n\": null})\"_bson); };\n\treturn Poco::BSON::writeDocument(writer, R\"({\"b\": ?, \"c\": [true, 1.5]})\"_bson(members));"
		TRUE "#define NOMINMAX\n#include <windows.h>")
endif()
