//
// Utility.h
//
// Library: Data/ODBC
// Package: ODBC
// Module:  Utility
//
// Definition of Utility.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_ODBC_Utility_INCLUDED
#define Data_ODBC_Utility_INCLUDED


#include "Poco/Data/ODBC/ODBC.h"
#include "Poco/Data/ODBC/TypeInfo.h"
#include "Poco/Data/Date.h"
#include "Poco/Data/Time.h"
#include "Poco/DateTime.h"
#include "Poco/UUID.h"
#include <sqltypes.h>
#include <concepts>
#include <map>


namespace Poco::Data::ODBC {


class ConnectionHandle;


namespace Impl {


template <typename T>
concept IsFixedSizeValue = std::same_as<T, Date> || std::same_as<T, Time> || std::same_as<T, DateTime> ||
	std::same_as<T, UUID>;
	/// The date, time and UUID values, for which Utility::sizeOf() returns the size of the ODBC value.


} // namespace Impl


class ODBC_API Utility
	/// Various utility functions
{
public:
	inline static const std::string MS_SQL_SERVER_DBMS_NAME = "Microsoft SQL Server"s;

	using DSNMap = std::map<std::string, std::string>;
	using DriverMap = DSNMap;

	[[nodiscard]] static bool isError(SQLRETURN rc);
		/// Returns true if return code is error

	[[nodiscard]] static DriverMap& drivers(DriverMap& driverMap);
		/// Returns driver-attributes map of available ODBC drivers.

	[[nodiscard]] static DSNMap& dataSources(DSNMap& dsnMap);
		/// Returns DSN-description map of available ODBC data sources.

	template<typename MapType, typename KeyArgType, typename ValueArgType>
	static typename MapType::iterator mapInsert(MapType& m, const KeyArgType& k, const ValueArgType& v)
		/// Utility map "insert or replace" function (from S. Meyers: Effective STL, Item 24)
	{
		typename MapType::iterator lb = m.lower_bound(k);
		if (lb != m.end() && !(m.key_comp()(k, lb->first)))
		{
			lb->second = v;
			return lb;
		}
		else
		{
			using MVT = typename MapType::value_type;
			return m.insert(lb, MVT(k,v));
		}
	}

	[[nodiscard]] static int cDataType(int sqlDataType);
		/// Returns C data type corresponding to supplied SQL data type.

	[[nodiscard]] static int sqlDataType(int cDataType);
		/// Returns SQL data type corresponding to supplied C data type.

	static void dateSync(Date& dt, const SQL_DATE_STRUCT& ts);
		/// Transfers data from ODBC SQL_DATE_STRUCT to Poco::DateTime.

	template <typename T, typename F>
	static void dateSync(T& d, const F& ds)
		/// Transfers data from ODBC SQL_DATE_STRUCT container to Poco::DateTime container.
	{
		std::size_t size = ds.size();
		if (d.size() != size) d.resize(size);
		typename T::iterator dIt = d.begin();
		typename F::const_iterator it = ds.begin();
		typename F::const_iterator end = ds.end();
		for (; it != end; ++it, ++dIt) dateSync(*dIt, *it);
	}

	static void timeSync(Time& dt, const SQL_TIME_STRUCT& ts);
		/// Transfers data from ODBC SQL_TIME_STRUCT to Poco::DateTime.

	template <typename T, typename F>
	static void timeSync(T& t, const F& ts)
		/// Transfers data from ODBC SQL_TIME_STRUCT container to Poco::DateTime container.
	{
		std::size_t size = ts.size();
		if (t.size() != size) t.resize(size);
		typename T::iterator dIt = t.begin();
		typename F::const_iterator it = ts.begin();
		typename F::const_iterator end = ts.end();
		for (; it != end; ++it, ++dIt) timeSync(*dIt, *it);
	}

	static void dateTimeSync(Poco::DateTime& dt, const SQL_TIMESTAMP_STRUCT& ts);
		/// Transfers data from ODBC SQL_TIMESTAMP_STRUCT to Poco::DateTime.

	template <typename T, typename F>
	static void dateTimeSync(T& dt, const F& ts)
		/// Transfers data from ODBC SQL_TIMESTAMP_STRUCT container to Poco::DateTime container.
	{
		std::size_t size = ts.size();
		if (dt.size() != size) dt.resize(size);
		typename T::iterator dIt = dt.begin();
		typename F::const_iterator it = ts.begin();
		typename F::const_iterator end = ts.end();
		for (; it != end; ++it, ++dIt) dateTimeSync(*dIt, *it);
	}

	static void dateSync(SQL_DATE_STRUCT& ts, const Date& dt);
		/// Transfers data from Poco::Data::Date to ODBC SQL_DATE_STRUCT.

	template <typename C>
	static void dateSync(std::vector<SQL_DATE_STRUCT>& ds, const C& d)
		/// Transfers data from Poco::Data::Date vector to ODBC SQL_DATE_STRUCT container.
	{
		std::size_t size = d.size();
		if (ds.size() != size) ds.resize(size);
		std::vector<SQL_DATE_STRUCT>::iterator dIt = ds.begin();
		typename C::const_iterator it = d.begin();
		typename C::const_iterator end = d.end();
		for (; it != end; ++it, ++dIt) dateSync(*dIt, *it);
	}

	static void timeSync(SQL_TIME_STRUCT& ts, const Time& dt);
		/// Transfers data from Poco::Data::Time to ODBC SQL_TIME_STRUCT.

	template <typename C>
	static void timeSync(std::vector<SQL_TIME_STRUCT>& ts, const C& t)
		/// Transfers data from Poco::Data::Time container to ODBC SQL_TIME_STRUCT vector.
	{
		std::size_t size = t.size();
		if (ts.size() != size) ts.resize(size);
		std::vector<SQL_TIME_STRUCT>::iterator tIt = ts.begin();
		typename C::const_iterator it = t.begin();
		typename C::const_iterator end = t.end();
		for (; it != end; ++it, ++tIt) timeSync(*tIt, *it);
	}

	static void dateTimeSync(SQL_TIMESTAMP_STRUCT& ts, const Poco::DateTime& dt);
		/// Transfers data from Poco::DateTime to ODBC SQL_TIMESTAMP_STRUCT.

	template <typename C>
	static void dateTimeSync(std::vector<SQL_TIMESTAMP_STRUCT>& ts, const C& dt)
		/// Transfers data from Poco::DateTime to ODBC SQL_TIMESTAMP_STRUCT.
	{
		std::size_t size = dt.size();
		if (ts.size() != size) ts.resize(size);
		std::vector<SQL_TIMESTAMP_STRUCT>::iterator tIt = ts.begin();
		typename C::const_iterator it = dt.begin();
		typename C::const_iterator end = dt.end();
		for (; it != end; ++it, ++tIt) dateTimeSync(*tIt, *it);
	}

	static void uuidSync(UUID& uuid, const SQLGUID& guid);
		/// Transfers data from ODBC SQLGUID, whose first three fields are in
		/// host byte order, to Poco::UUID.

	static void uuidSync(SQLGUID& guid, const UUID& uuid);
		/// Transfers data from Poco::UUID to ODBC SQLGUID.

	[[nodiscard]] static std::string sqlGetInfo(const ConnectionHandle& db, SQLUSMALLINT type);
		/// Returns the requested info about the DBMS or ODBC driver.
		/// A value that does not fit into a buffer of 1024 bytes is
		/// truncated to the part that does, which can end inside a
		/// multi-byte character.
		/// On error, returns "unknown".
		/// Throws NullPointerException if db has no connection handle,
		/// e.g. after disconnect().

	[[nodiscard]] static std::string sqlGetInfo(const ConnectionHandle& db, SQLUSMALLINT type, SQLSMALLINT bufferSize);
		/// Returns the requested info about the DBMS or ODBC driver.
		/// A value that does not fit into a buffer of bufferSize bytes
		/// is truncated to the part that does, which can end inside a
		/// multi-byte character. Buffer sizes above 16382 bytes are
		/// reduced to 16382, the size whose UTF-16 form, with its
		/// terminator, fits the SQLSMALLINT length of the ODBC API.
		/// On error, returns "unknown".
		/// Throws InvalidArgumentException if bufferSize is not positive.
		/// Throws NullPointerException if db has no connection handle,
		/// e.g. after disconnect().

	[[nodiscard]] static std::string dbmsName(const ConnectionHandle& db);
		/// Returns the back end DBMS name.
		/// Throws NullPointerException if db has no connection handle.

	[[nodiscard]] static std::string dbmsVersion(const ConnectionHandle& db);
		/// Returns the back end DBMS version.
		/// Throws NullPointerException if db has no connection handle.

	[[nodiscard]] static std::string driverName(const ConnectionHandle& db);
		/// Returns the driver name.
		/// Throws NullPointerException if db has no connection handle.

	[[nodiscard]] static std::string driverVersion(const ConnectionHandle& db);
		/// Returns the driver version.
		/// Throws NullPointerException if db has no connection handle.

	[[nodiscard]] static std::string driverODBCVersion(const ConnectionHandle& db);
		/// Returns the driver ODBC standard version.
		/// Throws NullPointerException if db has no connection handle.

	template <Impl::IsFixedSizeValue T>
	[[nodiscard]] static constexpr SQLINTEGER sizeOf()
		/// Returns size of the data type.
	{
		if constexpr (std::same_as<T, Date>) return sizeof(SQL_DATE_STRUCT);
		else if constexpr (std::same_as<T, Time>) return sizeof(SQL_TIME_STRUCT);
		else if constexpr (std::same_as<T, DateTime>) return sizeof(SQL_TIMESTAMP_STRUCT);
		else
		{
			static_assert(std::same_as<T, UUID>, "sizeOf() must handle every type of IsFixedSizeValue");
			return 16;
		}
	}

	template <Impl::IsFixedSizeValue T>
	[[nodiscard]] static constexpr SQLINTEGER sizeOf(const T&)
		/// Returns size of the data type.
	{
		return sizeOf<T>();
	}

	[[nodiscard]] static std::size_t arraySize(std::size_t rows, std::size_t rowLength, std::size_t elementSize);
		/// Returns the size in bytes of an array of rows rows, each of rowLength
		/// elements of elementSize bytes, such as a bulk parameter buffer.
		/// Throws LengthExceededException if the size does not fit into std::size_t.

	[[nodiscard]] static void* allocArray(std::size_t rows, std::size_t rowLength, std::size_t elementSize);
		/// Allocates a zero-filled array of rows rows, each of rowLength elements
		/// of elementSize bytes, with std::calloc(); the caller frees it with std::free().
		/// At least one element is allocated, also for an empty array.
		/// Throws LengthExceededException if the size of the array does not fit
		/// into std::size_t (see arraySize()), or OutOfMemoryException if the
		/// array can not be allocated.

private:
	static const TypeInfo _dataTypes;
		/// C <==> SQL data type mapping
};


///
/// inlines
///
inline bool Utility::isError(SQLRETURN rc)
{
	return (0 != (rc & (~1)));
}


inline int Utility::cDataType(int sqlDataType)
{
	return _dataTypes.cDataType(sqlDataType);
}


inline int Utility::sqlDataType(int cDataType)
{
	return _dataTypes.sqlDataType(cDataType);
}


inline void Utility::dateSync(Date& d, const SQL_DATE_STRUCT& ts)
{
	d.assign(ts.year, ts.month, ts.day);
}


inline void Utility::timeSync(Time& t, const SQL_TIME_STRUCT& ts)
{
	t.assign(ts.hour, ts.minute, ts.second);
}


} // namespace Poco::Data::ODBC


#endif
