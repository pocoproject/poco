//
// Array.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Array
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Array.h"
#include <sstream>
#include <utility>


namespace Poco::MongoDB {


Array::Array():
	Document()
{
}


Array::Array(std::shared_ptr<const Poco::Buffer<char>> buffer, Poco::UInt32 offset, int depthBound):
	Document(std::move(buffer), offset, depthBound)
{
}


Element::Ptr Array::get(std::size_t pos) const
{
	std::string name = Poco::NumberFormatter::format(pos);
	return Document::get(name);
}


Int64 Array::getInteger(std::size_t pos) const
{
	const std::string name = Poco::NumberFormatter::format(pos);
	if (isEncoded())
		return integerValue(encodedElement(pos, name), name);
	return Document::getInteger(name);
}


std::string Array::toString(int indent) const
{
	std::ostringstream oss;

	oss << '[';

	if (indent > 0) oss << std::endl;

	LinearContainer scratch;
	const LinearContainer& elems = readableElements(scratch);
	for (auto it = elems.begin(); it != elems.end(); ++it)
	{
		if (it != elems.begin())
		{
			oss << ',';
			if (indent > 0) oss << std::endl;
		}

		for (int i = 0; i < indent; ++i) oss << ' ';

		oss << (*it)->toString(indent > 0 ? indent + 2 : 0);
	}

	if (indent > 0)
	{
		oss << std::endl;
		if (indent >= 2) indent -= 2;
		for (int i = 0; i < indent; ++i) oss << ' ';
	}

	oss << ']';

	return oss.str();
}


} // namespace Poco::MongoDB
