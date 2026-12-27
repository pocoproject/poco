//
// TestDecorator.h
//


#ifndef CppUnit_TestDecorator_INCLUDED
#define CppUnit_TestDecorator_INCLUDED


#include "CppUnit/CppUnit.h"
#include "CppUnit/Guards.h"
#include "CppUnit/Test.h"


namespace CppUnit {


class TestResult;


/*
 * A Decorator for Tests
 *
 * Does not assume ownership of the test it decorates
 *
 */
class CppUnit_API TestDecorator: public Test
{
	REFERENCEOBJECT(TestDecorator)

public:
	explicit TestDecorator(Test* test);

	~TestDecorator() override;

	[[nodiscard]] int countTestCases() const override;

	void run(TestResult* result, const Test::Callback& callback = nullptr) override;

	[[nodiscard]] std::string toString() const override;

protected:
	Test* _test;
};


} // namespace CppUnit


#endif // CppUnit_TestDecorator_INCLUDED
