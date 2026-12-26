//
// AttributeGroupRef.cpp
//
// Library: XSD/Types
// Package: XSDAttributes
// Module:  AttributeGroupRef
//
// Copyright (c) 2008-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/XSD/Types/AttributeGroupRef.h"
#include "Poco/XSD/Types/Visitor.h"
#include "Poco/XSD/Types/TypesManager.h"
#include "Poco/XSD/Types/XSDException.h"


namespace Poco::XSD::Types {


AttributeGroupRef::AttributeGroupRef(const std::string& id, const QName& ref):
	AbstractAttributeGroup(id, ref.name()),
	_ref(ref)
{
}


AttributeGroupRef::~AttributeGroupRef() = default;


const AbstractAttributeGroup::Attributes& AttributeGroupRef::getAttributes() const
{
	poco_assert_dbg (_pGroup != nullptr);
	return _pGroup->getAttributes();
}


bool AttributeGroupRef::hasAnyAttribute() const
{
	poco_assert_dbg (_pGroup != nullptr);
	return _pGroup->hasAnyAttribute();
}


AnyAttribute::Ptr AttributeGroupRef::getAny() const
{
	poco_assert_dbg (_pGroup != nullptr);
	return _pGroup->getAny();
}


void AttributeGroupRef::fixup()
{
	if (_pGroup == nullptr)
	{
		_pGroup = TypesManager::instance().getAttributeGroup(_ref);
		if (_pGroup == nullptr)
			throw InvalidTypeException("AttributeGroupRef references invalid attribute group:" + _ref.name());
		// check for possible infinite ref loop
		if (dynamic_cast<const AttributeGroupRef*>(_pGroup) != nullptr)
			throw XSDException("AttributeGroupRef can't reference another AttributeGroupRef: possible infinite recursion");
	}
}


void AttributeGroupRef::accept(Visitor& v) const
{
	poco_assert_dbg (_pGroup != nullptr);
}


} // namespace Poco::XSD::Types
