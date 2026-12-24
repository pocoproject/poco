//
// TestResult.cpp
//


#if (defined(__clang__) || defined(__GNUC__)) && !defined(_MSC_VER)
	#define HAVE_CXXABI_H
#endif


#include "CppUnit/TestResult.h"
#ifdef HAVE_CXXABI_H
#include <cxxabi.h>
#include <cstdlib>
#endif


namespace CppUnit {


// Destroys a test result
TestResult::~TestResult()
{
	for (TestFailure* pError: _errors)
		delete pError;

	for (TestFailure* pFailure: _failures)
		delete pFailure;

	delete _syncObject;
}


std::string TestResult::demangle(const char* typeName)
{
	std::string result;
#ifdef HAVE_CXXABI_H
	int status;
	char* demangled = abi::__cxa_demangle(typeName, nullptr, nullptr, &status);
	if (demangled != nullptr)
	{
		result = demangled;
		std::free(demangled);
	}
	else
	{
		result = typeName;
	}
#else
	result = typeName;
#endif
	return result;
}


} // namespace CppUnit
