//
// ApacheConnector.cpp
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApacheConnector.h"
#include "ApacheApplication.h"
#include "ApacheServerRequest.h"
#include "ApacheServerResponse.h"
#include "ApacheRequestHandlerFactory.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include <cstring>
#include <memory>
#include "httpd.h"
#include "http_connection.h"
#include "http_config.h"
#include "http_core.h"
#include "http_protocol.h"
#include "http_log.h"
#include "http_main.h"
#include "apr.h"
#include "apr_lib.h"
#include "apr_strings.h"
#include "apr_buckets.h"
#include "apr_file_info.h"
#include "apr_hash.h"
#define APR_WANT_STRFUNC
#include "apr_want.h"
#include "http_request.h"
#include "util_filter.h"


using Poco::FileException;
using Poco::FileNotFoundException;
using Poco::OpenFileException;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPResponse;


extern "C" module AP_MODULE_DECLARE_DATA poco_module;


ApacheRequestRec::ApacheRequestRec(request_rec* pRec):
	_pRec(pRec)
{
}


bool ApacheRequestRec::haveRequestBody()
{
	return ap_should_client_block(_pRec) != 0;
}


int ApacheRequestRec::readRequest(char* buffer, int length)
{
	return ap_get_client_block(_pRec, buffer, length);
}


void ApacheRequestRec::writeResponse(const char* buffer, int length)
{
	ap_rwrite(buffer, length, _pRec);
}


void ApacheRequestRec::sendErrorResponse(int status)
{
	_pRec->connection->keepalive = AP_CONN_CLOSE;
	_pRec->status = status;
	ap_set_keepalive(_pRec);

	ap_send_error_response(_pRec, 0);
}


void ApacheRequestRec::abortResponse()
{
	// mod_cache must not store the incomplete response, or a page that includes it.
	_pRec->no_cache = 1;
	if (_pRec->main != nullptr) _pRec->main->no_cache = 1;

	// Apache sends an error response with the first status if the headers are still in its buffers. Later, only
	// HTTP_BAD_GATEWAY makes it close the connection without the last chunk.
	apr_bucket_alloc_t* pAllocator = _pRec->connection->bucket_alloc;
	apr_bucket_brigade* pBrigade = apr_brigade_create(_pRec->pool, pAllocator);
	APR_BRIGADE_INSERT_TAIL(pBrigade,
		ap_bucket_error_create(HTTP_INTERNAL_SERVER_ERROR, nullptr, _pRec->pool, pAllocator));
	APR_BRIGADE_INSERT_TAIL(pBrigade, ap_bucket_error_create(HTTP_BAD_GATEWAY, nullptr, _pRec->pool, pAllocator));
	APR_BRIGADE_INSERT_TAIL(pBrigade, apr_bucket_eos_create(pAllocator));
	ap_pass_brigade(_pRec->output_filters, pBrigade);
}


void ApacheRequestRec::addHeader(const std::string& key, const std::string& value)
{
	// Apache evaluates only the first Connection header, and sets one to offer another protocol.
	if (Poco::icompare(key, "Connection") == 0)
	{
		apr_table_merge(_pRec->headers_out, key.c_str(), value.c_str());
		return;
	}

	const apr_array_header_t *arr = apr_table_elts(_pRec->headers_out);
	apr_table_add(const_cast<apr_table_t*>(reinterpret_cast<const apr_table_t*>(arr)), key.c_str(), value.c_str());
}


void ApacheRequestRec::setContentType(const std::string& mediaType)
{
	// ap_set_content_type() stores the pointer, not the text.
	ap_set_content_type(_pRec, apr_pstrdup(_pRec->pool, mediaType.c_str()));
}


apr_file_t* ApacheRequestRec::openFile(const std::string& path)
{
	apr_file_t* pFile = nullptr;
	const apr_status_t status = apr_file_open(&pFile, path.c_str(), APR_READ, APR_UREAD | APR_GREAD, _pRec->pool);
	if (APR_STATUS_IS_ENOENT(status)) throw FileNotFoundException(path);

	apr_finfo_t finfo;
	if (status != APR_SUCCESS || apr_file_info_get(&finfo, APR_FINFO_TYPE, pFile) != APR_SUCCESS || finfo.filetype == APR_DIR)
		throw OpenFileException(path);

	return pFile;
}


void ApacheRequestRec::sendFile(apr_file_t* pFile, const std::string& mediaType)
{
	// setting content-type
	setContentType(mediaType);

	// getting fileinfo
	apr_finfo_t finfo;
	if (apr_file_info_get(&finfo, APR_FINFO_SIZE | APR_FINFO_MTIME, pFile) != APR_SUCCESS)
		throw FileException("cannot read the size of the file");

	// setting last-updated & co
	ap_update_mtime(_pRec, finfo.mtime);
	ap_set_last_modified(_pRec);
	ap_set_content_length(_pRec, finfo.size);

	// The length parameter of ap_send_fd() has only 32 bits on some platforms.
	apr_bucket_brigade* pBrigade = apr_brigade_create(_pRec->pool, _pRec->connection->bucket_alloc);
	apr_brigade_insert_file(pBrigade, pFile, 0, finfo.size, _pRec->pool);
	ap_pass_brigade(_pRec->output_filters, pBrigade);
}


bool ApacheRequestRec::secure()
{
	const char* scheme = ap_http_scheme(_pRec);
	return DEFAULT_HTTPS_PORT == ap_default_port(_pRec) && scheme != nullptr && std::strcmp(scheme, "https") == 0;
}


void ApacheRequestRec::setStatus(int status)
{
	_pRec->status = status;
}


void ApacheRequestRec::copyHeaders(ApacheServerRequest& request)
{
	const apr_array_header_t* arr = apr_table_elts(_pRec->headers_in);
	const apr_table_entry_t* elts = reinterpret_cast<const apr_table_entry_t*>(arr->elts);

	request.setMethod(_pRec->method);
	request.setURI(_pRec->unparsed_uri);
	request.setVersion(_pRec->protocol);

	// iterating over raw-headers and printing them
	for (int i = 0; i < arr->nelts; i++)
	{
		request.add(elts[i].key, elts[i].val);
	}
}


void ApacheConnector::log(const char* file, int line, int level, int status, const char *text)
{
	// ap_log_error() has undergone significant changes in Apache 2.4.
	// Validate Apache version for using a proper ap_log_error() version.
#if AP_SERVER_MAJORVERSION_NUMBER == 2 && AP_SERVER_MINORVERSION_NUMBER < 4
		ap_log_error(file, line, level, 0, nullptr, "%s", text);
#else
	// ApacheConnector::LogLevel has the values of the Apache log levels.
	ap_log_error(file, line, poco_module.module_index, level, status, ap_server_conf, "%s", text);
#endif
}


extern "C" int ApacheConnector_handler(request_rec *r)
{
	ApacheRequestRec rec(r);
	ApacheApplication& app(ApacheApplication::instance());

	try
	{
		// ensure application is ready
		app.setup();

		// if the ApacheRequestHandler declines handling - we stop
		// request handling here and let other modules do their job!
		if (!app.factory().mustHandle(r->uri))
			return DECLINED;

		apr_status_t rv;
		if ((rv = ap_setup_client_block(r, REQUEST_CHUNKED_DECHUNK)))
			return rv;

				// The properties conn_rec->remote_ip and conn_rec->remote_addr have undergone significant changes in Apache 2.4.
				// Validate Apache version for using conn_rec->remote_ip and conn_rec->remote_addr proper versions.
#if AP_SERVER_MAJORVERSION_NUMBER == 2 && AP_SERVER_MINORVERSION_NUMBER < 4
				const char* clientIp = r->connection->remote_ip;
				apr_port_t clientPort = r->connection->remote_addr->port;
#else
				const char* clientIp = r->connection->client_ip;
				apr_port_t clientPort = r->connection->client_addr->port;
#endif
				auto pRequest = std::make_unique<ApacheServerRequest>(
						&rec,
						r->connection->local_ip,
						r->connection->local_addr->port,
						clientIp,
						clientPort);

		// add header information to request
		rec.copyHeaders(*pRequest);

		auto pResponse = std::make_unique<ApacheServerResponse>(pRequest.get());

		try
		{

			std::unique_ptr<HTTPRequestHandler> pHandler(app.factory().createRequestHandler(r->uri, *pRequest));

			if (pHandler.get() != nullptr)
			{
				pHandler->handleRequest(*pRequest, *pResponse);
			}
			else
			{
				pResponse->sendErrorResponse(HTTP_NOT_IMPLEMENTED);
			}
		}
		catch (...)
		{
			if (pResponse->sent())
			{
				pResponse->abort();
			}
			else
			{
				pResponse->sendErrorResponse(HTTP_INTERNAL_SERVER_ERROR);
			}
			throw;
		}
	}
	catch (Poco::Exception& exc)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, exc.displayText().c_str());
	}
	catch (...)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, "Unknown exception");
	}
	return OK;
}


extern "C" void ApacheConnector_register_hooks(apr_pool_t *p)
{
	ap_hook_handler(ApacheConnector_handler, nullptr, nullptr, APR_HOOK_MIDDLE);
}


extern "C" const char* ApacheConnector_uris(cmd_parms *cmd, void *in_dconf, const char *in_str)
{
	try
	{
		ApacheApplication::instance().factory().handleURIs(in_str);
	}
	catch (Poco::Exception& exc)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, exc.displayText().c_str());
	}
	catch (...)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, "Unknown exception");
	}
	return nullptr;
}


extern "C" const char* ApacheConnector_config(cmd_parms *cmd, void *in_dconf, const char *in_str)
{
	try
	{
		ApacheApplication::instance().loadConfiguration(in_str);
	}
	catch (Poco::Exception& exc)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, exc.displayText().c_str());
	}
	catch (...)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, "Unknown exception");
	}
	return nullptr;
}


extern "C" const command_rec ApacheConnector_cmds[] =
{
	AP_INIT_RAW_ARGS(
		"AddPocoRequestHandler",
		reinterpret_cast<cmd_func>(ApacheConnector_uris),
		nullptr,
		RSRC_CONF,
		"POCO RequestHandlerFactory class name followed by shared library path followed by a list of ' ' separated URIs that must be handled by this module."),
	AP_INIT_RAW_ARGS(
		"AddPocoConfig",
		reinterpret_cast<cmd_func>(ApacheConnector_config),
		nullptr,
		RSRC_CONF,
		"Path of the POCO configuration file."),
	{ nullptr }
};


extern "C" module AP_MODULE_DECLARE_DATA poco_module =
{
	STANDARD20_MODULE_STUFF,
	nullptr,
	nullptr,
	nullptr,
	nullptr,
	ApacheConnector_cmds,
	ApacheConnector_register_hooks
};
