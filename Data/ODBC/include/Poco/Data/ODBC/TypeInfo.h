//
// TypeInfo.h
//
// Library: Data/ODBC
// Package: ODBC
// Module:  TypeInfo
//
// Definition of TypeInfo.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_ODBC_DataTypes_INCLUDED
#define Data_ODBC_DataTypes_INCLUDED


#include "Poco/Data/ODBC/ODBC.h"
#include "Poco/NamedTuple.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include <vector>
#include <map>
#ifdef POCO_OS_FAMILY_WINDOWS
#include "Poco/UnWindows.h"
#endif
#include <sqlext.h>


namespace Poco::Data::ODBC {


class ODBC_API TypeInfo
	/// Datatypes mapping utility class.
	///
	/// This class provides mapping between C and SQL datatypes as well
	/// as datatypes supported by the underlying database. In order for database
	/// types to be available, a valid connection handle must be supplied at either
	/// object construction time, or at a later point in time, through call to
	/// fillTypeInfo member function.
	///
	/// Class also provides a convenient debugging function that prints
	/// tabulated data to an output stream.
{
public:
	typedef std::map<int, int> DataTypeMap;
	typedef DataTypeMap::value_type ValueType;
	typedef Poco::NamedTuple<std::string,
		SQLSMALLINT,
		SQLINTEGER,
		std::string,
		std::string,
		std::string,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		std::string,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLSMALLINT,
		SQLINTEGER,
		SQLSMALLINT> TypeInfoTup;
	typedef std::vector<TypeInfoTup> TypeInfoVec;

	explicit TypeInfo(SQLHDBC* pHDBC=nullptr);
		/// Creates the TypeInfo.

	~TypeInfo();
		/// Destroys the TypeInfo.

	[[nodiscard]] SQLSMALLINT cDataType(SQLSMALLINT sqlDataType) const;
		/// Returns C data type corresponding to supplied SQL data type.

	template <SQLSMALLINT T>
	[[nodiscard]] static consteval SQLSMALLINT cDataType()
		/// Returns C data type corresponding to supplied SQL data type.
	{
		switch (T)
		{
		case SQL_CHAR: return SQL_C_CHAR;
		case SQL_VARCHAR: return SQL_C_CHAR;
		case SQL_LONGVARCHAR: return SQL_C_CHAR;
		case SQL_DECIMAL: return SQL_C_DOUBLE;
		case SQL_NUMERIC: return SQL_C_DOUBLE;
		case SQL_BIT: return SQL_C_BIT;
		case SQL_TINYINT: return SQL_C_STINYINT;
		case SQL_SMALLINT: return SQL_C_SSHORT;
		case SQL_INTEGER: return SQL_C_SLONG;
		case SQL_BIGINT: return SQL_C_SBIGINT;
		case SQL_REAL: return SQL_C_FLOAT;
		case SQL_FLOAT: return SQL_C_DOUBLE;
		case SQL_DOUBLE: return SQL_C_DOUBLE;
		case SQL_BINARY: return SQL_C_BINARY;
		case SQL_VARBINARY: return SQL_C_BINARY;
		case SQL_LONGVARBINARY: return SQL_C_BINARY;
		case SQL_TYPE_DATE: return SQL_C_TYPE_DATE;
		case SQL_TYPE_TIME: return SQL_C_TYPE_TIME;
		case SQL_TYPE_TIMESTAMP: return SQL_C_TYPE_TIMESTAMP;
		default: throw InvalidArgumentException("unknown SQL data type");
		}
	}

	[[nodiscard]] SQLSMALLINT sqlDataType(SQLSMALLINT cDataType) const;
		/// Returns SQL data type corresponding to supplied C data type.

	template <SQLSMALLINT T>
	[[nodiscard]] static consteval SQLSMALLINT sqlDataType()
		/// Returns SQL data type corresponding to supplied C data type.
	{
		switch (T)
		{
		case SQL_C_CHAR: return SQL_VARCHAR;
		case SQL_C_WCHAR: return SQL_WVARCHAR;
		case SQL_C_BIT: return SQL_BIT;
		case SQL_C_TINYINT: return SQL_TINYINT;
		case SQL_C_STINYINT: return SQL_TINYINT;
		case SQL_C_UTINYINT: return SQL_TINYINT;
		case SQL_C_SHORT: return SQL_SMALLINT;
		case SQL_C_SSHORT: return SQL_SMALLINT;
		case SQL_C_USHORT: return SQL_SMALLINT;
		case SQL_C_LONG: return SQL_INTEGER;
		case SQL_C_SLONG: return SQL_INTEGER;
		case SQL_C_ULONG: return SQL_INTEGER;
		case SQL_C_SBIGINT: return SQL_BIGINT;
		case SQL_C_UBIGINT: return SQL_BIGINT;
		case SQL_C_FLOAT: return SQL_REAL;
		case SQL_C_DOUBLE: return SQL_DOUBLE;
		case SQL_C_BINARY: return SQL_LONGVARBINARY;
		case SQL_C_TYPE_DATE: return SQL_TYPE_DATE;
		case SQL_C_TYPE_TIME: return SQL_TYPE_TIME;
		case SQL_C_TYPE_TIMESTAMP: return SQL_TYPE_TIMESTAMP;
		default: throw InvalidArgumentException("unknown C data type");
		}
	}

	void fillTypeInfo(const SQLHDBC* pHDBC);
		/// Fills the data type info structure for the database.

	void reset();
		/// Clears cached type info, allowing refill on next fillTypeInfo call.

	[[nodiscard]] Dynamic::Var getInfo(SQLSMALLINT type, const std::string& param) const;
		/// Returns information about specified data type as specified by parameter 'type'.
		/// The requested information is specified by parameter 'param'.
		/// Will fail with a Poco::NotFoundException thrown if the param is not found

	[[nodiscard]] bool tryGetInfo(SQLSMALLINT type, const std::string& param, Dynamic::Var& result) const;
		/// Returns information about specified data type as specified by parameter 'type' in param result.
		/// The requested information is specified by parameter 'param'.
		/// Will return false if the param is not found. The value of result will be not changed in this case.


	void print(std::ostream& ostr);
		/// Prints all the types (as reported by the underlying database)
		/// to the supplied output stream.

private:
	void fillCTypes();
	void fillSQLTypes();

	DataTypeMap _cDataTypes;
	DataTypeMap _sqlDataTypes;
	TypeInfoVec _typeInfo;
	const SQLHDBC* _pHDBC;
};


} // namespace Poco::Data::ODBC


#endif
