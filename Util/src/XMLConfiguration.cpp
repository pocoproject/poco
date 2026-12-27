//
// XMLConfiguration.cpp
//
// Library: Util
// Package: Configuration
// Module:  XMLConfiguration
//
// Copyright (c) 2004-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/XMLConfiguration.h"


#ifndef POCO_UTIL_NO_XMLCONFIGURATION


#include "Poco/SAX/InputSource.h"
#include "Poco/DOM/DOMParser.h"
#include "Poco/DOM/Element.h"
#include "Poco/DOM/Attr.h"
#include "Poco/DOM/Text.h"
#include "Poco/XML/XMLWriter.h"
#include "Poco/Exception.h"
#include "Poco/NumberParser.h"
#include "Poco/NumberFormatter.h"
#include "Poco/String.h"
#include <iterator>
#include <set>
#include <utility>


using namespace std::string_literals;


namespace Poco::Util {



XMLConfiguration::~XMLConfiguration() = default;


XMLConfiguration::XMLConfiguration(char delim):
	_delim(delim)
{
	loadEmpty("config"s);
}


XMLConfiguration::XMLConfiguration(Poco::XML::InputSource* pInputSource, char delim):
	_delim(delim)
{
	load(pInputSource);
}


XMLConfiguration::XMLConfiguration(std::istream& istr, char delim):
	_delim(delim)
{
	load(istr);
}


XMLConfiguration::XMLConfiguration(const std::string& path, char delim):
	_delim(delim)
{
	load(path);
}


XMLConfiguration::XMLConfiguration(const Poco::XML::Document* pDocument, char delim):
	_delim(delim)
{
	load(pDocument);
}


XMLConfiguration::XMLConfiguration(const Poco::XML::Node* pNode, char delim):
	_delim(delim)
{
	load(pNode);
}


void XMLConfiguration::load(Poco::XML::InputSource* pInputSource, unsigned long namePoolSize)
{
	poco_check_ptr (pInputSource);

	Poco::XML::DOMParser parser(namePoolSize);
	parser.setFeature(Poco::XML::XMLReader::FEATURE_NAMESPACES, false);
	parser.setFeature(Poco::XML::DOMParser::FEATURE_FILTER_WHITESPACE, true);
	Poco::XML::AutoPtr<Document> pDoc = parser.parse(pInputSource);
	load(pDoc);
}


void XMLConfiguration::load(Poco::XML::InputSource* pInputSource)
{
	load(pInputSource, POCO_XML_NAMEPOOL_DEFAULT_SIZE);
}


void XMLConfiguration::load(std::istream& istr)
{
	Poco::XML::InputSource src(istr);
	load(&src);
}


void XMLConfiguration::load(const std::string& path)
{
	Poco::XML::InputSource src(path);
	load(&src);
}


void XMLConfiguration::load(const Document* pDocument)
{
	poco_check_ptr (pDocument);

	AbstractConfiguration::ScopedLock lock(*this);

	_pDocument = Poco::XML::AutoPtr<Document>(const_cast<Document*>(pDocument), true);
	_pRoot     = Poco::XML::AutoPtr<Node>(pDocument->documentElement(), true);
}


void XMLConfiguration::load(const Node* pNode)
{
	poco_check_ptr (pNode);

	if (pNode->nodeType() == Node::DOCUMENT_NODE)
	{
		load(static_cast<const Document*>(pNode));
	}
	else
	{
		AbstractConfiguration::ScopedLock lock(*this);

		_pDocument = Poco::XML::AutoPtr<Document>(pNode->ownerDocument(), true);
		_pRoot     = Poco::XML::AutoPtr<Node>(const_cast<Node*>(pNode), true);
	}
}


void XMLConfiguration::loadEmpty(const std::string& rootElementName)
{
	AbstractConfiguration::ScopedLock lock(*this);

	_pDocument = new Document;
	_pRoot     = _pDocument->createElement(rootElementName);
	_pDocument->appendChild(_pRoot);
}


void XMLConfiguration::save(const std::string& path) const
{
	AbstractConfiguration::ScopedLock lock(*this);

	Poco::XML::DOMWriter writer;
	writer.setNewLine("\n"s);
	writer.setOptions(Poco::XML::XMLWriter::PRETTY_PRINT);
	writer.writeNode(path, _pDocument);
}


void XMLConfiguration::save(std::ostream& ostr) const
{
	AbstractConfiguration::ScopedLock lock(*this);

	Poco::XML::DOMWriter writer;
	writer.setNewLine("\n"s);
	writer.setOptions(Poco::XML::XMLWriter::PRETTY_PRINT);
	writer.writeNode(ostr, _pDocument);
}


void XMLConfiguration::save(Poco::XML::DOMWriter& writer, const std::string& path) const
{
	AbstractConfiguration::ScopedLock lock(*this);

	writer.writeNode(path, _pDocument);
}


void XMLConfiguration::save(Poco::XML::DOMWriter& writer, std::ostream& ostr) const
{
	AbstractConfiguration::ScopedLock lock(*this);

	writer.writeNode(ostr, _pDocument);
}


bool XMLConfiguration::getRaw(const std::string& key, std::string& value) const
{
	const Node* pNode = findNode(key);
	if (pNode != nullptr)
	{
		value = pNode->innerText();
		return true;
	}
	else return false;
}


void XMLConfiguration::setRaw(const std::string& key, const std::string& value)
{
	auto it = key.begin();
	Node* pNode = findNode(it, key.end(), _pRoot, true);
	if (pNode != nullptr)
	{
		unsigned short nodeType = pNode->nodeType();
		if (Node::ATTRIBUTE_NODE == nodeType)
		{
			pNode->setNodeValue(value);
		}
		else if (Node::ELEMENT_NODE == nodeType)
		{
			Node* pChildNode = pNode->firstChild();
			if (pChildNode != nullptr)
			{
				if (Node::TEXT_NODE == pChildNode->nodeType())
				{
					pChildNode->setNodeValue(value);
				}
			}
			else
			{
				Poco::AutoPtr<Node> pText = _pDocument->createTextNode(value);
				pNode->appendChild(pText);
			}
		}
	}
	else throw NotFoundException("Node not found in XMLConfiguration", key);
}


void XMLConfiguration::enumerate(const std::string& key, Keys& range) const
{
	using Poco::NumberFormatter;

	std::map<std::string, size_t> keys;
	const Node* pNode = findNode(key);
	if (pNode != nullptr)
	{
		const Node* pChild = pNode->firstChild();
		while (pChild != nullptr)
		{
			if (pChild->nodeType() == Node::ELEMENT_NODE)
			{
				const std::string& nodeName = pChild->nodeName();
				size_t& count = keys[nodeName];
				std::string name = nodeName;
				if (name.find(_delim) != std::string::npos)
				{
					const std::string delim(1, _delim);
					Poco::replaceInPlace(name, delim, "\\" + delim);
				}
				if (count)
					range.push_back(name + "[" + NumberFormatter::format(count) + "]");
				else
					range.push_back(std::move(name));
				++count;
			}
			pChild = pChild->nextSibling();
		}
	}
}


void XMLConfiguration::removeRaw(const std::string& key)
{
	Node* pNode = findNode(key);
	if (pNode != nullptr)
	{
		if (pNode->nodeType() == Node::ELEMENT_NODE)
		{
			Node* pParent = pNode->parentNode();
			if (pParent != nullptr)
			{
				pParent->removeChild(pNode);
			}
		}
		else if (pNode->nodeType() == Node::ATTRIBUTE_NODE)
		{
			auto* pAttr = static_cast<Attr*>(pNode);
			Element* pOwner = pAttr->ownerElement();
			if (pOwner != nullptr)
			{
				pOwner->removeAttributeNode(pAttr);
			}
		}
	}
}


const XMLConfiguration::Node* XMLConfiguration::findNode(const std::string& key) const
{
	auto it = key.begin();
	auto* const pRoot = const_cast<Node*>(_pRoot.get());
	return findNode(it, key.end(), pRoot);
}


XMLConfiguration::Node* XMLConfiguration::findNode(const std::string& key)
{
	auto it = key.begin();
	auto* const pRoot = _pRoot.get();
	return findNode(it, key.end(), pRoot);
}


XMLConfiguration::Node* XMLConfiguration::findNode(std::string::const_iterator& it, const std::string::const_iterator& end, Node* pNode, bool create) const
{
	while (pNode != nullptr && it != end)
	{
		if (*it == '[')
		{
			++it;
			if (it != end && *it == '@')
			{
				++it;
				std::string attr;
				while (it != end && *it != ']' && *it != '=') attr += *it++;
				if (it != end && *it == '=')
				{
					++it;
					std::string value;
					if (it != end && *it == '\'')
					{
						++it;
						while (it != end && *it != '\'') value += *it++;
						if (it != end) ++it;
					}
					else
					{
						while (it != end && *it != ']') value += *it++;
					}
					if (it != end) ++it;
					pNode = findElement(attr, value, pNode);
				}
				else
				{
					if (it != end) ++it;
					return findAttribute(attr, pNode, create);
				}
			}
			else
			{
				std::string index;
				while (it != end && *it != ']') index += *it++;
				if (it != end) ++it;
				pNode = findElement(Poco::NumberParser::parse(index), pNode, create);
			}
		}
		else
		{
			while (it != end && *it == _delim) ++it;
			std::string key;
			while (it != end && *it != _delim && *it != '[')
			{
				// A backslash cannot occur in an XML name, so a backslash before the delimiter escapes it.
				if (*it == '\\' && std::next(it) != end && *std::next(it) == _delim) ++it;
				key += *it++;
			}
			pNode = findElement(key, pNode, create);
		}
	}
	return pNode;
}


XMLConfiguration::Node* XMLConfiguration::findElement(const std::string& name, Node* pNode, bool create)
{
	Node* pChild = pNode->firstChild();
	while (pChild != nullptr)
	{
		if (pChild->nodeType() == Node::ELEMENT_NODE && pChild->nodeName() == name)
			return pChild;
		pChild = pChild->nextSibling();
	}
	if (create)
	{
		Poco::AutoPtr<Element> pElem = pNode->ownerDocument()->createElement(name);
		pNode->appendChild(pElem);
		return pElem;
	}
	else return nullptr;
}


XMLConfiguration::Node* XMLConfiguration::findElement(int index, Node* pNode, bool create)
{
	const auto* pRefNode = pNode;
	if (index > 0)
	{
		pNode = pNode->nextSibling();
		while (pNode != nullptr)
		{
			if (pNode->nodeName() == pRefNode->nodeName())
			{
				if (--index == 0) break;
			}
			pNode = pNode->nextSibling();
		}
	}
	if (pNode == nullptr && create)
	{
		if (index == 1)
		{
			Poco::AutoPtr<Element> pElem = pRefNode->ownerDocument()->createElement(pRefNode->nodeName());
			pRefNode->parentNode()->appendChild(pElem);
			return pElem;
		}
		else throw Poco::InvalidArgumentException("Element index out of range.");
	}
	return pNode;
}


XMLConfiguration::Node* XMLConfiguration::findElement(const std::string& attr, const std::string& value, Node* pNode)
{
	const auto* pRefNode = pNode;
	auto* pElem = pNode->nodeType() == Node::ELEMENT_NODE ? static_cast<Element*>(pNode) : nullptr;
	if (!(pElem != nullptr && pElem->getAttribute(attr) == value))
	{
		pNode = pNode->nextSibling();
		while (pNode != nullptr)
		{
			if (pNode->nodeName() == pRefNode->nodeName())
			{
				pElem = pNode->nodeType() == Node::ELEMENT_NODE ? static_cast<Element*>(pNode) : nullptr;
				if (pElem != nullptr && pElem->getAttribute(attr) == value) break;
			}
			pNode = pNode->nextSibling();
		}
	}
	return pNode;
}


XMLConfiguration::Node* XMLConfiguration::findAttribute(const std::string& name, Node* pNode, bool create)
{
	Node* pResult(nullptr);
	auto* pElem = pNode->nodeType() == Node::ELEMENT_NODE ? static_cast<Element*>(pNode) : nullptr;
	if (pElem != nullptr)
	{
		pResult = pElem->getAttributeNode(name);
		if (pResult == nullptr && create)
		{
			Poco::AutoPtr<Attr> pAttr = pNode->ownerDocument()->createAttribute(name);
			pElem->setAttributeNode(pAttr);
			return pAttr;
		}
	}
	return pResult;
}


} // namespace Poco::Util


#endif // POCO_UTIL_NO_XMLCONFIGURATION
