//
// AttrMap.h
//
// Library: XML
// Package: DOM
// Module:  DOM
//
// Definition of the AttrMap class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DOM_AttrMap_INCLUDED
#define DOM_AttrMap_INCLUDED


#include "Poco/XML/XML.h"
#include "Poco/DOM/NamedNodeMap.h"


namespace Poco::XML {


class Element;


class XML_API AttrMap: public NamedNodeMap
	// This implementation of NamedNodeMap is
	// returned by Element::attributes()
{
public:
	[[nodiscard]] Node* getNamedItem(const XMLString& name) const override;
	[[nodiscard]] Node* setNamedItem(Node* arg) override;
	Node* removeNamedItem(const XMLString& name) override;
	[[nodiscard]] Node* item(unsigned long index) const override;
	[[nodiscard]] unsigned long length() const override;

	[[nodiscard]] Node* getNamedItemNS(const XMLString& namespaceURI, const XMLString& localName) const override;
	[[nodiscard]] Node* setNamedItemNS(Node* arg) override;
	[[nodiscard]] Node* removeNamedItemNS(const XMLString& namespaceURI, const XMLString& localName) override;

	void autoRelease() override;

protected:
	explicit AttrMap(Element* pElement);
	~AttrMap() override;

private:
	AttrMap();

	Element* _pElement;

	friend class Element;
};


} // namespace Poco::XML


#endif // DOM_AttrMap_INCLUDED
