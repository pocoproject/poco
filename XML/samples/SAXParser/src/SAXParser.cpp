//
// SAXParser.cpp
//
// This sample demonstrates the SAXParser class. Its argument names the
// document, for example XML/samples/data/sample.xml.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/SAX/SAXParser.h"
#include "Poco/SAX/ContentHandler.h"
#include "Poco/SAX/LexicalHandler.h"
#include "Poco/SAX/Attributes.h"
#include "Poco/SAX/Locator.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::XML::SAXParser;
using Poco::XML::XMLReader;
using Poco::XML::XMLString;
using Poco::XML::XMLChar;
using Poco::XML::ContentHandler;
using Poco::XML::LexicalHandler;
using Poco::XML::Attributes;
using Poco::XML::Locator;


class MyHandler: public ContentHandler, public LexicalHandler
{
public:
	MyHandler() = default;

	// ContentHandler
	void setDocumentLocator(const Locator* loc) override;
	void startDocument() override;
	void endDocument() override;
	void startElement(const XMLString& uri, const XMLString& localName, const XMLString& qname, const Attributes& attributes) override;
	void endElement(const XMLString& uri, const XMLString& localName, const XMLString& qname) override;
	void characters(const XMLChar ch[], int start, int length) override;
	void ignorableWhitespace(const XMLChar ch[], int start, int length) override;
	void processingInstruction(const XMLString& target, const XMLString& data) override;
	void startPrefixMapping(const XMLString& prefix, const XMLString& uri) override;
	void endPrefixMapping(const XMLString& prefix) override;
	void skippedEntity(const XMLString& name) override;

	// LexicalHandler
	void startDTD(const XMLString& name, const XMLString& publicId, const XMLString& systemId) override;
	void endDTD() override;
	void startEntity(const XMLString& name) override;
	void endEntity(const XMLString& name) override;
	void startCDATA() override;
	void endCDATA() override;
	void comment(const XMLChar ch[], int start, int length) override;

protected:
	void where(const std::string& meth);

private:
	const Locator* _pLocator = nullptr;
};


void MyHandler::setDocumentLocator(const Locator* loc)
{
	_pLocator = loc;
}


void MyHandler::startDocument()
{
	where("startDocument");
}


void MyHandler::endDocument()
{
	where("endDocument");
}


void MyHandler::startElement(const XMLString& uri, const XMLString& localName, const XMLString& qname, const Attributes& attributes)
{
	where("startElement");
	std::cout << "uri:       " << uri << std::endl
	          << "localName: " << localName << std::endl
	          << "qname:     " << qname << std::endl;
	std::cout << "Attributes: " << std::endl;
	for (int i = 0; i < attributes.getLength(); ++i)
	{
		std::cout << attributes.getQName(i) << "=" << attributes.getValue(i) << std::endl;
	}
}


void MyHandler::endElement(const XMLString& uri, const XMLString& localName, const XMLString& qname)
{
	where("endElement");
}


void MyHandler::characters(const XMLChar ch[], int start, int length)
{
	where("characters");
	std::cout << std::string(ch + start, length) << std::endl;
}


void MyHandler::ignorableWhitespace(const XMLChar ch[], int start, int length)
{
	where("ignorableWhitespace");
}


void MyHandler::processingInstruction(const XMLString& target, const XMLString& data)
{
	where("processingInstruction");
	std::cout << "target=" << target << ", data=" << data << std::endl;
}


void MyHandler::startPrefixMapping(const XMLString& prefix, const XMLString& uri)
{
	where("startPrefixMapping");
	std::cout << "prefix=" << prefix << " uri=" << uri << std::endl;
}


void MyHandler::endPrefixMapping(const XMLString& prefix)
{
	where("endPrefixMapping");
	std::cout << "prefix=" << prefix << std::endl;
}


void MyHandler::skippedEntity(const XMLString& name)
{
	where("skippedEntity");
	std::cout << "name=" << name << std::endl;
}


void MyHandler::startDTD(const XMLString& name, const XMLString& publicId, const XMLString& systemId)
{
	where("startDTD");
}


void MyHandler::endDTD()
{
	where("endDTD");
}


void MyHandler::startEntity(const XMLString& name)
{
	where("startEntity");
}


void MyHandler::endEntity(const XMLString& name)
{
	where("endEntity");
}


void MyHandler::startCDATA()
{
	where("startCDATA");
}


void MyHandler::endCDATA()
{
	where("endCDATA");
}


void MyHandler::comment(const XMLChar ch[], int start, int length)
{
	where("comment");
}


void MyHandler::where(const std::string& meth)
{
	std::cout << "*** " << meth;
	if (_pLocator != nullptr)
	{
		std::cout << " in "
		          << _pLocator->getSystemId()
		          << ", line " << _pLocator->getLineNumber()
		          << ", col " << _pLocator->getColumnNumber();
	}
	std::cout << std::endl;
}


int main(int argc, char** argv)
{
	// parse an XML document and print the generated SAX events

	if (argc < 2)
	{
		std::cout << "usage: " << argv[0] << ": <xmlfile>" << std::endl;
		return 1;
	}

	MyHandler handler;

	SAXParser parser;
	parser.setFeature(XMLReader::FEATURE_NAMESPACES, true);
	parser.setFeature(XMLReader::FEATURE_NAMESPACE_PREFIXES, true);
	parser.setContentHandler(&handler);
	parser.setProperty(XMLReader::PROPERTY_LEXICAL_HANDLER, static_cast<LexicalHandler*>(&handler));

	try
	{
		parser.parse(argv[1]);
	}
	catch (Poco::Exception& e)
	{
		std::cerr << e.displayText() << std::endl;
		return 2;
	}

	return 0;
}
