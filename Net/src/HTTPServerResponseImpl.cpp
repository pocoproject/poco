//
// HTTPServerResponseImpl.cpp
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerResponseImpl
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPServerResponseImpl.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerSession.h"
#include "Poco/Net/HTTPHeaderStream.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/HTTPStream.h"
#include "Poco/Net/HTTPFixedLengthStream.h"
#include "Poco/Net/HTTPChunkedStream.h"
#include "Poco/File.h"
#include "Poco/Timestamp.h"
#include "Poco/NumberFormatter.h"
#include "Poco/StreamCopier.h"
#include "Poco/CountingStream.h"
#include "Poco/Exception.h"
#include "Poco/FileStream.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Error.h"
#include "Poco/Net/NetException.h"
#include "HeaderField.h"
#include <memory>
#include <utility>


using Poco::File;
using Poco::Timestamp;
using Poco::NumberFormatter;
using Poco::StreamCopier;
using Poco::OpenFileException;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;
using Poco::Error;
using namespace std::string_literals;


namespace Poco::Net {


HTTPServerResponseImpl::HTTPServerResponseImpl(HTTPSession& session):
	_session(session)
{
}


HTTPServerResponseImpl::~HTTPServerResponseImpl()
{
	delete _pStream;
}


void HTTPServerResponseImpl::sendContinue()
{
	HTTPHeaderOutputStream hs(_session);
	hs << getVersion() << " 100 Continue\r\n\r\n";
}


std::ostream& HTTPServerResponseImpl::send()
{
	poco_assert (_pStream == nullptr);

	if ((_pRequest != nullptr && _pRequest->getMethod() == HTTPRequest::HTTP_HEAD) ||
		getStatus() < 200 ||
		getStatus() == HTTPResponse::HTTP_NO_CONTENT ||
		getStatus() == HTTPResponse::HTTP_NOT_MODIFIED)
	{
		Poco::CountingOutputStream cs;
		write(cs);
		_pStream = new HTTPFixedLengthOutputStream(_session, cs.chars());
		write(*_pStream);
	}
	else if (getChunkedTransferEncoding())
	{
		HTTPHeaderOutputStream hs(_session);
		write(hs);
		_pStream = new HTTPChunkedOutputStream(_session, &_session.responseTrailer());
	}
	else if (hasContentLength())
	{
		Poco::CountingOutputStream cs;
		write(cs);
#if defined(POCO_HAVE_INT64)
		_pStream = new HTTPFixedLengthOutputStream(_session, getContentLength64() + cs.chars());
#else
		_pStream = new HTTPFixedLengthOutputStream(_session, getContentLength() + cs.chars());
#endif
		write(*_pStream);
	}
	else
	{
		setKeepAlive(false);
		HTTPHeaderOutputStream hs(_session);
		write(hs);
		_pStream = new HTTPOutputStream(_session);
	}
	return *_pStream;
}


void HTTPServerResponseImpl::sendFile(const std::string& path, const std::string& mediaType)
{
	poco_assert (_pStream == nullptr);

	File f(path);
	Timestamp dateTime    = f.getLastModified();
	set("Last-Modified"s, DateTimeFormatter::format(dateTime, DateTimeFormat::HTTP_FORMAT));
	setContentType(mediaType);
	setChunkedTransferEncoding(false);

	auto pFile = std::make_unique<Poco::FileInputStream>(path);
	if (pFile->good())
	{
		// Content-Length is the size of the open file, and exactly that many bytes are sent,
		// so the body matches it even if the file changes meanwhile.
		const auto length = static_cast<std::streamsize>(pFile->size());
#if defined(POCO_HAVE_INT64)
		setContentLength64(length);
#else
		setContentLength(static_cast<int>(length));
#endif
		// _pStream is set only after write() succeeded, so that an invalid header leaves sent() false.
		std::unique_ptr<std::ostream> pStream = std::make_unique<HTTPHeaderOutputStream>(_session);
		write(*pStream);
		_pStream = pStream.release();
		// a count of 0 would send the whole file, which may no longer be empty
		if (_pRequest != nullptr && _pRequest->getMethod() != HTTPRequest::HTTP_HEAD && length > 0)
		{
			_pStream->flush(); // flush the HTTP headers to the socket, required by HTTP 1.0 and above
			if (_session.sendFile(std::move(pFile), path, length) < length)
			{
				setKeepAlive(false);
				throw Poco::IOException("file truncated while sending", path);
			}
		}
	}
	else throw OpenFileException(path);
}


void HTTPServerResponseImpl::sendBuffer(const void* pBuffer, std::size_t length)
{
	poco_assert (_pStream == nullptr);

	setContentLength(static_cast<int>(length));
	setChunkedTransferEncoding(false);

	std::unique_ptr<std::ostream> pStream = std::make_unique<HTTPHeaderOutputStream>(_session);
	write(*pStream);
	_pStream = pStream.release();
	if (_pRequest != nullptr && _pRequest->getMethod() != HTTPRequest::HTTP_HEAD)
	{
		_pStream->write(static_cast<const char*>(pBuffer), static_cast<std::streamsize>(length));
	}
}


void HTTPServerResponseImpl::redirect(const std::string& uri, HTTPStatus status)
{
	poco_assert (_pStream == nullptr);

	setContentLength(0);
	setChunkedTransferEncoding(false);

	setStatusAndReason(status);
	set("Location"s, uri);

	std::unique_ptr<std::ostream> pStream = std::make_unique<HTTPHeaderOutputStream>(_session);
	write(*pStream);
	_pStream = pStream.release();
}


void HTTPServerResponseImpl::requireAuthentication(const std::string& realm)
{
	poco_assert (_pStream == nullptr);

	setStatusAndReason(HTTPResponse::HTTP_UNAUTHORIZED);
	std::string auth("Basic realm=");
	HeaderField::appendQuotedString(realm, auth);
	set("WWW-Authenticate"s, auth);
}


} // namespace Poco::Net
