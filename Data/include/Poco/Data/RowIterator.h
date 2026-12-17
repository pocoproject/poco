//
// RowIterator.h
//
// Library: Data
// Package: DataCore
// Module:  RowIterator
//
// Definition of the RowIterator class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_RowIterator_INCLUDED
#define Data_RowIterator_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Row.h"
#include "Poco/Dynamic/Var.h"
#include <iterator>
#include <algorithm>
#include <limits>
#include <utility>


POCO_CHECK_MINMAX_MACROS


namespace Poco::Data {


class RecordSet;


class Data_API RowIterator
	/// RowIterator class.
{
public:
	using iterator_category = std::bidirectional_iterator_tag;
	using value_type = Row;
	using difference_type = std::ptrdiff_t;
	using pointer = Row*;
	using reference = Row&;

	static constexpr std::size_t POSITION_END = std::numeric_limits<std::size_t>::max();
		/// End position indicator.

	RowIterator(RecordSet* pRecordSet, bool positionEnd);
		/// Creates the RowIterator and positions it at the end of
		/// the recordset if positionEnd is true. Otherwise, it is
		/// positioned at the beginning.

	RowIterator(const RowIterator& other);
		/// Creates a copy of other RowIterator.

	RowIterator(RowIterator&& other) noexcept;
		/// Move constructor.

	~RowIterator();
		/// Destroys the RowIterator.

	RowIterator& operator = (const RowIterator& other);
		/// Assigns the other RowIterator.

	RowIterator& operator = (RowIterator&& other) noexcept;
		/// Move assignment.

	[[nodiscard]] bool operator == (const RowIterator& other) const;
		/// Equality operator.

	[[nodiscard]] bool operator != (const RowIterator& other) const;
		/// Inequality operator.

	Row& operator * () const;
		/// Returns reference to the current row.

	Row* operator -> () const;
		/// Returns pointer to the current row.

	const RowIterator& operator ++ () const;
		/// Advances by one position and returns current position.

	RowIterator operator ++ (int) const;
		/// Advances by one position and returns copy of the iterator with
		/// previous current position.

	const RowIterator& operator -- () const;
		/// Goes back by one position and returns copy of the iterator with
		/// previous current position.

	RowIterator operator -- (int) const;
		/// Goes back by one position and returns previous current position.

	RowIterator operator + (std::size_t diff) const;
		/// Returns a copy the RowIterator advanced by diff positions.

	RowIterator operator - (std::size_t diff) const;
		/// Returns a copy the RowIterator backed by diff positions.
		/// Throws RangeException if diff is larger than current position.

	void swap(RowIterator& other) noexcept;
		/// Swaps the RowIterator with another one.

private:
	RowIterator();

	void increment() const;
		/// Increments the iterator position by one.
		/// Throws RangeException if position is out of range.

	void decrement() const;
		/// Decrements the iterator position by one.
		/// Throws RangeException if position is out of range.

	void setPosition(std::size_t pos) const;
		/// Sets the iterator position.
		/// Throws RangeException if position is out of range.

	void setRecordSet(RecordSet* pRecordSet) noexcept;
		/// Associates this iterator with the given recordset;
		/// used when swapping with a moved-from RecordSet.

	void swapPosition(RowIterator& other) noexcept;
		/// Exchanges only the iterator position with other, keeping
		/// each iterator associated with its own RecordSet.

	RecordSet*          _pRecordSet;
	mutable std::size_t _position;

	friend class RecordSet;
};


///
/// inlines
///


inline bool RowIterator::operator == (const RowIterator& other) const
{
	return _pRecordSet == other._pRecordSet && _position == other._position;
}


inline bool RowIterator::operator != (const RowIterator& other) const
{
	return _pRecordSet != other._pRecordSet || _position != other._position;
}


inline void RowIterator::setRecordSet(RecordSet* pRecordSet) noexcept
{
	_pRecordSet = pRecordSet;
}


inline void RowIterator::swapPosition(RowIterator& other) noexcept
{
	std::swap(_position, other._position);
}


inline void swap(RowIterator& it1, RowIterator& it2) noexcept
	/// Swaps it1 with it2.
{
	it1.swap(it2);
}


} // namespace Poco::Data


#endif // Data_RowIterator_INCLUDED
