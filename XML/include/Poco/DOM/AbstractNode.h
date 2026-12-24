//
// AbstractNode.h
//
// Library: XML
// Package: DOM
// Module:  DOM
//
// Definition of the AbstractNode class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DOM_AbstractNode_INCLUDED
#define DOM_AbstractNode_INCLUDED


#include "Poco/XML/XML.h"
#include "Poco/DOM/Node.h"
#include "Poco/DOM/MutationEvent.h"
#include "Poco/XML/XMLString.h"


namespace Poco::XML {


class AbstractContainerNode;
class Attr;
class EventDispatcher;


class XML_API AbstractNode: public Node
	/// AbstractNode provides a basic implementation
	/// of the Node interface for all types of nodes
	/// that do not contain other nodes.
{
public:
	// Node
	[[nodiscard]] const XMLString& nodeName() const override;
	[[nodiscard]] const XMLString& getNodeValue() const override;
	void setNodeValue(const XMLString& value) override;
	[[nodiscard]] Node* parentNode() const override;
	[[nodiscard]] NodeList* childNodes() const override;
	[[nodiscard]] Node* firstChild() const override;
	[[nodiscard]] Node* lastChild() const override;
	[[nodiscard]] Node* previousSibling() const override;
	[[nodiscard]] Node* nextSibling() const override;
	[[nodiscard]] NamedNodeMap* attributes() const override;
	[[nodiscard]] Document* ownerDocument() const override;
	Node* insertBefore(Node* newChild, Node* refChild) override;
	Node* insertAfterNP(Node* newChild, Node* refChild) override;
	Node* replaceChild(Node* newChild, Node* oldChild) override;
	Node* removeChild(Node* oldChild) override;
	Node* appendChild(Node* newChild) override;
	[[nodiscard]] bool hasChildNodes() const override;
	[[nodiscard]] Node* cloneNode(bool deep) const override;
	void normalize() override;
	[[nodiscard]] bool isSupported(const XMLString& feature, const XMLString& version) const override;
	[[nodiscard]] const XMLString& namespaceURI() const override;
	[[nodiscard]] XMLString prefix() const override;
	[[nodiscard]] const XMLString& localName() const override;
	[[nodiscard]] bool hasAttributes() const override;

	// EventTarget
	void addEventListener(const XMLString& type, EventListener* listener, bool useCapture) override;
	void removeEventListener(const XMLString& type, EventListener* listener, bool useCapture) override;
	bool dispatchEvent(Event* evt) override;

	// Extensions
	[[nodiscard]] XMLString innerText() const override;
	[[nodiscard]] Node* getNodeByPath(const XMLString& path) const override;
	[[nodiscard]] Node* getNodeByPathNS(const XMLString& path, const NSMap& nsMap) const override;

	void autoRelease() override;

protected:
	explicit AbstractNode(Document* pOwnerDocument);
	AbstractNode(Document* pOwnerDocument, const AbstractNode& node);
	~AbstractNode() override;

	[[nodiscard]] virtual Node* copyNode(bool deep, Document* pOwnerDocument) const = 0;

	[[nodiscard]] virtual bool events() const;
	[[nodiscard]] virtual bool eventsSuspended() const;
	void captureEvent(Event* evt);
	void bubbleEvent(Event* evt);
	void dispatchSubtreeModified();
	void dispatchNodeInserted();
	void dispatchNodeRemoved();
	virtual void dispatchNodeRemovedFromDocument();
	virtual void dispatchNodeInsertedIntoDocument();
	void dispatchAttrModified(Attr* pAttr, MutationEvent::AttrChangeType changeType, const XMLString& prevValue, const XMLString& newValue);
	void dispatchCharacterDataModified(const XMLString& prevValue, const XMLString& newValue);
	void setOwnerDocument(Document* pOwnerDocument);

	static const XMLString EMPTY_STRING;

private:
	AbstractContainerNode* _pParent = nullptr;
	AbstractNode*          _pNext = nullptr;
	Document*              _pOwner;
	EventDispatcher*       _pEventDispatcher = nullptr;

	static const XMLString NODE_NAME;

	friend class AbstractContainerNode;
	friend class Document;
	friend class DocumentFragment;
	friend class Element;
	friend class Attr;
	friend class CharacterData;
	friend class DOMBuilder;
	friend class NodeAppender;
};


} // namespace Poco::XML


#endif // DOM_AbstractNode_INCLUDED
