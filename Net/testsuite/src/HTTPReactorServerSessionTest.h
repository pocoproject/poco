#ifndef HTTPReactorServerSessionTest_INCLUDED
#define HTTPReactorServerSessionTest_INCLUDED

#include "CppUnit/TestCase.h"


class HTTPReactorServerSessionTest: public CppUnit::TestCase
{
public:
	explicit HTTPReactorServerSessionTest(const std::string& name);
	~HTTPReactorServerSessionTest() override;

	void testCheckRequestComplete();
	void testCheckRequestCompleteChunked();
	void testCheckRequestCompleteChunkedWithTrailer();
	void testCheckRequestCompleteChunkedWithTrailerAndBody();
	void testCheckRequestCompleteChunkedWithBody();
	void testCheckRequestCompleteChunkedWithStickyBody();
	void testCheckRequestCompleteChunkedMalformedSize();
	void testCheckRequestCompleteChunkedSizeExtension();
	void testCheckRequestCompleteChunkedMissingCRLF();
	void testChunkExtensionHighByte();
	void testCheckRequestCompleteBareLF();
	void testCheckRequestCompleteBareCR();
	void testCheckRequestCompleteBlankRequestLine();
	void testCheckRequestCompleteHeaderLimits();
	void testCheckRequestCompleteFieldsRefused();
	void testCheckRequestCompleteLargestSizes();
	void testRequestAppendedByteByByte();
	void testCheckedBytesNotReadAgain();
	void testHeaderStreamLongLine();
	void testCheckRequestCompleteContentLength();
	void testCheckRequestCompleteContentLengthIncomplete();
	void testCheckRequestCompleteContentLengthWithStickyBody();
	void testResponseOnPlainSocket();


	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};

#endif // HTTPReactorServerSessionTest_INCLUDED

