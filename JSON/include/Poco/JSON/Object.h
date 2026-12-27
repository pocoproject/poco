//
// Object.h
//
// Library: JSON
// Package: JSON
// Module:  Object
//
// Definition of the Object class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSON_Object_INCLUDED
#define JSON_Object_INCLUDED


#include "Poco/JSON/JSON.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/JSONString.h"
#include "Poco/SharedPtr.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Nullable.h"
#include <atomic>
#include <cstddef>
#include <iterator>
#include <map>
#include <vector>
#include <deque>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>


namespace Poco::JSON {

class JSON_API Object;

} // namespace Poco::JSON

// With MinGW, a DLL does not export the inline members of an explicit instantiation,
// so code that uses the template instantiates it itself.
#if !defined(POCO_COMPILER_MINGW)
#if defined(POCO_OS_FAMILY_WINDOWS) && defined(JSON_EXPORTS)
// Explicitly instantiated shared pointer in JSON library
extern template class Poco::SharedPtr<Poco::JSON::Object>;
#else
// Explicitly instantiated shared pointer in JSON library
extern template class JSON_API Poco::SharedPtr<Poco::JSON::Object>;
#endif
#endif

namespace Poco::JSON {

class JSON_API Object
	/// Represents a JSON object. Object provides a representation based on
	/// shared pointers and optimized for performance. It is possible to
	/// convert Object to DynamicStruct. Conversion requires copying and therefore
	/// has performance penalty; the benefit is in improved syntax, eg:
	///
	///    std::string json = "{ \"test\" : { \"property\" : \"value\" } }";
	///    Parser parser;
	///    Var result = parser.parse(json);
	///
	///    // use pointers to avoid copying
	///    Object::Ptr object = result.extract<Object::Ptr>();
	///    Var test = object->get("test"); // holds { "property" : "value" }
	///    Object::Ptr subObject = test.extract<Object::Ptr>();
	///    test = subObject->get("property");
	///    std::string val = test.toString(); // val holds "value"
	///
	///    // copy/convert to Poco::DynamicStruct
	///    Poco::DynamicStruct ds = *object;
	///    val = ds["test"]["property"]; // val holds "value"
	///
{
public:
	using Ptr = SharedPtr<Object>;
	using ValueMap = std::map<std::string, Dynamic::Var>;
	using ValueType = ValueMap::value_type;
	using Iterator = ValueMap::iterator;
	using ConstIterator = ValueMap::const_iterator;
	using NameList = std::vector<std::string>;

	explicit Object(int options = 0);
		/// Creates an empty Object.
		///
		/// If JSON_PRESERVE_KEY_ORDER is specified, the object will
		/// preserve the items insertion order. Otherwise, items will be
		/// sorted by keys.
		///
		/// If JSON_ESCAPE_UNICODE is specified, when the object is
		/// stringified, all unicode characters will be escaped in the
		/// resulting string.

	Object(const Object& copy);
		/// Creates an Object by copying another one.

	Object(Object&& other) noexcept(NOTHROW_MOVE_CONSTRUCTIBLE);
		/// Move constructor

	~Object();
		/// Destroys the Object.

	Object &operator = (const Object &other);
		// Assignment operator

	Object &operator = (Object &&other) noexcept;
		// Move asignment operator

	void setEscapeUnicode(bool escape = true);
		/// Sets the flag for escaping unicode.

	[[nodiscard]] bool getEscapeUnicode() const;
		/// Returns the flag for escaping unicode.

	void setLowercaseHex(bool lowercaseHex);
		/// Sets the flag for using lowercase hex numbers

	[[nodiscard]] bool getLowercaseHex() const;
		/// Returns the flag for using lowercase hex numbers

	[[nodiscard]] bool getPreserveInsertionOrder() const;
		/// Returns true if the object preserves the insertion order of its properties.

	[[nodiscard]] Iterator begin();
		/// Returns begin iterator for values.
		/// A write through the iterator is not seen by an existing cached
		/// conversion; write with mutableValue() or set() instead.
		/// Neither is a write through a Dynamic::Var that holds the object
		/// (v["a"] = 1, iteration), until set() or mutableValue() marks the
		/// cached conversion as stale.

	[[nodiscard]] ConstIterator begin() const;
		/// Returns const begin iterator for values.

	[[nodiscard]] Iterator end();
		/// Returns end iterator for values.

	[[nodiscard]] ConstIterator end() const;
		/// Returns const end iterator for values.

	[[nodiscard]] ConstIterator find(const std::string& key) const;
		/// Returns a const iterator to the property with the given key,
		/// or end() if there is none.

	[[nodiscard]] ConstIterator memberAt(std::size_t position) const;
		/// Returns a const iterator to the property at position, which must be
		/// less than size(), in the order of stringify(): the insertion order if
		/// the object preserves it, otherwise the key order. Takes constant time
		/// if the object preserves the insertion order, otherwise linear time.

	[[nodiscard]] Dynamic::Var& mutableValue(ConstIterator it);
		/// Returns the value of the property at it, which must not be end(),
		/// for writing and marks the cached Poco::DynamicStruct and
		/// Poco::OrderedDynamicStruct conversions as stale, so that the next
		/// conversion rebuilds them. A write through a reference that is kept
		/// across a later conversion is not seen by that conversion.

	[[nodiscard]] Dynamic::Var get(const std::string& key) const;
		/// Retrieves a property. An empty value is
		/// returned when the property doesn't exist.

	[[nodiscard]] Array::Ptr getArray(const std::string& key) const;
		/// Returns a SharedPtr to an array when the property
		/// is an array. An empty SharedPtr is returned when
		/// the element doesn't exist or is not an array.

	[[nodiscard]] Object::Ptr getObject(const std::string& key) const;
		/// Returns a SharedPtr to an object when the property
		/// is an object. An empty SharedPtr is returned when
		/// the property doesn't exist or is not an object

	template <typename T>
	[[nodiscard]] T getValue(const std::string& key) const
		/// Retrieves the property with the given name and will
		/// try to convert the value to the given template type.
		/// The convert<T>() method of Var is called
		/// which can also throw exceptions for invalid values.
		/// Note: This will not work for an array or an object.
	{
		Dynamic::Var value = get(key);
		return value.convert<T>();
	}

	template <typename T>
	[[nodiscard]] Poco::Nullable<T> getNullableValue(const std::string& key) const
		/// Retrieves the property with the given name and will
		/// try to convert the value to the given template type.
		///
		/// The convert<T> method of Var is called
		/// which can also throw exceptions for invalid values.
		/// Note: This will not work for an array or an object.
	{
		if (isNull(key))
			return Poco::Nullable<T>();

		Dynamic::Var value = get(key);
		return value.convert<T>();
	}

	void getNames(NameList& names) const;
		/// Fills the supplied vector with all property names.

	[[nodiscard]] NameList getNames() const;
		/// Returns all property names.

	[[nodiscard]] bool has(const std::string& key) const;
		/// Returns true when the given property exists.

	[[nodiscard]] bool isArray(const std::string& key) const;
		/// Returns true when the given property contains an array.

	[[nodiscard]] bool isArray(const ConstIterator& it) const;
		/// Returns true when the given property contains an array.

	[[nodiscard]] bool isNull(const std::string& key) const;
		/// Returns true when the given property contains a null value.

	[[nodiscard]] bool isObject(const std::string& key) const;
		/// Returns true when the given property contains an object.

	[[nodiscard]] bool isObject(const ConstIterator& it) const;
		/// Returns true when the given property contains an object.

	template <typename T>
	[[nodiscard]] T optValue(const std::string& key, const T& def) const
		/// Returns the value of a property when the property exists
		/// and can be converted to the given type. Otherwise
		/// def will be returned.
	{
		T value = def;
		auto it = _values.find(key);
		if (it != _values.end() && ! it->second.isEmpty())
		{
			try
			{
				value = it->second.convert<T>();
			}
			catch (...)
			{
				// The default value will be returned
			}
		}
		return value;
	}

	[[nodiscard]] std::size_t size() const;
		/// Returns the number of properties.

	Object& set(const std::string& key, const Dynamic::Var& value);
		/// Sets a new value.

	void stringify(std::ostream& out, unsigned int indent = 0, int step = -1) const;
		/// Prints the object to out stream.
		///
		/// When indent is 0, the object will be printed on a single
		/// line without indentation.

	void stringify(std::ostream& out, unsigned int indent, int step, int options) const;
		/// Prints the object to out stream, like stringify(out, indent, step),
		/// but with the given options instead of the stored escape and
		/// lowercase-hex flags, which are neither read nor changed.
		/// Only JSON_ESCAPE_UNICODE and JSON_LOWERCASE_HEX are used from options;
		/// they apply to nested objects and arrays as well.

	void remove(const std::string& key);
		/// Removes the property with the given key.

	[[nodiscard]] static Poco::DynamicStruct makeStruct(const Object::Ptr& obj);
		/// Utility function for creation of struct.

	[[nodiscard]] static Poco::OrderedDynamicStruct makeOrderedStruct(const Object::Ptr& obj);
		/// Utility function for creation of ordered struct.

	[[nodiscard]] operator const Poco::OrderedDynamicStruct& () const;
		/// Cast operator to Poco::OrderedDynamiStruct.

	[[nodiscard]] operator const Poco::DynamicStruct& () const;
		/// Cast operator to Poco::DynamiStruct.

	void clear();
		/// Clears the contents of the object.
		///
		/// Insertion order preservation property is left intact.

private:
	using KeyList = std::deque<ValueMap::const_iterator>;
	using StructPtr = Poco::DynamicStruct::Ptr;
	using OrdStructPtr = Poco::OrderedDynamicStruct::Ptr;

	static constexpr bool NOTHROW_MOVE_CONSTRUCTIBLE = std::is_nothrow_default_constructible_v<ValueMap> &&
		std::is_nothrow_swappable_v<ValueMap> && std::is_nothrow_move_constructible_v<KeyList> &&
		std::is_nothrow_move_constructible_v<StructPtr> && std::is_nothrow_move_constructible_v<OrdStructPtr>;
		/// False with libstdc++, whose std::deque allocates when it is moved.

	void syncKeys(const KeyList& keys);

	[[nodiscard]] Dynamic::Var& elementAt(ConstIterator it) noexcept;
		/// Like mutableValue(), but keeps the cached conversions.

	template <typename T>
	void resetDynStruct(T& pStruct) const
	{
		if (pStruct == nullptr)
			pStruct = new typename T::Type;
		else
			pStruct->clear();
	}

	template <typename C>
	void doStringify(const C& container, std::ostream& out, unsigned int indent, int step, int options) const
	{
		out << '{';

		if (indent > 0) out << std::endl;

		typename C::const_iterator it = container.begin();
		typename C::const_iterator end = container.end();
		for (; it != end;)
		{
			for (unsigned int i = 0; i < indent; i++) out << ' ';

			Stringifier::stringify(getKey(it), out, indent, step, options);
			out << ((indent > 0) ? ": " : ":");

			Stringifier::stringify(getValue(it), out, indent + static_cast<unsigned int>(step), step, options);

			if (++it != container.end()) out << ',';

			if (step > 0) out << std::endl;
		}

		if (step > 0 && indent >= static_cast<unsigned int>(step)) indent -= static_cast<unsigned int>(step);

		for (unsigned int i = 0; i < indent; i++) out << ' ';

		out << '}';
	}

	template <typename S>
	[[nodiscard]] static S makeStructImpl(const Object::Ptr& obj)
	{
		S ds;

		if (obj->_preserveInsOrder)
		{
			for (const auto& it: obj->_keys)
			{
				if (obj->isObject(it->first))
				{
					Object::Ptr pObj = obj->getObject(it->first);
					S str = makeStructImpl<S>(pObj);
					ds.insert(it->first, std::move(str));
				}
				else if (obj->isArray(it->first))
				{
					Array::Ptr pArr = obj->getArray(it->first);
					std::vector<Poco::Dynamic::Var> v = Poco::JSON::Array::makeArray(pArr);
					ds.insert(it->first, std::move(v));
				}
				else
					ds.insert(it->first, it->second);
			}
		}
		else
		{
			auto it = obj->begin();
			const auto end = obj->end();
			for (; it != end; ++it)
			{
				if (obj->isObject(it))
				{
					Object::Ptr pObj = obj->getObject(it->first);
					S str = makeStructImpl<S>(pObj);
					ds.insert(it->first, std::move(str));
				}
				else if (obj->isArray(it))
				{
					Array::Ptr pArr = obj->getArray(it->first);
					std::vector<Poco::Dynamic::Var> v = Poco::JSON::Array::makeArray(pArr);
					ds.insert(it->first, std::move(v));
				}
				else
					ds.insert(it->first, it->second);
			}
		}

		return ds;
	}

	const std::string& getKey(ValueMap::const_iterator& it) const;
	const Dynamic::Var& getValue(ValueMap::const_iterator& it) const;
	const std::string& getKey(KeyList::const_iterator& it) const;
	const Dynamic::Var& getValue(KeyList::const_iterator& it) const;

	ValueMap          _values;
	KeyList           _keys;
	bool              _preserveInsOrder;
	// Note:
	//  The flags are the defaults for stringify(out, indent, step) and
	//  Dynamic::Var::toString(), which have no options argument.
	bool              _escapeUnicode;
	bool              _lowercaseHex;
	mutable StructPtr    _pStruct;
	mutable OrdStructPtr _pOrdStruct;
	mutable std::atomic<bool> _structModified;
	mutable std::atomic<bool> _ordStructModified;

	friend class Dynamic::VarHolderImpl<Ptr>;
	friend class Dynamic::VarHolderImpl<Object>;
};


//
// inlines
//

inline void Object::setEscapeUnicode(bool escape)
{
	_escapeUnicode = escape;
}


inline bool Object::getEscapeUnicode() const
{
	return _escapeUnicode;
}

inline void Object::setLowercaseHex(bool lowercaseHex)
{
	_lowercaseHex = lowercaseHex;
}


inline bool Object::getLowercaseHex() const
{
	return _lowercaseHex;
}


inline Object::Iterator Object::begin()
{
	return _values.begin();
}


inline Object::ConstIterator Object::begin() const
{
	return _values.begin();
}


inline Object::Iterator Object::end()
{
	return _values.end();
}


inline Object::ConstIterator Object::end() const
{
	return _values.end();
}


inline Object::ConstIterator Object::find(const std::string& key) const
{
	return _values.find(key);
}


inline Object::ConstIterator Object::memberAt(std::size_t position) const
{
	poco_assert_dbg (position < _values.size());
	if (_preserveInsOrder) return _keys[position];
	return std::next(_values.begin(), static_cast<std::ptrdiff_t>(position));
}


inline bool Object::getPreserveInsertionOrder() const
{
	return _preserveInsOrder;
}


inline Dynamic::Var& Object::mutableValue(ConstIterator it)
{
	_structModified.store(true, std::memory_order_relaxed);
	_ordStructModified.store(true, std::memory_order_relaxed);
	return elementAt(it);
}


inline Dynamic::Var& Object::elementAt(ConstIterator it) noexcept
{
	// Erasing the empty range at it returns it as an Iterator.
	return _values.erase(it, it)->second;
}


inline bool Object::has(const std::string& key) const
{
	const auto it = _values.find(key);
	return it != _values.end();
}


inline bool Object::isArray(const std::string& key) const
{
	const auto it = _values.find(key);
	return isArray(it);
}


inline bool Object::isArray(const ConstIterator& it) const
{
	return it != _values.end() && (it->second.type() == typeid(Array::Ptr) || it->second.type() == typeid(Array));
}


inline bool Object::isNull(const std::string& key) const
{
	const auto it = _values.find(key);
	return it == _values.end() || it->second.isEmpty();
}


inline bool Object::isObject(const std::string& key) const
{
	const auto it = _values.find(key);
	return isObject(it);
}


inline bool Object::isObject(const ConstIterator& it) const
{
	return it != _values.end() && (it->second.type() == typeid(Object::Ptr) || it->second.type() == typeid(Object));
}


inline std::size_t Object::size() const
{
	return static_cast<std::size_t>(_values.size());
}


inline void Object::remove(const std::string& key)
{
	if (_preserveInsOrder)
	{
		auto it = _keys.begin();
		const auto end = _keys.end();
		for (; it != end; ++it)
		{
			if (key == (*it)->first)
			{
				_keys.erase(it);
				break;
			}
		}
	}
	_values.erase(key);
	_structModified.store(true, std::memory_order_relaxed);
	_ordStructModified.store(true, std::memory_order_relaxed);
}


inline const std::string& Object::getKey(ValueMap::const_iterator& it) const
{
	return it->first;
}


inline const Dynamic::Var& Object::getValue(ValueMap::const_iterator& it) const
{
	return it->second;
}


inline const std::string& Object::getKey(KeyList::const_iterator& it) const
{
	return (*it)->first;
}


inline const Dynamic::Var& Object::getValue(KeyList::const_iterator& it) const
{
	return (*it)->second;
}


} // namespace Poco::JSON


namespace Poco::Dynamic {


template <>
class JSON_API VarHolderImpl<JSON::Object::Ptr>: public VarHolder
{
public:
	explicit VarHolderImpl(const JSON::Object::Ptr& val): _val(val)
	{
	}

	explicit VarHolderImpl(JSON::Object::Ptr&& val) noexcept(std::is_nothrow_move_constructible_v<JSON::Object::Ptr>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(bool& value) const override;

	void convert(std::string& s) const override;

	void convert(DateTime& val) const override;

	void convert(LocalDateTime& ldt) const override;

	void convert(Timestamp& ts) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const JSON::Object::Ptr& value() const
	{
		return _val;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.isNull() ? 0 : _val->size();
	}

protected:
	using VarHolder::at;

	[[nodiscard]] Var& at(std::string_view name) override
	{
		// Looked up first, so that a null pointer gives NotFoundException like the const overload.
		const auto it = property(name);
		return _val->elementAt(it);
	}

	[[nodiscard]] const Var& at(std::string_view name) const override
	{
		return property(name)->second;
	}

	void moveCursor(Impl::ElementCursor& cursor, std::size_t position) const override
	{
		if (_val.isNull() || _val->getPreserveInsertionOrder())
			VarHolder::moveCursor(cursor, position);
		else
			Impl::moveCursor(*_val, cursor, position);
	}

	[[nodiscard]] const Var* element(const Impl::ElementCursor& cursor, std::size_t position) const override
	{
		if (_val.isNull() || position >= _val->size()) return nullptr;
		return &memberAt(cursor, position)->second;
	}

	[[nodiscard]] Var* element(const Impl::ElementCursor& cursor, std::size_t position) override
	{
		if (_val.isNull() || position >= _val->size()) return nullptr;
		return &_val->elementAt(memberAt(cursor, position));
	}

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<JSON::Object::Ptr>) override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	[[nodiscard]] JSON::Object::ConstIterator memberAt(const Impl::ElementCursor& cursor, std::size_t position) const
		/// Returns the property at position in the order of the object.
	{
		if (_val->getPreserveInsertionOrder()) return _val->memberAt(position);
		return Impl::cursorIterator(*_val, cursor, position);
	}

	[[nodiscard]] JSON::Object::ConstIterator property(std::string_view name) const
	{
		const std::string key(name);
		if (!_val.isNull())
		{
			const auto it = _val->find(key);
			if (it != _val->end()) return it;
		}
		throw NotFoundException(key);
	}

	JSON::Object::Ptr _val;
};


template <>
class JSON_API VarHolderImpl<JSON::Object>: public VarHolder
{
public:
	explicit VarHolderImpl(const JSON::Object& val): _val(val)
	{
	}

	explicit VarHolderImpl(JSON::Object&& val) noexcept(std::is_nothrow_move_constructible_v<JSON::Object>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(bool& value) const override;

	void convert(std::string& s) const override;

	void convert(DateTime& val) const override;

	void convert(LocalDateTime& ldt) const override;

	void convert(Timestamp& ts) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const JSON::Object& value() const
	{
		return _val;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.size();
	}

protected:
	using VarHolder::at;

	[[nodiscard]] Var& at(std::string_view name) override
	{
		return _val.elementAt(property(name));
	}

	[[nodiscard]] const Var& at(std::string_view name) const override
	{
		return property(name)->second;
	}

	void moveCursor(Impl::ElementCursor& cursor, std::size_t position) const override
	{
		if (_val.getPreserveInsertionOrder())
			VarHolder::moveCursor(cursor, position);
		else
			Impl::moveCursor(_val, cursor, position);
	}

	[[nodiscard]] const Var* element(const Impl::ElementCursor& cursor, std::size_t position) const override
	{
		return (position < _val.size()) ? &memberAt(cursor, position)->second : nullptr;
	}

	[[nodiscard]] Var* element(const Impl::ElementCursor& cursor, std::size_t position) override
	{
		return (position < _val.size()) ? &_val.elementAt(memberAt(cursor, position)) : nullptr;
	}

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<JSON::Object>) override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	[[nodiscard]] JSON::Object::ConstIterator memberAt(const Impl::ElementCursor& cursor, std::size_t position) const
		/// Returns the property at position in the order of the object.
	{
		if (_val.getPreserveInsertionOrder()) return _val.memberAt(position);
		return Impl::cursorIterator(_val, cursor, position);
	}

	[[nodiscard]] JSON::Object::ConstIterator property(std::string_view name) const
	{
		const std::string key(name);
		const auto it = _val.find(key);
		if (it != _val.end()) return it;

		throw NotFoundException(key);
	}

	JSON::Object _val;
};


} // namespace Poco::Dynamic


#endif // JSON_Object_INCLUDED
