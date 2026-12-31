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


POCO_CHECK_MINMAX_MACROS


namespace Poco::Data {


class RecordSet;


class Data_API RowIterator
	/// RowIterator class.
	///
	/// If the RecordSet has a filter, the iterator visits only the
	/// rows that the filter allows, and offsets count only these rows.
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
		/// positioned at the first row, even if the filter of the
		/// recordset does not allow it; RecordSet::begin() skips such rows.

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
		/// Goes back by one position and returns current position.

	RowIterator operator -- (int) const;
		/// Goes back by one position and returns copy of the iterator with
		/// previous current position.

	RowIterator operator + (std::size_t diff) const;
		/// Returns a copy of the RowIterator advanced by diff positions.
		/// Throws RangeException if fewer than diff rows are left.

	RowIterator operator - (std::size_t diff) const;
		/// Returns a copy of the RowIterator moved back by diff positions.
		/// Throws RangeException if fewer than diff rows are before it.

	void swap(RowIterator& other) noexcept;
		/// Swaps the RowIterator with another one.

private:
	void increment() const;
		/// Moves the iterator to the next row that the filter allows,
		/// or to the end.
		/// Throws RangeException if the iterator is at the end.

	void decrement() const;
		/// Moves the iterator to the previous row that the filter allows.
		/// Throws RangeException, and does not move the iterator,
		/// if there is none.

	void setRecordSet(RecordSet* pRecordSet) noexcept;
		/// Associates this iterator with the given recordset;
		/// used when a RecordSet is swapped.

	RecordSet*          _pRecordSet;
	mutable std::size_t _position;
		// The position in the unfiltered result.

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


inline void swap(RowIterator& it1, RowIterator& it2) noexcept
	/// Swaps it1 with it2.
{
	it1.swap(it2);
}


} // namespace Poco::Data


#endif // Data_RowIterator_INCLUDED
