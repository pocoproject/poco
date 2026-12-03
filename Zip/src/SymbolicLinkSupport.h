//
// SymbolicLinkSupport.h
//
// Library: Zip
// Package: Zip
// Module:  SymbolicLinkSupport
//
// Definition of the POCO_ZIP_HAVE_SYMBOLIC_LINKS macro, defined on the
// platforms where the Zip library reads and creates symbolic links.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_SymbolicLinkSupport_INCLUDED
#define Zip_SymbolicLinkSupport_INCLUDED


#include "Poco/Zip/Zip.h"


#if defined(POCO_OS_FAMILY_UNIX) && POCO_OS != POCO_OS_VXWORKS
#define POCO_ZIP_HAVE_SYMBOLIC_LINKS 1
#endif


#endif // Zip_SymbolicLinkSupport_INCLUDED
