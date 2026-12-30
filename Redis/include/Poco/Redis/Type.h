//
// Type.h
//
// Library: Redis
// Package: Redis
// Module:  Type
//
// Definition of the Type class.
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Redis_Type_INCLUDED
#define Redis_Type_INCLUDED


#include "Poco/LineEndingConverter.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NumberParser.h"
#include "Poco/SharedPtr.h"
#include "Poco/Nullable.h"
#include "Poco/Redis/Redis.h"
#include "Poco/Redis/RedisStream.h"
#include "Poco/Redis/Exception.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <utility>


namespace Poco::Redis {


class Redis_API RedisType
	/// Base class for all Redis types. This class makes it possible to store
	/// element with different types in Array.
{
public:
	enum Types
	{
		REDIS_INTEGER,       /// Redis Integer
		REDIS_SIMPLE_STRING, /// Redis Simple String
		REDIS_BULK_STRING,   /// Redis Bulkstring
		REDIS_ARRAY,         /// Redis Array
		REDIS_ERROR          /// Redis Error
	};

	using Ptr = SharedPtr<RedisType>;

	RedisType();
		/// Creates the RedisType.

	virtual ~RedisType();
		/// Destroys the RedisType.

	[[nodiscard]] bool isArray() const;
		/// Returns true when the value is a Redis array.

	[[nodiscard]] bool isBulkString() const;
		/// Returns true when the value is a Redis bulkstring.

	[[nodiscard]] bool isError() const;
		/// Returns true when the value is a Redis error.

	[[nodiscard]] bool isInteger() const;
		/// Returns true when the value is a Redis integer (64 bit integer).

	[[nodiscard]] bool isSimpleString() const;
		/// Returns true when the value is a simple string.

	[[nodiscard]] virtual int type() const = 0;
		/// Returns the type of the value.

	virtual void read(RedisInputStream& input) = 0;
		/// Reads the value from the stream.

	[[nodiscard]] virtual std::string toString() const = 0;
		/// Converts the value to a RESP (REdis Serialization Protocol) string.

	[[nodiscard]] static RedisType::Ptr createRedisType(char marker);
		/// Create a Redis type based on the marker:
		///
		///     - '+': a simple string (std::string)
		///     - '-': an error (Error)
		///     - '$': a bulk string (BulkString)
		///     - '*': an array (Array)
		///     - ':': a signed 64 bit integer (Int64)
};


//
// inlines
//


inline bool RedisType::isArray() const
{
	return type() == REDIS_ARRAY;
}


inline bool RedisType::isBulkString() const
{
	return type() == REDIS_BULK_STRING;
}


inline bool RedisType::isError() const
{
	return type() == REDIS_ERROR;
}


inline bool RedisType::isInteger() const
{
	return type() == REDIS_INTEGER;
}


inline bool RedisType::isSimpleString() const
{
	return type() == REDIS_SIMPLE_STRING;
}


template<typename T>
struct RedisTypeTraits
{
};


template<>
struct RedisTypeTraits<Int64>
{
	static constexpr int TypeId = RedisType::REDIS_INTEGER;

	static constexpr char marker = ':';

	static std::string toString(const Int64& value)
	{
		return marker + NumberFormatter::format(value) + "\r\n";
	}

	static void read(RedisInputStream& input, Int64& value)
	{
		std::string number = input.getline();
		value = NumberParser::parse64(number);
	}
};


template<>
struct RedisTypeTraits<std::string>
{
	static constexpr int TypeId = RedisType::REDIS_SIMPLE_STRING;

	static constexpr char marker = '+';

	static std::string toString(const std::string& value)
	{
		return marker + value + LineEnding::NEWLINE_CRLF;
	}

	static void read(RedisInputStream& input, std::string& value)
	{
		value = input.getline();
	}
};


using BulkString = Nullable<std::string>;
	/// A bulk string is a string that can contain a NULL value.
	/// So, BulkString is an alias for Nullable<std::string>.


template<>
struct RedisTypeTraits<BulkString>
{
	static constexpr int TypeId = RedisType::REDIS_BULK_STRING;

	static constexpr char marker = '$';

	static std::string toString(const BulkString& value)
	{
		if ( value.isNull() )
		{
			return marker + std::string("-1") + LineEnding::NEWLINE_CRLF;
		}
		else
		{
			const std::string& s = value.value();
			return marker
				+ NumberFormatter::format(s.length())
				+ LineEnding::NEWLINE_CRLF
				+ s
				+ LineEnding::NEWLINE_CRLF;
		}
	}

	static void read(RedisInputStream& input, BulkString& value)
	{
		value.clear();

		const std::string line = input.getline();
		const Int64 length = NumberParser::parse64(line);

		if (length >= 0)
		{
			// The allocation follows the bytes received, not the declared length;
			// see the reply checks of RedisInputStream.
			constexpr Int64 READ_CHUNK_SIZE = 64 * 1024;
			std::string s;
			for (Int64 remaining = length; remaining > 0; )
			{
				const auto chunkSize = static_cast<std::streamsize>(std::min(remaining, READ_CHUNK_SIZE));
				const std::size_t offset = s.size();
				s.resize(offset + static_cast<std::size_t>(chunkSize));
				input.read(s.data() + offset, chunkSize);
				if (input.gcount() != chunkSize)
				{
					throw RedisException("Incomplete bulk string reply from Redis server: received "
						+ NumberFormatter::format(length - remaining + input.gcount())
						+ " of " + NumberFormatter::format(length) + " bytes");
				}
				remaining -= chunkSize;
			}
			// Exactly CRLF: with a length one byte too long, getline() would accept the LF that remains.
			std::array<char, 2> terminator{};
			input.read(terminator.data(), static_cast<std::streamsize>(terminator.size()));
			if (std::string_view(terminator.data(), static_cast<std::size_t>(input.gcount())) != LineEnding::NEWLINE_CRLF)
			{
				throw RedisException("Bulk string reply from Redis server does not end after its "
					+ NumberFormatter::format(length) + " bytes");
			}
			value.assign(std::move(s));
		}
	}
};


template<typename T>
class Type: public RedisType
	/// Template class for all Redis types. This class will use
	/// RedisTypeTraits structure for calling the type specific code.
{
public:
	Type() = default;
		/// Creates the Type.

	explicit Type(const T& t) : _value(t)
		/// Creates the Type from another one.
	{
	}

	Type(const Type& copy) = default;
		/// Creates the Type by copying another one.

	~Type() override = default;
		/// Destroys the Type.

	[[nodiscard]] int type() const override
		/// Returns the type of the value
	{
		return RedisTypeTraits<T>::TypeId;
	}

	void read(RedisInputStream& socket) override
		/// Reads the value from the stream (RESP).
	{
		RedisTypeTraits<T>::read(socket, _value);
	}

	[[nodiscard]] std::string toString() const override
		/// Converts the value to a string based on the RESP protocol.
	{
		return RedisTypeTraits<T>::toString(_value);
	}

	T& value()
		/// Returns the value
	{
		return _value;
	}

	[[nodiscard]] const T& value() const
		/// Returns a const value
	{
		return _value;
	}

private:
	T _value;
};


} // namespace Poco::Redis


#endif // Redis_Type_INCLUDED
