//
// DescriptorSet.h
//
// Library: Net
// Package: Sockets
// Module:  DescriptorSet
//
// Definition of the functions that access the descriptor sets of select().
//
// Copyright (c) 2027, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_DescriptorSet_INCLUDED
#define Net_DescriptorSet_INCLUDED


#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketDefs.h"


namespace Poco::Net {


//
// For systems where an fd_set is a bit field: FD_SET() and FD_ISSET() access
// memory outside of it for a descriptor that is not below FD_SETSIZE.
//


[[nodiscard]] inline bool fitsInSet(poco_socket_t fd)
	/// Returns true if an fd_set can hold the descriptor.
{
	return fd >= 0 && fd < static_cast<poco_socket_t>(FD_SETSIZE);
}


inline void checkSetSize(poco_socket_t fd)
	/// Throws an InvalidSocketException if an fd_set cannot hold the descriptor.
{
	if (!fitsInSet(fd)) throw InvalidSocketException("descriptor not below FD_SETSIZE", fd);
}


inline void addToSet(poco_socket_t fd, fd_set& set)
	/// Adds the descriptor to the set. Throws an InvalidSocketException if
	/// the set cannot hold it.
{
	checkSetSize(fd);
	FD_SET(fd, &set);
}


[[nodiscard]] inline bool isInSet(poco_socket_t fd, const fd_set& set)
	/// Returns true if the descriptor is in the set.
{
	return fitsInSet(fd) && FD_ISSET(fd, &set);
}


} // namespace Poco::Net


#endif // Net_DescriptorSet_INCLUDED
