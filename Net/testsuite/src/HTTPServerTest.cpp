//
// HTTPServerTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPServerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "ErrorHandlerGuard.h"
#include "CountingErrorHandler.h"
#include "TextErrorHandler.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/AbstractHTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponseImpl.h"
#include "Poco/Net/HTTPFixedLengthStream.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPAuthenticationParams.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPServerSession.h"
#include "Poco/Net/HTTPBufferAllocator.h"
#include "Poco/Net/HTTPServerConnectionFactory.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/TCPServer.h"
#include "Poco/NumberFormatter.h"
#include "Poco/StreamCopier.h"
#include "Poco/FileStream.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Stopwatch.h"
#include "Poco/Clock.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/SharedPtr.h"
#include "Poco/Timespan.h"
#include "Poco/Exception.h"
#include <chrono>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>


using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerParams;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::AbstractHTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPMessage;
using Poco::Net::ServerSocket;
using Poco::StreamCopier;
using Poco::FileOutputStream;
using CppUnit::waitForCondition;


namespace
{
	static constexpr int sendFileSize = 64000;
	static constexpr std::chrono::seconds ROUND_TRIP_TIMEOUT{10};

	// The header stream reads a line in parts of this size: the buffer without its 4 putback characters.
	// If the length of a line without CR LF is a multiple of it, the CR LF is a part of its own that must not end the header.
	static constexpr std::size_t HEADER_CHUNK_SIZE = Poco::Net::HTTPBufferAllocator::BUFFER_SIZE - 4;

	class EchoBodyRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			if (request.getChunkedTransferEncoding())
				response.setChunkedTransferEncoding(true);
			else if (request.getContentLength() != HTTPMessage::UNKNOWN_CONTENT_LENGTH)
				response.setContentLength(request.getContentLength());

			response.setContentType(request.getContentType());

			std::istream& istr = request.stream();
			std::ostream& ostr = response.send();
			StreamCopier::copyStream(istr, ostr);
		}
	};

	class EchoUntilCloseRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			response.setContentType(request.getContentType());
			StreamCopier::copyStream(request.stream(), response.send());
		}
	};

	class EchoHeaderRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			std::ostringstream osstr;
			request.write(osstr);
			int n = static_cast<int>(osstr.str().length());
			response.setContentLength(n);
			std::ostream& ostr = response.send();
			if (request.getMethod() != HTTPRequest::HTTP_HEAD)
				request.write(ostr);
		}
	};

	class RedirectRequestHandler: public AbstractHTTPRequestHandler
	{
	public:
		void run() override
		{
			response().redirect("http://www.appinf.com/");
		}
	};

	class LineBreakRedirectRequestHandler: public AbstractHTTPRequestHandler
	{
	public:
		void run() override
		{
			response().redirect("/target\r\nSet-Cookie: injected=1");
		}
	};

	class LineBreakSendRequestHandler: public AbstractHTTPRequestHandler
	{
	public:
		void run() override
		{
			response().set("X-Field", "a\r\nSet-Cookie: injected=1");
			response().send();
		}
	};

	class EchoFieldRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			response.set("X-Echo", request.get("X-Echo", ""));
			response.setContentLength(0);
			response.send();
		}
	};

	class AuthRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			response.requireAuthentication("/auth");
			response.send();
		}
	};

	class QuotedAuthRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.requireAuthentication("realm \"quoted\" \\ test");
			response.send();
		}
	};

	class BufferRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			std::string data("xxxxxxxxxx");
			response.sendBuffer(data.data(), data.length());
		}
	};
	
	class FileRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			std::string payload(sendFileSize, 'x');
			Poco::TemporaryFile testFile;
			const std::string fileName = testFile.path();
			FileOutputStream fout(fileName);
			fout << payload;
			fout.close();
			response.sendFile(fileName, "text/plain");
		}
	};

	class EmptyFileRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::TemporaryFile testFile;
			const std::string fileName = testFile.path();
			FileOutputStream fout(fileName);
			fout.close();
			response.sendFile(fileName, "text/plain");
		}
	};
	
	class TrailerRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			std::string data("xxxxxxxxxx");

			response.setChunkedTransferEncoding(true);
			Poco::Net::MessageHeader& trailer = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).session().responseTrailer();
			trailer.set("Trailer-1", "Value 1");
			trailer.set("Trailer-2", "Value 2");
			response.send() << data;
		}
	};

	class NonBlockingRequestHandler: public BufferRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setBlocking(false);
			BufferRequestHandler::handleRequest(request, response);
		}
	};

	class NonBlockingFileRequestHandler: public FileRequestHandler
	{
	public:
		NonBlockingFileRequestHandler() = default;
		~NonBlockingFileRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setBlocking(false);
			FileRequestHandler::handleRequest(request, response);
		}
	};

	class ToggleBlockingRequestHandler: public BufferRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::StreamSocket& socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
			socket.setBlocking(false);
			std::string body;
			StreamCopier::copyToString(request.stream(), body);
			socket.setBlocking(true);
			BufferRequestHandler::handleRequest(request, response);
		}
	};

	class BodyStatusRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			std::string body;
			StreamCopier::copyToString(request.stream(), body);
			const bool incomplete = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).session().networkException() != nullptr;
			const std::string status(std::to_string(body.size()) + (incomplete ? " incomplete" : " complete"));
			response.sendBuffer(status.data(), status.length());
		}
	};

	class SocketTimeoutRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::StreamSocket& socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
			const std::string timeouts(std::to_string(socket.getSendTimeout().totalSeconds()) + " " + std::to_string(socket.getReceiveTimeout().totalSeconds()));
			response.sendBuffer(timeouts.data(), timeouts.length());
		}
	};

	class SocketMovedOutRequestHandler: public HTTPRequestHandler
		/// Moves the socket out of the session and sends a complete response through it.
	{
	public:
		SocketMovedOutRequestHandler() = default;
		~SocketMovedOutRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override;
	};


	void SocketMovedOutRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse&)
	{
		Poco::Net::StreamSocket socket(std::move(static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket()));
		const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
		socket.sendBytes(reply.data(), static_cast<int>(reply.size()));
	}


	class SocketMovedOutThrowingRequestHandler: public HTTPRequestHandler
		/// Moves the socket out of the session, sends nothing and throws.
	{
	public:
		SocketMovedOutThrowingRequestHandler() = default;
		~SocketMovedOutThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override;
	};


	void SocketMovedOutThrowingRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse&)
	{
		const Poco::Net::StreamSocket socket(std::move(static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket()));
		throw Poco::RuntimeException("the handler failed");
	}


	class SocketDetachedThrowingRequestHandler: public HTTPRequestHandler
		/// Takes the socket of the session with detachSocket(), sends nothing and throws.
	{
	public:
		SocketDetachedThrowingRequestHandler() = default;
		~SocketDetachedThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override;
	};


	void SocketDetachedThrowingRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse&)
	{
		const Poco::Net::StreamSocket socket(static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket());
		throw Poco::RuntimeException("the handler failed");
	}


	class SocketDetachedMessageExceptionRequestHandler: public HTTPRequestHandler
		/// Takes the socket of the session with detachSocket(), sends nothing and throws a Poco::Net::MessageException.
	{
	public:
		SocketDetachedMessageExceptionRequestHandler() = default;
		~SocketDetachedMessageExceptionRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override;
	};


	void SocketDetachedMessageExceptionRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse&)
	{
		const Poco::Net::StreamSocket socket(static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket());
		throw Poco::Net::MessageException("the handler failed");
	}


	class MultipartThrowingRequestHandler: public HTTPRequestHandler
		/// Sends nothing and throws a Poco::Net::MultipartException.
	{
	public:
		MultipartThrowingRequestHandler() = default;
		~MultipartThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override;
	};


	void MultipartThrowingRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse&)
	{
		throw Poco::Net::MultipartException("the handler failed");
	}


	class RespondingMessageExceptionRequestHandler: public HTTPRequestHandler
		/// Sends a complete response and then throws a Poco::Net::MessageException.
	{
	public:
		RespondingMessageExceptionRequestHandler() = default;
		~RespondingMessageExceptionRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override;
	};


	void RespondingMessageExceptionRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse& response)
	{
		response.sendBuffer("ok", 2);
		throw Poco::Net::MessageException("the handler failed");
	}


	class NoMessageThrowingRequestHandler: public HTTPRequestHandler
		/// Throws what an HTTPClientSession throws when its server closes without a response.
	{
	public:
		NoMessageThrowingRequestHandler() = default;
		~NoMessageThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override;
	};


	void NoMessageThrowingRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse&)
	{
		throw Poco::Net::NoMessageException("the handler failed");
	}


	class ChunkedThrowingRequestHandler: public HTTPRequestHandler
		/// Sends one chunk, leaves data in the buffer of the stream and throws.
	{
	public:
		ChunkedThrowingRequestHandler() = default;
		~ChunkedThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override;
	};


	void ChunkedThrowingRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse& response)
	{
		response.setChunkedTransferEncoding(true);
		std::ostream& ostr = response.send();
		ostr << "sent";
		ostr.flush();
		ostr << "buffered";
		throw Poco::RuntimeException("the handler failed");
	}


	class StdExceptionRequestHandler: public HTTPRequestHandler
		/// Sends nothing and throws a std::runtime_error.
	{
	public:
		StdExceptionRequestHandler() = default;
		~StdExceptionRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override;
	};


	void StdExceptionRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse&)
	{
		throw std::runtime_error("the handler failed");
	}


	class SwitchingProtocolsRequestHandler: public HTTPRequestHandler
		/// Responds with status 101 and leaves the socket to the session.
	{
	public:
		SwitchingProtocolsRequestHandler() = default;
		~SwitchingProtocolsRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override;
	};


	void SwitchingProtocolsRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse& response)
	{
		response.setStatusAndReason(HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
		response.set("Upgrade", "test");
		response.set("Connection", "Upgrade");
		response.send();
	}


	class LargeResponseRequestHandler: public HTTPRequestHandler
		/// Waits until its socket has further input, leaves it there and sends a response with
		/// a body of BODY_SIZE bytes. Without further input, the body is empty.
	{
	public:
		static constexpr std::size_t BODY_SIZE = 1000000;

		LargeResponseRequestHandler() = default;
		~LargeResponseRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
	};


	void LargeResponseRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
	{
		Poco::Net::StreamSocket& socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
		const bool inputWaiting = socket.poll(Poco::Timespan(ROUND_TRIP_TIMEOUT), Poco::Net::Socket::SELECT_READ);
		const std::string body(inputWaiting ? BODY_SIZE : 0, 'x');
		response.sendBuffer(body.data(), body.size());
	}


	class KeepAliveRequestHandler: public HTTPRequestHandler
	{
	public:
		KeepAliveRequestHandler() = default;
		~KeepAliveRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			const std::string body("keep-alive");
			response.setKeepAlive(true);
			response.sendBuffer(body.data(), body.size());
		}
	};

	class RequestHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/echoBody")
				return new EchoBodyRequestHandler;
			else if (request.getURI() == "/echoUntilClose")
				return new EchoUntilCloseRequestHandler;
			else if (request.getURI().starts_with("/echoHeader"))
				return new EchoHeaderRequestHandler;
			else if (request.getURI() == "/redirect")
				return new RedirectRequestHandler;
			else if (request.getURI() == "/lineBreakRedirect")
				return new LineBreakRedirectRequestHandler;
			else if (request.getURI() == "/lineBreakSend")
				return new LineBreakSendRequestHandler;
			else if (request.getURI() == "/echoField")
				return new EchoFieldRequestHandler;
			else if (request.getURI() == "/auth")
				return new AuthRequestHandler;
			else if (request.getURI() == "/authQuoted")
				return new QuotedAuthRequestHandler;
			else if (request.getURI() == "/buffer")
				return new BufferRequestHandler;
			else if (request.getURI() == "/trailer")
				return new TrailerRequestHandler;
			else if (request.getURI() == "/file")
				return new FileRequestHandler;
			else if (request.getURI() == "/emptyFile")
				return new EmptyFileRequestHandler;
			else if (request.getURI() == "/nonBlocking")
				return new NonBlockingRequestHandler;
			else if (request.getURI() == "/nonBlockingFile")
				return new NonBlockingFileRequestHandler;
			else if (request.getURI() == "/toggleBlocking")
				return new ToggleBlockingRequestHandler;
			else if (request.getURI() == "/bodyStatus")
				return new BodyStatusRequestHandler;
			else if (request.getURI() == "/socketTimeouts")
				return new SocketTimeoutRequestHandler;
			else if (request.getURI() == "/socketMovedOut")
				return new SocketMovedOutRequestHandler;
			else if (request.getURI() == "/socketMovedOutThrows")
				return new SocketMovedOutThrowingRequestHandler;
			else if (request.getURI() == "/socketDetachedThrows")
				return new SocketDetachedThrowingRequestHandler;
			else if (request.getURI() == "/socketDetachedThrowsMessage")
				return new SocketDetachedMessageExceptionRequestHandler;
			else if (request.getURI() == "/multipartThrows")
				return new MultipartThrowingRequestHandler;
			else if (request.getURI() == "/respondsThenThrowsMessage")
				return new RespondingMessageExceptionRequestHandler;
			else if (request.getURI() == "/throwsNoMessage")
				return new NoMessageThrowingRequestHandler;
			else if (request.getURI() == "/chunkedThrows")
				return new ChunkedThrowingRequestHandler;
			else if (request.getURI() == "/stdThrows")
				return new StdExceptionRequestHandler;
			else if (request.getURI() == "/switchingProtocols")
				return new SwitchingProtocolsRequestHandler;
			else if (request.getURI() == "/largeResponse")
				return new LargeResponseRequestHandler;
			else if (request.getURI() == "/keepAlive")
				return new KeepAliveRequestHandler;
			else
				return nullptr;
		}
	};


	class DerivedHTTPServer: public HTTPServer
		/// Its destructor runs while the server thread is still running.
	{
	public:
		using HTTPServer::HTTPServer;
		DerivedHTTPServer() = delete;
		~DerivedHTTPServer() override;
	};

	DerivedHTTPServer::~DerivedHTTPServer() = default;


	class WaitingRequestHandler: public HTTPRequestHandler
		/// Reports the start of the request and waits for the release before it responds.
	{
	public:
		WaitingRequestHandler() = delete;
		WaitingRequestHandler(Poco::Event& started, Poco::Event& released);
		~WaitingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override;

	private:
		static constexpr std::chrono::milliseconds RELEASE_TIMEOUT{5000};

		Poco::Event& _started;
		Poco::Event& _released;
	};


	WaitingRequestHandler::WaitingRequestHandler(Poco::Event& started, Poco::Event& released):
		_started(started),
		_released(released)
	{
	}


	void WaitingRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse& response)
	{
		_started.set();
		const std::string body(_released.tryWait(static_cast<long>(RELEASE_TIMEOUT.count())) ? "released" : "not released");
		response.sendBuffer(body.data(), body.size());
	}


	class WaitingRequestHandlerFactory: public HTTPRequestHandlerFactory
		/// Owns the events of its handlers, because a connection can outlive the test but not the factory.
	{
	public:
		WaitingRequestHandlerFactory() = default;
		~WaitingRequestHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override;

		[[nodiscard]] bool waitStarted(std::chrono::milliseconds timeout);
		void release();

	private:
		Poco::Event _started;
		Poco::Event _released{Poco::Event::EVENT_MANUALRESET};
	};


	HTTPRequestHandler* WaitingRequestHandlerFactory::createRequestHandler(const HTTPServerRequest&)
	{
		return new WaitingRequestHandler(_started, _released);
	}


	bool WaitingRequestHandlerFactory::waitStarted(std::chrono::milliseconds timeout)
	{
		return _started.tryWait(static_cast<long>(timeout.count()));
	}


	void WaitingRequestHandlerFactory::release()
	{
		_released.set();
	}


	class StoppingRequestHandlerFactory: public RequestHandlerFactory
		/// Fires the stop event itself, as a factory of connections that belong to no HTTPServer does.
	{
	public:
		StoppingRequestHandlerFactory() = default;
		~StoppingRequestHandlerFactory() override = default;

		void stopConnections(bool abortCurrent);
	};


	void StoppingRequestHandlerFactory::stopConnections(bool abortCurrent)
	{
		serverStopped(this, abortCurrent);
	}
}


HTTPServerTest::HTTPServerTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPServerTest::~HTTPServerTest() = default;


void HTTPServerTest::testIdentityRequest()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/echoBody");
	request.setContentLength(static_cast<int>(body.length()));
	request.setContentType("text/plain");
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == body.size());
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (rbody == body);
}


void HTTPServerTest::testPutIdentityRequest()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	std::string body(5000, 'x');
	HTTPRequest request("PUT", "/echoBody");
	request.setContentLength(static_cast<int>(body.length()));
	request.setContentType("text/plain");
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == body.size());
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (rbody == body);
}


void HTTPServerTest::testChunkedRequest()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/echoBody");
	request.setContentType("text/plain");
	request.setChunkedTransferEncoding(true);
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (rbody == body);
}


void HTTPServerTest::testIdentityRequestKeepAlive()
{
	HTTPServer srv(new RequestHandlerFactory, 8008);
	srv.start();

	HTTPClientSession cs("127.0.0.1", srv.socket().address().port());
	cs.setKeepAlive(true);
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/echoBody", HTTPMessage::HTTP_1_1);
	request.setContentLength(static_cast<int>(body.length()));
	request.setContentType("text/plain");
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == body.size());
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (response.getKeepAlive());
	assertTrue (rbody == body);

	body.assign(1000, 'y');
	request.setContentLength(static_cast<int>(body.length()));
	request.setKeepAlive(false);
	cs.sendRequest(request) << body;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == body.size());
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (!response.getKeepAlive());
	assertTrue (rbody == body);}


void HTTPServerTest::testChunkedRequestKeepAlive()
{
	HTTPServer srv(new RequestHandlerFactory, 8009);
	srv.start();

	HTTPClientSession cs("127.0.0.1", srv.socket().address().port());
	cs.setKeepAlive(true);
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/echoBody", HTTPMessage::HTTP_1_1);
	request.setContentType("text/plain");
	request.setChunkedTransferEncoding(true);
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (rbody == body);

	body.assign(1000, 'y');
	request.setKeepAlive(false);
	cs.sendRequest(request) << body;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (!response.getKeepAlive());
	assertTrue (rbody == body);
}


void HTTPServerTest::testMaxKeepAlive()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxKeepAliveRequests(4);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setKeepAlive(true);
	HTTPRequest request("POST", "/echoBody", HTTPMessage::HTTP_1_1);
	request.setContentType("text/plain");
	request.setChunkedTransferEncoding(true);
	std::string body(5000, 'x');
	for (int i = 0; i < 3; ++i)
	{
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (response.getKeepAlive());
		assertTrue (rbody == body);
	}

	{
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (!response.getKeepAlive());
		assertTrue (rbody == body);
	}

	{
		cs.setKeepAlive(false);
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (!response.getKeepAlive());
		assertTrue (rbody == body);
	}
}


void HTTPServerTest::testKeepAliveTimeout()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxKeepAliveRequests(4);
	pParams->setKeepAliveTimeout(Poco::Timespan(3, 0));
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setKeepAlive(true);
	cs.setKeepAliveTimeout(Poco::Timespan(2, 0));
	HTTPRequest request("POST", "/echoBody", HTTPMessage::HTTP_1_1);
	request.setContentType("text/plain");
	request.setChunkedTransferEncoding(true);
	std::string body(5000, 'x');
	for (int i = 0; i < 3; ++i)
	{
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (response.getKeepAlive());
		assertTrue (rbody == body);
	}

	Poco::Thread::sleep(4000);

	{
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (response.getKeepAlive());
		assertTrue (rbody == body);
	}
}


void HTTPServerTest::test100Continue()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/echoBody");
	request.setContentLength(static_cast<int>(body.length()));
	request.setContentType("text/plain");
	request.set("Expect", "100-Continue");
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getContentLength() == body.size());
	assertTrue (response.getContentType() == "text/plain");
	assertTrue (rbody == body);
}


void HTTPServerTest::testRedirect()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/redirect");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_FOUND);
	assertTrue (response.get("Location") == "http://www.appinf.com/");
	assertTrue (rbody.empty());
}


void HTTPServerTest::testAuth()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/auth");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_UNAUTHORIZED);
	assertTrue (response.get("WWW-Authenticate") == "Basic realm=\"/auth\"");
	assertTrue (rbody.empty());
}


void HTTPServerTest::testAuthQuotedRealm()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/authQuoted");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_UNAUTHORIZED);
	assertEqual ("Basic realm=\"realm \\\"quoted\\\" \\\\ test\"", response.get("WWW-Authenticate"));
	Poco::Net::HTTPAuthenticationParams params;
	params.fromResponse(response);
	assertEqual ("realm \"quoted\" \\ test", params.getRealm());
	assertTrue (rbody.empty());
}


void HTTPServerTest::testNotImpl()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/notImpl");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_NOT_IMPLEMENTED);
	assertTrue (rbody.empty());
}


void HTTPServerTest::testBuffer()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/buffer");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (rbody == "xxxxxxxxxx");
}

void HTTPServerTest::testFile()
{
	std::string payload(sendFileSize, 'x');
	
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();
	
	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/file");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (rbody == payload);
}


void HTTPServerTest::testFileKeepAlive()
{
	std::string payload(sendFileSize, 'x');

	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setKeepAlive(true);
	for (int i = 0; i < 2; ++i)
	{
		HTTPRequest request("GET", "/file", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request);
		HTTPResponse response;
		std::string rbody;
		cs.receiveResponse(response) >> rbody;
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
		assertTrue (response.getContentLength() == sendFileSize);
		assertTrue (response.getKeepAlive());
		assertTrue (rbody == payload);
	}
}


void HTTPServerTest::testEmptyFileKeepAlive()
{
	std::string payload(sendFileSize, 'x');

	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setKeepAlive(true);
	HTTPRequest request("GET", "/emptyFile", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (response.getContentLength() == 0);
	assertTrue (response.getKeepAlive());
	assertTrue (rbody.empty());
	const Poco::Net::SocketAddress clientAddress = cs.socket().address();

	// the connection still carries the next request
	HTTPRequest fileRequest("GET", "/file", HTTPMessage::HTTP_1_1);
	cs.sendRequest(fileRequest);
	HTTPResponse fileResponse;
	std::string fileBody;
	cs.receiveResponse(fileResponse) >> fileBody;
	assertTrue (fileResponse.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (fileBody == payload);
	assertTrue (cs.socket().address() == clientAddress);
}


void HTTPServerTest::testChunkedTrailer()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	HTTPRequest request("GET", "/trailer");
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	cs.receiveResponse(response) >> rbody;
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (rbody == "xxxxxxxxxx");
	assertTrue (!cs.responseTrailer().empty());
	assertTrue (cs.responseTrailer().get("Trailer-1") == "Value 1");
	assertTrue (cs.responseTrailer().get("Trailer-2") == "Value 2");
}


void HTTPServerTest::setUp()
{
}


void HTTPServerTest::tearDown()
{
}


namespace
{
	std::string sendRaw(Poco::UInt16 port, const std::string& request)
	{
		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", port));
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		std::string response;
		char buffer[512];
		try
		{
			int n = ss.receiveBytes(buffer, sizeof(buffer));
			while (n > 0)
			{
				response.append(buffer, n);
				if (response.find("\r\n\r\n") != std::string::npos) break;
				n = ss.receiveBytes(buffer, sizeof(buffer));
			}
		}
		catch (Poco::Exception&)
		{
		}
		return response;
	}

	std::optional<std::string> receiveUntilClosed(Poco::Net::StreamSocket& ss)
		/// Returns everything received until the server closes the connection, or
		/// nothing if the connection is still open when the receive timeout expires.
	{
		std::string response;
		char buffer[1024];
		try
		{
			int n = ss.receiveBytes(buffer, sizeof(buffer));
			while (n > 0)
			{
				response.append(buffer, n);
				n = ss.receiveBytes(buffer, sizeof(buffer));
			}
		}
		catch (Poco::Net::NetException&)
		{
			// A server that closes the connection with unread data resets or aborts it.
		}
		catch (Poco::TimeoutException&)
		{
			return std::nullopt;
		}
		return response;
	}


	[[nodiscard]] std::string receiveToEnd(Poco::Net::StreamSocket& ss)
		/// Returns everything received until the server shuts down its sending side.
		/// Throws if the server resets the connection or the receive timeout expires.
	{
		std::string response;
		char buffer[1024];
		int n = ss.receiveBytes(buffer, sizeof(buffer));
		while (n > 0)
		{
			response.append(buffer, n);
			n = ss.receiveBytes(buffer, sizeof(buffer));
		}
		return response;
	}


	std::optional<std::string> receiveUntil(Poco::Net::StreamSocket& ss, const std::string& marker)
		/// Returns everything received once it contains the marker, or nothing if the
		/// receive timeout expires or the server closes or resets the connection before that.
	{
		std::string response;
		char buffer[1024];
		try
		{
			int n = ss.receiveBytes(buffer, sizeof(buffer));
			while (n > 0)
			{
				response.append(buffer, n);
				if (response.find(marker) != std::string::npos) return response;
				n = ss.receiveBytes(buffer, sizeof(buffer));
			}
		}
		catch (Poco::Net::NetException&)
		{
		}
		catch (Poco::TimeoutException&)
		{
		}
		return std::nullopt;
	}

	std::optional<std::string> exchangeUntilClosed(HTTPServerParams* pParams, const std::string& request, bool shutdownSend)
		/// Starts a server with the given parameters, sends the request on a new connection,
		/// shuts down its sending side if shutdownSend is true and returns what receiveUntilClosed() returns.
		/// A send that fails because the server closed the connection is not an error;
		/// a send that times out returns nothing.
	{
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, pParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(10, 0));
		ss.setSendTimeout(Poco::Timespan(10, 0));
		try
		{
			ss.sendBytes(request.data(), static_cast<int>(request.size()));
			if (shutdownSend) ss.shutdownSend();
		}
		catch (Poco::TimeoutException&)
		{
			return std::nullopt;
		}
		catch (Poco::IOException&)
		{
		}
		return receiveUntilClosed(ss);
	}

	bool trickleUntilClosed(Poco::Net::StreamSocket& ss)
		/// Sends one byte every 300 ms, which stays well within the connection timeout of each read,
		/// and returns true once the server closes the connection, or false after 5 seconds.
	{
		const Poco::Timespan interval(0, 300000);
		Poco::Stopwatch sw;
		sw.start();
		try
		{
			while (sw.elapsedSeconds() < 5)
			{
				if (ss.poll(interval, Poco::Net::Socket::SELECT_READ))
					return receiveUntilClosed(ss).has_value();
				ss.sendBytes("a", 1);
			}
		}
		catch (Poco::IOException&)
		{
			// The server closed the connection before the last byte was sent.
			return true;
		}
		return false;
	}

	class TimeoutSendSession: public Poco::Net::HTTPServerSession
		/// Sends half of the first write and then fails with a TimeoutException,
		/// as a blocking send with a send timeout does after a partial send.
	{
	public:
		TimeoutSendSession(const Poco::Net::StreamSocket& socket, HTTPServerParams::Ptr pParams):
			HTTPServerSession(socket, pParams)
		{
		}

	protected:
		int write(const char* buffer, std::streamsize length) override
		{
			if (_failed) return HTTPServerSession::write(buffer, length);
			_failed = true;
			HTTPServerSession::write(buffer, length / 2);
			const Poco::TimeoutException exc("Send timed out after a partial send");
			setException(exc);
			throw exc;
		}

	private:
		bool _failed = false;
	};

	class SendFileSession: public Poco::Net::HTTPServerSession
		/// Gives access to sendFile().
	{
	public:
		using HTTPServerSession::HTTPServerSession;
		using HTTPServerSession::sendFile;
	};

	std::string runKeepAliveSession(Poco::UInt16 port, char fill, int requests)
		/// Sends requests whose responses have fixed-length, chunked and
		/// until-close bodies over one keep-alive client session. Returns
		/// a description of the first error, or an empty string.
	{
		try
		{
			HTTPClientSession cs("127.0.0.1", port);
			cs.setKeepAlive(true);
			cs.setTimeout(Poco::Timespan(10, 0));
			for (int i = 0; i < requests; ++i)
			{
				const std::string body(3000 + 1000*(i % 7), fill);
				const int framing = i % 3;
				HTTPRequest request("POST", framing == 2 ? "/echoUntilClose" : "/echoBody", HTTPMessage::HTTP_1_1);
				request.setContentType("text/plain");
				if (framing == 1)
					request.setChunkedTransferEncoding(true);
				else
					request.setContentLength(static_cast<std::streamsize>(body.length()));
				cs.sendRequest(request) << body;
				HTTPResponse response;
				std::string rbody;
				StreamCopier::copyToString(cs.receiveResponse(response), rbody);
				if (rbody != body)
					return "request " + std::to_string(i) + ": response body differs from the request body";
				if (framing == 0 && response.getContentLength() != static_cast<std::streamsize>(body.length()))
					return "request " + std::to_string(i) + ": response has no matching Content-Length";
				if (framing == 1 && !response.getChunkedTransferEncoding())
					return "request " + std::to_string(i) + ": response is not chunked";
				if (framing == 2 && response.getKeepAlive())
					return "request " + std::to_string(i) + ": until-close response keeps the connection alive";
			}
		}
		catch (Poco::Exception& exc)
		{
			return exc.displayText();
		}
		return std::string();
	}
}


void HTTPServerTest::testFramingConflicts()
{
	ServerSocket svs(0);
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();
	const Poco::UInt16 port = svs.address().port();

	const std::string head("POST /echoBody HTTP/1.1\r\nHost: test\r\n");

	// Both framing headers present: the length is ambiguous.
	std::string response = sendRaw(port, head +
		"Transfer-Encoding: chunked\r\nContent-Length: 2\r\n\r\n");
	assertTrue (response.starts_with("HTTP/1.1 400"));

	response = sendRaw(port, head + "Content-Length: 2\r\nContent-Length: 3\r\n\r\nhi");
	assertTrue (response.starts_with("HTTP/1.1 400"));

	// A thousands separator must not turn 5 into 55.
	response = sendRaw(port, head + "Content-Length: 5,5\r\n\r\nhello");
	assertTrue (response.starts_with("HTTP/1.1 400"));

	response = sendRaw(port, head + "Content-Length: 99999999999999999999\r\n\r\nhello");
	assertTrue (response.starts_with("HTTP/1.1 400"));

	// A transfer coding other than chunked does not frame the body.
	response = sendRaw(port, head + "Transfer-Encoding: gzip, chunked\r\n\r\n");
	assertTrue (response.starts_with("HTTP/1.1 400"));

	// The unambiguous case must still be served.
	response = sendRaw(port, head + "Content-Length: 2\r\n\r\nhi");
	assertTrue (response.starts_with("HTTP/1.1 200"));

	srv.stop();
}


void HTTPServerTest::testChunkedFramingError()
{
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /echoBody HTTP/1.1\r\nHost: test\r\nTransfer-Encoding: chunked\r\n\r\n"
		"0\n\n"
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\n\r\n", true);
	assertTrue (response.has_value());
	assertTrue (response->find("GET /echoHeader") == std::string::npos);
}


void HTTPServerTest::testHeaderEndWithoutLF()
{
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\n\rX: y\r\n\r\n", true);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 400"));
}


void HTTPServerTest::testIncompleteHeader()
{
	const std::string requestLine("GET /buffer HTTP/1.1\r\n");
	const std::string header(requestLine + "A: b\r\n\r\n");
	for (std::size_t size = requestLine.size(); size <= header.size(); ++size)
	{
		const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams, header.substr(0, size), true);
		assertTrue (response.has_value());
		assertTrue (response->starts_with(size < header.size() ? "HTTP/1.1 400" : "HTTP/1.1 200"));
	}
}


void HTTPServerTest::testUnreadRequestBody()
{
	const std::string body("GET /echoHeader HTTP/1.1\r\nHost: smuggled\r\n\r\n");
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /buffer HTTP/1.1\r\nHost: test\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body +
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->find("smuggled") == std::string::npos);
	assertTrue (response->find("Host: test") != std::string::npos);
}


void HTTPServerTest::testUnreadChunkedRequestBody()
{
	const std::string body("GET /echoHeader HTTP/1.1\r\nHost: smuggled\r\n\r\n");
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /buffer HTTP/1.1\r\nHost: test\r\nTransfer-Encoding: chunked\r\n\r\n" +
		Poco::NumberFormatter::formatHex(body.size()) + "\r\n" + body + "\r\n0\r\n\r\n"
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->find("smuggled") == std::string::npos);
	assertTrue (response->find("Host: test") != std::string::npos);
}


// Checks that the server ends the connection after a request with an unread body above the drain limit.
void HTTPServerTest::testLargeUnreadRequestBody()
{
	const std::string body(10 * 1024 * 1024, 'x');
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /buffer HTTP/1.1\r\nHost: test\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body, false);
	assertTrue (response.has_value());
}


void HTTPServerTest::testResponseBeforeUnreadRequestBody()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();

	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	const std::string head("POST /buffer HTTP/1.1\r\nHost: test\r\nContent-Length: 10\r\n\r\nxxxxx");
	ss.sendBytes(head.data(), static_cast<int>(head.size()));
	if (!receiveUntil(ss, "\r\n\r\nxxxxxxxxxx").has_value()) failmsg("server held the response back until the request body was complete");

	const std::string rest("xxxxxGET /echoHeader HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n");
	ss.sendBytes(rest.data(), static_cast<int>(rest.size()));
	const std::optional<std::string> next = receiveUntilClosed(ss);
	assertTrue (next.has_value());
	assertTrue (next->find("GET /echoHeader") != std::string::npos);

	srv.stop();
}


void HTTPServerTest::testNonBlockingHandlerClosesConnection()
{
	const std::string framedBodies[] = {
		"Transfer-Encoding: chunked\r\n\r\n40\r\n0123",
		"Content-Length: 64\r\n\r\n0123"
	};
	for (const std::string& body: framedBodies)
	{
		HTTPServerParams* pParams = new HTTPServerParams;
		pParams->setTimeout(Poco::Timespan(5, 0));
		const std::optional<std::string> response = exchangeUntilClosed(pParams,
			"POST /nonBlocking HTTP/1.1\r\nHost: test\r\n" + body, false);
		assertTrue (response.has_value());
		assertTrue (response->find("HTTP/1.1 200 OK") != std::string::npos);
	}
}


void HTTPServerTest::testSendFileOnNonBlockingSocket()
{
	// The header is sent before the file.
	assertOneResponseThenHandlerException("/nonBlockingFile", "HTTP/1.1 200", "Net Exception: sendFile() not supported for non-blocking sockets");
}


void HTTPServerTest::testFailedSendFileIsNetworkException()
{
	Poco::TemporaryFile file;
	{
		FileOutputStream ostr(file.path());
		ostr << std::string(sendFileSize, 'x');
	}
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	Poco::Net::StreamSocket client(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	SendFileSession session(svs.acceptConnection(), new HTTPServerParams);
	client.setLinger(true, 0);
	client.close();
	if (!session.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_READ)) failmsg("the reset did not arrive");

	bool failed = false;
	try
	{
		static_cast<void>(session.sendFile(std::make_unique<Poco::FileInputStream>(file.path()), file.path(), sendFileSize));
	}
	catch (const Poco::Exception&)
	{
		failed = true;
	}
	assertTrue (failed);
	assertTrue (session.networkException() != nullptr);
}


void HTTPServerTest::testHandlerNonBlockingReadThenBlocking()
{
	std::string data("GET /echoHeader HTTP/1.1\r\nHost: smuggled\r\n\r\n");
	data.resize(60, 'x');
	const std::pair<std::string, std::string> framedBodies[] = {
		{"Content-Length: 64\r\n\r\n0123", data},
		{"Transfer-Encoding: chunked\r\n\r\n40\r\n0123", data + "\r\n0\r\n\r\n"}
	};
	for (const auto& [head, rest]: framedBodies)
	{
		HTTPServerParams* pParams = new HTTPServerParams;
		pParams->setTimeout(Poco::Timespan(5, 0));
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, pParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(10, 0));
		const std::string request("POST /toggleBlocking HTTP/1.1\r\nHost: test\r\n" + head);
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		if (!receiveUntil(ss, "\r\n\r\nxxxxxxxxxx").has_value()) failmsg("server did not respond to the request");

		const std::string next(rest + "GET /echoHeader HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n");
		ss.sendBytes(next.data(), static_cast<int>(next.size()));
		const std::optional<std::string> response = receiveUntilClosed(ss);
		assertTrue (response.has_value());
		assertTrue (response->find("smuggled") == std::string::npos);
		assertTrue (response->find("Host: test") != std::string::npos);

		srv.stop();
	}
}


void HTTPServerTest::testIncompleteFixedLengthRequest()
{
	const std::string request("POST /bodyStatus HTTP/1.1\r\nHost: test\r\nContent-Length: 100\r\n\r\n0123456789");
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams, request, true);
	assertTrue (response.has_value());
	assertTrue (response->find("\r\n\r\n10 incomplete") != std::string::npos);
}


void HTTPServerTest::testSocketTimeouts()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request("GET", "/socketTimeouts", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	HTTPResponse response;
	std::string rbody;
	StreamCopier::copyToString(cs.receiveResponse(response), rbody);
	assertEqual ("60 60", rbody);

	srv.stop();

	ServerSocket svs2(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setTimeout(Poco::Timespan(7, 0));
	HTTPServer srv2(new RequestHandlerFactory, svs2, pParams);
	srv2.start();

	HTTPClientSession cs2("127.0.0.1", svs2.address().port());
	cs2.setTimeout(Poco::Timespan(10, 0));
	cs2.sendRequest(request);
	std::string rbody2;
	StreamCopier::copyToString(cs2.receiveResponse(response), rbody2);
	assertEqual ("7 7", rbody2);

	srv2.stop();
}


void HTTPServerTest::testFieldNameWhitespace()
{
	const std::string body("GET /echoHeader HTTP/1.1\r\nHost: smuggled\r\n\r\n");
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /echoBody HTTP/1.1\r\nHost: test\r\nContent-Length : " + std::to_string(body.size()) + "\r\n\r\n" + body, false);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, 12, "HTTP/1.1 400") == 0);
	assertTrue (response->find("smuggled") == std::string::npos);
}


void HTTPServerTest::testRedirectLineBreak()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	const std::optional<std::string> response = exchangeUntilClosed(pParams,
		"GET /lineBreakRedirect HTTP/1.1\r\nHost: test\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, 12, "HTTP/1.1 500") == 0);
	assertTrue (response->find("injected") == std::string::npos);
}


void HTTPServerTest::testSendLineBreak()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	const std::optional<std::string> response = exchangeUntilClosed(pParams,
		"GET /lineBreakSend HTTP/1.1\r\nHost: test\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, 12, "HTTP/1.1 500") == 0);
	assertTrue (response->find("injected") == std::string::npos);
}


void HTTPServerTest::testEchoDecodedLineBreak()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setAutoDecodeHeaders(true);
	const std::optional<std::string> response = exchangeUntilClosed(pParams,
		"GET /echoField HTTP/1.1\r\nHost: test\r\nX-Echo: =?UTF-8?Q?x=0D=0ASet-Cookie:_injected=1?=\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, 12, "HTTP/1.1 200") == 0);
	assertTrue (response->find("\r\nX-Echo: =?UTF-8?Q?x=0D=0ASet-Cookie:_injected=1?=\r\n") != std::string::npos);
	assertTrue (response->find("\r\nSet-Cookie") == std::string::npos);
}


void HTTPServerTest::testNoAutoDecode()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	assertTrue (!pParams->getAutoDecodeHeaders());
	pParams->setKeepAlive(false);
	const std::optional<std::string> response = exchangeUntilClosed(pParams,
		"GET /echoField HTTP/1.1\r\nHost: test\r\nX-Echo: =?UTF-8?Q?abc?=\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, 12, "HTTP/1.1 200") == 0);
	assertTrue (response->find("\r\nX-Echo: =?UTF-8?Q?abc?=\r\n") != std::string::npos);
}


void HTTPServerTest::testSlowRequestHeader()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setRequestHeaderTimeout(Poco::Timespan(1, 0));
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	const std::string head("GET /echoHeader HTTP/1.1\r\nHost: test\r\nX-Slow: ");
	ss.sendBytes(head.data(), static_cast<int>(head.size()));
	if (!trickleUntilClosed(ss)) failmsg("server did not close a connection whose request header exceeded the timeout");

	srv.stop();
}


void HTTPServerTest::testSlowUnreadRequestBody()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setRequestHeaderTimeout(Poco::Timespan(1, 0));
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	const std::string head("POST /echoField HTTP/1.1\r\nHost: test\r\nContent-Length: 1000\r\n\r\n");
	ss.sendBytes(head.data(), static_cast<int>(head.size()));

	std::string response;
	char buffer[1024];
	while (response.find("\r\n\r\n") == std::string::npos)
	{
		const int n = ss.receiveBytes(buffer, sizeof(buffer));
		if (n <= 0) failmsg("server closed the connection before the response");
		response.append(buffer, n);
	}
	assertTrue (response.starts_with("HTTP/1.1 200"));
	if (!trickleUntilClosed(ss)) failmsg("server did not close a connection whose unread request body exceeded the timeout");

	srv.stop();
}


void HTTPServerTest::testInvalidRequestHeaderClearsDeadline()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setTimeout(Poco::Timespan(5, 0));
	pParams->setRequestHeaderTimeout(Poco::Timespan(1, 0));
	Poco::Net::HTTPServerSession session(svs.acceptConnection(), pParams);
	Poco::Net::HTTPServerResponseImpl response(session);

	// A method one character longer than the limit; the header stream consumes the whole line.
	const std::string invalid(std::string(33, 'X') + "\r\n");
	ss.sendBytes(invalid.data(), static_cast<int>(invalid.size()));
	try
	{
		Poco::Net::HTTPServerRequestImpl request(response, session, pParams.get());
		fail("invalid request method - must throw");
	}
	catch (Poco::Net::MessageException&)
	{
	}

	// A read after the request header deadline has passed.
	Poco::Thread::sleep(1200);
	ss.sendBytes("data", 4);
	Poco::Net::HTTPFixedLengthInputStream istr(session, 4);
	std::string data;
	istr >> data;
	assertTrue (data == "data");
}


void HTTPServerTest::testFailedResponseWriteNotRepeated()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	ss.setReceiveTimeout(Poco::Timespan(2, 0));
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	TimeoutSendSession session(svs.acceptConnection(), pParams);
	const std::string body("0123456789");
	{
		Poco::Net::HTTPFixedLengthOutputStream ostr(session, static_cast<Poco::Net::HTTPFixedLengthStreamBuf::ContentLength>(body.size()));
		ostr << body;
		ostr.flush();
		assertTrue (ostr.bad());
	}
	session.socket().close();
	const std::optional<std::string> received = receiveUntilClosed(ss);
	assertTrue (received.has_value());
	assertTrue (*received == "01234");
}


void HTTPServerTest::testParallelKeepAliveSessions()
{
	// Concurrency smoke test.
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	// Every client operation has a 10 second timeout, which bounds each thread.
	constexpr int sessions = 8;
	std::vector<std::string> errors(sessions);
	std::vector<std::thread> clients;
	for (int i = 0; i < sessions; ++i)
	{
		clients.emplace_back([&errors, i, port = svs.address().port()]()
		{
			errors[i] = runKeepAliveSession(port, static_cast<char>('a' + i), 60);
		});
	}
	for (auto& client: clients) client.join();
	srv.stop();

	for (const auto& error: errors)
	{
		if (!error.empty()) failmsg(error);
	}
}


void HTTPServerTest::testDestroyRunningSubclass()
{
	// Only ThreadSanitizer shows the defect: a data race on the vptr between the destructor of the
	// derived class and a virtual call of run() in the server thread. The rest checks that a server
	// of a derived class still answers a request.
	{
		ServerSocket svs(0);
		DerivedHTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();
	}
	ServerSocket svs(0);
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	DerivedHTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();
	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
	const std::string body("hello, world");
	HTTPRequest request("POST", "/echoBody");
	request.setContentLength(static_cast<std::streamsize>(body.length()));
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	StreamCopier::copyToString(cs.receiveResponse(response), rbody);
	assertTrue (rbody == body);
}


void HTTPServerTest::testStopEndsIdleKeepAliveConnection()
{
	const Poco::Timespan KEEP_ALIVE_TIMEOUT(10, 0);
	const Poco::Timespan IDLE_PAUSE(0, 200000);
	const Poco::Timespan END_TIMEOUT(5, 0);
	const Poco::Timespan CHECK_INTERVAL(0, 10000);

	for (const bool abortCurrent: {true, false})
	{
		CountingErrorHandler handler;
		ErrorHandlerGuard guard(handler);

		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setKeepAlive(true);
		pParams->setKeepAliveTimeout(KEEP_ALIVE_TIMEOUT);
		HTTPServer srv(new RequestHandlerFactory, svs, pParams);
		srv.start();

		HTTPClientSession cs("127.0.0.1", svs.address().port());
		cs.setTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		cs.setKeepAlive(true);
		const std::string body("hello, world");
		HTTPRequest request("POST", "/echoBody", HTTPMessage::HTTP_1_1);
		request.setContentLength(static_cast<std::streamsize>(body.length()));
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		StreamCopier::copyToString(cs.receiveResponse(response), rbody);
		assertTrue (rbody == body);
		assertTrue (response.getKeepAlive());

		// nothing reports that the connection waits for the next request: the pause lets it get there
		Poco::Thread::sleep(static_cast<long>(IDLE_PAUSE.totalMilliseconds()));

		srv.stopAll(abortCurrent);
		const Poco::Clock stopped;
		while (srv.currentConnections() > 0 && stopped.elapsed() < END_TIMEOUT.totalMicroseconds())
		{
			Poco::Thread::sleep(static_cast<long>(CHECK_INTERVAL.totalMilliseconds()));
		}

		// the connection has ended long before its keep-alive timeout, and without an error report
		assertEqual (0, srv.currentConnections());
		assertEqual (0, handler.reports());
	}
}


void HTTPServerTest::testStopKeepsIdleConnectionOfOtherServer()
{
	const std::string request("GET /keepAlive HTTP/1.1\r\nHost: localhost\r\n\r\n");
	const std::string body("\r\n\r\nkeep-alive");

	for (const bool abortCurrent: {true, false})
	{
		HTTPRequestHandlerFactory::Ptr pFactory = new RequestHandlerFactory;
		ServerSocket stoppedSocket(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer stoppedServer(pFactory, stoppedSocket, new HTTPServerParams);
		stoppedServer.start();
		ServerSocket runningSocket(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer runningServer(pFactory, runningSocket, new HTTPServerParams);
		runningServer.start();

		Poco::Net::StreamSocket stoppedClient(Poco::Net::SocketAddress("127.0.0.1", stoppedSocket.address().port()));
		stoppedClient.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		stoppedClient.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveUntil(stoppedClient, body).has_value());
		Poco::Net::StreamSocket runningClient(Poco::Net::SocketAddress("127.0.0.1", runningSocket.address().port()));
		runningClient.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		runningClient.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveUntil(runningClient, body).has_value());

		stoppedServer.stopAll(abortCurrent);

		assertTrue (receiveUntilClosed(stoppedClient).has_value());
		runningClient.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveUntil(runningClient, body).has_value());
	}
}


void HTTPServerTest::testStopKeepsRequestOfOtherServer()
{
	const std::string request("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	const std::string body("\r\n\r\nreleased");

	for (const bool abortCurrent: {true, false})
	{
		Poco::SharedPtr<WaitingRequestHandlerFactory> pFactory = new WaitingRequestHandlerFactory;
		ServerSocket stoppedSocket(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer stoppedServer(pFactory, stoppedSocket, new HTTPServerParams);
		stoppedServer.start();
		ServerSocket runningSocket(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer runningServer(pFactory, runningSocket, new HTTPServerParams);
		runningServer.start();

		Poco::Net::StreamSocket client(Poco::Net::SocketAddress("127.0.0.1", runningSocket.address().port()));
		client.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		client.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (pFactory->waitStarted(ROUND_TRIP_TIMEOUT));

		stoppedServer.stopAll(abortCurrent);
		pFactory->release();

		assertTrue (receiveUntil(client, body).has_value());
		client.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveUntil(client, body).has_value());
	}
}


void HTTPServerTest::testFactoryStopsConnectionWithoutServer()
{
	const std::string request("GET /keepAlive HTTP/1.1\r\nHost: localhost\r\n\r\n");

	for (const bool abortCurrent: {true, false})
	{
		Poco::SharedPtr<StoppingRequestHandlerFactory> pFactory = new StoppingRequestHandlerFactory;
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		Poco::Net::TCPServer srv(new Poco::Net::HTTPServerConnectionFactory(pParams, pFactory), svs, pParams);
		srv.start();

		Poco::Net::StreamSocket client(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		client.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		client.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveUntil(client, "\r\n\r\nkeep-alive").has_value());

		pFactory->stopConnections(abortCurrent);

		assertTrue (receiveUntilClosed(client).has_value());
	}
}


void HTTPServerTest::testSocketMovedOut()
{
	for (const bool keepAlive: {false, true})
	{
		CountingErrorHandler handler;
		ErrorHandlerGuard guard(handler);

		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		HTTPClientSession cs("127.0.0.1", svs.address().port());
		cs.setTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		cs.setKeepAlive(keepAlive);
		HTTPRequest request("GET", "/socketMovedOut", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request);
		HTTPResponse response;
		std::string rbody;
		StreamCopier::copyToString(cs.receiveResponse(response), rbody);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
		assertTrue (rbody.empty());

		// The connection releases its socket only after it has reported its exceptions.
		char c = 0;
		assertEqual (0, cs.socket().receiveBytes(&c, 1));
		assertEqual (0, handler.reports());
	}
}


void HTTPServerTest::testSocketMovedOutThrows()
{
	assertOnlyHandlerExceptionReported("/socketMovedOutThrows", "Runtime exception: the handler failed");
}


void HTTPServerTest::testSocketDetachedThrows()
{
	assertOnlyHandlerExceptionReported("/socketDetachedThrows", "Runtime exception: the handler failed");
}


void HTTPServerTest::testSocketDetachedThrowsMessageException()
{
	assertOnlyHandlerExceptionReported("/socketDetachedThrowsMessage", "Malformed message: the handler failed");
}


void HTTPServerTest::testHandlerMessageExceptionOneResponse()
{
	assertOneResponseThenHandlerException("/multipartThrows", "HTTP/1.1 500", "Malformed multipart message: the handler failed");
}


void HTTPServerTest::testHandlerMessageExceptionAfterResponse()
{
	assertOneResponseThenHandlerException("/respondsThenThrowsMessage", "HTTP/1.1 200", "Malformed message: the handler failed");
}


void HTTPServerTest::testHandlerNoMessageExceptionReported()
{
	assertOneResponseThenHandlerException("/throwsNoMessage", "HTTP/1.1 500", "No message received: the handler failed");
}


void HTTPServerTest::assertOneResponseThenHandlerException(const std::string& uri, const std::string& statusLine, const std::string& exceptionText)
{
	const Poco::Timespan END_TIMEOUT(5, 0);
	const Poco::Timespan CHECK_INTERVAL(0, 10000);

	TextErrorHandler handler;
	ErrorHandlerGuard guard(handler);

	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();

	Poco::Net::StreamSocket cs(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	cs.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
	const std::string request("GET " + uri + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
	cs.sendBytes(request.data(), static_cast<int>(request.size()));

	const std::optional<std::string> response = receiveUntilClosed(cs);
	assertTrue (response.has_value());
	assertTrue (response->compare(0, statusLine.size(), statusLine) == 0);
	assertTrue (response->find("HTTP/1.1", statusLine.size()) == std::string::npos);

	// The session closes the connection before the exception reaches the ErrorHandler.
	const Poco::Clock closed;
	while (srv.currentConnections() > 0 && closed.elapsed() < END_TIMEOUT.totalMicroseconds())
	{
		Poco::Thread::sleep(static_cast<long>(CHECK_INTERVAL.totalMilliseconds()));
	}
	assertEqual (0, srv.currentConnections());
	assertEqual (1, handler.reports());
	assertEqual (exceptionText, handler.text());
}


void HTTPServerTest::assertOnlyHandlerExceptionReported(const std::string& uri, const std::string& exceptionText)
{
	const Poco::Timespan RECEIVE_TIMEOUT(5, 0);

	for (const bool keepAlive: {false, true})
	{
		TextErrorHandler handler;
		ErrorHandlerGuard guard(handler);

		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		Poco::Net::StreamSocket cs(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		cs.setReceiveTimeout(RECEIVE_TIMEOUT);
		std::string request("GET " + uri + " HTTP/1.1\r\nHost: localhost\r\n");
		if (!keepAlive) request += "Connection: close\r\n";
		request += "\r\n";
		cs.sendBytes(request.data(), static_cast<int>(request.size()));

		// The connection releases its socket only after it has reported its exceptions.
		char c = 0;
		assertEqual (0, cs.receiveBytes(&c, 1));
		assertEqual (1, handler.reports());
		assertEqual (exceptionText, handler.text());
	}
}


void HTTPServerTest::testExceptionLeavesChunkedBodyIncomplete()
{
	const std::string chunk("\r\n\r\n4\r\nsent\r\n");
	const std::string lastChunk("0\r\n\r\n");
	std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /echoBody HTTP/1.1\r\nHost: test\r\nConnection: close\r\nTransfer-Encoding: chunked" + chunk + lastChunk, false);
	assertTrue (response.has_value());
	assertTrue (response->ends_with(chunk + lastChunk));

	TextErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	response = exchangeUntilClosed(new HTTPServerParams, "GET /chunkedThrows HTTP/1.1\r\nHost: test\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 200"));
	assertTrue (response->ends_with(chunk));
}


void HTTPServerTest::testHandlerKeepAliveDoesNotOverrideClose()
{
	// The client does not shut down its sending side: the server ends the connection.
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"GET /keepAlive HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n"
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->find("keep-alive") != std::string::npos);
	assertTrue (response->find("GET /echoHeader") == std::string::npos);
}


void HTTPServerTest::testHeaderLineBufferBoundary()
{
	const std::string fieldPrefix("X-Long: ");

	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	constexpr std::size_t LINE_LENGTHS[] = {
		HEADER_CHUNK_SIZE - 1,
		HEADER_CHUNK_SIZE,
		HEADER_CHUNK_SIZE + 1,
		2 * HEADER_CHUNK_SIZE - 1,
		2 * HEADER_CHUNK_SIZE,
		2 * HEADER_CHUNK_SIZE + 1
	};

	for (const std::size_t lineLen: LINE_LENGTHS)
	{
		HTTPClientSession cs("127.0.0.1", svs.address().port());
		cs.setTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		cs.setKeepAlive(true);

		const std::string longValue(lineLen - fieldPrefix.size(), 'a');
		HTTPRequest request(HTTPRequest::HTTP_GET, "/echoHeader", HTTPMessage::HTTP_1_1);
		request.set("X-Long", longValue);
		request.set("X-After", "preserved");
		cs.sendRequest(request);

		HTTPResponse response;
		std::string rbody;
		StreamCopier::copyToString(cs.receiveResponse(response), rbody);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);

		std::istringstream echoedStream(rbody);
		HTTPRequest echoed;
		echoed.read(echoedStream);
		assertEqual (longValue, echoed.get("X-Long"));
		assertEqual (std::string("preserved"), echoed.get("X-After"));

		// Verify the keep-alive connection stays framed for a subsequent request.
		HTTPRequest second(HTTPRequest::HTTP_GET, "/echoHeader", HTTPMessage::HTTP_1_1);
		second.set("X-Second", "ok");
		cs.sendRequest(second);

		HTTPResponse secondResponse;
		std::string secondBody;
		StreamCopier::copyToString(cs.receiveResponse(secondResponse), secondBody);
		assertTrue (secondResponse.getStatus() == HTTPResponse::HTTP_OK);

		std::istringstream secondStream(secondBody);
		HTTPRequest echoedSecond;
		echoedSecond.read(secondStream);
		assertEqual (std::string("ok"), echoedSecond.get("X-Second"));
	}
}


void HTTPServerTest::testRequestLineBufferBoundary()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	HTTPServer srv(new RequestHandlerFactory, svs, pParams);
	srv.start();

	HTTPClientSession cs("127.0.0.1", svs.address().port());
	cs.setTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
	cs.setKeepAlive(true);

	// Request line of exact length HEADER_CHUNK_SIZE without CR LF:
	// "GET " (4) + "/echoHeader?" (12) + query + " HTTP/1.1" (9).
	const std::string uriPrefix("/echoHeader?");
	const std::size_t queryLen = HEADER_CHUNK_SIZE - 4 - uriPrefix.size() - 9;
	const std::string uri = uriPrefix + std::string(queryLen, 'q');
	HTTPRequest request(HTTPRequest::HTTP_GET, uri, HTTPMessage::HTTP_1_1);
	request.set("X-After", "after-request-line");
	cs.sendRequest(request);

	HTTPResponse response;
	std::string rbody;
	StreamCopier::copyToString(cs.receiveResponse(response), rbody);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);

	std::istringstream echoedStream(rbody);
	HTTPRequest echoed;
	echoed.read(echoedStream);
	assertEqual (uri, echoed.getURI());
	assertEqual (std::string("after-request-line"), echoed.get("X-After"));
}


void HTTPServerTest::testLeadingBareLFBeforeRequestLine()
{
	// A bare LF before the request line is skipped; it does not end the header.
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"\nGET /echoHeader HTTP/1.1\r\nHost: test\r\nX-After: bare-lf\r\nConnection: close\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 200"));
	assertTrue (response->find("\r\n\r\nGET /echoHeader HTTP/1.1\r\n") != std::string::npos);
	assertTrue (response->find("X-After: bare-lf\r\n") != std::string::npos);
}


void HTTPServerTest::testStdExceptionGets500()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"GET /stdThrows HTTP/1.1\r\nHost: test\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 500"));

	// The connection closes before the exception reaches the ErrorHandler.
	assertTrue (waitForCondition([&handler] { return handler.reports() > 0; }, 5000, 10));
	assertEqual (1, handler.stdExceptions());
	assertEqual (1, handler.reports());
}


void HTTPServerTest::testExceptionAfterCutOffChunkedBody()
{
	TextErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"POST /multipartThrows HTTP/1.1\r\nHost: test\r\nTransfer-Encoding: chunked\r\n\r\n4", true);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 500"));

	// The connection closes before the exception reaches the ErrorHandler.
	assertTrue (waitForCondition([&handler] { return handler.reports() > 0; }, 5000, 10));
	assertEqual ("Malformed multipart message: the handler failed", handler.text());
	assertEqual (1, handler.reports());
}


void HTTPServerTest::testSwitchingProtocolsWithoutDetachEndsConnection()
{
	const std::optional<std::string> response = exchangeUntilClosed(new HTTPServerParams,
		"GET /switchingProtocols HTTP/1.1\r\nHost: test\r\n\r\n"
		"GET /echoHeader HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n", false);
	assertTrue (response.has_value());
	assertTrue (response->starts_with("HTTP/1.1 101"));
	assertTrue (response->find("GET /echoHeader") == std::string::npos);
}


void HTTPServerTest::testResponseBeforeDiscardedInput()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);

	const std::string data(1024 * 1024, 'x');
	const std::string length("Content-Length: " + std::to_string(data.size()) + "\r\n\r\n");
	const std::pair<std::string, std::string> requests[] = {
		// the last request of the connection and one behind it
		{"GET /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\nPOST /buffer HTTP/1.1\r\nHost: test\r\n" + length, "HTTP/1.1 200"},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\n" + length, "HTTP/1.1 200"},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\n" + length, "HTTP/1.1 200"},
		{"POST /unknown HTTP/1.1\r\nHost: test\r\n" + length, "HTTP/1.1 501"},
		{"POST /multipartThrows HTTP/1.1\r\nHost: test\r\n" + length, "HTTP/1.1 500"},
		{"POST /buffer HTTP/1.1\r\nHost : test\r\n" + length, "HTTP/1.1 400"}
	};
	for (const auto& [head, statusLine]: requests)
	{
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		ss.setSendTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		const std::string request(head + data);
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		const std::string response = receiveToEnd(ss);
		assertTrue (response.starts_with(statusLine));
		assertTrue (response.find("HTTP/1.1", statusLine.size()) == std::string::npos);
		ss.close();
		assertTrue (waitForCondition([&srv] { return srv.currentConnections() == 0; }, 5000, 10));
	}
	// the exception of /multipartThrows
	assertEqual (1, handler.reports());
}


void HTTPServerTest::testDiscardEndsWhileClientSends()
{
	ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();

	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
	ss.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
	const std::string request("POST /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\nContent-Length: 1000\r\n\r\n");
	ss.sendBytes(request.data(), static_cast<int>(request.size()));
	assertTrue (receiveToEnd(ss).starts_with("HTTP/1.1 200"));

	const auto ended = [&srv, &ss]
	{
		if (srv.currentConnections() == 0) return true;
		try
		{
			ss.sendBytes("x", 1);
		}
		catch (const Poco::IOException&)
		{
			// The server has closed the connection, which still counts for a moment.
		}
		return false;
	};
	assertTrue (waitForCondition(ended, 10000));
}


void HTTPServerTest::testResponseBeforeFurtherRequest()
{
	const std::string body("hello");
	const std::string fields(" /largeResponse HTTP/1.1\r\nHost: test\r\nConnection: close\r\nExpect: 100-continue\r\n");
	const std::string further("GET /buffer HTTP/1.1\r\nHost: test\r\n\r\n");
	const std::pair<std::string, std::string> requests[] = {
		{"GET" + fields + "\r\n", further},
		// the handler does not read the body
		{"POST" + fields + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n", body + further}
	};
	for (const auto& [request, input]: requests)
	{
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		// The server has read the header of the request, so the input behind it stays in the socket.
		assertTrue (receiveUntil(ss, "100 Continue\r\n\r\n").has_value());
		ss.sendBytes(input.data(), static_cast<int>(input.size()));

		const std::string response = receiveToEnd(ss);
		assertTrue (response.starts_with("HTTP/1.1 200"));
		const std::string headerEnd("\r\n\r\n");
		const std::size_t headerSize = response.find(headerEnd);
		assertTrue (headerSize != std::string::npos);
		assertEqual (LargeResponseRequestHandler::BODY_SIZE, response.size() - headerSize - headerEnd.size());
	}
}


void HTTPServerTest::testOpenClientHoldsNoThread()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);

	const std::string chunkedBody("Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n");
	// larger than the buffer of the session
	const std::string largeBody("Content-Length: 8000\r\n\r\n" + std::string(8000, 'x'));
	const std::pair<std::string, std::string> requests[] = {
		{"GET /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\n\r\n", "HTTP/1.1 200"},
		{"POST /echoBody HTTP/1.1\r\nHost: test\r\nConnection: close\r\nContent-Length: 5\r\n\r\nhello", "HTTP/1.1 200"},
		{"POST /echoBody HTTP/1.1\r\nHost: test\r\nConnection: close\r\n" + chunkedBody, "HTTP/1.1 200"},
		// the handler does not read the body, which arrives completely
		{"POST /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\nContent-Length: 5\r\n\r\nhello", "HTTP/1.1 200"},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\n" + chunkedBody, "HTTP/1.1 200"},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\nConnection: close\r\n" + largeBody, "HTTP/1.1 200"},
		{"POST /multipartThrows HTTP/1.1\r\nHost: test\r\n" + chunkedBody, "HTTP/1.1 500"}
	};
	for (const auto& [request, statusLine]: requests)
	{
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveToEnd(ss).starts_with(statusLine));

		// less than the 2 s for which the server discards input
		assertTrue (waitForCondition([&srv] { return srv.currentConnections() == 0; }, 1000, 10));
	}
	// the exception of /multipartThrows
	assertEqual (1, handler.reports());
}


void HTTPServerTest::testStopEndsDiscard()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);

	const std::string fields("Connection: close\r\nContent-Length: 1000\r\n\r\n");
	const std::pair<std::string, bool> requests[] = {
		{"POST /buffer HTTP/1.1\r\nHost: test\r\n" + fields, true},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\n" + fields, false},
		{"POST /unknown HTTP/1.1\r\nHost: test\r\n" + fields, false},
		{"POST /multipartThrows HTTP/1.1\r\nHost: test\r\n" + fields, false},
		{"POST /buffer HTTP/1.1\r\nHost: test\r\nTransfer-Encoding: gzip\r\n" + fields, false}
	};
	for (const auto& [request, abortCurrent]: requests)
	{
		ServerSocket svs(Poco::Net::SocketAddress("127.0.0.1", 0));
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		srv.start();

		Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", svs.address().port()));
		ss.setReceiveTimeout(Poco::Timespan(ROUND_TRIP_TIMEOUT));
		ss.sendBytes(request.data(), static_cast<int>(request.size()));
		assertTrue (receiveToEnd(ss).starts_with("HTTP/1.1"));

		// the server waits for the rest of the body
		assertFalse (waitForCondition([&srv] { return srv.currentConnections() == 0; }, 300, 10));

		// less than what is left of the 2 s for which the server discards input
		const Poco::Clock stopped;
		srv.stopAll(abortCurrent);
		assertTrue (waitForCondition([&srv] { return srv.currentConnections() == 0; }, 5000, 10));
		assertTrue (stopped.elapsed() < Poco::Timespan::SECONDS);
	}
	// the exception of /multipartThrows
	assertEqual (1, handler.reports());
}


CppUnit::Test* HTTPServerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPServerTest");

	CppUnit_addTest(pSuite, HTTPServerTest, testIdentityRequest);
	CppUnit_addTest(pSuite, HTTPServerTest, testFramingConflicts);
	CppUnit_addTest(pSuite, HTTPServerTest, testPutIdentityRequest);
	CppUnit_addTest(pSuite, HTTPServerTest, testChunkedRequest);
	CppUnit_addTest(pSuite, HTTPServerTest, testIdentityRequestKeepAlive);
	CppUnit_addTest(pSuite, HTTPServerTest, testChunkedRequestKeepAlive);
	CppUnit_addTest(pSuite, HTTPServerTest, testMaxKeepAlive);
	CppUnit_addTest(pSuite, HTTPServerTest, testKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPServerTest, test100Continue);
	CppUnit_addTest(pSuite, HTTPServerTest, testRedirect);
	CppUnit_addTest(pSuite, HTTPServerTest, testAuth);
	CppUnit_addTest(pSuite, HTTPServerTest, testAuthQuotedRealm);
	CppUnit_addTest(pSuite, HTTPServerTest, testNoAutoDecode);
	CppUnit_addTest(pSuite, HTTPServerTest, testNotImpl);
	CppUnit_addTest(pSuite, HTTPServerTest, testBuffer);
	CppUnit_addTest(pSuite, HTTPServerTest, testFile);
	CppUnit_addTest(pSuite, HTTPServerTest, testFileKeepAlive);
	CppUnit_addTest(pSuite, HTTPServerTest, testEmptyFileKeepAlive);
	CppUnit_addTest(pSuite, HTTPServerTest, testChunkedTrailer);
	CppUnit_addTest(pSuite, HTTPServerTest, testChunkedFramingError);
	CppUnit_addTest(pSuite, HTTPServerTest, testHeaderEndWithoutLF);
	CppUnit_addTest(pSuite, HTTPServerTest, testIncompleteHeader);
	CppUnit_addTest(pSuite, HTTPServerTest, testUnreadRequestBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testUnreadChunkedRequestBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testLargeUnreadRequestBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testResponseBeforeUnreadRequestBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testNonBlockingHandlerClosesConnection);
	CppUnit_addTest(pSuite, HTTPServerTest, testSendFileOnNonBlockingSocket);
	CppUnit_addTest(pSuite, HTTPServerTest, testFailedSendFileIsNetworkException);
	CppUnit_addTest(pSuite, HTTPServerTest, testHandlerNonBlockingReadThenBlocking);
	CppUnit_addTest(pSuite, HTTPServerTest, testIncompleteFixedLengthRequest);
	CppUnit_addTest(pSuite, HTTPServerTest, testSocketTimeouts);
	CppUnit_addTest(pSuite, HTTPServerTest, testFieldNameWhitespace);
	CppUnit_addTest(pSuite, HTTPServerTest, testRedirectLineBreak);
	CppUnit_addTest(pSuite, HTTPServerTest, testSendLineBreak);
	CppUnit_addTest(pSuite, HTTPServerTest, testEchoDecodedLineBreak);
	CppUnit_addTest(pSuite, HTTPServerTest, testSlowRequestHeader);
	CppUnit_addTest(pSuite, HTTPServerTest, testSlowUnreadRequestBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testInvalidRequestHeaderClearsDeadline);
	CppUnit_addTest(pSuite, HTTPServerTest, testFailedResponseWriteNotRepeated);
	CppUnit_addTest(pSuite, HTTPServerTest, testParallelKeepAliveSessions);
	CppUnit_addTest(pSuite, HTTPServerTest, testDestroyRunningSubclass);
	CppUnit_addTest(pSuite, HTTPServerTest, testStopEndsIdleKeepAliveConnection);
	CppUnit_addTest(pSuite, HTTPServerTest, testStopKeepsIdleConnectionOfOtherServer);
	CppUnit_addTest(pSuite, HTTPServerTest, testStopKeepsRequestOfOtherServer);
	CppUnit_addTest(pSuite, HTTPServerTest, testFactoryStopsConnectionWithoutServer);
	CppUnit_addTest(pSuite, HTTPServerTest, testSocketMovedOut);
	CppUnit_addTest(pSuite, HTTPServerTest, testSocketMovedOutThrows);
	CppUnit_addTest(pSuite, HTTPServerTest, testSocketDetachedThrows);
	CppUnit_addTest(pSuite, HTTPServerTest, testSocketDetachedThrowsMessageException);
	CppUnit_addTest(pSuite, HTTPServerTest, testHandlerMessageExceptionOneResponse);
	CppUnit_addTest(pSuite, HTTPServerTest, testHandlerMessageExceptionAfterResponse);
	CppUnit_addTest(pSuite, HTTPServerTest, testHandlerNoMessageExceptionReported);
	CppUnit_addTest(pSuite, HTTPServerTest, testExceptionLeavesChunkedBodyIncomplete);
	CppUnit_addTest(pSuite, HTTPServerTest, testHandlerKeepAliveDoesNotOverrideClose);
	CppUnit_addTest(pSuite, HTTPServerTest, testHeaderLineBufferBoundary);
	CppUnit_addTest(pSuite, HTTPServerTest, testRequestLineBufferBoundary);
	CppUnit_addTest(pSuite, HTTPServerTest, testLeadingBareLFBeforeRequestLine);
	CppUnit_addTest(pSuite, HTTPServerTest, testStdExceptionGets500);
	CppUnit_addTest(pSuite, HTTPServerTest, testExceptionAfterCutOffChunkedBody);
	CppUnit_addTest(pSuite, HTTPServerTest, testSwitchingProtocolsWithoutDetachEndsConnection);
	CppUnit_addTest(pSuite, HTTPServerTest, testResponseBeforeDiscardedInput);
	CppUnit_addTest(pSuite, HTTPServerTest, testDiscardEndsWhileClientSends);
	CppUnit_addTest(pSuite, HTTPServerTest, testResponseBeforeFurtherRequest);
	CppUnit_addTest(pSuite, HTTPServerTest, testOpenClientHoldsNoThread);
	CppUnit_addTest(pSuite, HTTPServerTest, testStopEndsDiscard);

	return pSuite;
}
