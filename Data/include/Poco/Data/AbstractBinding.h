//
// AbstractBinding.h
//
// Library: Data
// Package: DataCore
// Module:  AbstractBinding
//
// Definition of the AbstractBinding class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_AbstractBinding_INCLUDED
#define Data_AbstractBinding_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/AbstractBinder.h"
#include "Poco/Any.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <vector>
#include <list>
#include <deque>
#include <cstddef>


namespace Poco::Data {


class Data_API AbstractBinding
	/// AbstractBinding connects a value with a placeholder via an AbstractBinder interface.
{
public:
	using Ptr = SharedPtr<AbstractBinding>;
	using BinderPtr = AbstractBinder::Ptr;

	enum class Direction
	{
		PD_IN = static_cast<int>(AbstractBinder::PD_IN),
		PD_OUT = static_cast<int>(AbstractBinder::PD_OUT),
		PD_IN_OUT = static_cast<int>(AbstractBinder::PD_IN_OUT)
	};

	using enum Direction;

	explicit AbstractBinding(const std::string& name = "", Direction direction = PD_IN, Poco::UInt32 bulkSize = 0);
		/// Creates the AbstractBinding.

	virtual ~AbstractBinding();
		/// Destroys the AbstractBinding.

	void setBinder(BinderPtr pBinder);
		/// Sets the object used for binding; object does NOT take ownership of the pointer.

	[[nodiscard]] BinderPtr getBinder() const;
		/// Returns the AbstractBinder used for binding data.

	[[nodiscard]] virtual std::size_t numOfColumnsHandled() const = 0;
		/// Returns the number of columns that the binding handles.
		///
		/// The trivial case will be one single column but when
		/// complex types are used this value can be larger than one.

	[[nodiscard]] virtual std::size_t numOfRowsHandled() const = 0;
		/// Returns the number of rows that the binding handles.
		///
		/// The trivial case will be one single row but
		/// for collection data types it can be larger.

	[[nodiscard]] virtual bool canBind() const = 0;
		/// Returns true if we have enough data to bind

	virtual void bind(std::size_t pos) = 0;
		/// Binds a value to the given column position

	virtual void reset() = 0;
		/// Allows a binding to be reused.

	[[nodiscard]] AbstractBinder::Direction getDirection() const;
		/// Returns the binding direction.

	[[nodiscard]] const std::string& name() const;
		/// Returns the name for this binding.

	[[nodiscard]] bool isBulk() const;
		/// Returns true if extraction is bulk.

	[[nodiscard]] Poco::UInt32 bulkSize() const;
		/// Returns the size of the bulk binding.

private:
	BinderPtr    _pBinder;
	std::string  _name;
	Direction    _direction;
	Poco::UInt32 _bulkSize;
};


using AbstractBindingVec = std::vector<AbstractBinding::Ptr>;
using AbstractBindingDeq = std::deque<AbstractBinding::Ptr>;
using AbstractBindingLst = std::list<AbstractBinding::Ptr>;


//
// inlines
//
inline AbstractBinder::Ptr AbstractBinding::getBinder() const
{
	return _pBinder;
}


inline const std::string& AbstractBinding::name() const
{
	return _name;
}


inline AbstractBinder::Direction AbstractBinding::getDirection() const
{
	return static_cast<AbstractBinder::Direction>(_direction);
}


inline bool AbstractBinding::isBulk() const
{
	return _bulkSize > 0;
}


inline Poco::UInt32 AbstractBinding::bulkSize() const
{
	return _bulkSize;
}


} // namespace Poco::Data


#endif // Data_AbstractBinding_INCLUDED
