//
// CannedServer.h
//
// An in-test HTTP server on a loopback port of its own that answers every
// request with the response it is given and keeps the requests it got. The
// provider tests use it in place of a model API.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CannedServer_INCLUDED
#define CannedServer_INCLUDED


#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/StreamCopier.h"
#include "Poco/Condition.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>


class CannedServer
	/// Answers every request with the canned response. Not copyable.
{
public:
	struct Response
	{
		int status = 200;
		std::string contentType;
		std::string body;
		bool chunked = false;
			/// Sends the body with chunked transfer encoding.
		bool waitBeforeHeaders = false;
			/// Sends nothing until the server stops or the client goes away.
		std::size_t pauseAt = std::string::npos;
			/// Sends the body up to this offset, then waits until the server
			/// stops or the client goes away.
		bool hasLength = false;
			/// Sends a body that pauses with the Content-Length of the whole
			/// one, not chunked.
		bool continueFirst = false;
			/// Sends an interim answer, 100 Continue, before anything else.
		bool answerBeforeBody = false;
			/// Answers without having read the body of the request, and closes
			/// the connection, as a server may that refuses the request.
		bool stallBeforeBody = false;
			/// Reads next to nothing of the request and sends nothing until the
			/// server stops or the client goes away: an upload blocks.
		bool keepConnection = false;
			/// Where the server waits, it waits until it stops, also when the
			/// client goes away.
		std::vector<std::pair<std::string, std::string>> headers;
			/// More headers of the response.
	};

	static constexpr char CUT_TEXT[] = "{\"error\":{\"message\":\"Try again";
		/// What arrives of the text of makeCutError().

	using Responder = std::function<Response (const std::string& requestBody)>;
		/// Returns the response to a request with the given body. It is called
		/// on the threads of the server.

	CannedServer() = delete;

	explicit CannedServer(const Responder& responder);
		/// Answers every request with the response the responder returns for
		/// it, so that a test can refuse what a model API refuses.

	explicit CannedServer(const Response& response);

	CannedServer(const Response& response, const Poco::Net::ServerSocket& socket);
		/// Answers every request at the given socket with the response, over
		/// TLS if it is a Poco::Net::SecureServerSocket.

	CannedServer(const std::string& contentType, const std::string& body);

	CannedServer(const CannedServer&) = delete;
	CannedServer(CannedServer&&) = delete;
	CannedServer& operator = (const CannedServer&) = delete;
	CannedServer& operator = (CannedServer&&) = delete;

	~CannedServer();

	[[nodiscard]] static Response makeResponse(int status, const std::string& contentType, const std::string& body);

	[[nodiscard]] static Response makeCutError(int status);
		/// Returns an HTTP error with a retry-after of 7 seconds and the
		/// request id req_123, whose text stops after CUT_TEXT.

	[[nodiscard]] std::string baseUrl() const;
		/// Returns the base URL to give a provider.

	[[nodiscard]] int requests() const;
		/// Returns the number of requests the server has read.

	[[nodiscard]] std::string path() const;
		/// Returns the path of the last request.

	[[nodiscard]] std::string request(std::size_t index = std::string::npos) const;
		/// Returns the body of the request with the given index, or of the last.

	[[nodiscard]] std::string header(const std::string& name) const;
		/// Returns a header of the last request, or an empty string.

	[[nodiscard]] bool hasHeader(const std::string& name) const;
		/// Returns true if the last request had the header, even an empty one.

	[[nodiscard]] bool waitForRequest(long milliseconds);
		/// Waits until a request has arrived; false on timeout.

	[[nodiscard]] bool waitForRequests(int count, long milliseconds);
		/// Waits until count requests have arrived; false on timeout.

private:
	struct State
	{
		Response response;
		Responder responder;
		std::atomic<int> count{0};
		mutable Poco::FastMutex mutex;
		std::string path;
		std::vector<std::string> bodies;
		Poco::Net::NameValueCollection headers;
		Poco::Event arrived{Poco::Event::EVENT_MANUALRESET};
		Poco::Event stopping{Poco::Event::EVENT_MANUALRESET};
		Poco::Mutex countMutex;
		Poco::Condition counted;
	};

	class Handler: public Poco::Net::HTTPRequestHandler
	{
	public:
		Handler() = delete;
		explicit Handler(std::shared_ptr<State> pState);

		void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

	private:
		void serve(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);

		void waitForEnd(Poco::Net::HTTPServerRequest& request, bool keepConnection);
			/// Waits until the server stops or, unless the connection is to
			/// be kept, the client closes it.

		std::shared_ptr<State> _pState;
	};

	class Factory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		Factory() = delete;
		explicit Factory(std::shared_ptr<State> pState);

		[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest&) override;

	private:
		std::shared_ptr<State> _pState;
	};

	std::shared_ptr<State> _pState;
	Poco::ThreadPool _threadPool;
	Poco::Net::ServerSocket _socket;
	Poco::Net::HTTPServer _server;
};


//
// inlines
//
inline CannedServer::CannedServer(const Responder& responder):
	_pState(std::make_shared<State>()),
	_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
	_server(new Factory(_pState), _threadPool, _socket, new Poco::Net::HTTPServerParams)
{
	_pState->responder = responder;
	_server.start();
}


inline CannedServer::CannedServer(const Response& response):
	CannedServer(response, Poco::Net::ServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0)))
{
}


inline CannedServer::CannedServer(const Response& response, const Poco::Net::ServerSocket& socket):
	_pState(std::make_shared<State>()),
	_socket(socket),
	_server(new Factory(_pState), _threadPool, _socket, new Poco::Net::HTTPServerParams)
{
	_pState->response = response;
	_server.start();
}


inline CannedServer::CannedServer(const std::string& contentType, const std::string& body):
	CannedServer(makeResponse(200, contentType, body))
{
}


inline CannedServer::~CannedServer()
{
	// Wakes the handlers that wait, and waits for all threads.
	_pState->stopping.set();
	_server.stopAll(true);
	_threadPool.joinAll();
}


inline CannedServer::Response CannedServer::makeResponse(int status, const std::string& contentType, const std::string& body)
{
	Response response;
	response.status = status;
	response.contentType = contentType;
	response.body = body;
	return response;
}


inline CannedServer::Response CannedServer::makeCutError(int status)
{
	Response response = makeResponse(status, "application/json", std::string(CUT_TEXT) + " later.\"}}");
	response.pauseAt = std::string(CUT_TEXT).size();
	response.hasLength = true;
	response.headers.emplace_back("retry-after", "7");
	response.headers.emplace_back("request-id", "req_123");
	return response;
}


inline std::string CannedServer::baseUrl() const
{
	return (_socket.secure() ? "https://127.0.0.1:" : "http://127.0.0.1:") + std::to_string(_socket.address().port()) + "/v1";
}


inline int CannedServer::requests() const
{
	return _pState->count.load();
}


inline std::string CannedServer::path() const
{
	Poco::FastMutex::ScopedLock lock(_pState->mutex);
	return _pState->path;
}


inline std::string CannedServer::request(std::size_t index) const
{
	Poco::FastMutex::ScopedLock lock(_pState->mutex);
	if (_pState->bodies.empty()) return std::string();
	if (index == std::string::npos || index >= _pState->bodies.size()) return _pState->bodies.back();
	return _pState->bodies[index];
}


inline std::string CannedServer::header(const std::string& name) const
{
	Poco::FastMutex::ScopedLock lock(_pState->mutex);
	return _pState->headers.get(name, "");
}


inline bool CannedServer::hasHeader(const std::string& name) const
{
	Poco::FastMutex::ScopedLock lock(_pState->mutex);
	return _pState->headers.has(name);
}


inline bool CannedServer::waitForRequest(long milliseconds)
{
	return _pState->arrived.tryWait(milliseconds);
}


inline bool CannedServer::waitForRequests(int count, long milliseconds)
{
	const Poco::Timestamp start;
	Poco::Mutex::ScopedLock lock(_pState->countMutex);
	while (_pState->count.load() < count)
	{
		const long left = milliseconds - static_cast<long>(start.elapsed() / 1000);
		if (left <= 0) return false;
		_pState->counted.tryWait(_pState->countMutex, left);
	}
	return true;
}


inline CannedServer::Handler::Handler(std::shared_ptr<State> pState):
	_pState(std::move(pState))
{
}


inline void CannedServer::Handler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
{
	try
	{
		serve(request, response);
	}
	catch (...)
	{
	}
}


inline void CannedServer::Handler::serve(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
{
	Response canned;
	{
		Poco::FastMutex::ScopedLock lock(_pState->mutex);
		canned = _pState->response;
	}
	if (canned.continueFirst) response.sendContinue();
	std::string requestBody;
	if (canned.answerBeforeBody)
	{
		response.setKeepAlive(false);
	}
	else if (!canned.stallBeforeBody)
	{
		Poco::StreamCopier::copyToString(request.stream(), requestBody);
	}
	if (_pState->responder != nullptr) canned = _pState->responder(requestBody);
	{
		Poco::FastMutex::ScopedLock lock(_pState->mutex);
		_pState->path = request.getURI();
		_pState->bodies.push_back(requestBody);
		_pState->headers = request;
	}
	{
		Poco::Mutex::ScopedLock lock(_pState->countMutex);
		++_pState->count;
		_pState->counted.broadcast();
	}
	_pState->arrived.set();

	if (canned.waitBeforeHeaders || canned.stallBeforeBody)
	{
		waitForEnd(request, canned.keepConnection);
		return;
	}
	response.setStatus(static_cast<Poco::Net::HTTPResponse::HTTPStatus>(canned.status));
	response.setContentType(canned.contentType);
	for (const auto& header: canned.headers)
	{
		response.set(header.first, header.second);
	}
	if (canned.chunked || (canned.pauseAt != std::string::npos && !canned.hasLength))
	{
		response.setChunkedTransferEncoding(true);
	}
	else
	{
		response.setContentLength(static_cast<std::streamsize>(canned.body.size()));
	}
	std::ostream& out = response.send();
	if (canned.pauseAt != std::string::npos)
	{
		out << canned.body.substr(0, canned.pauseAt);
		out.flush();
		waitForEnd(request, canned.keepConnection);
		return;
	}
	out << canned.body;
}


inline void CannedServer::Handler::waitForEnd(Poco::Net::HTTPServerRequest& request, bool keepConnection)
{
	if (keepConnection)
	{
		_pState->stopping.wait();
		return;
	}
	Poco::Net::StreamSocket& socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
	for (;;)
	{
		if (_pState->stopping.tryWait(20)) return;
		try
		{
			if (socket.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ | Poco::Net::Socket::SELECT_ERROR))
			{
				char c;
				if (socket.receiveBytes(&c, 1) <= 0) return;
			}
		}
		catch (...)
		{
			return;
		}
	}
}


inline CannedServer::Factory::Factory(std::shared_ptr<State> pState):
	_pState(std::move(pState))
{
}


inline Poco::Net::HTTPRequestHandler* CannedServer::Factory::createRequestHandler(const Poco::Net::HTTPServerRequest&)
{
	return new Handler(_pState);
}


#endif // CannedServer_INCLUDED
