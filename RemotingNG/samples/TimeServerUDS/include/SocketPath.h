//
// SocketPath.h
//
// Functions for the paths of the UNIX domain sockets of the time server and its client.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketPath_INCLUDED
#define SocketPath_INCLUDED


#include "Poco/Net/SocketAddress.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/Path.h"
#include <cstddef>
#include <string>


namespace Services {


inline constexpr std::size_t MAX_SOCKET_PATH_LENGTH = sizeof(sockaddr_un::sun_path) - 1;
	/// The largest length of the path of a UNIX domain socket.


inline std::string defaultSocketPath()
	/// Returns the path of the server's socket in the temp directory
	/// of the user, where other users cannot create files.
{
	return Poco::Path::tempHome() + "TimeServer.sock";
}


inline std::string socketPath(const std::string& path)
	/// Returns the given path of a socket as an absolute path.
	/// Throws an InvalidArgumentException if it is too long.
{
	const std::string result = Poco::Path(path).absolute().toString();
	if (result.size() > MAX_SOCKET_PATH_LENGTH)
		throw Poco::InvalidArgumentException(Poco::format("The path of a socket must not exceed %z characters", MAX_SOCKET_PATH_LENGTH), result);
	return result;
}


} // namespace Services


#endif // SocketPath_INCLUDED
