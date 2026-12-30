//
// RowIterator.cpp
//
// Library: Data
// Package: DataCore
// Module:  RowIterator
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/RowIterator.h"
#include "Poco/Data/RecordSet.h"


namespace Poco::Data {


RowIterator::RowIterator(RecordSet* pRecordSet, bool positionEnd):
	_pRecordSet(pRecordSet),
	_position(positionEnd ? POSITION_END : 0)
{
}


RowIterator::RowIterator(const RowIterator& other) = default;


RowIterator::RowIterator(RowIterator&& other) noexcept:
	_pRecordSet(other._pRecordSet),
	_position(other._position)
{
	other._pRecordSet = nullptr;
	other._position = POSITION_END;
}

RowIterator::~RowIterator() = default;


RowIterator& RowIterator::operator = (const RowIterator& other)
{
	RowIterator tmp(other);
	swap(tmp);
	return *this;
}


RowIterator& RowIterator::operator = (RowIterator&& other) noexcept
{
	_pRecordSet = std::move(other._pRecordSet);
	_position = std::move(other._position);
	return *this;
}


void RowIterator::swap(RowIterator& other) noexcept
{
	using std::swap;

	swap(_pRecordSet, other._pRecordSet);
	swap(_position, other._position);
}


void RowIterator::increment() const
{
	if (POSITION_END == _position)
		throw RangeException("End of iterator reached.");

	_position = _pRecordSet->findAllowed(_position + 1);
}


void RowIterator::decrement() const
{
	std::size_t pos = POSITION_END == _position ? _pRecordSet->extractedRowCount() : _position;
	do
	{
		if (0 == pos) throw RangeException("Beginning of iterator reached.");
		--pos;
	} while (!_pRecordSet->isAllowed(pos));

	_position = pos;
}


Row& RowIterator::operator * () const
{
	if (POSITION_END == _position)
		throw InvalidAccessException("End of iterator reached.");

	return _pRecordSet->row(_position);
}


Row* RowIterator::operator -> () const
{
	if (POSITION_END == _position)
		throw InvalidAccessException("End of iterator reached.");

	return &_pRecordSet->row(_position);
}


const RowIterator& RowIterator::operator ++ () const
{
	increment();
	return *this;
}


RowIterator RowIterator::operator ++ ([[maybe_unused]] int n) const
{
	RowIterator old(*this);
	increment();
	return old;
}


const RowIterator& RowIterator::operator -- () const
{
	decrement();
	return *this;
}


RowIterator RowIterator::operator -- ([[maybe_unused]] int n) const
{
	RowIterator old(*this);
	decrement();
	return old;
}


RowIterator RowIterator::operator + (std::size_t diff) const
{
	RowIterator ri(*this);
	if (0 == diff) return ri;

	if (_pRecordSet->isFiltered())
	{
		for (; diff > 0; --diff) ri.increment();
		return ri;
	}

	const std::size_t rows = _pRecordSet->extractedRowCount();
	if (_position > rows || diff > rows - _position) throw RangeException("Invalid position argument.");
	ri._position = diff < rows - _position ? _position + diff : POSITION_END;
	return ri;
}


RowIterator RowIterator::operator - (std::size_t diff) const
{
	RowIterator ri(*this);
	if (0 == diff) return ri;

	if (_pRecordSet->isFiltered())
	{
		for (; diff > 0; --diff) ri.decrement();
		return ri;
	}

	const std::size_t pos = POSITION_END == _position ? _pRecordSet->extractedRowCount() : _position;
	if (diff > pos) throw RangeException("Invalid position argument.");
	ri._position = pos - diff;
	return ri;
}


} // namespace Poco::Data
