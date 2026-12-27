//
// DynamicValue.cpp
//
// Library: BSON
// Package: BSON
// Module:  DynamicValue
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/DynamicValue.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/Bugcheck.h"
#include "Poco/DateTime.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <deque>
#include <list>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>


namespace Poco::BSON {


namespace {


constexpr Poco::Int64 MIN_VAR_DATE_TIME = -62167219200000;
constexpr Poco::Int64 MAX_VAR_DATE_TIME = 253402300799999;
	// The range in which a Var converts a Timestamp to a string, 0000-01-01T00:00:00.000Z to
	// 9999-12-31T23:59:59.999Z, in milliseconds since the Unix epoch.


template <typename... T>
[[nodiscard]] bool writeHeld(ValueWriter& writer, const Dynamic::Var& value)
	// Writes the value of the first of the types T that the Var holds; returns false if it holds none of them.
{
	// Lambdas without captures: in a debug build, the closures of capturing lambdas take
	// stack space at each nesting level, which MAX_DEPTH levels do not fit on MSVC.
	return ([](ValueWriter& target, const Dynamic::Var& held)
	{
		if (const T* pValue = held.extractIf<T>(); pValue != nullptr)
		{
			target.write(*pValue);
			return true;
		}
		return false;
	}(writer, value) || ...);
}


template <typename S, typename Store>
class DynamicHandler
	// The DocumentView::parse() handler that adds the elements to its store: the target, the S
	// of a nested document or the vector of an array. A nested document or array is built in the
	// store of its own handler and moved into this store when it ends.
{
public:
	using DocumentHandler = DynamicHandler<S, S>;
	using ArrayHandler = DynamicHandler<S, std::vector<Dynamic::Var>>;

	DynamicHandler() = default;
		// A handler of a nested document or array, whose store starts empty.

	explicit DynamicHandler(S& target) requires std::is_reference_v<Store>;
		// The handler of the target of decode().

	DynamicHandler(const DynamicHandler&) = delete;
	DynamicHandler(DynamicHandler&&) = delete;
	DynamicHandler& operator = (const DynamicHandler&) = delete;
	DynamicHandler& operator = (DynamicHandler&&) = delete;
	~DynamicHandler() = default;

	void onDouble(std::string_view name, double value);
	void onString(std::string_view name, std::string_view value);
	void onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype);
	void onBool(std::string_view name, bool value);
	void onDateTime(std::string_view name, Poco::Int64 milliseconds);
	void onNull(std::string_view name);
	void onInt32(std::string_view name, Poco::Int32 value);
	void onInt64(std::string_view name, Poco::Int64 value);
	void onOther(const ElementView& element);
	[[nodiscard]] DocumentHandler beginDocument(std::string_view, const DocumentView&);
	void endDocument(std::string_view name, DocumentHandler& child);
	[[nodiscard]] ArrayHandler beginArray(std::string_view, const ArrayView&);
	void endArray(std::string_view name, ArrayHandler& child);

	[[nodiscard]] Dynamic::Var take() requires (!std::is_reference_v<Store>);
		// Returns a Var into which the store is moved.

private:
	void add(std::string_view name, Dynamic::Var&& value);

	Store _store;
};


template <typename S, typename Store>
DynamicHandler<S, Store>::DynamicHandler(S& target) requires std::is_reference_v<Store>:
	_store(target)
{
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onDouble(std::string_view name, double value)
{
	add(name, Dynamic::Var(value));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onString(std::string_view name, std::string_view value)
{
	add(name, Dynamic::Var(value));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype)
{
	if (subtype == Binary::SUBTYPE_UUID && data.size() == Impl::UUID_SIZE)
	{
		// The byte order of ValueTraits<Poco::UUID>::load().
		Poco::UUID uuid;
		uuid.copyFrom(reinterpret_cast<const char*>(data.data()));
		add(name, Dynamic::Var(uuid));
	}
	else
	{
		add(name, Dynamic::Var(Binary(data.data(), static_cast<Poco::Int32>(data.size()), subtype)));
	}
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onBool(std::string_view name, bool value)
{
	add(name, Dynamic::Var(value));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onDateTime(std::string_view name, Poco::Int64 milliseconds)
{
	add(name, Dynamic::Var(timestampFromMilliseconds(std::clamp(milliseconds, MIN_VAR_DATE_TIME, MAX_VAR_DATE_TIME))));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onNull(std::string_view name)
{
	add(name, Dynamic::Var());
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onInt32(std::string_view name, Poco::Int32 value)
{
	add(name, Dynamic::Var(value));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onInt64(std::string_view name, Poco::Int64 value)
{
	add(name, Dynamic::Var(value));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::onOther(const ElementView& element)
{
	switch (element.type())
	{
	case ElementType::OBJECT_ID:
		add(element.name(), Dynamic::Var(element.extract<ObjectId>()));
		break;
	case ElementType::DECIMAL128:
		add(element.name(), Dynamic::Var(element.extract<Decimal128>()));
		break;
	case ElementType::TIMESTAMP:
		add(element.name(), Dynamic::Var(element.extract<BSONTimestamp>()));
		break;
	case ElementType::REGEX:
		add(element.name(), Dynamic::Var(element.extract<RegularExpression>()));
		break;
	case ElementType::JAVASCRIPT:
		add(element.name(), Dynamic::Var(element.extract<JavaScriptCode>()));
		break;
	case ElementType::MIN_KEY:
		add(element.name(), Dynamic::Var(element.extract<MinKey>()));
		break;
	case ElementType::MAX_KEY:
		add(element.name(), Dynamic::Var(element.extract<MaxKey>()));
		break;
	default:
		poco_bugcheck();
	}
}


template <typename S, typename Store>
typename DynamicHandler<S, Store>::DocumentHandler DynamicHandler<S, Store>::beginDocument(std::string_view, const DocumentView&)
{
	return DocumentHandler();
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::endDocument(std::string_view name, DocumentHandler& child)
{
	add(name, child.take());
}


template <typename S, typename Store>
typename DynamicHandler<S, Store>::ArrayHandler DynamicHandler<S, Store>::beginArray(std::string_view, const ArrayView&)
{
	return ArrayHandler();
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::endArray(std::string_view name, ArrayHandler& child)
{
	add(name, child.take());
}


template <typename S, typename Store>
Dynamic::Var DynamicHandler<S, Store>::take() requires (!std::is_reference_v<Store>)
{
	return Dynamic::Var(std::move(_store));
}


template <typename S, typename Store>
void DynamicHandler<S, Store>::add(std::string_view name, Dynamic::Var&& value)
{
	// Array names are not checked, as parse() does not check them.
	if constexpr (std::is_same_v<Store, std::vector<Dynamic::Var>>)
		_store.push_back(std::move(value));
	else
		_store.insertOrAssign(std::string(name), std::move(value));
}


} // namespace


void Converter<Dynamic::Var>::write(ValueWriter& writer, const Dynamic::Var& value)
{
	if (value.isEmpty())
	{
		writer.write(nullptr);
		return;
	}
	// OrderedDynamicStruct first: it has no Var type id, and while a Var holds it, each check
	// for a type with an id compares type() instead of the id. The types that documents hold
	// most often follow, as each check costs time.
	const bool written = writeHeld<OrderedDynamicStruct, std::string, int, long, long long, double, bool, DynamicStruct,
		std::vector<Dynamic::Var>, Poco::Timestamp, Poco::UUID, Poco::DateTime, signed char, unsigned char, short, unsigned short, unsigned,
		unsigned long, unsigned long long, float, std::deque<Dynamic::Var>, std::list<Dynamic::Var>, ObjectId, Binary, Decimal128,
		BSONTimestamp, RegularExpression, JavaScriptCode, MinKey, MaxKey>(writer, value);
	if (!written)
		throw Poco::BadCastException("BSON cannot write a Var holding " + value.typeName());
}


void decode(const DocumentView& document, DynamicStruct& target)
{
	DynamicHandler<DynamicStruct, DynamicStruct&> handler(target);
	document.parse(handler);
}


void decode(const DocumentView& document, OrderedDynamicStruct& target)
{
	DynamicHandler<OrderedDynamicStruct, OrderedDynamicStruct&> handler(target);
	document.parse(handler);
}


} // namespace Poco::BSON
