//
// BSON.h
//
// Library: BSON
// Package: BSON
// Module:  BSON
//
// Basic definitions for the Poco BSON library.
// This file must be the first file included by every other BSON
// header file.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_BSON_INCLUDED
#define BSON_BSON_INCLUDED


#include "Poco/Foundation.h"


//
// PocoBSON_EXPORTS is defined only while this library is compiled (see POCO_API_EXPORT in Poco/Foundation.h).
// The macro is not named BSON_API: libbson defines that name, and an application may include both.
//
#if defined(PocoBSON_EXPORTS)
	#define PocoBSON_API POCO_API_EXPORT
#else
	#define PocoBSON_API POCO_API_IMPORT
#endif


//
// Automatically link BSON library.
//
#if defined(_MSC_VER)
	#if !defined(POCO_NO_AUTOMATIC_LIBS) && !defined(PocoBSON_EXPORTS)
		#pragma comment(lib, "PocoBSON" POCO_LIB_SUFFIX)
	#endif
#endif


#endif // BSON_BSON_INCLUDED
