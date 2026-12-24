//
// AbstractConfiguration.cpp
//
// Library: Util
// Package: Configuration
// Module:  AbstractConfiguration
//
// Copyright (c) 2004-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Util/ConfigurationView.h"
#include "Poco/Util/LocalConfigurationView.h"
#include "Poco/Exception.h"
#include "Poco/NumberParser.h"
#include "Poco/NumberFormatter.h"
#include "Poco/String.h"
#include <cstddef>
#include <map>
#include <optional>
#include <utility>


using Poco::Mutex;
using Poco::NotFoundException;
using Poco::SyntaxException;
using Poco::CircularReferenceException;
using Poco::DataException;
using Poco::NumberParser;
using Poco::NumberFormatter;
using Poco::icompare;


namespace Poco::Util {


AbstractConfiguration::AbstractConfiguration():
	_depth(0),
	_eventsEnabled(true)
{
}


bool AbstractConfiguration::hasProperty(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	return getRaw(key, value);
}


bool AbstractConfiguration::hasOption(const std::string& key) const
{
	return hasProperty(key);
}


bool AbstractConfiguration::has(const std::string& key) const
{
	return hasProperty(key);
}


std::string AbstractConfiguration::getString(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return internalExpand(value);
	else
		throw NotFoundException(key);
}


std::string AbstractConfiguration::getString(const std::string& key, const std::string& defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return internalExpand(value);
	else
		return defaultValue;
}


std::string AbstractConfiguration::getRawString(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return value;
	else
		throw NotFoundException(key);
}


std::string AbstractConfiguration::getRawString(const std::string& key, const std::string& defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return value;
	else
		return defaultValue;
}


int AbstractConfiguration::getInt(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt(internalExpand(value));
	else
		throw NotFoundException(key);
}


int AbstractConfiguration::getInt(const std::string& key, int defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt(internalExpand(value));
	else
		return defaultValue;
}


unsigned AbstractConfiguration::getUInt(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt(internalExpand(value));
	else
		throw NotFoundException(key);
}


unsigned AbstractConfiguration::getUInt(const std::string& key, unsigned defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt(internalExpand(value));
	else
		return defaultValue;
}


Poco::Int16 AbstractConfiguration::getInt16(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt16(internalExpand(value));
	else
		throw NotFoundException(key);
}


Poco::Int16 AbstractConfiguration::getInt16(const std::string& key, Poco::Int16 defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt16(internalExpand(value));
	else
		return defaultValue;
}


Poco::UInt16 AbstractConfiguration::getUInt16(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt16(internalExpand(value));
	else
		throw NotFoundException(key);
}


Poco::UInt16 AbstractConfiguration::getUInt16(const std::string& key, Poco::UInt16 defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt16(internalExpand(value));
	else
		return defaultValue;
}


#if defined(POCO_HAVE_INT64)


Int64 AbstractConfiguration::getInt64(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt64(internalExpand(value));
	else
		throw NotFoundException(key);
}


Int64 AbstractConfiguration::getInt64(const std::string& key, Int64 defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseInt64(internalExpand(value));
	else
		return defaultValue;
}


UInt64 AbstractConfiguration::getUInt64(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt64(internalExpand(value));
	else
		throw NotFoundException(key);
}


UInt64 AbstractConfiguration::getUInt64(const std::string& key, UInt64 defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseUInt64(internalExpand(value));
	else
		return defaultValue;
}


#endif // defined(POCO_HAVE_INT64)


double AbstractConfiguration::getDouble(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return NumberParser::parseFloat(internalExpand(value));
	else
		throw NotFoundException(key);
}


double AbstractConfiguration::getDouble(const std::string& key, double defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return NumberParser::parseFloat(internalExpand(value));
	else
		return defaultValue;
}


bool AbstractConfiguration::getBool(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseBool(internalExpand(value));
	else
		throw NotFoundException(key);
}


bool AbstractConfiguration::getBool(const std::string& key, bool defaultValue) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string value;
	if (getRaw(key, value))
		return parseBool(internalExpand(value));
	else
		return defaultValue;
}


void AbstractConfiguration::setString(const std::string& key, const std::string& value)
{
	setRawWithEvent(key, value);
}


void AbstractConfiguration::setInt(const std::string& key, int value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setUInt(const std::string& key, unsigned int value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setInt16(const std::string& key, Poco::Int16 value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setUInt16(const std::string& key, Poco::UInt16 value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setInt32(const std::string& key, Poco::Int32 value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setUInt32(const std::string& key, Poco::UInt32 value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


#if defined(POCO_HAVE_INT64)


void AbstractConfiguration::setInt64(const std::string& key, Int64 value)
{
	Mutex::ScopedLock lock(_mutex);

	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setUInt64(const std::string& key, UInt64 value)
{
	Mutex::ScopedLock lock(_mutex);

	setRawWithEvent(key, NumberFormatter::format(value));
}


#endif // defined(POCO_HAVE_INT64)


void AbstractConfiguration::setDouble(const std::string& key, double value)
{
	setRawWithEvent(key, NumberFormatter::format(value));
}


void AbstractConfiguration::setBool(const std::string& key, bool value)
{
	setRawWithEvent(key, value ? "true" : "false");
}


AbstractConfiguration::Keys AbstractConfiguration::keys(const std::string& key) const
{
	Mutex::ScopedLock lock(_mutex);

	Keys range;
	enumerate(key, range);
	return range;
}


void AbstractConfiguration::keys(Keys& range) const
{
	Mutex::ScopedLock lock(_mutex);

	std::string key;
	range.clear();
	enumerate(key, range);
}


void AbstractConfiguration::keys(const std::string& key, Keys& range) const
{
	Mutex::ScopedLock lock(_mutex);

	range.clear();
	enumerate(key, range);
}


const AbstractConfiguration::Ptr AbstractConfiguration::createView(const std::string& prefix) const
{
	return new ConfigurationView(prefix, AbstractConfiguration::Ptr(const_cast<AbstractConfiguration*>(this), true));
}


AbstractConfiguration::Ptr AbstractConfiguration::createView(const std::string& prefix)
{
	return new ConfigurationView(prefix, AbstractConfiguration::Ptr(this, true));
}


const AbstractConfiguration::Ptr AbstractConfiguration::createLocalView(const std::string& prefix) const
{
	return new LocalConfigurationView(prefix, AbstractConfiguration::Ptr(const_cast<AbstractConfiguration*>(this), true));
}


AbstractConfiguration::Ptr AbstractConfiguration::createLocalView(const std::string& prefix)
{
	return new LocalConfigurationView(prefix, AbstractConfiguration::Ptr(this, true));
}


namespace
{
	constexpr int MAX_REFERENCE_DEPTH = 10;
	constexpr int MAX_RESOLVED_REFERENCES = 1000;
	// Bounds the text that resolved references add to one value.
	constexpr std::size_t MAX_EXPANDED_SIZE = 1024*1024;
	// Bound the work for referenced values that add little or no text.
	constexpr int MAX_UNRESOLVED_REFERENCES = 10000;
	constexpr std::size_t MAX_PARSED_SIZE = 2*1024*1024;

	class AutoCounter
	{
	public:
		explicit AutoCounter(int& count): _count(count)
		{
			++_count;
		}

		~AutoCounter()
		{
			--_count;
		}

	private:
		int& _count;
	};
}


struct AbstractConfiguration::Expansion
	/// The state of the expansion of one value, shared by all nesting levels.
{
	const int depth;
		/// The value of _depth for the expanded value itself.
	int resolvedReferences = 0;
	int unresolvedReferences = 0;
		/// Counts only the references in referenced values.
	std::size_t expandedSize = 0;
		/// The size of the text that references add to the value.
	std::size_t parsedSize = 0;
		/// The size of the referenced values, counted at each reference.
	std::map<std::string, std::optional<std::string>> values{};
		/// The raw values of the referenced properties. A property that
		/// does not exist has no value.
};


std::string AbstractConfiguration::expand(const std::string& value) const
{
	Mutex::ScopedLock lock(_mutex);

	return internalExpand(value);
}


void AbstractConfiguration::remove(const std::string& key)
{
	if (_eventsEnabled)
	{
		propertyRemoving(this, key);
	}
	{

		Mutex::ScopedLock lock(_mutex);
		removeRaw(key);
	}
	if (_eventsEnabled)
	{
		propertyRemoved(this, key);
	}
}


void AbstractConfiguration::enableEvents(bool enable)
{
	_eventsEnabled = enable;
}


bool AbstractConfiguration::eventsEnabled() const
{
	return _eventsEnabled;
}


void AbstractConfiguration::removeRaw(const std::string& key)
{
	throw Poco::NotImplementedException("removeRaw()");
}


std::string AbstractConfiguration::internalExpand(const std::string& value) const
{
	AutoCounter counter(_depth);
	if (_depth > MAX_REFERENCE_DEPTH) throw CircularReferenceException("Too many property references encountered");
	std::string::const_iterator it  = value.begin();
	std::string::const_iterator end = value.end();
	while (it != end && *it != '$') ++it;
	if (it == end) return value;

	std::string result(value.begin(), it);
	Expansion expansion{_depth};
	uncheckedExpand(it, end, result, expansion);
	return result;
}


void AbstractConfiguration::uncheckedExpand(std::string::const_iterator it, std::string::const_iterator end, std::string& result, Expansion& expansion) const
{
	while (it != end)
	{
		if (*it == '$')
		{
			++it;
			if (it != end && *it == '{')
			{
				++it;
				std::string prop;
				std::string deflt;
				bool haveDefault = false;
				while (it != end && *it != '}')
				{
					if (*it == ':')
					{
						++it;
						if (it != end && *it == '-')
						{
							haveDefault = true;
							++it;
							while (it != end && *it != '}') deflt += *it++;
						}
						else prop += ':';
					}
					else prop += *it++;
				}
				if (it != end) ++it;
				// A lookup can be expensive, for example in a large XML document.
				const auto [itValue, isNew] = expansion.values.try_emplace(std::move(prop));
				auto& [name, propValue] = *itValue;
				if (isNew)
				{
					std::string rawValue;
					if (getRaw(name, rawValue)) propValue = std::move(rawValue);
				}
				if (propValue.has_value())
				{
					// The depth limit alone does not bound the work: values with k references
					// each, nested to the maximum depth, cause k^MAX_REFERENCE_DEPTH lookups.
					if (++expansion.resolvedReferences > MAX_RESOLVED_REFERENCES) throw CircularReferenceException("Too many property references encountered");
					// The nested expansion has counted the text of its own references, which is
					// part of the text that this reference adds.
					const std::size_t sizeBefore = expansion.expandedSize;
					const std::size_t resultLength = result.size();
					AutoCounter counter(_depth);
					if (_depth > MAX_REFERENCE_DEPTH) throw CircularReferenceException("Too many property references encountered");
					expansion.parsedSize += propValue->size();
					if (expansion.parsedSize > MAX_PARSED_SIZE) throw DataException("Referenced property values too long");
					uncheckedExpand(propValue->begin(), propValue->end(), result, expansion);
					expansion.expandedSize = sizeBefore + (result.size() - resultLength);
					if (expansion.expandedSize > MAX_EXPANDED_SIZE) throw DataException("Expanded property value too long");
				}
				else if (_depth > expansion.depth && ++expansion.unresolvedReferences > MAX_UNRESOLVED_REFERENCES)
				{
					throw CircularReferenceException("Too many property references encountered");
				}
				else if (haveDefault)
				{
					result.append(deflt);
				}
				else
				{
					result.append("${");
					result.append(name);
					result.append("}");
				}
			}
			else result += '$';
		}
		else result += *it++;
	}
}


int AbstractConfiguration::parseInt(const std::string& value)
{
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		return static_cast<int>(NumberParser::parseHex(value));
	else
		return NumberParser::parse(value);
}


unsigned AbstractConfiguration::parseUInt(const std::string& value)
{
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		return NumberParser::parseHex(value);
	else
		return NumberParser::parseUnsigned(value);
}


Poco::Int16 AbstractConfiguration::parseInt16(const std::string& value)
{
	int intValue = 0;
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		intValue = static_cast<int>(NumberParser::parseHex(value));
	else
		intValue = NumberParser::parse(value);
	if (intValue >= -32768 && intValue <= 32767)
		return static_cast<Poco::Int16>(intValue);
	else
		throw Poco::RangeException("Not a valid 16-bit integer value", value);
}


Poco::UInt16 AbstractConfiguration::parseUInt16(const std::string& value)
{
	unsigned uintValue;
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		uintValue = NumberParser::parseHex(value);
	else
		uintValue = NumberParser::parseUnsigned(value);
	if (uintValue <= 65535)
		return static_cast<Poco::UInt16>(uintValue);
	else
		throw Poco::RangeException("Not a valid unsigned 16-bit integer value", value);
}


Int64 AbstractConfiguration::parseInt64(const std::string& value)
{
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		return static_cast<Int64>(NumberParser::parseHex64(value));
	else
		return NumberParser::parse64(value);
}


UInt64 AbstractConfiguration::parseUInt64(const std::string& value)
{
	if ((value.compare(0, 2, "0x") == 0) || (value.compare(0, 2, "0X") == 0))
		return NumberParser::parseHex64(value);
	else
		return NumberParser::parseUnsigned64(value);
}


bool AbstractConfiguration::parseBool(const std::string& value)
{
	int n;
	if (NumberParser::tryParse(value, n))
		return n != 0;
	else if (icompare(value, "true") == 0)
		return true;
	else if (icompare(value, "yes") == 0)
		return true;
	else if (icompare(value, "on") == 0)
		return true;
	else if (icompare(value, "false") == 0)
		return false;
	else if (icompare(value, "no") == 0)
		return false;
	else if (icompare(value, "off") == 0)
		return false;
	else
		throw SyntaxException("Cannot convert to boolean", value);
}


void AbstractConfiguration::setRawWithEvent(const std::string& key, std::string value)
{
	KeyValue kv(key, value);
	if (_eventsEnabled)
	{
		propertyChanging(this, kv);
	}
	{
		Mutex::ScopedLock lock(_mutex);
		setRaw(key, value);
	}
	if (_eventsEnabled)
	{
		propertyChanged(this, kv);
	}
}


AbstractConfiguration::~AbstractConfiguration() = default;


} // namespace Poco::Util


template class Poco::BasicEvent<Poco::Util::AbstractConfiguration::KeyValue, Poco::FastMutex>;
template class Poco::BasicEvent<const Poco::Util::AbstractConfiguration::KeyValue, Poco::FastMutex>;
