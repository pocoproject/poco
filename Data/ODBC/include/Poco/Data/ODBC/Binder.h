//
// Binder.h
//
// Library: Data/ODBC
// Package: ODBC
// Module:  Binder
//
// Definition of the Binder class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_ODBC_Binder_INCLUDED
#define Data_ODBC_Binder_INCLUDED


#include "Poco/Data/ODBC/ODBC.h"
#include "Poco/Data/AbstractBinder.h"
#include "Poco/Data/LOB.h"
#include "Poco/Data/ODBC/Handle.h"
#include "Poco/Data/ODBC/Utility.h"
#include "Poco/Data/ODBC/TypeInfo.h"
#include "Poco/Exception.h"
#include <vector>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <algorithm>
#include <limits>
#include <utility>
#ifdef POCO_OS_FAMILY_WINDOWS
#include "Poco/UnWindows.h"
#endif
#include <sqlext.h>


namespace Poco {


class DateTime;


namespace Data {


class Date;
class Time;


namespace ODBC {


class ODBC_API Binder: public Poco::Data::AbstractBinder
	/// Binds placeholders in the sql query to the provided values. Performs data types mapping.
{
public:
	using AbstractBinder::bind;

	using Direction = AbstractBinder::Direction;
	using ParamMap = std::map<SQLPOINTER, SQLLEN>;

	static constexpr size_t DEFAULT_PARAM_SIZE = 1024;

	enum class ParameterBinding
	{
		PB_IMMEDIATE,
		PB_AT_EXEC
	};

	using enum ParameterBinding;

	Binder(const StatementHandle& rStmt,
		std::size_t maxFieldSize,
		ParameterBinding dataBinding = PB_IMMEDIATE,
		const TypeInfo* pDataTypes = nullptr,
		Poco::TextEncoding::Ptr pFromEncoding = nullptr,
		Poco::TextEncoding::Ptr pDBEncoding = nullptr);
		/// Creates the Binder.

	~Binder() override;
		/// Destroys the Binder.

	void bind(std::size_t pos, const Poco::Int8& val, Direction dir) override;
		/// Binds an Int8.

	void bind(std::size_t pos, const std::vector<Poco::Int8>& val, Direction dir) override;
		/// Binds an Int8 vector.

	void bind(std::size_t pos, const std::deque<Poco::Int8>& val, Direction dir) override;
		/// Binds an Int8 deque.

	void bind(std::size_t pos, const std::list<Poco::Int8>& val, Direction dir) override;
		/// Binds an Int8 list.

	void bind(std::size_t pos, const Poco::UInt8& val, Direction dir) override;
		/// Binds an UInt8.

	void bind(std::size_t pos, const std::vector<Poco::UInt8>& val, Direction dir) override;
		/// Binds an UInt8 vector.

	void bind(std::size_t pos, const std::deque<Poco::UInt8>& val, Direction dir) override;
		/// Binds an UInt8 deque.

	void bind(std::size_t pos, const std::list<Poco::UInt8>& val, Direction dir) override;
		/// Binds an UInt8 list.

	void bind(std::size_t pos, const Poco::Int16& val, Direction dir) override;
		/// Binds an Int16.

	void bind(std::size_t pos, const std::vector<Poco::Int16>& val, Direction dir) override;
		/// Binds an Int16 vector.

	void bind(std::size_t pos, const std::deque<Poco::Int16>& val, Direction dir) override;
		/// Binds an Int16 deque.

	void bind(std::size_t pos, const std::list<Poco::Int16>& val, Direction dir) override;
		/// Binds an Int16 list.

	void bind(std::size_t pos, const Poco::UInt16& val, Direction dir) override;
		/// Binds an UInt16.

	void bind(std::size_t pos, const std::vector<Poco::UInt16>& val, Direction dir) override;
		/// Binds an UInt16 vector.

	void bind(std::size_t pos, const std::deque<Poco::UInt16>& val, Direction dir) override;
		/// Binds an UInt16 deque.

	void bind(std::size_t pos, const std::list<Poco::UInt16>& val, Direction dir) override;
		/// Binds an UInt16 list.

	void bind(std::size_t pos, const Poco::Int32& val, Direction dir) override;
		/// Binds an Int32.

	void bind(std::size_t pos, const std::vector<Poco::Int32>& val, Direction dir) override;
		/// Binds an Int32 vector.

	void bind(std::size_t pos, const std::deque<Poco::Int32>& val, Direction dir) override;
		/// Binds an Int32 deque.

	void bind(std::size_t pos, const std::list<Poco::Int32>& val, Direction dir) override;
		/// Binds an Int32 list.

	void bind(std::size_t pos, const Poco::UInt32& val, Direction dir) override;
		/// Binds an UInt32.

	void bind(std::size_t pos, const std::vector<Poco::UInt32>& val, Direction dir) override;
		/// Binds an UInt32 vector.

	void bind(std::size_t pos, const std::deque<Poco::UInt32>& val, Direction dir) override;
		/// Binds an UInt32 deque.

	void bind(std::size_t pos, const std::list<Poco::UInt32>& val, Direction dir) override;
		/// Binds an UInt32 list.

	void bind(std::size_t pos, const Poco::Int64& val, Direction dir) override;
		/// Binds an Int64.

	void bind(std::size_t pos, const std::vector<Poco::Int64>& val, Direction dir) override;
		/// Binds an Int64 vector.

	void bind(std::size_t pos, const std::deque<Poco::Int64>& val, Direction dir) override;
		/// Binds an Int64 deque.

	void bind(std::size_t pos, const std::list<Poco::Int64>& val, Direction dir) override;
		/// Binds an Int64 list.

	void bind(std::size_t pos, const Poco::UInt64& val, Direction dir) override;
		/// Binds an UInt64.

	void bind(std::size_t pos, const std::vector<Poco::UInt64>& val, Direction dir) override;
		/// Binds an UInt64 vector.

	void bind(std::size_t pos, const std::deque<Poco::UInt64>& val, Direction dir) override;
		/// Binds an UInt64 deque.

	void bind(std::size_t pos, const std::list<Poco::UInt64>& val, Direction dir) override;
		/// Binds an UInt64 list.

#ifndef POCO_INT64_IS_LONG
	void bind(std::size_t pos, const long& val, Direction dir) override;
		/// Binds a long.

	void bind(std::size_t pos, const unsigned long& val, Direction dir) override;
		/// Binds an unsigned long.

	void bind(std::size_t pos, const std::vector<long>& val, Direction dir) override;
		/// Binds a long vector.

	void bind(std::size_t pos, const std::deque<long>& val, Direction dir) override;
		/// Binds a long deque.

	void bind(std::size_t pos, const std::list<long>& val, Direction dir) override;
		/// Binds a long list.
#endif

	void bind(std::size_t pos, const bool& val, Direction dir) override;
		/// Binds a boolean.

	void bind(std::size_t pos, const std::vector<bool>& val, Direction dir) override;
		/// Binds a boolean vector.

	void bind(std::size_t pos, const std::deque<bool>& val, Direction dir) override;
		/// Binds a boolean deque.

	void bind(std::size_t pos, const std::list<bool>& val, Direction dir) override;
		/// Binds a boolean list.

	void bind(std::size_t pos, const float& val, Direction dir) override;
		/// Binds a float.

	void bind(std::size_t pos, const std::vector<float>& val, Direction dir) override;
		/// Binds a float vector.

	void bind(std::size_t pos, const std::deque<float>& val, Direction dir) override;
		/// Binds a float deque.

	void bind(std::size_t pos, const std::list<float>& val, Direction dir) override;
		/// Binds a float list.

	void bind(std::size_t pos, const double& val, Direction dir) override;
		/// Binds a double.

	void bind(std::size_t pos, const std::vector<double>& val, Direction dir) override;
		/// Binds a double vector.

	void bind(std::size_t pos, const std::deque<double>& val, Direction dir) override;
		/// Binds a double deque.

	void bind(std::size_t pos, const std::list<double>& val, Direction dir) override;
		/// Binds a double list.

	void bind(std::size_t pos, const char& val, Direction dir) override;
		/// Binds a single character.

	void bind(std::size_t pos, const std::vector<char>& val, Direction dir) override;
		/// Binds a character vector.

	void bind(std::size_t pos, const std::deque<char>& val, Direction dir) override;
		/// Binds a character deque.

	void bind(std::size_t pos, const std::list<char>& val, Direction dir) override;
		/// Binds a character list.

	void bind(std::size_t pos, const std::string& val, Direction dir) override;
		/// Binds a string.

	void bind(std::size_t pos, const std::vector<std::string>& val, Direction dir) override;
		/// Binds a string vector.

	void bind(std::size_t pos, const std::deque<std::string>& val, Direction dir) override;
		/// Binds a string deque.

	void bind(std::size_t pos, const std::list<std::string>& val, Direction dir) override;
		/// Binds a string list.

	void bind(std::size_t pos, const UTF16String& val, Direction dir) override;
		/// Binds a string.

	void bind(std::size_t pos, const std::vector<UTF16String>& val, Direction dir) override;
		/// Binds a string vector.

	void bind(std::size_t pos, const std::deque<UTF16String>& val, Direction dir) override;
		/// Binds a string deque.

	void bind(std::size_t pos, const std::list<UTF16String>& val, Direction dir) override;
		/// Binds a string list.

	void bind(std::size_t pos, const BLOB& val, Direction dir) override;
		/// Binds a BLOB. In-bound only.

	void bind(std::size_t pos, const CLOB& val, Direction dir) override;
		/// Binds a CLOB. In-bound only.

	void bind(std::size_t pos, const std::vector<BLOB>& val, Direction dir) override;
		/// Binds a BLOB vector.

	void bind(std::size_t pos, const std::deque<BLOB>& val, Direction dir) override;
		/// Binds a BLOB deque.

	void bind(std::size_t pos, const std::list<BLOB>& val, Direction dir) override;
		/// Binds a BLOB list.

	void bind(std::size_t pos, const std::vector<CLOB>& val, Direction dir) override;
		/// Binds a CLOB vector.

	void bind(std::size_t pos, const std::deque<CLOB>& val, Direction dir) override;
		/// Binds a CLOB deque.

	void bind(std::size_t pos, const std::list<CLOB>& val, Direction dir) override;
		/// Binds a CLOB list.

	void bind(std::size_t pos, const Date& val, Direction dir) override;
		/// Binds a Date.

	void bind(std::size_t pos, const std::vector<Date>& val, Direction dir) override;
		/// Binds a Date vector.

	void bind(std::size_t pos, const std::deque<Date>& val, Direction dir) override;
		/// Binds a Date deque.

	void bind(std::size_t pos, const std::list<Date>& val, Direction dir) override;
		/// Binds a Date list.

	void bind(std::size_t pos, const Time& val, Direction dir) override;
		/// Binds a Time.

	void bind(std::size_t pos, const std::vector<Time>& val, Direction dir) override;
		/// Binds a Time vector.

	void bind(std::size_t pos, const std::deque<Time>& val, Direction dir) override;
		/// Binds a Time deque.

	void bind(std::size_t pos, const std::list<Time>& val, Direction dir) override;
		/// Binds a Time list.

	void bind(std::size_t pos, const DateTime& val, Direction dir) override;
		/// Binds a DateTime.

	void bind(std::size_t pos, const std::vector<DateTime>& val, Direction dir) override;
		/// Binds a DateTime vector.

	void bind(std::size_t pos, const std::deque<DateTime>& val, Direction dir) override;
		/// Binds a DateTime deque.

	void bind(std::size_t pos, const std::list<DateTime>& val, Direction dir) override;
		/// Binds a DateTime list.

	void bind(std::size_t pos, const UUID& val, Direction dir) override;
		/// Binds a UUID.
		/// If the data source has a GUID type, the UUID is passed as a GUID.
		/// SQL Server converts it to its own byte order for a binary column,
		/// which is read back as a different UUID. Bind a BLOB with the bytes
		/// of UUID::copyTo() there.

	void bind(std::size_t pos, const std::vector<Poco::UUID>& val, Direction dir) override;
		/// Binds a UUID vector.

	void bind(std::size_t pos, const std::deque<Poco::UUID>& val, Direction dir) override;
		/// Binds a UUID deque.

	void bind(std::size_t pos, const std::list<Poco::UUID>& val, Direction dir) override;
		/// Binds a UUID list.

	void bind(std::size_t pos, const NullData& val, Direction dir) override;
		/// Binds a null. In-bound only.

	void bind(std::size_t pos, const std::vector<NullData>& val, Direction dir) override;
		/// Binds a null vector.

	void bind(std::size_t pos, const std::deque<NullData>& val, Direction dir) override;
		/// Binds a null deque.

	void bind(std::size_t pos, const std::list<NullData>& val, Direction dir) override;
		/// Binds a null list.

	template <typename T>
	void bind(std::size_t pos, const std::vector<Nullable<T>>& val, Direction dir)
		/// Binds a nullable vector.
	{
		bindImplNullableContainer(pos, val, dir);
	}

	template <typename T>
	void bind(std::size_t pos, const std::deque<Nullable<T>>& val, Direction dir)
		/// Binds a nullable deque.
	{
		bindImplNullableContainer(pos, val, dir);
	}

	template <typename T>
	void bind(std::size_t pos, const std::list<Nullable<T>>& val, Direction dir)
		/// Binds a nullable list.
	{
		bindImplNullableContainer(pos, val, dir);
	}

	void setDataBinding(ParameterBinding binding);
		/// Set data binding type.

	[[nodiscard]] ParameterBinding getDataBinding() const;
		/// Return data binding type.

	[[nodiscard]] std::size_t parameterSize(SQLPOINTER pAddr) const;
		/// Returns bound data size for parameter at specified position.

	void synchronize();
		/// Transfers the results of non-POD outbound parameters from internal
		/// holders back into the externally supplied buffers.
		/// Throws LengthExceededException once all are transferred if the value
		/// of a string output parameter did not fit into its buffer; the string
		/// then holds the part that did. The statement has executed at that point.
		/// The buffer of a std::string output parameter has as many bytes as the
		/// driver reports characters for the parameter, so a value of multibyte
		/// characters can exceed it; an output string sized in advance (or io())
		/// gets a buffer of at least its size.

	void reset() override;
		/// Clears the cached storage.

	void detach();
		/// Resets the binder and detaches it from the statement handle. Called by
		/// the owning statement before the handle is destroyed. After this, the
		/// binder only frees memory and never touches the handle, so a binding
		/// that outlives its statement can still be reset or reused safely.

private:
	void rejectScalarWithParamArray() const
		/// Throws if a scalar parameter is bound while a parameter array of more
		/// than one row is already set: the driver would read (or write) that
		/// many values through the single scalar buffer.
	{
		if (_paramSetSize > 1)
			throw InvalidArgumentException("ODBC::Binder: a single value and a parameter array can not be bound together.");
	}

	template <typename S>
	struct OutString
		/// The buffer bound to a string output parameter.
	{
		S*      pValue;       /// receives the value
		SQLLEN  bufferLength; /// in bytes, including the terminator
		SQLLEN* pLength;      /// the length or indicator the driver returns
	};

	using LengthPtrVec    = std::vector<SQLLEN*>;
	using LengthVec       = std::vector<SQLLEN>;
	using LengthVecVec    = std::vector<LengthVec*>;
	using CharPtrVec      = std::vector<char*>;
	using UTF16CharPtrVec = std::vector<UTF16Char*>;
	using BoolPtrVec      = std::vector<bool*>;
	using DateVec         = std::vector<SQL_DATE_STRUCT>;
	using DateVecVec      = std::vector<DateVec*>;
	using TimeVec         = std::vector<SQL_TIME_STRUCT>;
	using TimeVecVec      = std::vector<TimeVec*>;
	using DateTimeVec     = std::vector<SQL_TIMESTAMP_STRUCT>;
	using DateTimeVecVec  = std::vector<DateTimeVec*>;
	using AnyVec          = std::vector<Poco::Any>;
	using AnyVecVec       = std::vector<AnyVec>;
	using StringMap = std::map<char*, OutString<std::string>>;
	using UTF16StringMap = std::map<UTF16Char*, OutString<UTF16String>>;
	using UUIDMap         = std::map<char*, UUID*>;
	using GUIDList        = std::list<std::pair<SQLGUID, UUID*>>;
	using DateMap         = std::map<SQL_DATE_STRUCT*, Date*>;
	using TimeMap         = std::map<SQL_TIME_STRUCT*, Time*>;
	using TimestampMap    = std::map<SQL_TIMESTAMP_STRUCT*, DateTime*>;

	void describeParameter(std::size_t pos);
		/// Sets the description field for the parameter, if needed.

	void bind(std::size_t pos, const char* const& pVal, Direction dir) override;
		/// Binds a const char ptr.
		/// This is a private no-op in this implementation
		/// due to security risk.

	[[nodiscard]] SQLSMALLINT toODBCDirection(Direction dir) const;
		/// Returns ODBC parameter direction based on the parameter binding direction
		/// specified by user.

	template <typename T>
	void bindImpl(std::size_t pos, T& val, SQLSMALLINT cDataType, Direction dir)
	{
		rejectScalarWithParamArray();
		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;

		getColSizeAndPrecision(pos, cDataType, colSize, decDigits);

		_lengthIndicator.push_back(nullptr);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			cDataType,
			Utility::sqlDataType(cDataType),
			colSize,
			decDigits,
			const_cast<void*>(static_cast<const void*>(&val)), 0, nullptr)))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::SQLBindParameter()");
		}
	}

	template <typename L>
	void bindImplLOB(std::size_t pos, const L& val, Direction dir)
	{
		rejectScalarWithParamArray();
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("LOB parameter type can only be inbound.");

		SQLPOINTER pVal = const_cast<typename L::ValueType*>(val.rawContent());
		// the length is passed to the driver as an SQLINTEGER
		if (val.size() > static_cast<std::size_t>(std::numeric_limits<SQLINTEGER>::max()))
			throw LengthExceededException("ODBC::Binder::bindImplLOB(): the value is too long.");
		SQLINTEGER size = static_cast<SQLINTEGER>(val.size());

		_inParams.insert(ParamMap::value_type(pVal, size));

		SQLLEN* pLenIn = new SQLLEN;
		*pLenIn  = static_cast<SQLLEN>(val.size());
		// prevent SQLSTATE = HY104 "Invalid precision value"
		SQLULEN columnSize = size ? size : 1;

		// SQL_LEN_DATA_AT_EXEC() negates its argument and subtracts 100, so the
		// length is passed as SQLLEN, in which that can not overflow
		if (PB_AT_EXEC == _paramBinding)
			*pLenIn  = SQL_LEN_DATA_AT_EXEC(static_cast<SQLLEN>(val.size()));

		_lengthIndicator.push_back(pLenIn);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			SQL_PARAM_INPUT,
			SQL_C_BINARY,
			TypeInfo::sqlDataType<SQL_C_BINARY>(),
			columnSize,
			0,
			pVal,
			size,
			_lengthIndicator.back())))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::SQLBindParameter(LOB)");
		}
	}

	template <typename T>
	void bindImplVec(std::size_t pos, const std::vector<T>& val, SQLSMALLINT cDataType, Direction dir)
	{
		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("std::vector can only be bound immediately.");

		std::size_t length = val.size();
		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, cDataType, colSize, decDigits);
		setParamSetSize(length);

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length);
		}

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			cDataType,
			Utility::sqlDataType(cDataType),
			colSize,
			decDigits,
			const_cast<T*>(&val[0]),
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::SQLBindParameter()");
		}
	}

	template <typename C>
	void bindImplContainer(std::size_t pos, const C& val, SQLSMALLINT cDataType, Direction dir)
		/// Utility function - a "stand-in" for non-vector containers.
		/// Creates, fills and stores the reference to the replacement std::vector container
		/// for std::deque and std::list. Calls std::vector binding.
	{
		using Type = typename C::value_type;

		if (_containers.size() <= pos)
			_containers.resize(pos + 1);

		_containers[pos].push_back(std::vector<Type>());

		std::vector<Type>& cont = RefAnyCast<std::vector<Type> >(_containers[pos].back());
		cont.assign(val.begin(), val.end());
		bindImplVec(pos, cont, cDataType, dir);
	}

	template <typename C>
	void bindImplContainerBool(std::size_t pos, const C& val, SQLSMALLINT cDataType, Direction dir)
	{
		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("std::vector can only be bound immediately.");

		std::size_t length = val.size();
		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, cDataType, colSize, decDigits);

		setParamSetSize(val.size());

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length);
		}

		if (_boolPtrs.size() <= pos)
			_boolPtrs.resize(pos + 1);

		_boolPtrs[pos] = new bool[val.size()];

		typename C::const_iterator it = val.begin();
		typename C::const_iterator end = val.end();
		for (int i = 0; it != end; ++it, ++i) _boolPtrs[pos][i] = *it;

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			cDataType,
			Utility::sqlDataType(cDataType),
			colSize,
			decDigits,
			static_cast<SQLPOINTER>(&_boolPtrs[pos][0]),
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::SQLBindParameter()");
		}
	}

	template <typename C>
	void bindImplContainerString(std::size_t pos, const C& valC, Direction dir)
		/// Utility function to bind containers of strings.
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("String container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("Containers can only be bound immediately.");

		// the transcoded copy is freed on every path, also when binding throws
		std::unique_ptr<C> pTranscoded;
		const C* pVal = &valC;
		if (transcodeRequired())
		{
			pTranscoded = std::make_unique<C>(valC.size());
			typename C::const_iterator valIt = valC.begin();
			typename C::const_iterator valEnd = valC.end();
			typename C::iterator tcIt = pTranscoded->begin();
			for (; valIt != valEnd; ++valIt, ++tcIt)
				transcode(*valIt, *tcIt);
			pVal = pTranscoded.get();
		}

		std::size_t length = pVal->size();

		if (0 == length)
			throw InvalidArgumentException("Empty container not allowed.");

		setParamSetSize(length);

		SQLINTEGER size = 0;
		if (!getColumnOrParameterSize(pos, size))
		{
			// without a size from the driver, the rows are as long as the longest
			// value (see below), limited by maxFieldSize, not DEFAULT_PARAM_SIZE
			size = static_cast<SQLINTEGER>((std::min)(_maxFieldSize,
				static_cast<std::size_t>((std::numeric_limits<SQLINTEGER>::max)())));
		}
		poco_assert (size > 0);

		if (static_cast<std::size_t>(size) == _maxFieldSize)
		{
			getMinValueSize(*pVal, size);
			// accommodate for terminating zero
			if (static_cast<std::size_t>(size) != _maxFieldSize) ++size;
		}

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		if (_charPtrs.size() <= pos)
			_charPtrs.resize(pos + 1, nullptr);

		_charPtrs[pos] = static_cast<char*>(Utility::allocArray(pVal->size(), static_cast<std::size_t>(size), sizeof(char)));

		std::string typeID = typeid(*pVal).name();
		std::size_t strSize;
		std::size_t offset = 0;
		// Every row is passed with its length: a value as long as its row has no
		// terminator, so the driver must not look for one.
		LengthVec::iterator lIt = _vecLengthIndicator[pos]->begin();
		typename C::const_iterator it = pVal->begin();
		typename C::const_iterator end = pVal->end();
		for (; it != end; ++it, ++lIt)
		{
			strSize = it->size();
			if (strSize > static_cast<std::size_t>(size))
				throw LengthExceededException(Poco::format("SQLBindParameter(%s)", typeID));
			std::memcpy(_charPtrs[pos] + offset, it->c_str(), strSize);
			*lIt = static_cast<SQLLEN>(strSize);
			offset += size;
		}

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			SQL_C_CHAR,
			TypeInfo::sqlDataType<SQL_C_CHAR>(),
			getStringColSize(size),
			0,
			_charPtrs[pos],
			static_cast<SQLINTEGER>(size),
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "SQLBindParameter(std::vector<std::string>)");
		}
	}

	template <typename C>
	void bindImplContainerUTF16String(std::size_t pos, const C& val, Direction dir)
		/// Utility function to bind containers of strings.
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("String container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("Containers can only be bound immediately.");

		std::size_t length = val.size();
		if (0 == length)
			throw InvalidArgumentException("Empty container not allowed.");

		setParamSetSize(val.size());

		// the column size, the row length and the maximum field size count characters
		SQLINTEGER size = 0;
		if (!getColumnOrParameterSize(pos, size))
		{
			// without a size from the driver, the rows are as long as the longest
			// value (see below), limited by maxFieldSize, not DEFAULT_PARAM_SIZE
			size = static_cast<SQLINTEGER>((std::min)(_maxFieldSize,
				static_cast<std::size_t>((std::numeric_limits<SQLINTEGER>::max)())));
		}
		poco_assert(size > 0);

		if (static_cast<std::size_t>(size) == _maxFieldSize)
		{
			getMinValueSize(val, size);
			// accommodate for terminating zero
			if (static_cast<std::size_t>(size) != _maxFieldSize) ++size;
		}

		// BufferLength, the distance between the rows, counts bytes
		if (static_cast<std::size_t>(size) > static_cast<std::size_t>(std::numeric_limits<SQLINTEGER>::max()) / sizeof(UTF16Char))
			throw LengthExceededException("ODBC::Binder::bindImplContainerUTF16String:SQLBindParameter(std::vector<UTF16String>)");
		const SQLINTEGER rowLength = static_cast<SQLINTEGER>(static_cast<std::size_t>(size) * sizeof(UTF16Char));

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		if (_utf16CharPtrs.size() <= pos)
			_utf16CharPtrs.resize(pos + 1, nullptr);

		_utf16CharPtrs[pos] = static_cast<UTF16Char*>(Utility::allocArray(val.size(), static_cast<std::size_t>(size), sizeof(UTF16Char)));

		std::size_t strSize;
		std::size_t offset = 0;
		// every row is passed with its length in bytes, as in bindImplContainerString()
		LengthVec::iterator lIt = _vecLengthIndicator[pos]->begin();
		typename C::const_iterator it = val.begin();
		typename C::const_iterator end = val.end();
		for (; it != end; ++it, ++lIt)
		{
			strSize = it->size();
			if (strSize > static_cast<std::size_t>(size))
				throw LengthExceededException("ODBC::Binder::bindImplContainerUTF16String:SQLBindParameter(std::vector<UTF16String>)");
			std::memcpy(_utf16CharPtrs[pos] + offset, it->data(), strSize * sizeof(UTF16Char));
			*lIt = static_cast<SQLLEN>(strSize * sizeof(UTF16Char));
			offset += size;
		}

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			SQL_C_WCHAR,
			TypeInfo::sqlDataType<SQL_C_WCHAR>(),
			getStringColSize(size),
			0,
			_utf16CharPtrs[pos],
			rowLength,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerUTF16String:SQLBindParameter(std::vector<UTF16String>)");
		}
	}

	template <typename C>
	void bindImplContainerLOB(std::size_t pos, const C& val, Direction dir)
	{
		using LOBType = typename C::value_type;
		using CharType = typename LOBType::ValueType;

		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplContainerLOB():BLOB container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplContainerLOB():Containers can only be bound immediately.");

		std::size_t length = val.size();
		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplContainerLOB():Empty container not allowed.");

		setParamSetSize(length);

		std::size_t size = 0;

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		std::vector<SQLLEN>::iterator lIt = _vecLengthIndicator[pos]->begin();
		std::vector<SQLLEN>::iterator lEnd = _vecLengthIndicator[pos]->end();
		typename C::const_iterator cIt = val.begin();
		for (; lIt != lEnd; ++lIt, ++cIt)
		{
			std::size_t sz = cIt->size();
			if (sz > size) size = sz;
			*lIt = static_cast<SQLLEN>(sz);
		}

		// the row length is passed to SQLBindParameter() as ColumnSize and BufferLength
		if (size > static_cast<std::size_t>(std::numeric_limits<SQLINTEGER>::max()))
			throw LengthExceededException("ODBC::Binder::bindImplContainerLOB():SQLBindParameter(std::vector<BLOB>)");

		if (_charPtrs.size() <= pos)
			_charPtrs.resize(pos + 1, nullptr);

		_charPtrs[pos] = static_cast<char*>(Utility::allocArray(val.size(), size, sizeof(CharType)));

		std::size_t blobSize;
		std::size_t offset = 0;
		for (const auto& lob: val)
		{
			blobSize = lob.size();
			if (blobSize > size)
				throw LengthExceededException("ODBC::Binder::bindImplContainerLOB():SQLBindParameter(std::vector<BLOB>)");
			std::memcpy(_charPtrs[pos] + offset, lob.rawContent(), blobSize * sizeof(CharType));
			offset += size;
		}

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			SQL_PARAM_INPUT,
			SQL_C_BINARY,
			TypeInfo::sqlDataType<SQL_C_BINARY>(),
			static_cast<SQLUINTEGER>(size),
			0,
			_charPtrs[pos],
			static_cast<SQLINTEGER>(size),
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerLOB():SQLBindParameter(std::vector<BLOB>)");
		}
	}

	template<typename C>
	void bindImplContainerDate(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplContainerDate():Date vector parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplContainerDate():std::vector can only be bound immediately.");

		std::size_t length = val.size();

		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplContainerDate():Empty vector not allowed.");

		setParamSetSize(length);

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		if (_dateVecVec.size() <= pos)
		{
			_dateVecVec.resize(pos + 1, nullptr);
			_dateVecVec[pos] = new DateVec(length ? length : 1);
		}

		Utility::dateSync(*_dateVecVec[pos], val);

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_TYPE_DATE, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			SQL_C_TYPE_DATE,
			TypeInfo::sqlDataType<SQL_C_TYPE_DATE>(),
			colSize,
			decDigits,
			static_cast<SQLPOINTER>(&(*_dateVecVec[pos])[0]),
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerDate():SQLBindParameter(Date[])");
		}
	}

	template<typename C>
	void bindImplContainerTime(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplContainerTime():Time container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplContainerTime():Containers can only be bound immediately.");

		std::size_t length = val.size();
		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplContainerTime():Empty container not allowed.");

		setParamSetSize(val.size());

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		if (_timeVecVec.size() <= pos)
		{
			_timeVecVec.resize(pos + 1, nullptr);
			_timeVecVec[pos] = new TimeVec(length ? length : 1);
		}

		Utility::timeSync(*_timeVecVec[pos], val);

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_TYPE_TIME, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			SQL_C_TYPE_TIME,
			TypeInfo::sqlDataType<SQL_C_TYPE_TIME>(),
			colSize,
			decDigits,
			static_cast<SQLPOINTER>(&(*_timeVecVec[pos])[0]),
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerTime():SQLBindParameter(Time[])");
		}
	}

	template<typename C>
	void bindImplContainerDateTime(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplContainerDateTime():DateTime container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplContainerDateTime():Containers can only be bound immediately.");

		std::size_t length = val.size();

		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplContainerDateTime():Empty Containers not allowed.");

		setParamSetSize(length);

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1);
		}

		if (_dateTimeVecVec.size() <= pos)
		{
			_dateTimeVecVec.resize(pos + 1, nullptr);
			_dateTimeVecVec[pos] = new DateTimeVec(length ? length : 1);
		}

		Utility::dateTimeSync(*_dateTimeVecVec[pos], val);

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_TYPE_TIMESTAMP, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			SQL_C_TYPE_TIMESTAMP,
			TypeInfo::sqlDataType<SQL_C_TYPE_TIMESTAMP>(),
			colSize,
			decDigits,
			static_cast<SQLPOINTER>(&(*_dateTimeVecVec[pos])[0]),
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerDateTime():SQLBindParameter(Time[])");
		}
	}

	template<typename C>
	void bindImplContainerUUID(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplContainerUUID():UUID container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplContainerUUID():Containers can only be bound immediately.");

		std::size_t length = val.size();

		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplContainerUUID():Empty Containers not allowed.");

		setParamSetSize(length);

		SQLINTEGER size = 16; // UUID is fixed 16 bytes
		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length ? length : 1, size);
		}

		if (_charPtrs.size() <= pos)
			_charPtrs.resize(pos + 1, nullptr);

		const bool isGUID = hasGUIDType();
		_charPtrs[pos] = static_cast<char*>(Utility::allocArray(val.size(), static_cast<std::size_t>(size), sizeof(char)));
		std::size_t offset = 0;
		for (const auto& uuid: val)
		{
			if (isGUID)
			{
				SQLGUID guid;
				Utility::uuidSync(guid, uuid);
				std::memcpy(_charPtrs[pos] + offset, &guid, size);
			}
			else uuid.copyTo(_charPtrs[pos] + offset);
			offset += size;
		}

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_C_BINARY, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			toODBCDirection(dir),
			isGUID ? SQL_C_GUID : SQL_C_BINARY,
			SQL_GUID,
			colSize,
			decDigits,
			_charPtrs[pos],
			static_cast<SQLINTEGER>(size),
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplContainerUUID():SQLBindParameter(UUID[])");
		}
	}

	template<typename C>
	void bindImplNullContainer(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplNullContainer():Null container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplNullContainer():Container can only be bound immediately.");

		std::size_t length = val.size();
		poco_assert (length);

		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplNullContainer():Empty container not allowed.");

		setParamSetSize(length);

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length, SQL_NULL_DATA);
		}

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_C_CHAR, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			SQL_PARAM_INPUT,
			SQL_C_CHAR,
			TypeInfo::sqlDataType<SQL_C_CHAR>(),
			colSize,
			decDigits,
			nullptr,
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplNullContainer():SQLBindParameter()");
		}
	}

	template<typename C>
	void bindImplNullableContainer(std::size_t pos, const C& val, Direction dir)
	{
		if (isOutBound(dir) || !isInBound(dir))
			throw NotImplementedException("ODBC::Binder::bindImplNullContainer():Null container parameter type can only be inbound.");

		if (PB_IMMEDIATE != _paramBinding)
			throw InvalidAccessException("ODBC::Binder::bindImplNullContainer():Container can only be bound immediately.");

		std::size_t length = val.size();
		poco_assert (length);

		if (0 == length)
			throw InvalidArgumentException("ODBC::Binder::bindImplNullContainer():Empty container not allowed.");

		setParamSetSize(length);

		if (_vecLengthIndicator.size() <= pos)
		{
			_vecLengthIndicator.resize(pos + 1, nullptr);
			_vecLengthIndicator[pos] = new LengthVec(length, SQL_NULL_DATA);
			auto valIt = val.begin(), valEnd = val.end();
			auto lenIt = _vecLengthIndicator[pos]->begin(), lenEnd = _vecLengthIndicator[pos]->end();
			for (; valIt != valEnd && lenIt != lenEnd; ++valIt, ++lenIt)
			{
				if (valIt->isNull()) *lenIt = SQL_NULL_DATA;
				else *lenIt = Utility::sizeOf<C>();
			}

		}

		SQLINTEGER colSize = 0;
		SQLSMALLINT decDigits = 0;
		getColSizeAndPrecision(pos, SQL_C_CHAR, colSize, decDigits);

		if (Utility::isError(SQLBindParameter(_rStmt.handle(),
			static_cast<SQLUSMALLINT>(pos) + 1,
			SQL_PARAM_INPUT,
			SQL_C_CHAR,
			TypeInfo::sqlDataType<SQL_C_CHAR>(),
			colSize,
			decDigits,
			nullptr,
			0,
			&(*_vecLengthIndicator[pos])[0])))
		{
			throw StatementException(_rStmt.handle(), "ODBC::Binder::bindImplNullContainer():SQLBindParameter()");
		}
	}

	SQLUINTEGER getStringColSize(SQLUINTEGER columnSize);
		/// Returns the string column size.
		/// If the back end is not SQL Server, it returns
		/// the `columnSize` passed in.

	void getColSizeAndPrecision(std::size_t pos,
		SQLSMALLINT cDataType,
		SQLINTEGER& colSize,
		SQLSMALLINT& decDigits,
		std::size_t actualSize = 0);
		/// Used to retrieve column size and precision.
		/// Not all drivers cooperate with this inquiry under all circumstances
		/// This function runs for query and stored procedure parameters (in and
		/// out-bound). Some drivers, however, do not care about knowing this
		/// information to start with. For that reason, after all the attempts
		/// to discover the required values are unsuccessfully exhausted, the values
		/// are both set to zero and no exception is thrown.
		/// However, if the colSize is successfully retrieved and it is greater than
		/// session-wide maximum allowed field size, LengthExceededException is thrown.

	[[nodiscard]] bool hasGUIDType() const;
		/// Returns true if the data source has a GUID type. A UUID is then bound
		/// as SQLGUID, otherwise as 16 bytes in network byte order.

	void setParamSetSize(std::size_t length);
		/// Sets the parameter set size. Used for column-wise binding.

	bool getColumnOrParameterSize(std::size_t pos, SQLINTEGER& size);
		/// Fills the size the driver describes for the parameter into the 'size'
		/// argument, or, if it describes none, the size of the result column at
		/// the same position, or DEFAULT_PARAM_SIZE if neither can be obtained
		/// from the driver (see getParamSizeDirect()), limited to the maximum
		/// field size and to the largest SQLINTEGER. Returns false if the size
		/// is DEFAULT_PARAM_SIZE because the driver gave none.

	[[nodiscard]] std::size_t getParamSizeDirect(std::size_t pos);
		/// A "last ditch" attempt" to obtain parameter size directly from the driver.
		/// Returns 0 if it can not be obtained.

	void freeMemory();
		/// Frees all dynamically allocated memory resources.

	template<typename T>
	void getMinValueSize(T& val, SQLINTEGER& size)
		/// Some ODBC drivers return DB-wide maximum allowed size for variable size columns,
		/// rather than the allowed size for the actual column. In such cases, the length is
		/// automatically resized to the maximum field size allowed by the session.
		/// This function, in order to prevent unnecessary memory allocation, does further
		/// optimization, looking for the maximum length within supplied data container and
		/// uses the smaller of maximum found and maximum predefined data length.
		/// Lengths count characters, as column sizes do.
	{
		std::size_t maxSize = 0;
		for (const auto& element: val)
		{
			std::size_t sz = element.size();
			if (sz > _maxFieldSize)
				throw LengthExceededException("ODBC::Binder::getMinValueSize(%s, %d)", std::string(typeid(T).name()), static_cast<int>(size));

			if (sz == _maxFieldSize)
			{
				maxSize = 0;
				break;
			}

			if (sz < _maxFieldSize && sz > maxSize)
				maxSize = sz;
		}
		if (maxSize) size = static_cast<SQLINTEGER>(maxSize);
	}

	const StatementHandle& _rStmt;

	LengthPtrVec     _lengthIndicator;
	LengthVecVec     _vecLengthIndicator;

	ParamMap         _inParams;
	ParamMap         _outParams;
	ParameterBinding _paramBinding;

	DateMap          _dates;
	TimeMap          _times;
	TimestampMap     _timestamps;
	StringMap        _strings;
	UTF16StringMap   _utf16Strings;
	UUIDMap          _uuids;
	GUIDList         _guids;

	DateVecVec       _dateVecVec;
	TimeVecVec       _timeVecVec;
	DateTimeVecVec   _dateTimeVecVec;
	CharPtrVec       _charPtrs;
	UTF16CharPtrVec  _utf16CharPtrs;
	BoolPtrVec       _boolPtrs;
	const TypeInfo*  _pTypeInfo;
	SQLINTEGER       _paramSetSize = 0;
	std::size_t      _maxFieldSize;
	AnyVecVec        _containers;
	CharPtrVec       _transcodedStrings;
	bool             _detached = false;
};


//
// inlines
//
inline void Binder::bind(std::size_t pos, const Poco::Int8& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::Int8>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::Int8>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::Int8>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::UInt8& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_UTINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::UInt8>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_UTINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::UInt8>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_UTINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::UInt8>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_UTINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::Int16& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_SSHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::Int16>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_SSHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::Int16>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SSHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::Int16>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SSHORT, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::UInt16& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_USHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::UInt16>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_USHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::UInt16>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_USHORT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::UInt16>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_USHORT, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::Int32& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::Int32>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::Int32>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::Int32>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::UInt32& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_ULONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::UInt32>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_ULONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::UInt32>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_ULONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::UInt32>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_ULONG, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::Int64& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_SBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::Int64>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_SBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::Int64>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::Int64>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const Poco::UInt64& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_UBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::UInt64>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_UBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::UInt64>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_UBIGINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::UInt64>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_UBIGINT, dir);
}


#ifndef POCO_INT64_IS_LONG
inline void Binder::bind(std::size_t pos, const long& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const unsigned long& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<long>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<long>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SLONG, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<long>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_SLONG, dir);
}
#endif


inline void Binder::bind(std::size_t pos, const float& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_FLOAT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<float>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_FLOAT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<float>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_FLOAT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<float>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_FLOAT, dir);
}


inline void Binder::bind(std::size_t pos, const double& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_DOUBLE, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<double>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_DOUBLE, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<double>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_DOUBLE, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<double>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_DOUBLE, dir);
}


inline void Binder::bind(std::size_t pos, const bool& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_BIT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<bool>& val, Direction dir)
{
	bindImplContainerBool(pos, val, SQL_C_BIT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<bool>& val, Direction dir)
{
	bindImplContainerBool(pos, val, SQL_C_BIT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<bool>& val, Direction dir)
{
	bindImplContainerBool(pos, val, SQL_C_BIT, dir);
}


inline void Binder::bind(std::size_t pos, const char& val, Direction dir)
{
	bindImpl(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<char>& val, Direction dir)
{
	bindImplVec(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<char>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<char>& val, Direction dir)
{
	bindImplContainer(pos, val, SQL_C_STINYINT, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<std::string>& val, Direction dir)
{
	bindImplContainerString(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<std::string>& val, Direction dir)
{
	bindImplContainerString(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<std::string>& val, Direction dir)
{
	bindImplContainerString(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<UTF16String>& val, Direction dir)
{
	bindImplContainerUTF16String(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<UTF16String>& val, Direction dir)
{
	bindImplContainerUTF16String(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<UTF16String>& val, Direction dir)
{
	bindImplContainerUTF16String(pos, val, dir);
}

inline void Binder::bind(std::size_t pos, const BLOB& val, Direction dir)
{
	bindImplLOB<BLOB>(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const CLOB& val, Direction dir)
{
	bindImplLOB<CLOB>(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<BLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<BLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<BLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<CLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<CLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<CLOB>& val, Direction dir)
{
	bindImplContainerLOB(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Date>& val, Direction dir)
{
	bindImplContainerDate(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Date>& val, Direction dir)
{
	bindImplContainerDate(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Date>& val, Direction dir)
{
	bindImplContainerDate(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Time>& val, Direction dir)
{
	bindImplContainerTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Time>& val, Direction dir)
{
	bindImplContainerTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Time>& val, Direction dir)
{
	bindImplContainerTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<DateTime>& val, Direction dir)
{
	bindImplContainerDateTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<DateTime>& val, Direction dir)
{
	bindImplContainerDateTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<DateTime>& val, Direction dir)
{
	bindImplContainerDateTime(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<Poco::UUID>& val, Direction dir)
{
	bindImplContainerUUID(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<Poco::UUID>& val, Direction dir)
{
	bindImplContainerUUID(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<Poco::UUID>& val, Direction dir)
{
	bindImplContainerUUID(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::vector<NullData>& val, Direction dir)
{
	bindImplNullContainer(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::deque<NullData>& val, Direction dir)
{
	bindImplNullContainer(pos, val, dir);
}


inline void Binder::bind(std::size_t pos, const std::list<NullData>& val, Direction dir)
{
	bindImplNullContainer(pos, val, dir);
}


inline void Binder::setDataBinding(Binder::ParameterBinding binding)
{
	_paramBinding = binding;
}


inline Binder::ParameterBinding Binder::getDataBinding() const
{
	return _paramBinding;
}


} } } // namespace Poco::Data::ODBC


#endif // Data_ODBC_Binder_INCLUDED
