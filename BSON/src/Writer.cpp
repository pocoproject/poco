//
// Writer.cpp
//
// Library: BSON
// Package: BSON
// Module:  Writer
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Writer.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <limits>
#include <new>
#include <string>


namespace Poco::BSON {


Writer::Writer() noexcept
{
	// Not in the initializer list, where the uninitialized _inlineBuffer would count as used.
	_data = _inlineBuffer.data();
}


Writer::Writer(std::size_t capacity):
	Writer()
{
	if (capacity > INLINE_CAPACITY)
		reallocate(capacity);
}


Writer::Writer(Writer&& other) noexcept:
	Writer()
{
	*this = std::move(other);
}


Writer& Writer::operator = (Writer&& other) noexcept
{
	if (&other != this)
	{
		_heap = std::move(other._heap);
		_size = other._size;
		_capacity = other._capacity;
		if (_heap != nullptr)
		{
			_data = _heap.get();
		}
		else
		{
			_data = _inlineBuffer.data();
			std::memcpy(_data, other._inlineBuffer.data(), _size);
		}
		other._data = other._inlineBuffer.data();
		other._size = 0;
		other._capacity = INLINE_CAPACITY;
	}
	return *this;
}


Writer::~Writer() = default;


std::unique_ptr<char[]> Writer::reallocate(std::size_t bytes)
{
	if (bytes > std::numeric_limits<std::size_t>::max() - _size)
		throw std::bad_alloc();
	const std::size_t capacity = std::max(2 * _capacity, _size + bytes);
	auto pData = std::make_unique_for_overwrite<char[]>(capacity);
	std::memcpy(pData.get(), _data, _size);
	_heap.swap(pData);
	_data = _heap.get();
	_capacity = capacity;
	return pData;
}


void Writer::throwNullCharacter()
{
	throw Poco::InvalidArgumentException("BSON name or regular expression contains a null character");
}


void Writer::throwTooLarge(std::size_t size)
{
	throw Poco::RangeException("BSON size of " + std::to_string(size) + " bytes exceeds the maximum of " +
		std::to_string(MAX_SIZE) + " bytes");
}


} // namespace Poco::BSON
