//
// Binding.h
//
// Library: Data
// Package: DataCore
// Module:  Binding
//
// Definition of the Binding class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Binding_INCLUDED
#define Data_Binding_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/AbstractBinding.h"
#include "Poco/Data/DataException.h"
#include "Poco/Data/TypeHandler.h"
#include "Poco/SharedPtr.h"
#include "Poco/Bugcheck.h"
#include <concepts>
#include <type_traits>
#include <vector>
#include <list>
#include <deque>
#include <set>
#include <map>
#include <cstddef>


namespace Poco::Data {


template <class T>
class Binding final: public AbstractBinding
	/// Binding maps a value or multiple values (see Binding specializations for STL containers as
	/// well as type handlers) to database column(s). Values to be bound can be either mapped
	/// directly (by reference) or a copy can be created, depending on the value of the copy argument.
	/// To pass a reference to a variable, it is recommended to pass it to the intermediate
	/// utility function use(), which will create the proper binding. In cases when a reference
	/// is passed to binding, the storage it refers to must be valid at the statement execution time.
	/// To pass a copy of a variable, constant or string literal, use utility function bind().
	/// Variables can be passed as either copies or references (i.e. using either use() or bind()).
	/// Constants, however, can only be passed as copies. This is best achieved using bind() utility
	/// function. An attempt to pass a constant by reference shall result in compile-time error.
{
public:
	using ValType = T;
	using ValPtr = SharedPtr<ValType>;
	using Type = Binding<ValType>;
	using Ptr = SharedPtr<Type>;

	explicit Binding(T& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val)
		/// Creates the Binding using the passed reference as bound value.
		/// If copy is true, a copy of the value referred to is created.
	{
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] bool canBind() const override
	{
		return !_bound;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		TypeHandler<T>::bind(pos, _val, getBinder(), getDirection());
		_bound = true;
	}

	void reset () override
	{
		_bound = false;
		AbstractBinder::Ptr pBinder = getBinder();
		if (pBinder != nullptr) pBinder->reset();
	}

private:
	const T& _val;
	bool     _bound{false};
};



template <class T>
class CopyBinding final: public AbstractBinding
	/// Binding maps a value or multiple values (see Binding specializations for STL containers as
	/// well as type handlers) to database column(s). Values to be bound can be either mapped
	/// directly (by reference) or a copy can be created, depending on the value of the copy argument.
	/// To pass a reference to a variable, it is recommended to pass it to the intermediate
	/// utility function use(), which will create the proper binding. In cases when a reference
	/// is passed to binding, the storage it refers to must be valid at the statement execution time.
	/// To pass a copy of a variable, constant or string literal, use utility function bind().
	/// Variables can be passed as either copies or references (i.e. using either use() or bind()).
{
public:
	using ValType = T;
	using ValPtr = SharedPtr<ValType>;
	using Type = CopyBinding<ValType>;
	using Ptr = SharedPtr<Type>;

	explicit CopyBinding(T& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new T(val))
		/// Creates the Binding using the passed reference as bound value.
		/// If copy is true, a copy of the value referred to is created.
	{
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return 1;
	}

	[[nodiscard]] bool canBind() const override
	{
		return !_bound;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		TypeHandler<T>::bind(pos, *_pVal, getBinder(), getDirection());
		_bound = true;
	}

	void reset() override
	{
		_bound = false;
		AbstractBinder::Ptr pBinder = getBinder();
		if (pBinder != nullptr) pBinder->reset();
	}

private:
	ValPtr _pVal;
	bool   _bound{false};
};


template <>
class Binding<const char*> final: public AbstractBinding
	/// Binding const char* specialization wraps char pointer into string.
{
public:
	using ValType = const char*;
	using ValPtr = SharedPtr<ValType>;
	using Type = Binding<const char*>;
	using Ptr = SharedPtr<Type>;

	explicit Binding(const char* pVal,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(pVal != nullptr ? pVal : throw NullPointerException() )
		/// Creates the Binding by copying the passed string.
	{
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] bool canBind() const override
	{
		return !_bound;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		TypeHandler<std::string>::bind(pos, _val, getBinder(), getDirection());
		_bound = true;
	}

	void reset() override
	{
		_bound = false;
		AbstractBinder::Ptr pBinder = getBinder();
		if (pBinder != nullptr) pBinder->reset();
	}

private:
	std::string _val;
	bool        _bound{false};
};



template <>
class CopyBinding<const char*> final: public AbstractBinding
	/// Binding const char* specialization wraps char pointer into string.
{
public:
	using ValType = const char*;
	using ValPtr = SharedPtr<ValType>;
	using Type = CopyBinding<const char*>;
	using Ptr = SharedPtr<Type>;

	explicit CopyBinding(const char* pVal,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(pVal != nullptr ? pVal : throw NullPointerException() )
		/// Creates the Binding by copying the passed string.
	{
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] bool canBind() const override
	{
		return !_bound;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		TypeHandler<std::string>::bind(pos, _val, getBinder(), getDirection());
		_bound = true;
	}

	void reset() override
	{
		_bound = false;
		AbstractBinder::Ptr pBinder = getBinder();
		if (pBinder != nullptr) pBinder->reset();
	}

private:
	std::string _val;
	bool        _bound{false};
};


template <class T>
class Binding<std::vector<T>> final: public AbstractBinding
	/// Specialization for std::vector.
{
public:
	using ValType = std::vector<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::vector<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());

		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class T>
class CopyBinding<std::vector<T>> final: public AbstractBinding
	/// Specialization for std::vector.
{
public:

	using ValType = std::vector<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::vector<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::vector<T>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());

		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


template <>
class Binding<std::vector<bool>> final: public AbstractBinding
	/// Specialization for std::vector<bool>.
	/// This specialization is necessary due to the nature of std::vector<bool>.
	/// For details, see the standard library implementation of std::vector<bool>
	/// or
	/// S. Meyers: "Effective STL" (Copyright Addison-Wesley 2001),
	/// Item 18: "Avoid using vector<bool>."
	///
	/// The workaround employed here is using std::deque<bool> as an
	/// internal replacement container.
	///
	/// IMPORTANT:
	/// Only IN binding is supported.
{
public:
	using ValType = std::vector<bool>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = ValType::const_iterator;

	explicit Binding(const std::vector<bool>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_deq(_val.begin(), _val.end()),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN != direction)
			throw BindingException("Only IN direction is legal for std:vector<bool> binding.");

		if (numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<bool>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _deq.begin();
		_end   = _deq.end();
	}

private:
	const std::vector<bool>&         _val;
	std::deque<bool>                 _deq;
	std::deque<bool>::const_iterator _begin;
	std::deque<bool>::const_iterator _end;
};


template <>
class CopyBinding<std::vector<bool>> final: public AbstractBinding
	/// Specialization for std::vector<bool>.
	/// This specialization is necessary due to the nature of std::vector<bool>.
	/// For details, see the standard library implementation of std::vector<bool>
	/// or
	/// S. Meyers: "Effective STL" (Copyright Addison-Wesley 2001),
	/// Item 18: "Avoid using vector<bool>."
	///
	/// The workaround employed here is using std::deque<bool> as an
	/// internal replacement container.
	///
	/// IMPORTANT:
	/// Only IN binding is supported.
{
public:
	using ValType = std::vector<bool>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = ValType::const_iterator;

	explicit CopyBinding(const std::vector<bool>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_deq(val.begin(), val.end()),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN != direction)
			throw BindingException("Only IN direction is legal for std:vector<bool> binding.");

		if (numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");

		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return 1u;
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_deq.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<bool>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _deq.begin();
		_end   = _deq.end();
	}

private:
	std::deque<bool>                 _deq;
	std::deque<bool>::const_iterator _begin;
	std::deque<bool>::const_iterator _end;
};


template <class T>
class Binding<std::list<T>> final: public AbstractBinding
	/// Specialization for std::list.
{
public:
	using ValType = std::list<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::list<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _val.size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class T>
class CopyBinding<std::list<T>> final: public AbstractBinding
	/// Specialization for std::list.
{
public:
	using ValType = typename std::list<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(ValType& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::list<T>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


template <class T>
class Binding<std::deque<T>> final: public AbstractBinding
	/// Specialization for std::deque.
{
public:
	using ValType = std::deque<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::deque<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _val.size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class T>
class CopyBinding<std::deque<T>> final: public AbstractBinding
	/// Specialization for std::deque.
{
public:
	using ValType = std::deque<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::deque<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::deque<T>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


template <class T>
class Binding<std::set<T>> final: public AbstractBinding
	/// Specialization for std::set.
{
public:
	using ValType = std::set<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::set<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class T>
class CopyBinding<std::set<T>> final: public AbstractBinding
	/// Specialization for std::set.
{
public:
	using ValType = std::set<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::set<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::set<T>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


template <class T>
class Binding<std::multiset<T>> final: public AbstractBinding
	/// Specialization for std::multiset.
{
public:
	using ValType = std::multiset<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::multiset<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class T>
class CopyBinding<std::multiset<T>> final: public AbstractBinding
	/// Specialization for std::multiset.
{
public:
	using ValType = std::multiset<T>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::multiset<T>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::multiset<T>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<T>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<T>::bind(pos, *_begin, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr    _pVal;
	Iterator _begin;
	Iterator _end;
};


template <class K, class V>
class Binding<std::map<K, V>> final: public AbstractBinding
	/// Specialization for std::map.
{
public:
	using ValType = std::map<K, V>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::map<K, V>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<V>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<V>::bind(pos, _begin->second, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class K, class V>
class CopyBinding<std::map<K, V>> final: public AbstractBinding
	/// Specialization for std::map.
{
public:
	using ValType = std::map<K, V>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::map<K, V>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::map<K, V>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<V>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<V>::bind(pos, _begin->second, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


template <class K, class V>
class Binding<std::multimap<K, V>> final: public AbstractBinding
	/// Specialization for std::multimap.
{
public:
	using ValType = std::multimap<K, V>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<Binding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit Binding(std::multimap<K, V>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_val(val),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~Binding() override = default;
		/// Destroys the Binding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<V>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return static_cast<std::size_t>(_val.size());
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<V>::bind(pos, _begin->second, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _val.begin();
		_end   = _val.end();
	}

private:
	const ValType& _val;
	Iterator       _begin;
	Iterator       _end;
};


template <class K, class V>
class CopyBinding<std::multimap<K, V>> final: public AbstractBinding
	/// Specialization for std::multimap.
{
public:
	using ValType = std::multimap<K, V>;
	using ValPtr = SharedPtr<ValType>;
	using Ptr = SharedPtr<CopyBinding<ValType>>;
	using Iterator = typename ValType::const_iterator;

	explicit CopyBinding(std::multimap<K, V>& val,
		const std::string& name = "",
		Direction direction = PD_IN):
		AbstractBinding(name, direction),
		_pVal(new std::multimap<K, V>(val)),
		_begin(),
		_end()
		/// Creates the Binding.
	{
		if (PD_IN == direction && numOfRowsHandled() == 0)
			throw BindingException("It is illegal to bind to an empty data collection");
		reset();
	}

	~CopyBinding() override = default;
		/// Destroys the CopyBinding.

	[[nodiscard]] std::size_t numOfColumnsHandled() const override
	{
		return TypeHandler<V>::size();
	}

	[[nodiscard]] std::size_t numOfRowsHandled() const override
	{
		return _pVal->size();
	}

	[[nodiscard]] bool canBind() const override
	{
		return _begin != _end;
	}

	void bind(std::size_t pos) override
	{
		poco_assert_dbg(!getBinder().isNull());
		poco_assert_dbg(canBind());
		TypeHandler<V>::bind(pos, _begin->second, getBinder(), getDirection());
		++_begin;
	}

	void reset() override
	{
		_begin = _pVal->begin();
		_end   = _pVal->end();
	}

private:
	ValPtr   _pVal;
	Iterator _begin;
	Iterator _end;
};


namespace Keywords {


template <typename T>
	requires (!std::is_const_v<T>)
[[nodiscard]] inline AbstractBinding::Ptr use(T& t, const std::string& name = "")
	/// Convenience function for a more compact Binding creation.
	///
	/// t must not be const. For a const value, use bind(), which copies the value, or
	/// useRef() if the value is guaranteed to exist when the statement is executed,
	/// which can be much later.
{
	return new Binding<T>(t, name, AbstractBinding::PD_IN);
}


template <std::same_as<NullData> T>
[[nodiscard]] inline AbstractBinding::Ptr use(const T& t, const std::string& name = "")
	/// NullData overload. A template, so that a const value that converts to NullData,
	/// such as a Poco::Nullable, is rejected and not stored as null.
{
	return new Binding<NullData>(const_cast<NullData&>(t), name, AbstractBinding::PD_IN);
}


template <typename T>
[[nodiscard]] inline AbstractBinding::Ptr useRef(T& t, const std::string& name = "")
	/// Convenience function for a more compact Binding creation.
{
	return new Binding<T>(t, name, AbstractBinding::PD_IN);
}


template <typename T>
	requires (!std::is_const_v<T>)
[[nodiscard]] inline AbstractBinding::Ptr in(T& t, const std::string& name = "")
	/// Convenience function for a more compact Binding creation.
	/// t must not be const; see use().
{
	return use(t, name);
}


template <std::same_as<NullData> T>
[[nodiscard]] inline AbstractBinding::Ptr in(const T& t, const std::string& name = "")
	/// NullData overload; see use().
{
	return use(t, name);
}


template <typename T>
	requires (!std::is_const_v<T>)
[[nodiscard]] inline AbstractBinding::Ptr out(T& t)
	/// Convenience function for a more compact Binding creation.
	/// t must not be const: the statement writes to it.
{
	return new Binding<T>(t, "", AbstractBinding::PD_OUT);
}


template <typename T>
	requires (!std::is_const_v<T>)
[[nodiscard]] inline AbstractBinding::Ptr io(T& t)
	/// Convenience function for a more compact Binding creation.
	/// t must not be const: the statement writes to it.
{
	return new Binding<T>(t, "", AbstractBinding::PD_IN_OUT);
}


inline AbstractBindingVec& use(AbstractBindingVec& bv)
	/// Convenience dummy function (for syntax purposes only).
{
	return bv;
}


inline AbstractBindingVec& in(AbstractBindingVec& bv)
	/// Convenience dummy function (for syntax purposes only).
{
	return bv;
}


inline AbstractBindingVec& out(AbstractBindingVec& bv)
	/// Convenience dummy function (for syntax purposes only).
{
	return bv;
}


inline AbstractBindingVec& io(AbstractBindingVec& bv)
	/// Convenience dummy function (for syntax purposes only).
{
	return bv;
}


template <typename T>
[[nodiscard]] inline AbstractBinding::Ptr bind(T t, const std::string& name)
	/// Convenience function for a more compact Binding creation.
	/// This function differs from use() in its value copy semantics.
{
	return new CopyBinding<T>(t, name, AbstractBinding::PD_IN);
}


template <typename T>
[[nodiscard]] inline AbstractBinding::Ptr bind(T t)
	/// Convenience function for a more compact Binding creation.
	/// This function differs from use() in its value copy semantics.
{
	return Poco::Data::Keywords::bind(t, "");
}


} // namespace Keywords


} // namespace Poco::Data


#endif // Data_Binding_INCLUDED
