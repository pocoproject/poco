//
// ApacheServerResponse.cpp
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApacheServerResponse.h"
#include "ApacheServerRequest.h"
#include "ApacheStream.h"
#include "ApacheConnector.h"
#include <iomanip>
#include <sstream>


ApacheServerResponse::ApacheServerResponse(ApacheServerRequest* pRequest):
	_pApacheRequest(pRequest->_pApacheRequest)
{
	setVersion(pRequest->getVersion());

	pRequest->setResponse(this);
}


ApacheServerResponse::~ApacheServerResponse()
{
	delete _pStream;
}


void ApacheServerResponse::initApacheOutputStream()
{
	poco_assert (_pStream == nullptr);

	_pApacheRequest->setContentType(getContentType());

	int statusCode = static_cast<std::underlying_type_t<Poco::Net::HTTPResponse::HTTPStatus>>(getStatus());
	_pApacheRequest->setStatus(statusCode);

	// Apache selects the transfer encoding and encodes the body.
	setChunkedTransferEncoding(false);

	for (const auto& [name, value]: *this)
	{
		_pApacheRequest->addHeader(name, value);
	}

	_pStream = new ApacheOutputStream(_pApacheRequest);
}


void ApacheServerResponse::sendContinue()
{
	// should be handled by Apache
}


std::ostream& ApacheServerResponse::send()
{
	poco_assert (_pStream == nullptr);

	// Apache does not check a large body against a length that the handler has set.
	if (hasContentLength()) setKeepAlive(false);

	initApacheOutputStream();

	return *_pStream;
}


void ApacheServerResponse::sendFile(const std::string& path, const std::string& mediaType)
{
	poco_assert (_pStream == nullptr);

	// If this fails, the handler can still send another response.
	apr_file_t* pFile = _pApacheRequest->openFile(path);

	initApacheOutputStream();

	_pApacheRequest->sendFile(pFile, mediaType);
	_complete = true;
}


void ApacheServerResponse::sendBuffer(const void* pBuffer, std::size_t length)
{
	poco_assert (_pStream == nullptr);

	// setContentLength() replaces only the first header, and the handler may have added more.
	erase(CONTENT_LENGTH);
	setContentLength(static_cast<std::streamsize>(length));

	initApacheOutputStream();

	_pStream->write(static_cast<const char*>(pBuffer), static_cast<std::streamsize>(length));
	_complete = true;
}


void ApacheServerResponse::redirect(const std::string& uri, HTTPStatus status)
{
	poco_assert (_pStream == nullptr);

	setStatusAndReason(status);
	set("Location", uri);

	sendBuffer("", 0);
}


void ApacheServerResponse::sendErrorResponse(int status)
{
	initApacheOutputStream();

	_pApacheRequest->sendErrorResponse(status);
}


void ApacheServerResponse::abort()
{
	poco_assert (_pStream != nullptr);

	if (_complete) return;

	// The destructor of the stream must not write after the end of the response.
	_pStream->close();

	_pApacheRequest->abortResponse();
}


void ApacheServerResponse::requireAuthentication(const std::string& realm)
{
	poco_assert (_pStream == nullptr);

	setStatusAndReason(HTTP_UNAUTHORIZED);
	std::ostringstream auth;
	auth << "Basic realm=" << std::quoted(realm);
	set("WWW-Authenticate", auth.str());
}
