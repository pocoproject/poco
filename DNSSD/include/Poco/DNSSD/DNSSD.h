//
// DNSSD.h
//
// $Id: //poco/1.7/DNSSD/include/Poco/DNSSD/DNSSD.h#1 $
//
// Library: DNSSD
// Package: Core
// Module:  DNSSD
//
// Basic definitions for the Poco DNSSD library.
// This file must be the first file included by every other DNSSD
// header file.
//
// Copyright (c) 2006-2024, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DNSSD_DNSSD_INCLUDED
#define DNSSD_DNSSD_INCLUDED


#include "Poco/Poco.h"


//
// DNSSD_EXPORTS is defined only while this library is compiled (see POCO_API_EXPORT in Poco/Foundation.h).
//
#if defined(DNSSD_EXPORTS)
	#define DNSSD_API POCO_API_EXPORT
#else
	#define DNSSD_API POCO_API_IMPORT
#endif


#if defined(_MSC_VER) && !defined(POCO_LIB_SUFFIX)
	#if defined(POCO_DLL)
		#if defined(_DEBUG)
			#define POCO_LIB_SUFFIX "d.lib"
		#else
			#define POCO_LIB_SUFFIX ".lib"
		#endif
	#elif defined(_DLL)
		#if defined(_DEBUG)
			#define POCO_LIB_SUFFIX "mdd.lib"
		#else
			#define POCO_LIB_SUFFIX "md.lib"
		#endif
	#else
		#if defined(_DEBUG)
			#define POCO_LIB_SUFFIX "mtd.lib"
		#else
			#define POCO_LIB_SUFFIX "mt.lib"
		#endif
	#endif
#endif


#if defined(_MSC_VER)
	#if !defined(POCO_NO_AUTOMATIC_LIBS) && !defined(DNSSD_EXPORTS)
		#pragma comment(lib, "PocoDNSSD" POCO_LIB_SUFFIX)
	#endif
#endif


namespace Poco::DNSSD {


enum HandleType
{
	SD_SERVICE_HANDLE = 1,
	SD_RECORD_HANDLE  = 2,
	SD_BROWSE_HANDLE  = 3
};


template <typename Base, int Type, Base Invalid>
class OpaqueHandle
{
public:
	static constexpr int TYPE = Type;

	OpaqueHandle():
		_h(Invalid),
		_subtype(0)
	{
	}

	explicit OpaqueHandle(Base h, int subtype = 0):
		_h(h),
		_subtype(subtype)
	{
	}

	template <typename T>
	explicit OpaqueHandle(T h, int subtype = 0):
		_h(reinterpret_cast<Base>(h)),
		_subtype(subtype)
	{
	}

	~OpaqueHandle() = default;

	[[nodiscard]] int subtype() const
	{
		return _subtype;
	}

	template <typename T>
	[[nodiscard]] T cast() const
	{
		return reinterpret_cast<T>(_h);
	}

	[[nodiscard]] bool operator == (const OpaqueHandle& other) const
	{
		return _h == other._h;
	}

	[[nodiscard]] bool operator != (const OpaqueHandle& other) const
	{
		return _h != other._h;
	}

	[[nodiscard]] bool operator <= (const OpaqueHandle& other) const
	{
		return _h <= other._h;
	}

	[[nodiscard]] bool operator < (const OpaqueHandle& other) const
	{
		return _h < other._h;
	}

	[[nodiscard]] bool operator >= (const OpaqueHandle& other) const
	{
		return _h >= other._h;
	}

	[[nodiscard]] bool operator > (const OpaqueHandle& other) const
	{
		return _h > other._h;
	}

	void reset()
	{
		_h = Invalid;
	}

	[[nodiscard]] bool isValid() const
	{
		return _h != Invalid;
	}

	[[nodiscard]] bool isNull() const
	{
		return _h == Invalid;
	}

private:
	Base _h;
	int  _subtype;
};


using ServiceHandle = OpaqueHandle<Poco::IntPtr, SD_SERVICE_HANDLE, 0>;
using RecordHandle = OpaqueHandle<Poco::IntPtr, SD_RECORD_HANDLE, 0>;
using BrowseHandle = OpaqueHandle<Poco::IntPtr, SD_BROWSE_HANDLE, 0>;


} // namespace Poco::DNSSD


#endif // DNSSD_DNSSD_INCLUDED
