//
// ResultMetadata.h
//
// Library: Data/MySQL
// Package: MySQL
// Module:  ResultMetadata
//
// Definition of the ResultMetadata class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_MySQL_ResultMetadata_INCLUDED
#define Data_MySQL_ResultMetadata_INCLUDED


#include "Poco/Data/MySQL/MySQL.h"
#include "Poco/Data/MetaColumn.h"
#include <mysql/mysql.h>
#include <vector>


#if LIBMYSQL_VERSION_ID >= 80000
using my_bool = bool;  // Workaround to make library work with MySQL client 8.0 as well as earlier versions
using my_boolv = char; // Workaround for std::vector<bool>
#else
using my_boolv = my_bool;
#endif


namespace Poco::Data::MySQL {


class MySQL_API ResultMetadata
	/// MySQL result metadata
{
public:
	~ResultMetadata();
		/// Destroys the ResultMetadata.

	void reset();
		/// Resets the metadata.

	void init(MYSQL_STMT* stmt);
		/// Initializes the metadata.

	[[nodiscard]] std::size_t columnsReturned() const;
		/// Returns the number of columns in resultset.

	[[nodiscard]] const MetaColumn& metaColumn(std::size_t pos) const;
		/// Returns the reference to the specified metacolumn.

	[[nodiscard]] MYSQL_BIND* row();
		/// Returns pointer to native row.

	[[nodiscard]] std::size_t length(std::size_t pos) const;
		/// Returns the length.

	[[nodiscard]] const unsigned char* rawData(std::size_t pos) const;
		/// Returns raw data.

	[[nodiscard]] bool isNull(std::size_t pos) const;
		/// Returns true if value at pos is null.

private:
	void freeMemory();

	std::vector<MetaColumn>    _columns;
	std::vector<MYSQL_BIND>    _row;
	std::vector<char*>         _buffer;
	std::vector<unsigned long> _lengths;
	std::vector<my_boolv>      _isNull; // using char instead of bool to avoid std::vector<bool> disaster
};


} // namespace Poco::Data::MySQL


#endif //Data_MySQL_ResultMetadata_INCLUDED
