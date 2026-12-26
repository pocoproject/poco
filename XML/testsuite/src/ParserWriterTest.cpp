//
// ParserWriterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ParserWriterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/DOM/DOMParser.h"
#include "Poco/DOM/DOMWriter.h"
#include "Poco/DOM/Document.h"
#include "Poco/DOM/Element.h"
#include "Poco/DOM/Attr.h"
#include "Poco/DOM/Comment.h"
#include "Poco/DOM/ProcessingInstruction.h"
#include "Poco/DOM/NodeList.h"
#include "Poco/DOM/Text.h"
#include "Poco/DOM/AutoPtr.h"
#include "Poco/SAX/EntityResolver.h"
#include "Poco/SAX/InputSource.h"
#include "Poco/XML/XMLWriter.h"
#include "Poco/XML/XMLException.h"
#include <sstream>


using Poco::XML::DOMParser;
using Poco::XML::DOMWriter;
using Poco::XML::XMLReader;
using Poco::XML::XMLWriter;
using Poco::XML::Document;
using Poco::XML::NodeList;
using Poco::XML::Element;
using Poco::XML::Attr;
using Poco::XML::Text;
using Poco::XML::Comment;
using Poco::XML::ProcessingInstruction;
using Poco::XML::AutoPtr;
using Poco::XML::EntityResolver;
using Poco::XML::InputSource;
using Poco::XML::XMLString;


class StringEntityResolver final: public EntityResolver
	/// Resolves an external entity to the content given to the constructor.
	/// Serves a single entity reference.
{
public:
	StringEntityResolver() = delete;
	explicit StringEntityResolver(const std::string& content);
	~StringEntityResolver() override = default;
	StringEntityResolver(const StringEntityResolver&) = delete;
	StringEntityResolver& operator = (const StringEntityResolver&) = delete;

	InputSource* resolveEntity(const XMLString* publicId, const XMLString& systemId) override;
	void releaseInputSource(InputSource* pSource) override;

private:
	std::istringstream _istr;
	InputSource _source;
};


StringEntityResolver::StringEntityResolver(const std::string& content):
	_istr(content),
	_source(_istr)
{
}


InputSource* StringEntityResolver::resolveEntity(const XMLString*, const XMLString& systemId)
{
	_source.setSystemId(systemId);
	return &_source;
}


void StringEntityResolver::releaseInputSource(InputSource*)
{
}


ParserWriterTest::ParserWriterTest(const std::string& name): CppUnit::TestCase(name)
{
}


ParserWriterTest::~ParserWriterTest() = default;


void ParserWriterTest::testParseWriteXHTML()
{
	std::ostringstream ostr;

	DOMParser parser;
	parser.setFeature(XMLReader::FEATURE_NAMESPACE_PREFIXES, false);
	DOMWriter writer;
	AutoPtr<Document> pDoc = parser.parseString(XHTML);
	writer.writeNode(ostr, pDoc);

	std::string xml = ostr.str();
	assertTrue (xml == XHTML);
}


void ParserWriterTest::testParseWriteXHTML2()
{
	std::ostringstream ostr;

	DOMParser parser;
	parser.setFeature(XMLReader::FEATURE_NAMESPACE_PREFIXES, true);
	DOMWriter writer;
	AutoPtr<Document> pDoc = parser.parseString(XHTML2);
	writer.writeNode(ostr, pDoc);

	std::string xml = ostr.str();
	assertTrue (xml == XHTML2);
}


void ParserWriterTest::testParseWriteSimple()
{
	static const std::string simple =
		"<config>\n"
		"\t<prop1>value1</prop1>\n"
		"\t<prop2>value2</prop2>\n"
		"</config>\n";

	std::istringstream istr(simple);
	std::ostringstream ostr;

	DOMParser parser;
	parser.setFeature(DOMParser::FEATURE_FILTER_WHITESPACE, true);
	parser.setFeature(XMLReader::FEATURE_NAMESPACE_PREFIXES, false);
	DOMWriter writer;
	writer.setNewLine("\n");
	writer.setOptions(XMLWriter::PRETTY_PRINT);
	InputSource source(istr);
	AutoPtr<Document> pDoc = parser.parse(&source);
	writer.writeNode(ostr, pDoc);

	unsigned int numChildren = 0;
	Poco::XML::Node* child = pDoc->documentElement()->firstChild();
	while (child != nullptr) {
		numChildren++;
		child = child->nextSibling();
	}
	assertTrue (numChildren == 2);

	std::string xml = ostr.str();
	assertTrue (xml == simple);
}


void ParserWriterTest::testParseWriteCDATATerminator()
{
	DOMParser parser;
	AutoPtr<Document> pDoc = parser.parseString("<r><![CDATA[a]]]]><![CDATA[><x/>]]></r>");
	assertTrue (pDoc->documentElement()->innerText() == "a]]><x/>");

	std::ostringstream ostr;
	DOMWriter writer;
	writer.writeNode(ostr, pDoc);

	AutoPtr<Document> pReparsed = parser.parseString(ostr.str());
	AutoPtr<NodeList> pElements = pReparsed->getElementsByTagName("x");
	assertTrue (pElements->length() == 0);
	assertTrue (pReparsed->documentElement()->innerText() == "a]]><x/>");
}


void ParserWriterTest::testWriteCommentPITerminator()
{
	AutoPtr<Document> pDoc = new Document;
	AutoPtr<Element> pRoot = pDoc->createElement("r");
	AutoPtr<Comment> pComment = pDoc->createComment("--><admin/><!--");
	pRoot->appendChild(pComment);
	pDoc->appendChild(pRoot);

	DOMWriter writer;
	try
	{
		std::ostringstream ostr;
		writer.writeNode(ostr, pDoc);
		fail("comment with \"--\" - must throw exception");
	}
	catch (const Poco::XML::XMLException&)
	{
	}

	pRoot->removeChild(pComment);
	AutoPtr<ProcessingInstruction> pPI = pDoc->createProcessingInstruction("target", "?><admin/><?x");
	pRoot->appendChild(pPI);
	try
	{
		std::ostringstream ostr;
		writer.writeNode(ostr, pDoc);
		fail("\"?>\" in processing instruction data - must throw exception");
	}
	catch (const Poco::XML::XMLException&)
	{
	}
}


void ParserWriterTest::testMaxElementDepth()
{
	DOMParser parser;
	parser.setFeature(XMLReader::FEATURE_NAMESPACE_PREFIXES, false);
	parser.setMaxElementDepth(2);
	try
	{
		AutoPtr<Document> pDoc = parser.parseString(XHTML);
		fail("max element depth exceeded - must throw");
	}
	catch (const Poco::Exception&)
	{
		
	}
}


void ParserWriterTest::testWriteParseTextCR()
{
	const std::string CR_TEXT("a\r\nb\rc");

	AutoPtr<Document> pDoc = new Document;
	AutoPtr<Element> pRoot = pDoc->createElement("v");
	AutoPtr<Text> pText = pDoc->createTextNode(CR_TEXT);
	pRoot->appendChild(pText);
	pDoc->appendChild(pRoot);

	std::ostringstream ostr;
	DOMWriter writer;
	writer.writeNode(ostr, pDoc);
	assertEqual ("<v>a&#xD;\nb&#xD;c</v>", ostr.str());

	DOMParser parser;
	AutoPtr<Document> pParsedDoc = parser.parseString(ostr.str());
	assertEqual (CR_TEXT, pParsedDoc->documentElement()->innerText());
}


void ParserWriterTest::testExternalEntityAttributeSpecified()
{
	StringEntityResolver resolver("<elem attr=\"value\"/>");
	DOMParser parser;
	parser.setEntityResolver(&resolver);
	parser.setFeature(XMLReader::FEATURE_EXTERNAL_GENERAL_ENTITIES, true);
	AutoPtr<Document> pDoc = parser.parseString("<!DOCTYPE test [<!ENTITY ext SYSTEM \"ext.xml\">]><sample>&ext;</sample>");
	Element* pElem = pDoc->documentElement()->getChildElement("elem");
	assertTrue (pElem != nullptr);
	Attr* pAttr = pElem->getAttributeNode("attr");
	assertTrue (pAttr != nullptr);
	assertTrue (pAttr->specified());
}


void ParserWriterTest::setUp()
{
}


void ParserWriterTest::tearDown()
{
}


CppUnit::Test* ParserWriterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ParserWriterTest");

	CppUnit_addTest(pSuite, ParserWriterTest, testParseWriteXHTML);
	CppUnit_addTest(pSuite, ParserWriterTest, testParseWriteXHTML2);
	CppUnit_addTest(pSuite, ParserWriterTest, testParseWriteSimple);
	CppUnit_addTest(pSuite, ParserWriterTest, testParseWriteCDATATerminator);
	CppUnit_addTest(pSuite, ParserWriterTest, testWriteCommentPITerminator);
	CppUnit_addTest(pSuite, ParserWriterTest, testMaxElementDepth);
	CppUnit_addTest(pSuite, ParserWriterTest, testWriteParseTextCR);
	CppUnit_addTest(pSuite, ParserWriterTest, testExternalEntityAttributeSpecified);

	return pSuite;
}


const std::string ParserWriterTest::XHTML =
	"<!--\n"
	"\tThis is a comment.\n"
	"-->"
	"<ns1:html xml:lang=\"en\" xmlns:ns1=\"http://www.w3.org/1999/xhtml\">\n"
	"\t<ns1:head>\n"
	"\t\t<ns1:link href=\"styles.css\" rel=\"stylesheet\" type=\"text/css\"/>\n"
	"\t\t<?xml-stylesheet href=\"styles.css\" type=\"text/css\"?>\n"
	"\t\t<ns1:title>A XHTML Example</ns1:title>\n"
	"\t</ns1:head>\n"
	"\t<ns1:body>\n"
	"\t\t<ns1:h1>XHTML Example</ns1:h1>\n"
	"\t\t<ns1:p>This is a XHTML example page.</ns1:p>\n"
	"\t\t<ns1:img alt=\"Example Picture\" border=\"0\" height=\"192\" src=\"example.gif\" width=\"256\"/>\n"
	"\t\t<![CDATA[\n"
	"\t\tThe following <tag attr=\"value\">is inside a CDATA section</tag>.\n"
	"\t\t]]>\n"
	"\t</ns1:body>\n"
	"</ns1:html>";


const std::string ParserWriterTest::XHTML2 =
	"<!--\n"
	"\tThis is a comment.\n"
	"-->"
	"<xns:html xml:lang=\"en\" xmlns:xns=\"http://www.w3.org/1999/xhtml\">\n"
	"\t<xns:head>\n"
	"\t\t<xns:link href=\"styles.css\" rel=\"stylesheet\" type=\"text/css\"/>\n"
	"\t\t<?xml-stylesheet href=\"styles.css\" type=\"text/css\"?>\n"
	"\t\t<xns:title>A XHTML Example</xns:title>\n"
	"\t</xns:head>\n"
	"\t<xns:body>\n"
	"\t\t<xns:h1>XHTML Example</xns:h1>\n"
	"\t\t<xns:p>This is a XHTML example page.</xns:p>\n"
	"\t\t<xns:img alt=\"Example Picture\" border=\"0\" height=\"192\" src=\"example.gif\" width=\"256\"/>\n"
	"\t\t<![CDATA[\n"
	"\t\tThe following <tag attr=\"value\">is inside a CDATA section</tag>.\n"
	"\t\t]]>\n"
	"\t</xns:body>\n"
	"</xns:html>";

