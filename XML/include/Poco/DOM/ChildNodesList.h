//
// ChildNodesList.h
//
// Library: XML
// Package: DOM
// Module:  DOM
//
// Definition of the ChildNodesList class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DOM_ChildNodesList_INCLUDED
#define DOM_ChildNodesList_INCLUDED


#include "Poco/XML/XML.h"
#include "Poco/DOM/NodeList.h"


namespace Poco::XML {


class XML_API ChildNodesList: public NodeList
	// This implementation of NodeList is returned
	// by Node::getChildNodes().
{
public:
	[[nodiscard]] Node* item(unsigned long index) const override;
	[[nodiscard]] unsigned long length() const override;

	void autoRelease() override;

protected:
	explicit ChildNodesList(const Node* pParent);
	~ChildNodesList() override;

private:
	ChildNodesList();

	const Node* _pParent;

	friend class AbstractNode;
};


} // namespace Poco::XML


#endif // DOM_ChildNodesList_INCLUDED
