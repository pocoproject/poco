//
// ULIDGenerator.cpp
//
// Library: Foundation
// Package: ULID
// Module:  ULID
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/ULIDGenerator.h"
#include "Poco/RandomStream.h"
#include "Poco/ByteOrder.h"
#include "Poco/Exception.h"
#include <cstring>
#include <utility>


namespace Poco {


namespace {


[[nodiscard]] std::pair<UInt16, UInt64> randomPart()
	/// Returns the 80 random bits of a ULID from the random source of the system.
{
	UInt8 bytes[sizeof(UInt16) + sizeof(UInt64)];
	RandomBuf::fillFromSystem(bytes, sizeof(bytes));
	UInt16 hi = 0;
	std::memcpy(&hi, bytes, sizeof(hi));
	UInt64 lo = 0;
	std::memcpy(&lo, bytes + sizeof(hi), sizeof(lo));
	return {ByteOrder::fromNetwork(hi), ByteOrder::fromNetwork(lo)};
}


} // namespace


ULIDGenerator::ULIDGenerator() = default;


ULIDGenerator::~ULIDGenerator() = default;


ULID ULIDGenerator::create()
{
	Poco::Timestamp now;
	Poco::UInt64 time = now.epochMicroseconds()/1000;
	Poco::UInt16 lastRandomHi;
	Poco::UInt64 lastRandomLo;

	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		while (true)
		{
			if (time == _lastTime)
			{
				if (++_lastRandomLo == 0) 
				{
					if (++_lastRandomHi == 0)
					{
						// random overflow, wait until next millisecond
						Poco::UInt64 ntime = time;
						while (ntime == time)
						{
							now.update();
							ntime = now.epochMicroseconds()/1000;
						}
						time = ntime;
						continue;
					}
				}
			}
			else
			{
				const auto [randomHi, randomLo] = randomPart();
				_lastTime = time;
				_lastRandomHi = randomHi;
				_lastRandomLo = randomLo;
			}
			lastRandomHi = _lastRandomHi;
			lastRandomLo = _lastRandomLo;
			break;
		}
	}

	return ULID(time, lastRandomHi, lastRandomLo);
}


ULID ULIDGenerator::create(UInt64 time)
{
	Poco::UInt16 lastRandomHi;
	Poco::UInt64 lastRandomLo;

	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (time == _lastTime)
		{
			if (++_lastRandomLo == 0) 
			{
				if (++_lastRandomHi == 0) throw RuntimeException("Too many ULIDs created in a single millisecond");
			}
		}
		else
		{
			const auto [randomHi, randomLo] = randomPart();
			_lastTime = time;
			_lastRandomHi = randomHi;
			_lastRandomLo = randomLo;
		}
		lastRandomHi = _lastRandomHi;
		lastRandomLo = _lastRandomLo;
	}

	return ULID(time, lastRandomHi, lastRandomLo);
}


ULIDGenerator& ULIDGenerator::defaultGenerator()
{
	static ULIDGenerator gen;
	return gen;
}


} // namespace Poco
