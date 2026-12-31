//
// RecordSet.cpp
//
// Library: Data
// Package: DataCore
// Module:  RecordSet
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/RecordSet.h"
#include "Poco/Data/Extraction.h"
#include "Poco/Data/RowFilter.h"
#include "Poco/Data/Date.h"
#include "Poco/Data/Time.h"
#include "Poco/Data/DataException.h"
#include "Poco/DateTime.h"
#include "Poco/UTFString.h"
#include <algorithm>
#include <memory>
#include <utility>


using namespace Poco::Data::Keywords;
using Poco::DateTime;
using Poco::UTF16String;


namespace Poco::Data {


namespace {


void checkEmptyRange(std::size_t offset, std::size_t length)
	/// Throws RangeException, as for a range that ends after the last row,
	/// if offset and length select rows of a RecordSet that has none.
{
	if (offset > 0 || (length > 0 && length != RowIterator::POSITION_END))
		throw RangeException("Invalid position argument.");
}


} // namespace


RecordSet::RecordSet(const Statement& rStatement,
	RowFormatter::Ptr pRowFormatter):
	Statement(rStatement),
	_pBegin(new RowIterator(this, 0 == rowsExtracted())),
	_pEnd(new RowIterator(this, true))
{
	if (pRowFormatter != nullptr) setRowFormatter(pRowFormatter);
}


RecordSet::RecordSet(Session& rSession,
	const std::string& query,
	RowFormatter::Ptr pRowFormatter):
	Statement((rSession << query, now)),
	_pBegin(new RowIterator(this, 0 == rowsExtracted())),
	_pEnd(new RowIterator(this, true))
{
	if (pRowFormatter != nullptr) setRowFormatter(pRowFormatter);
}


RecordSet::RecordSet(const RecordSet& other):
	Statement(other),
	_currentRow(other._currentRow),
	_filterRevision(other._filterRevision),
	_pBegin(new RowIterator(this, impl() == nullptr || 0 == rowsExtracted())),
	_pEnd(new RowIterator(this, true)),
	_rowMap(other._rowMap),
	_pFilter(other._pFilter),
	_totalRowCount(other._totalRowCount)
{
}


RecordSet::RecordSet(RecordSet&& other) noexcept:
	Statement(std::move(other)),
	_currentRow(other._currentRow),
	_filterRevision(other._filterRevision),
	_pBegin(new RowIterator(this, impl() == nullptr || 0 == rowsExtracted())),
	_pEnd(new RowIterator(this, true)),
	_rowMap(std::move(other._rowMap)),
	_pFilter(other._pFilter),
	_totalRowCount(other._totalRowCount)
{
	other._currentRow = 0;
	other._filterRevision = 0;
	delete other._pBegin;
	other._pBegin = nullptr;
	delete other._pEnd;
	other._pEnd = nullptr;
	other._rowMap.clear();
	other._pFilter.reset();
	other._totalRowCount = UNKNOWN_TOTAL_ROW_COUNT;
	if (_pFilter != nullptr && _pFilter->_pRecordSet == &other) _pFilter->setRecordSet(this);
}


RecordSet::~RecordSet()
{
	try
	{
		if (_pFilter != nullptr && _pFilter->_pRecordSet == this) _pFilter->setRecordSet(nullptr);
		delete _pBegin;
		delete _pEnd;
	}
	catch (...)
	{
		poco_unexpected();
	}
}


RecordSet& RecordSet::operator = (RecordSet&& other) noexcept
{
	if (this == &other) return *this;

	Statement::operator = (std::move(other));
	_currentRow = std::move(other._currentRow);
	other._currentRow = 0;
	_filterRevision = other._filterRevision;
	other._filterRevision = 0;
	delete _pBegin;
	_pBegin = new RowIterator(this, impl() == nullptr || 0 == rowsExtracted());
	delete other._pBegin;
	other._pBegin = nullptr;
	delete _pEnd;
	_pEnd = new RowIterator(this, true);
	delete other._pEnd;
	other._pEnd = nullptr;
	_rowMap = std::move(other._rowMap);
	other._rowMap.clear();
	if (_pFilter != nullptr && _pFilter != other._pFilter && _pFilter->_pRecordSet == this) _pFilter->setRecordSet(nullptr);
	_pFilter = std::move(other._pFilter);
	other._pFilter.reset();
	if (_pFilter != nullptr && _pFilter->_pRecordSet == &other) _pFilter->setRecordSet(this);
	_totalRowCount = std::move(other._totalRowCount);
	other._totalRowCount = UNKNOWN_TOTAL_ROW_COUNT;

	return *this;
}


void RecordSet::swap(RecordSet& other) noexcept
{
	if (this == &other) return;

	using std::swap;

	Statement::swap(other);
	swap(_currentRow, other._currentRow);
	swap(_filterRevision, other._filterRevision);

	// the iterators trade places with the state and point back at their new owner
	swap(_pBegin, other._pBegin);
	swap(_pEnd, other._pEnd);
	for (RowIterator* pIterator: {_pBegin, _pEnd})
	{
		if (pIterator != nullptr) pIterator->setRecordSet(this);
	}
	for (RowIterator* pIterator: {other._pBegin, other._pEnd})
	{
		if (pIterator != nullptr) pIterator->setRecordSet(&other);
	}

	_rowMap.swap(other._rowMap);
	_pFilter.swap(other._pFilter);
	RowFilter* pThisFilter = _pFilter.get();
	RowFilter* pOtherFilter = other._pFilter.get();
	const bool updateThisFilter = (pThisFilter != nullptr && pThisFilter->_pRecordSet == &other);
	const bool updateOtherFilter = (pOtherFilter != nullptr && pOtherFilter->_pRecordSet == this);
	if (updateThisFilter) pThisFilter->setRecordSet(this);
	if (updateOtherFilter) pOtherFilter->setRecordSet(&other);
	swap(_totalRowCount, other._totalRowCount);
}


void RecordSet::reset(const Statement& stmt)
{
	assignStatement(stmt, 0 == stmt.rowsExtracted());
}


void RecordSet::assignStatement(const Statement& stmt, bool empty)
{
	auto pBegin = std::make_unique<RowIterator>(this, empty);
	auto pEnd = std::make_unique<RowIterator>(this, true);
	Statement::operator = (stmt);

	delete _pBegin;
	_pBegin = pBegin.release();
	delete _pEnd;
	_pEnd = pEnd.release();
	_currentRow = 0;
	_totalRowCount = UNKNOWN_TOTAL_ROW_COUNT;

	_rowMap.clear();
}


template <class C>
const Column<C>& RecordSet::column(const std::string& name) const
	/// Returns the reference to the first Column with the specified name.
{
	if (isBulkExtraction())
	{
		using E = InternalBulkExtraction<C>;
		return columnImpl<C,E>(name);
	}
	else
	{
		using E = InternalExtraction<C>;
		return columnImpl<C,E>(name);
	}
}


template Data_API const Column<std::vector<bool>>& RecordSet::column<std::vector<bool>>(const std::string& name) const;
template Data_API const Column<std::vector<UInt8>>& RecordSet::column<std::vector<UInt8>>(const std::string& name) const;
template Data_API const Column<std::vector<Int16>>& RecordSet::column<std::vector<Int16>>(const std::string& name) const;
template Data_API const Column<std::vector<UInt16>>& RecordSet::column<std::vector<UInt16>>(const std::string& name) const;
template Data_API const Column<std::vector<Int32>>& RecordSet::column<std::vector<Int32>>(const std::string& name) const;
template Data_API const Column<std::vector<UInt32>>& RecordSet::column<std::vector<UInt32>>(const std::string& name) const;
template Data_API const Column<std::vector<Int64>>& RecordSet::column<std::vector<Int64>>(const std::string& name) const;
template Data_API const Column<std::vector<UInt64>>& RecordSet::column<std::vector<UInt64>>(const std::string& name) const;
template Data_API const Column<std::vector<float>>& RecordSet::column<std::vector<float>>(const std::string& name) const;
template Data_API const Column<std::vector<double>>& RecordSet::column<std::vector<double>>(const std::string& name) const;
template Data_API const Column<std::vector<std::string>>& RecordSet::column<std::vector<std::string>>(const std::string& name) const;
template Data_API const Column<std::vector<UTF16String>>& RecordSet::column<std::vector<UTF16String>>(const std::string& name) const;
template Data_API const Column<std::vector<BLOB>>& RecordSet::column<std::vector<BLOB>>(const std::string& name) const;
template Data_API const Column<std::vector<CLOB>>& RecordSet::column<std::vector<CLOB>>(const std::string& name) const;
template Data_API const Column<std::vector<Date>>& RecordSet::column<std::vector<Date>>(const std::string& name) const;
template Data_API const Column<std::vector<Time>>& RecordSet::column<std::vector<Time>>(const std::string& name) const;
template Data_API const Column<std::vector<DateTime>>& RecordSet::column<std::vector<DateTime>>(const std::string& name) const;
template Data_API const Column<std::vector<UUID>>& RecordSet::column<std::vector<UUID>>(const std::string& name) const;

template Data_API const Column<std::list<bool>>& RecordSet::column<std::list<bool>>(const std::string& name) const;
template Data_API const Column<std::list<UInt8>>& RecordSet::column<std::list<UInt8>>(const std::string& name) const;
template Data_API const Column<std::list<Int16>>& RecordSet::column<std::list<Int16>>(const std::string& name) const;
template Data_API const Column<std::list<UInt16>>& RecordSet::column<std::list<UInt16>>(const std::string& name) const;
template Data_API const Column<std::list<Int32>>& RecordSet::column<std::list<Int32>>(const std::string& name) const;
template Data_API const Column<std::list<UInt32>>& RecordSet::column<std::list<UInt32>>(const std::string& name) const;
template Data_API const Column<std::list<Int64>>& RecordSet::column<std::list<Int64>>(const std::string& name) const;
template Data_API const Column<std::list<UInt64>>& RecordSet::column<std::list<UInt64>>(const std::string& name) const;
template Data_API const Column<std::list<float>>& RecordSet::column<std::list<float>>(const std::string& name) const;
template Data_API const Column<std::list<double>>& RecordSet::column<std::list<double>>(const std::string& name) const;
template Data_API const Column<std::list<std::string>>& RecordSet::column<std::list<std::string>>(const std::string& name) const;
template Data_API const Column<std::list<UTF16String>>& RecordSet::column<std::list<UTF16String>>(const std::string& name) const;
template Data_API const Column<std::list<BLOB>>& RecordSet::column<std::list<BLOB>>(const std::string& name) const;
template Data_API const Column<std::list<CLOB>>& RecordSet::column<std::list<CLOB>>(const std::string& name) const;
template Data_API const Column<std::list<Date>>& RecordSet::column<std::list<Date>>(const std::string& name) const;
template Data_API const Column<std::list<Time>>& RecordSet::column<std::list<Time>>(const std::string& name) const;
template Data_API const Column<std::list<DateTime>>& RecordSet::column<std::list<DateTime>>(const std::string& name) const;
template Data_API const Column<std::list<UUID>>& RecordSet::column<std::list<UUID>>(const std::string& name) const;

template Data_API const Column<std::deque<bool>>& RecordSet::column<std::deque<bool>>(const std::string& name) const;
template Data_API const Column<std::deque<UInt8>>& RecordSet::column<std::deque<UInt8>>(const std::string& name) const;
template Data_API const Column<std::deque<Int16>>& RecordSet::column<std::deque<Int16>>(const std::string& name) const;
template Data_API const Column<std::deque<UInt16>>& RecordSet::column<std::deque<UInt16>>(const std::string& name) const;
template Data_API const Column<std::deque<Int32>>& RecordSet::column<std::deque<Int32>>(const std::string& name) const;
template Data_API const Column<std::deque<UInt32>>& RecordSet::column<std::deque<UInt32>>(const std::string& name) const;
template Data_API const Column<std::deque<Int64>>& RecordSet::column<std::deque<Int64>>(const std::string& name) const;
template Data_API const Column<std::deque<UInt64>>& RecordSet::column<std::deque<UInt64>>(const std::string& name) const;
template Data_API const Column<std::deque<float>>& RecordSet::column<std::deque<float>>(const std::string& name) const;
template Data_API const Column<std::deque<double>>& RecordSet::column<std::deque<double>>(const std::string& name) const;
template Data_API const Column<std::deque<std::string>>& RecordSet::column<std::deque<std::string>>(const std::string& name) const;
template Data_API const Column<std::deque<UTF16String>>& RecordSet::column<std::deque<UTF16String>>(const std::string& name) const;
template Data_API const Column<std::deque<BLOB>>& RecordSet::column<std::deque<BLOB>>(const std::string& name) const;
template Data_API const Column<std::deque<CLOB>>& RecordSet::column<std::deque<CLOB>>(const std::string& name) const;
template Data_API const Column<std::deque<Date>>& RecordSet::column<std::deque<Date>>(const std::string& name) const;
template Data_API const Column<std::deque<Time>>& RecordSet::column<std::deque<Time>>(const std::string& name) const;
template Data_API const Column<std::deque<DateTime>>& RecordSet::column<std::deque<DateTime>>(const std::string& name) const;
template Data_API const Column<std::deque<UUID>>& RecordSet::column<std::deque<UUID>>(const std::string& name) const;


template <class C>
const Column<C>& RecordSet::column(std::size_t pos) const
	/// Returns the reference to column at specified position.
{
	if (isBulkExtraction())
	{
		using E = InternalBulkExtraction<C>;
		return columnImpl<C,E>(pos);
	}
	else
	{
		using E = InternalExtraction<C>;
		return columnImpl<C,E>(pos);
	}
}


template Data_API const Column<std::vector<bool>>& RecordSet::column<std::vector<bool>>(std::size_t pos) const;
template Data_API const Column<std::vector<UInt8>>& RecordSet::column<std::vector<UInt8>>(std::size_t pos) const;
template Data_API const Column<std::vector<Int16>>& RecordSet::column<std::vector<Int16>>(std::size_t pos) const;
template Data_API const Column<std::vector<UInt16>>& RecordSet::column<std::vector<UInt16>>(std::size_t pos) const;
template Data_API const Column<std::vector<Int32>>& RecordSet::column<std::vector<Int32>>(std::size_t pos) const;
template Data_API const Column<std::vector<UInt32>>& RecordSet::column<std::vector<UInt32>>(std::size_t pos) const;
template Data_API const Column<std::vector<Int64>>& RecordSet::column<std::vector<Int64>>(std::size_t pos) const;
template Data_API const Column<std::vector<UInt64>>& RecordSet::column<std::vector<UInt64>>(std::size_t pos) const;
template Data_API const Column<std::vector<float>>& RecordSet::column<std::vector<float>>(std::size_t pos) const;
template Data_API const Column<std::vector<double>>& RecordSet::column<std::vector<double>>(std::size_t pos) const;
template Data_API const Column<std::vector<std::string>>& RecordSet::column<std::vector<std::string>>(std::size_t pos) const;
template Data_API const Column<std::vector<UTF16String>>& RecordSet::column<std::vector<UTF16String>>(std::size_t pos) const;
template Data_API const Column<std::vector<BLOB>>& RecordSet::column<std::vector<BLOB>>(std::size_t pos) const;
template Data_API const Column<std::vector<CLOB>>& RecordSet::column<std::vector<CLOB>>(std::size_t pos) const;
template Data_API const Column<std::vector<Date>>& RecordSet::column<std::vector<Date>>(std::size_t pos) const;
template Data_API const Column<std::vector<Time>>& RecordSet::column<std::vector<Time>>(std::size_t pos) const;
template Data_API const Column<std::vector<DateTime>>& RecordSet::column<std::vector<DateTime>>(std::size_t pos) const;
template Data_API const Column<std::vector<UUID>>& RecordSet::column<std::vector<UUID>>(std::size_t pos) const;

template Data_API const Column<std::list<bool>>& RecordSet::column<std::list<bool>>(std::size_t pos) const;
template Data_API const Column<std::list<UInt8>>& RecordSet::column<std::list<UInt8>>(std::size_t pos) const;
template Data_API const Column<std::list<Int16>>& RecordSet::column<std::list<Int16>>(std::size_t pos) const;
template Data_API const Column<std::list<UInt16>>& RecordSet::column<std::list<UInt16>>(std::size_t pos) const;
template Data_API const Column<std::list<Int32>>& RecordSet::column<std::list<Int32>>(std::size_t pos) const;
template Data_API const Column<std::list<UInt32>>& RecordSet::column<std::list<UInt32>>(std::size_t pos) const;
template Data_API const Column<std::list<Int64>>& RecordSet::column<std::list<Int64>>(std::size_t pos) const;
template Data_API const Column<std::list<UInt64>>& RecordSet::column<std::list<UInt64>>(std::size_t pos) const;
template Data_API const Column<std::list<float>>& RecordSet::column<std::list<float>>(std::size_t pos) const;
template Data_API const Column<std::list<double>>& RecordSet::column<std::list<double>>(std::size_t pos) const;
template Data_API const Column<std::list<std::string>>& RecordSet::column<std::list<std::string>>(std::size_t pos) const;
template Data_API const Column<std::list<UTF16String>>& RecordSet::column<std::list<UTF16String>>(std::size_t pos) const;
template Data_API const Column<std::list<BLOB>>& RecordSet::column<std::list<BLOB>>(std::size_t pos) const;
template Data_API const Column<std::list<CLOB>>& RecordSet::column<std::list<CLOB>>(std::size_t pos) const;
template Data_API const Column<std::list<Date>>& RecordSet::column<std::list<Date>>(std::size_t pos) const;
template Data_API const Column<std::list<Time>>& RecordSet::column<std::list<Time>>(std::size_t pos) const;
template Data_API const Column<std::list<DateTime>>& RecordSet::column<std::list<DateTime>>(std::size_t pos) const;
template Data_API const Column<std::list<UUID>>& RecordSet::column<std::list<UUID>>(std::size_t pos) const;

template Data_API const Column<std::deque<bool>>& RecordSet::column<std::deque<bool>>(std::size_t pos) const;
template Data_API const Column<std::deque<UInt8>>& RecordSet::column<std::deque<UInt8>>(std::size_t pos) const;
template Data_API const Column<std::deque<Int16>>& RecordSet::column<std::deque<Int16>>(std::size_t pos) const;
template Data_API const Column<std::deque<UInt16>>& RecordSet::column<std::deque<UInt16>>(std::size_t pos) const;
template Data_API const Column<std::deque<Int32>>& RecordSet::column<std::deque<Int32>>(std::size_t pos) const;
template Data_API const Column<std::deque<UInt32>>& RecordSet::column<std::deque<UInt32>>(std::size_t pos) const;
template Data_API const Column<std::deque<Int64>>& RecordSet::column<std::deque<Int64>>(std::size_t pos) const;
template Data_API const Column<std::deque<UInt64>>& RecordSet::column<std::deque<UInt64>>(std::size_t pos) const;
template Data_API const Column<std::deque<float>>& RecordSet::column<std::deque<float>>(std::size_t pos) const;
template Data_API const Column<std::deque<double>>& RecordSet::column<std::deque<double>>(std::size_t pos) const;
template Data_API const Column<std::deque<std::string>>& RecordSet::column<std::deque<std::string>>(std::size_t pos) const;
template Data_API const Column<std::deque<UTF16String>>& RecordSet::column<std::deque<UTF16String>>(std::size_t pos) const;
template Data_API const Column<std::deque<BLOB>>& RecordSet::column<std::deque<BLOB>>(std::size_t pos) const;
template Data_API const Column<std::deque<CLOB>>& RecordSet::column<std::deque<CLOB>>(std::size_t pos) const;
template Data_API const Column<std::deque<Date>>& RecordSet::column<std::deque<Date>>(std::size_t pos) const;
template Data_API const Column<std::deque<Time>>& RecordSet::column<std::deque<Time>>(std::size_t pos) const;
template Data_API const Column<std::deque<DateTime>>& RecordSet::column<std::deque<DateTime>>(std::size_t pos) const;
template Data_API const Column<std::deque<UUID>>& RecordSet::column<std::deque<UUID>>(std::size_t pos) const;


template <class T>
const T& RecordSet::value(std::size_t col, std::size_t row, bool useFilter) const
	/// Returns the reference to data value at [col, row] location.
{
	if (useFilter && isFiltered() && !isAllowed(row))
		throw InvalidAccessException("Row not allowed");

	switch (storage())
	{
		case STORAGE_VECTOR:
		{
			using C = typename std::vector<T>;
			return column<C>(col).value(row);
		}
		case STORAGE_LIST:
		{
			using C = typename std::list<T>;
			return column<C>(col).value(row);
		}
		case STORAGE_DEQUE:
		case STORAGE_UNKNOWN:
		{
			using C = typename std::deque<T>;
			return column<C>(col).value(row);
		}
		default:
			throw IllegalStateException("Invalid storage setting.");
	}
}


template Data_API const bool& RecordSet::value<bool>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UInt8& RecordSet::value<UInt8>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const Int16& RecordSet::value<Int16>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UInt16& RecordSet::value<UInt16>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const Int32& RecordSet::value<Int32>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UInt32& RecordSet::value<UInt32>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const Int64& RecordSet::value<Int64>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UInt64& RecordSet::value<UInt64>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const float& RecordSet::value<float>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const double& RecordSet::value<double>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const std::string& RecordSet::value<std::string>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UTF16String& RecordSet::value<UTF16String>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const BLOB& RecordSet::value<BLOB>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const CLOB& RecordSet::value<CLOB>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const Date& RecordSet::value<Date>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const Time& RecordSet::value<Time>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const DateTime& RecordSet::value<DateTime>(std::size_t col, std::size_t row, bool useFilter) const;
template Data_API const UUID& RecordSet::value<UUID>(std::size_t col, std::size_t row, bool useFilter) const;


template <class T>
const T& RecordSet::value(const std::string& name, std::size_t row, bool useFilter) const
	/// Returns the reference to data value at named column, row location.
{
	if (useFilter && isFiltered() && !isAllowed(row))
		throw InvalidAccessException("Row not allowed");

	switch (storage())
	{
		case STORAGE_VECTOR:
		{
			using C = typename std::vector<T>;
			return column<C>(name).value(row);
		}
		case STORAGE_LIST:
		{
			using C = typename std::list<T>;
			return column<C>(name).value(row);
		}
		case STORAGE_DEQUE:
		case STORAGE_UNKNOWN:
		{
			using C = typename std::deque<T>;
			return column<C>(name).value(row);
		}
		default:
			throw IllegalStateException("Invalid storage setting.");
	}
}


template Data_API const bool& RecordSet::value<bool>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UInt8& RecordSet::value<UInt8>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const Int16& RecordSet::value<Int16>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UInt16& RecordSet::value<UInt16>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const Int32& RecordSet::value<Int32>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UInt32& RecordSet::value<UInt32>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const Int64& RecordSet::value<Int64>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UInt64& RecordSet::value<UInt64>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const float& RecordSet::value<float>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const double& RecordSet::value<double>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const std::string& RecordSet::value<std::string>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UTF16String& RecordSet::value<UTF16String>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const BLOB& RecordSet::value<BLOB>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const CLOB& RecordSet::value<CLOB>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const Date& RecordSet::value<Date>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const Time& RecordSet::value<Time>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const DateTime& RecordSet::value<DateTime>(const std::string& name, std::size_t row, bool useFilter) const;
template Data_API const UUID& RecordSet::value<UUID>(const std::string& name, std::size_t row, bool useFilter) const;


Poco::Dynamic::Var RecordSet::value(std::size_t col, std::size_t row, bool useFilter) const
{
	if (useFilter && isFiltered() && !isAllowed(row))
		throw InvalidAccessException("Row not allowed");

	if (isNull(col, row)) return Poco::Dynamic::Var();

	switch (columnType(col))
	{
	case MetaColumn::FDT_BOOL:      return value<bool>(col, row, useFilter);
	case MetaColumn::FDT_INT8:      return value<Int8>(col, row, useFilter);
	case MetaColumn::FDT_UINT8:     return value<UInt8>(col, row, useFilter);
	case MetaColumn::FDT_INT16:     return value<Int16>(col, row, useFilter);
	case MetaColumn::FDT_UINT16:    return value<UInt16>(col, row, useFilter);
	case MetaColumn::FDT_INT32:	    return value<Int32>(col, row, useFilter);
	case MetaColumn::FDT_UINT32:    return value<UInt32>(col, row, useFilter);
	case MetaColumn::FDT_INT64:     return value<Int64>(col, row, useFilter);
	case MetaColumn::FDT_UINT64:    return value<UInt64>(col, row, useFilter);
	case MetaColumn::FDT_FLOAT:     return value<float>(col, row, useFilter);
	case MetaColumn::FDT_DOUBLE:    return value<double>(col, row, useFilter);
	case MetaColumn::FDT_STRING:    return value<std::string>(col, row, useFilter);
	case MetaColumn::FDT_WSTRING:   return value<UTF16String>(col, row, useFilter);
	case MetaColumn::FDT_BLOB:      return value<BLOB>(col, row, useFilter);
	case MetaColumn::FDT_CLOB:      return value<CLOB>(col, row, useFilter);
	case MetaColumn::FDT_DATE:      return value<Date>(col, row, useFilter);
	case MetaColumn::FDT_TIME:      return value<Time>(col, row, useFilter);
	case MetaColumn::FDT_TIMESTAMP: return value<DateTime>(col, row, useFilter);
	case MetaColumn::FDT_UUID:      return value<UUID>(col, row, useFilter);
	case MetaColumn::FDT_JSON:      return value<std::string>(col, row, useFilter);
	default:
		throw UnknownTypeException("Data type not supported.");
	}
}


Poco::Dynamic::Var RecordSet::value(const std::string& name, std::size_t row, bool useFilter) const
{
	if (useFilter && isFiltered() && !isAllowed(row))
		throw InvalidAccessException("Row not allowed");

	if (isNull(metaColumn(name).position(), row)) return Poco::Dynamic::Var();

	switch (columnType(name))
	{
	case MetaColumn::FDT_BOOL:      return value<bool>(name, row, useFilter);
	case MetaColumn::FDT_INT8:      return value<Int8>(name, row, useFilter);
	case MetaColumn::FDT_UINT8:     return value<UInt8>(name, row, useFilter);
	case MetaColumn::FDT_INT16:     return value<Int16>(name, row, useFilter);
	case MetaColumn::FDT_UINT16:    return value<UInt16>(name, row, useFilter);
	case MetaColumn::FDT_INT32:	    return value<Int32>(name, row, useFilter);
	case MetaColumn::FDT_UINT32:    return value<UInt32>(name, row, useFilter);
	case MetaColumn::FDT_INT64:     return value<Int64>(name, row, useFilter);
	case MetaColumn::FDT_UINT64:    return value<UInt64>(name, row, useFilter);
	case MetaColumn::FDT_FLOAT:     return value<float>(name, row, useFilter);
	case MetaColumn::FDT_DOUBLE:    return value<double>(name, row, useFilter);
	case MetaColumn::FDT_STRING:    return value<std::string>(name, row, useFilter);
	case MetaColumn::FDT_WSTRING:   return value<UTF16String>(name, row, useFilter);
	case MetaColumn::FDT_BLOB:      return value<BLOB>(name, row, useFilter);
	case MetaColumn::FDT_CLOB:      return value<CLOB>(name, row, useFilter);
	case MetaColumn::FDT_DATE:      return value<Date>(name, row, useFilter);
	case MetaColumn::FDT_TIME:      return value<Time>(name, row, useFilter);
	case MetaColumn::FDT_TIMESTAMP: return value<DateTime>(name, row, useFilter);
	case MetaColumn::FDT_UUID:      return value<UUID>(name, row, useFilter);
	default:
		throw UnknownTypeException("Data type not supported.");
	}
}


Row& RecordSet::row(std::size_t pos)
{
	if (impl() == nullptr || extractions().size() == 0 || pos >= rowsExtracted())
		throw RangeException("Invalid recordset row requested.");
	if (!isAllowed(pos))
		throw InvalidAccessException("Row not allowed");

	RowMap::const_iterator it = _rowMap.find(pos);
	Row* pRow = nullptr;
	std::size_t columns = columnCount();
	if (it == _rowMap.end())
	{
		if (_rowMap.size())
		{
			//reuse first row column names and sorting fields to save some memory
			pRow = new Row(_rowMap.begin()->second->names(),
				_rowMap.begin()->second->getSortMap(),
				getRowFormatter());

			for (std::size_t col = 0; col < columns; ++col)
				pRow->set(col, value(col, pos, false));
		}
		else
		{
			pRow = new Row;
			pRow->setFormatter(getRowFormatter());
			for (std::size_t col = 0; col < columns; ++col)
				pRow->append(metaColumn(static_cast<UInt32>(col)).name(), value(col, pos, false));
		}

		_rowMap.insert(RowMap::value_type(pos, pRow));
	}
	else
	{
		pRow = it->second.get();
		poco_check_ptr (pRow);
	}

	return *pRow;
}


std::size_t RecordSet::rowCount() const
{
	if (impl() == nullptr || extractions().size() == 0) return 0;

	const std::size_t rc = rowsExtracted();
	if (!isFiltered()) return rc;

	std::size_t counter = 0;
	for (std::size_t row = 0; row < rc; ++row)
	{
		if (isAllowed(row)) ++counter;
	}

	return counter;
}


std::size_t RecordSet::affectedRowCount() const
{
	return Statement::affectedRowCount();
}


bool RecordSet::isAllowed(std::size_t row) const
{
	if (!isFiltered()) return true;
	return _pFilter->isAllowed(row, *this);
}


std::size_t RecordSet::findAllowed(std::size_t row) const
{
	const std::size_t rows = rowsExtracted();
	for (; row < rows; ++row)
	{
		if (isAllowed(row)) return row;
	}
	return RowIterator::POSITION_END;
}


RecordSet::ConstIterator RecordSet::begin() const
{
	poco_check_ptr (_pBegin);
	RowIterator it(*_pBegin);
	if (RowIterator::POSITION_END != it._position) it._position = findAllowed(it._position);
	return it;
}


RecordSet::Iterator RecordSet::begin()
{
	return std::as_const(*this).begin();
}


Poco::UInt64 RecordSet::filterRevision() const
{
	return _pFilter != nullptr ? _pFilter->_revision : 0;
}


std::size_t RecordSet::currentRow() const
{
	if (_filterRevision == filterRevision()) return _currentRow;
	const std::size_t row = findAllowed(0);
	return RowIterator::POSITION_END != row ? row : _currentRow;
}


void RecordSet::setCurrentRow(std::size_t row)
{
	_currentRow = row;
	_filterRevision = filterRevision();
}


bool RecordSet::moveFirst()
{
	const std::size_t row = findAllowed(0);
	const bool isFound = RowIterator::POSITION_END != row;
	setCurrentRow(isFound ? row : _currentRow);
	return isFound;
}


bool RecordSet::moveNext()
{
	std::size_t row = currentRow();
	do
	{
		if (row + 1 >= rowsExtracted()) return false;
		++row;
	} while (!isAllowed(row));

	setCurrentRow(row);
	return true;
}


bool RecordSet::movePrevious()
{
	// The current row can be behind the last one after a bulk extraction of fewer rows.
	std::size_t row = std::min(currentRow(), rowsExtracted());
	do
	{
		if (0 == row) return false;
		--row;
	} while (!isAllowed(row));

	setCurrentRow(row);
	return true;
}


bool RecordSet::moveLast()
{
	std::size_t row = rowsExtracted();
	do
	{
		if (0 == row) return false;
		--row;
	} while (!isAllowed(row));

	setCurrentRow(row);
	return true;
}


void RecordSet::setRowFormatter(RowFormatter::Ptr pRowFormatter)
{
	pRowFormatter->setTotalRowCount(static_cast<int>(getTotalRowCount()));
	Statement::setRowFormatter(pRowFormatter);
	for (auto& entry: _rowMap)
	{
		// A copy of this recordset can have the same row, and keeps its formatter.
		if (entry.second.use_count() > 1) entry.second = std::make_shared<Row>(*entry.second);
		entry.second->setFormatter(getRowFormatter());
	}
}


std::ostream& RecordSet::copyNames(std::ostream& os) const
{
	std::string names;
	if (hasNoRows())
		names = formatter()->formatNames(columnNames(), names);
	else
		names = begin()->namesToString();
	if (!names.empty()) os << names;
	return os;
}


void RecordSet::formatNames() const
{
	if (hasNoRows())
		formatter()->formatNames(columnNames());
	else
		begin()->formatNames();
}


std::ostream& RecordSet::copyValues(std::ostream& os, std::size_t offset, std::size_t length) const
{
	if (hasNoRows())
	{
		checkEmptyRange(offset, length);
		return os;
	}
	RowIterator it = begin() + offset;
	RowIterator end = (RowIterator::POSITION_END != length) ? it + length : *_pEnd;
	std::copy(it, end, std::ostream_iterator<Row>(os));
	return os;
}


void RecordSet::formatValues(std::size_t offset, std::size_t length) const
{
	if (hasNoRows())
	{
		checkEmptyRange(offset, length);
		return;
	}
	RowIterator it = begin() + offset;
	RowIterator end = (RowIterator::POSITION_END != length) ? it + length : *_pEnd;
	for (; it != end; ++it) it->formatValues();
}


std::ostream& RecordSet::copy(std::ostream& os, std::size_t offset, std::size_t length) const
{
	RowFormatter& rf = hasNoRows() ? *formatter() : const_cast<RowFormatter&>(begin()->getFormatter());
	rf.setTotalRowCount(static_cast<int>(getTotalRowCount()));
	if (RowFormatter::FORMAT_PROGRESSIVE == rf.getMode())
	{
		os << rf.prefix();
		copyNames(os);
		copyValues(os, offset, length);
		os << rf.postfix();
	}
	else
	{
		formatNames();
		formatValues(offset, length);
		os << rf.toString();
	}

	return os;
}


bool RecordSet::hasNoRows() const
{
	poco_check_ptr (_pBegin);
	poco_check_ptr (_pEnd);
	if (impl() == nullptr || columnCount() == 0) return false;
	// Not by comparing _pBegin and _pEnd: they are out of date after another execution.
	return RowIterator::POSITION_END == findAllowed(0);
}


RowFormatter::Ptr RecordSet::formatter() const
{
	return getRowFormatter();
}


RowFormatter::NameVecPtr RecordSet::columnNames() const
{
	RowFormatter::NameVecPtr pNames = new RowFormatter::NameVec;
	// Not columnCount(): an extraction into a tuple handles several columns.
	std::size_t columns = 0;
	for (const auto& pExtraction: extractions()) columns += pExtraction->numOfColumnsHandled();
	pNames->reserve(columns);
	for (std::size_t col = 0; col < columns; ++col) pNames->push_back(columnName(col));
	return pNames;
}


void RecordSet::filter(const Poco::AutoPtr<RowFilter>& pFilter)
{
	if (_pFilter != nullptr && _pFilter != pFilter && _pFilter->_pRecordSet == this)
		_pFilter->setRecordSet(nullptr);
	_pFilter = pFilter;
	_filterRevision = filterRevision();
}


bool RecordSet::isFiltered() const
{
	return _pFilter != nullptr && !_pFilter->isEmpty();
}


void RecordSet::setTotalRowCount(const std::string& sql)
{
	session() << sql, into(_totalRowCount), now;
}


} // namespace Poco::Data
