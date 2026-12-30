//
// Preparator.cpp
//
// Library: Data/ODBC
// Package: ODBC
// Module:  Preparator
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/ODBC/Preparator.h"
#include "Poco/Data/ODBC/ODBCMetaColumn.h"
#include "Poco/Exception.h"
#include <limits>


using Poco::InvalidArgumentException;


namespace Poco::Data::ODBC {


Preparator::Preparator(const StatementHandle& rStmt,
	const std::string& statement,
	std::size_t maxFieldSize,
	DataExtraction dataExtraction):
	_rStmt(rStmt),
	_maxFieldSize(maxFieldSize),
	_dataExtraction(dataExtraction)
{
	SQLCHAR* pStr = const_cast<SQLCHAR*>(reinterpret_cast<const SQLCHAR*>(statement.c_str()));
	if (Utility::isError(Poco::Data::ODBC::SQLPrepare(_rStmt.handle(), pStr, static_cast<SQLINTEGER>(statement.length()))))
		throw StatementException(_rStmt.handle(), "ODBC::Preparator():SQLPrepare()");
}


Preparator::Preparator(const Preparator& other):
	AbstractPreparator(other),
	_rStmt(other._rStmt),
	_maxFieldSize(other._maxFieldSize),
	_dataExtraction(other._dataExtraction)
{
	resize();
}


Preparator::~Preparator()
{
	try
	{
		freeMemory();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void Preparator::freeMemory() const
{
	bool unknownType = false;
	for (const auto& [pos, type]: _varLengthArrays)
	{
		switch (type)
		{
			case DT_BOOL:
				deleteCachedArray<bool>(pos);
				break;

			case DT_CHAR:
				deleteCachedArray<char>(pos);
				break;

			case DT_WCHAR:
				deleteCachedArray<UTF16String::value_type>(pos);
				break;

			case DT_UCHAR:
				deleteCachedArray<unsigned char>(pos);
				break;

			case DT_CHAR_ARRAY:
			{
				char** pc = AnyCast<char*>(&_values[pos]);
				if (pc != nullptr) std::free(*pc);
				break;
			}

			case DT_WCHAR_ARRAY:
			{
				UTF16String::value_type** pc = AnyCast<UTF16String::value_type*>(&_values[pos]);
				if (pc != nullptr) std::free(*pc);
				break;
			}

			case DT_UCHAR_ARRAY:
			{
				unsigned char** pc = AnyCast<unsigned char*>(&_values[pos]);
				if (pc != nullptr) std::free(*pc);
				break;
			}

			case DT_BOOL_ARRAY:
			{
				bool** pb = AnyCast<bool*>(&_values[pos]);
				if (pb != nullptr) std::free(*pb);
				break;
			}

			default:
				// free the remaining arrays before reporting it
				unknownType = true;
				break;
		}
	}

	if (unknownType)
		throw InvalidArgumentException("Unknown data type.");
}


std::size_t Preparator::columns() const
{
	if (_values.empty()) resize();
	return _values.size();
}


void Preparator::resize() const
{
	// once the connection of the statement is closed, SQLDisconnect has freed the handle
	SQLSMALLINT nCol = 0;
	if (_rStmt.isValid() && !Utility::isError(SQLNumResultCols(_rStmt.handle(), &nCol)) && 0 != nCol)
	{
		_values.resize(nCol, 0);
		_lengths.resize(nCol, 0);
		_lenLengths.resize(nCol);
		_bufferSizes.resize(nCol, 0);
		_boundTypes.resize(nCol, MetaColumn::FDT_UNKNOWN);
		if(_varLengthArrays.size())
		{
			freeMemory();
			_varLengthArrays.clear();
		}
	}
}


std::size_t Preparator::maxDataSize(std::size_t pos) const
{
	poco_assert_dbg (pos < _values.size());

	std::size_t sz = 0;
	std::size_t maxsz = getMaxFieldSize();

	try
	{
		ODBCMetaColumn mc(_rStmt, pos);
		sz = mc.length();

		// The size of a character column is a number of characters. A character takes
		// up to 4 bytes in UTF-8 and up to 2 code units in UTF-16; one element more
		// holds the terminating zero, also in bulk rows.
		constexpr std::size_t MAX_CHAR_SIZE = 4;
		MetaColumn::ColumnDataType type = mc.type();
		if (sz && ((ODBCMetaColumn::FDT_WSTRING == type) || (ODBCMetaColumn::FDT_STRING == type)))
			sz = (sz < maxsz / MAX_CHAR_SIZE) ? sz * MAX_CHAR_SIZE + 1 : maxsz;
	}
	catch (StatementException&) { }

	// Note: some ODBC drivers (notably IBM Informix) report 0 or
	// unreliable column sizes for string columns. When this happens,
	// the buffer defaults to maxFieldSize (ODBC_MAX_FIELD_SIZE, 1024
	// bytes). This is sufficient for most columns, but string data
	// exceeding maxFieldSize will be truncated in bound extraction
	// mode, causing a DataException.
	//
	// Users working with drivers that misreport column sizes and
	// have string columns larger than 1024 bytes should increase
	// maxFieldSize via the session property:
	//   session.setProperty("maxFieldSize", Poco::Any(8192));
	if (!sz || sz > maxsz) sz = maxsz;

	return sz;
}


std::size_t Preparator::actualDataSize(std::size_t col, std::size_t row) const
{
	SQLLEN size = (POCO_DATA_INVALID_ROW == row) ? _lengths.at(col) :
		_lenLengths.at(col).at(row);

	// workaround for drivers returning negative length;
	// SQL_NULL_DATA and SQL_NO_TOTAL are not lengths and are returned unchanged.
	// The most negative value has no positive counterpart and is an unknown length.
	if (std::numeric_limits<SQLLEN>::min() == size) size = SQL_NO_TOTAL;
	else if (size < 0 && SQL_NULL_DATA != size && SQL_NO_TOTAL != size) size *= -1;

	return size;
}


void Preparator::prepareBoolArray(std::size_t pos, SQLSMALLINT valueType, std::size_t length)
{
	poco_assert_dbg (DE_BOUND == _dataExtraction);
	// release checks: a bulk bool extraction past the result set columns
	poco_assert (pos < _values.size());
	poco_assert (pos < _lengths.size());
	poco_assert (pos < _lenLengths.size());

	bool* pArray = static_cast<bool*>(std::calloc(length, sizeof(bool)));
	if (pArray == nullptr && length != 0)
		throw OutOfMemoryException("ODBC::Preparator::prepareBoolArray()");

	_values[pos] = Any(pArray);
	_lengths[pos] = 0;
	_lenLengths[pos].resize(length);
	_varLengthArrays.insert(IndexMap::value_type(pos, DT_BOOL_ARRAY));

	if (Utility::isError(SQLBindCol(_rStmt.handle(),
		static_cast<SQLUSMALLINT>(pos) + 1,
		valueType,
		static_cast<SQLPOINTER>(pArray),
		static_cast<SQLINTEGER>(sizeof(bool)),
		&_lenLengths[pos][0])))
	{
		throw StatementException(_rStmt.handle(), "ODBC::Preparator::prepareBoolArray():SQLBindCol()");
	}
}


} // namespace Poco::Data::ODBC
