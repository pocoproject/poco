//
// DocumentEncoded.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Document
//
// Reading the elements of a Document from its encoded bytes.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Decimal128.h"
#include "Poco/MongoDB/JavaScriptCode.h"
#include "Poco/MongoDB/MaxKey.h"
#include "Poco/MongoDB/MinKey.h"
#include "Poco/MongoDB/ObjectId.h"
#include "Poco/MongoDB/RegularExpression.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Format.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include <algorithm>
#include <numeric>
#include <span>
#include <sstream>
#include <utility>


namespace Poco::MongoDB {


namespace {


// Above this number of elements, a document read from BSON looks names up through an
// index instead of a scan of its bytes.
constexpr std::size_t LINEAR_LOOKUP_LIMIT = 16;


// Lookups that scan the views of the index before the names are sorted: a document
// that is read only a few times, or whose level is made soon, does not pay for the sort.
constexpr std::size_t SCANS_BEFORE_SORT = 8;


// A hand-out out of order makes the level once this many objects are handed out: inserting
// before the end moves the later objects.
constexpr std::size_t MAX_UNORDERED_HAND_OUTS = 32;


template<typename T>
[[nodiscard]] Element::Ptr valueElement(std::string&& name, const BSON::ElementView& element)
	/// Returns the Element with name that holds the value of element, of type T.
{
	return new ConcreteElement<T>(std::move(name), element.extract<T>());
}


template<typename X>
[[nodiscard]] Element::Ptr pointerElement(std::string&& name, const BSON::ElementView& element)
	/// Returns the Element with name that holds the value of element, an object of the class X.
{
	return new ConcreteElement<typename X::Ptr>(std::move(name), typename X::Ptr(new X(element.extract<X>())));
}


} // namespace


Element::Ptr Document::makeElement(const BSON::ElementView& element) const
{
	std::string name(element.name());
	switch (element.type())
	{
	case BSON::ElementType::DOCUMENT:
	case BSON::ElementType::ARRAY:
		return nestedElement(std::move(name), element.type(), makeNested(element));
	case BSON::ElementType::DOUBLE:
		return valueElement<double>(std::move(name), element);
	case BSON::ElementType::STRING:
		return valueElement<std::string>(std::move(name), element);
	case BSON::ElementType::BINARY:
		{
			// The data of the old binary subtype keeps its inner length field, as BSONReader reads it.
			const std::span<const char> data = element.value().subspan(BSON::Impl::BINARY_OVERHEAD);
			return new ConcreteElement<Binary::Ptr>(std::move(name),
				Binary::Ptr(new Binary(data.data(), static_cast<Int32>(data.size()), element.binarySubtype())));
		}
	case BSON::ElementType::OBJECT_ID:
		return pointerElement<ObjectId>(std::move(name), element);
	case BSON::ElementType::BOOLEAN:
		return valueElement<bool>(std::move(name), element);
	case BSON::ElementType::DATE_TIME:
		return valueElement<Poco::Timestamp>(std::move(name), element);
	case BSON::ElementType::NULL_VALUE:
		return new ConcreteElement<NullValue>(std::move(name), NullValue(0));
	case BSON::ElementType::REGEX:
		return pointerElement<RegularExpression>(std::move(name), element);
	case BSON::ElementType::JAVASCRIPT:
		return pointerElement<JavaScriptCode>(std::move(name), element);
	case BSON::ElementType::INT32:
		return valueElement<Int32>(std::move(name), element);
	case BSON::ElementType::TIMESTAMP:
		return valueElement<BSONTimestamp>(std::move(name), element);
	case BSON::ElementType::INT64:
		return valueElement<Int64>(std::move(name), element);
	case BSON::ElementType::DECIMAL128:
		return pointerElement<Decimal128>(std::move(name), element);
	case BSON::ElementType::MIN_KEY:
		return new ConcreteElement<MinKey>(std::move(name), MinKey{});
	case BSON::ElementType::MAX_KEY:
		return new ConcreteElement<MaxKey>(std::move(name), MaxKey{});
	default:
		{
			// DocumentView rejects the other types when it checks the element.
			std::stringstream ss;
			ss << "Element " << name << " contains an unsupported type 0x" << std::hex << static_cast<int>(element.type());
			throw Poco::NotImplementedException(ss.str());
		}
	}
}


Document::LinearContainer Document::readElements() const
{
	LinearContainer elements;
	elements.reserve(_count);
	// _handedOut is sorted by offset, as the elements are.
	auto itHanded = _handedOut.cbegin();
	const auto append = [this, &elements, &itHanded](const BSON::ElementView& element)
	{
		if (itHanded == _handedOut.cend() || itHanded->offset != relativeOffset(element))
		{
			elements.push_back(makeElement(element));
			return;
		}
		if (itHanded->element != nullptr)
			elements.push_back(itHanded->element);
		else
			elements.push_back(nestedElement(std::string(element.name()), element.type(), itHanded->document));
		++itHanded;
	};
	// The views of the index, where a lookup made them, so that the bytes are not parsed again.
	if (_index != nullptr)
	{
		for (const BSON::ElementView& element: _index->views)
			append(element);
	}
	else
	{
		for (const BSON::ElementView element: encodedView())
			append(element);
	}
	poco_assert_dbg(itHanded == _handedOut.cend());
	return elements;
}


void Document::buildLevel() const
{
	LinearContainer elements = readElements();
	_elements.swap(elements);
	_elementSetValid = false;
	_levelBuilt = true;
	_depthBound = BSON::MAX_DEPTH;
	_index.reset();
	std::vector<HandedOut>().swap(_handedOut);
}


const Document::HandedOut* Document::handedOut(const BSON::ElementView& element) const
{
	const Poco::UInt32 offset = relativeOffset(element);
	const auto it = std::ranges::lower_bound(_handedOut, offset, {}, &HandedOut::offset);
	if (it != _handedOut.end() && it->offset == offset)
		return &*it;
	if (it != _handedOut.end() && _handedOut.size() >= MAX_UNORDERED_HAND_OUTS)
	{
		buildLevel();
		return nullptr;
	}
	HandedOut handed;
	handed.offset = offset;
	if (element.isType<BSON::DocumentView>())
		handed.document = makeNested(element);
	else
		handed.element = makeElement(element);
	return &*_handedOut.insert(it, std::move(handed));
}


Document::Ptr Document::makeNested(const BSON::ElementView& element) const
{
	const auto offset = static_cast<Poco::UInt32>(element.value().data() - _buffer->begin());
	if (element.type() == BSON::ElementType::ARRAY)
		return Array::Ptr(new Array(_buffer, offset, _depthBound - 1));
	return new Document(_buffer, offset, _depthBound - 1);
}


Element::Ptr Document::nestedElement(std::string name, BSON::ElementType type, Document::Ptr document)
{
	if (type == BSON::ElementType::ARRAY)
		return new ConcreteElement<Array::Ptr>(std::move(name), document.unsafeCast<Array>());
	return new ConcreteElement<Document::Ptr>(std::move(name), std::move(document));
}


Poco::UInt32 Document::relativeOffset(const BSON::ElementView& element) const noexcept
{
	return static_cast<Poco::UInt32>(element.value().data() - (_buffer->begin() + _offset));
}


Document::Index& Document::index() const
{
	if (_index == nullptr)
	{
		auto index = std::make_unique<Index>();
		index->views.reserve(_count);
		BSON::ArrayIndex arrayIndex;
		bool canonical = true;
		for (const BSON::ElementView element: encodedView())
		{
			canonical = canonical && element.name() == arrayIndex.name();
			arrayIndex.next();
			index->views.push_back(element);
		}
		index->canonical = canonical;
		_index = std::move(index);
	}
	return *_index;
}


std::optional<BSON::ElementView> Document::findIndexed(std::string_view name) const
{
	const std::vector<BSON::ElementView>& views = _index->views;
	const auto it = std::ranges::lower_bound(_index->byName, name, {},
		[&views](Poco::UInt32 position) { return views[position].name(); });
	if (it != _index->byName.end() && views[*it].name() == name)
		return views[*it];
	return std::nullopt;
}


std::optional<BSON::ElementView> Document::encodedElement(std::string_view name) const
{
	if (_count <= LINEAR_LOOKUP_LIMIT)
		return encodedView().find(name);

	Index& lookup = index();
	if (lookup.byName.empty())
	{
		const std::vector<BSON::ElementView>& views = lookup.views;
		if (lookup.scans < SCANS_BEFORE_SORT)
		{
			++lookup.scans;
			const auto it = std::ranges::find(views, name, &BSON::ElementView::name);
			if (it != views.end())
				return *it;
			return std::nullopt;
		}
		std::vector<Poco::UInt32> byName(views.size());
		std::iota(byName.begin(), byName.end(), Poco::UInt32{0});
		// Stable, so that the first of equal names is found, as by a scan.
		std::ranges::stable_sort(byName, {}, [&views](Poco::UInt32 position) { return views[position].name(); });
		lookup.byName = std::move(byName);
	}
	return findIndexed(name);
}


std::optional<BSON::ElementView> Document::encodedElement(std::size_t position, std::string_view name) const
{
	const Index& lookup = index();
	if (!lookup.canonical)
		return encodedElement(name);
	if (position < lookup.views.size())
		return lookup.views[position];
	return std::nullopt;
}


} // namespace Poco::MongoDB
