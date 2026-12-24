//
// ApacheConnector.h
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ApacheConnector_ApacheConnector_INCLUDED
#define ApacheConnector_ApacheConnector_INCLUDED


#include <string>


struct apr_file_t;
struct request_rec;
class ApacheServerRequest;


class ApacheRequestRec
	/// This class wraps an Apache request_rec.
{
public:
	explicit ApacheRequestRec(request_rec* _pRec);
		/// Creates the ApacheRequestRec;

	[[nodiscard]] bool haveRequestBody();
		/// Returns true if the request contains a body.

	int readRequest(char* buffer, int length);
		/// Read up to length bytes from request body into buffer.
		/// Returns the number of bytes read, 0 if eof or -1 if an error occured.

	void writeResponse(const char* buffer, int length);
		/// Writes the given characters as response to the given request_rec.

	void addHeader(const std::string& key, const std::string& value);
		/// Adds the given key / value pair to the outgoing headers of the
		/// http response. The value of a Connection header is appended to
		/// the one that Apache has set.

	void setContentType(const std::string& mediaType);
		/// Sets the response content type.

	void sendErrorResponse(int status);
		/// Sends an error response with the given HTTP status code.

	void abortResponse();
		/// Ends an incomplete response: with an error response if the
		/// headers have not been sent, otherwise by closing the connection.

	[[nodiscard]] apr_file_t* openFile(const std::string& path);
		/// Opens the file for sendFile(). Apache closes it after the request.
		///
		/// Throws a FileNotFoundException if the file cannot be found, or
		/// an OpenFileException if it cannot be opened or is a directory.

	void sendFile(apr_file_t* pFile, const std::string& mediaType);
		/// Sends the file opened with openFile() as response.
		///
		/// Throws a FileException if the size of the file cannot be read.

	void copyHeaders(ApacheServerRequest& request);
		/// Copies the method, the URI, the version and the header fields
		/// from the Apache request to the ApacheServerRequest.

	[[nodiscard]] bool secure();
		/// Returns true if the request is using a secure
		/// connection. Returns false if no secure connection
		/// is used, or if it is not known whether a secure
		/// connection is used.

	void setStatus(int status);
		/// Set specific HTTP status code for the request.

private:
	request_rec* _pRec;
};


class ApacheConnector
	/// This class provides static methods wrapping the
	/// Apache API.
{
public:
	enum LogLevel
	{
		PRIO_FATAL = 1,   /// A fatal error. The application will most likely terminate. This is the highest priority.
		PRIO_CRITICAL,    /// A critical error. The application might not be able to continue running successfully.
		PRIO_ERROR,       /// An error. An operation did not complete successfully, but the application as a whole is not affected.
		PRIO_WARNING,     /// A warning. An operation completed with an unexpected result.
		PRIO_NOTICE,      /// A notice, which is an information with just a higher priority.
		PRIO_INFORMATION, /// An informational message, usually denoting the successful completion of an operation.
		PRIO_DEBUG,       /// A debugging message.
		PRIO_TRACE        /// A tracing message. This is the lowest priority.
	};

	static void log(const char* file, int line, int level, int status, const char* text);
		/// Log the given message.
};


#endif // ApacheConnector_ApacheConnector_INCLUDED
