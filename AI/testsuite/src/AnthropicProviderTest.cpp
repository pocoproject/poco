//
// AnthropicProviderTest.cpp
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "AnthropicProviderTest.h"
#include "CannedServer.h"
#include "WaitingSession.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/AnthropicProvider.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/ProxyConfig.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#if defined(POCO_AI_TEST_NETSSL)
#include "Poco/Net/Context.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Environment.h"
#include "Poco/Runnable.h"
#endif
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/Bugcheck.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Clock.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include "Poco/DateTime.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/Format.h"
#include "Poco/String.h"
#include "Poco/Timestamp.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <fstream>
#include <ios>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>


using namespace Poco::AI;
using Poco::JSON::Object;
using Poco::JSON::Array;
using namespace std::chrono_literals;
using StopReason = ChatResult::StopReason;
using FailureCode = ContentEvent::FailureCode;
using ContentEventCallback = LLMProvider::ContentEventCallback;
using SessionFactory = LLMProvider::SessionFactory;


namespace
{
	const std::string SSE("text/event-stream");

	constexpr std::array<long, 2> CANCEL_DELAYS{0, 200};
		/// The time in milliseconds between the event a test waits for and the
		/// cancel: the cancel meets a call that still runs, and one that waits.
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.
	constexpr Poco::Timestamp::TimeDiff MAX_END_TIME = 5 * Poco::Timestamp::resolution();
		/// The most that a call goes on after its cancel, in microseconds.
	constexpr std::chrono::milliseconds SHORT_TIMEOUT = 300ms;
		/// The timeout of a call that has to end with it.
	constexpr std::chrono::milliseconds LONG_TIMEOUT = 20s;
		/// The timeout of a call that must not wait for it.


	class SilentSession: public Poco::Net::HTTPClientSession
		/// A session that fails to send a request, with exceptions that have
		/// no message.
	{
	public:
		using Poco::Net::HTTPClientSession::HTTPClientSession;

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;
	};


	std::ostream& SilentSession::sendRequest(Poco::Net::HTTPRequest& request)
	{
		if (request.getMethod() == Poco::Net::HTTPRequest::HTTP_POST) throw Poco::TimeoutException();
		throw Poco::Net::HTTPException();
	}


	class BreakingSession: public Poco::Net::HTTPClientSession
		/// A session whose connection breaks after its first write, which has
		/// the head of a request.
	{
	public:
		using Poco::Net::HTTPClientSession::HTTPClientSession;

	protected:
		[[nodiscard]] int write(const char* buffer, std::streamsize length) override;

	private:
		bool _hasWritten = false;
	};


	int BreakingSession::write(const char* buffer, std::streamsize length)
	{
		if (_hasWritten)
		{
			const Poco::IOException broken("Broken pipe");
			setException(broken);
			throw broken;
		}
		_hasWritten = true;
		return Poco::Net::HTTPClientSession::write(buffer, length);
	}


	[[nodiscard]] std::string sse(const std::string& type, const std::string& json)
	{
		return "event: " + type + "\ndata: " + json + "\n\n";
	}


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] AnthropicProvider::Params params(const std::string& baseUrl)
	{
		AnthropicProvider::Params params;
		params.baseURI = Poco::URI(baseUrl);
		params.apiKey = "test-key";
		params.model = "test-model";
		params.maxTokens = 100;
		params.timeout = 30s;
		return params;
	}


	[[nodiscard]] ChatRequest userRequest(const std::string& text, const std::string& systemPrompt = std::string())
	{
		ChatRequest request;
		request.systemPrompt = systemPrompt;
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "user");
		pMessage->set("content", text);
		request.messages.add(pMessage);
		return request;
	}


	class PatientSession: public Poco::Net::HTTPClientSession
		/// A session that sends the body of a request once the server has
		/// begun to answer.
	{
	public:
		using Poco::Net::HTTPClientSession::HTTPClientSession;

	protected:
		int write(const char* buffer, std::streamsize length) override;

	private:
		bool _hasWritten = false;
	};


	int PatientSession::write(const char* buffer, std::streamsize length)
	{
		if (_hasWritten) socket().poll(Poco::Timespan(10, 0), Poco::Net::Socket::SELECT_READ);
		_hasWritten = true;
		return Poco::Net::HTTPClientSession::write(buffer, length);
	}


	class GlobalProxyGuard
		/// Sets a global proxy that wants a sign-in while it lives, and then
		/// puts back what there was.
	{
	public:
		GlobalProxyGuard();
		~GlobalProxyGuard();

		GlobalProxyGuard(const GlobalProxyGuard&) = delete;
		GlobalProxyGuard(GlobalProxyGuard&&) = delete;
		GlobalProxyGuard& operator = (const GlobalProxyGuard&) = delete;
		GlobalProxyGuard& operator = (GlobalProxyGuard&&) = delete;

	private:
		const Poco::Net::ProxyConfig _previous;
	};


	GlobalProxyGuard::GlobalProxyGuard():
		_previous(Poco::Net::HTTPClientSession::getGlobalProxyConfig())
	{
		Poco::Net::ProxyConfig config;
		config.host = "proxy.invalid";
		config.username = "user";
		config.password = "secret";
		config.authMethod = Poco::Net::ProxyAuthentication::Digest;
		Poco::Net::HTTPClientSession::setGlobalProxyConfig(config);
	}


	GlobalProxyGuard::~GlobalProxyGuard()
	{
		try
		{
			Poco::Net::HTTPClientSession::setGlobalProxyConfig(_previous);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


#if defined(__linux__)
	[[nodiscard]] bool connecting(Poco::UInt16 port)
		/// Returns true if the kernel lists a connection to the loopback port
		/// as SYN_SENT: a connect under way that nobody answers.
	{
		std::ifstream table("/proc/net/tcp");
		const std::string remote = Poco::format(":%04X", static_cast<unsigned>(port));
		std::string line;
		while (std::getline(table, line))
		{
			std::istringstream fields(line);
			std::string slot;
			std::string local;
			std::string peer;
			std::string state;
			fields >> slot >> local >> peer >> state;
			if (state == "02" && peer.size() > remote.size() && peer.ends_with(remote)) return true;
		}
		return false;
	}
#endif


	[[nodiscard]] Poco::AI::MCP::Tool weatherTool()
	{
		Poco::AI::MCP::Tool tool;
		tool.name = "weather";
		tool.description = "The weather of a city.";
		tool.inputSchema = parse("{\"type\":\"object\",\"properties\":{\"city\":{\"type\":\"string\"}}}");
		return tool;
	}


	struct Events
	{
		std::vector<ContentEvent> events;
		Poco::Event textArrived;
			/// Set once a piece of text has arrived.

		[[nodiscard]] ContentEventCallback callback();
		[[nodiscard]] int errors() const;
		[[nodiscard]] const ContentEvent* firstError() const;
		[[nodiscard]] const ContentEvent& error() const;
			/// The first error. Throws if there is none, which fails the test.
		[[nodiscard]] std::string text() const;
	};


	ContentEventCallback Events::callback()
	{
		return [this](const ContentEvent& event)
		{
			events.push_back(event);
			if (event.type == ContentEvent::Type::TEXT) textArrived.set();
		};
	}


	int Events::errors() const
	{
		int n = 0;
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::FAILURE) ++n;
		return n;
	}


	const ContentEvent* Events::firstError() const
	{
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::FAILURE) return &event;
		return nullptr;
	}


	const ContentEvent& Events::error() const
	{
		const ContentEvent* pError = firstError();
		poco_check_ptr(pError);
		return *pError;
	}


	std::string Events::text() const
	{
		std::string all;
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::TEXT) all += event.text;
		return all;
	}


	[[nodiscard]] std::string textStream()
	{
		return sse("message_start", "{\"type\":\"message_start\",\"message\":{\"id\":\"m1\",\"usage\":{\"input_tokens\":10,\"cache_read_input_tokens\":4,\"cache_creation_input_tokens\":0}}}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"Hel\"}}")
			+ sse("ping", "{\"type\":\"ping\"}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"lo\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
			+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"end_turn\"},\"usage\":{\"output_tokens\":5}}")
			+ sse("message_stop", "{\"type\":\"message_stop\"}");
	}


	[[nodiscard]] std::string toolStream(const std::string& arguments1 = "{\\\"city\\\":", const std::string& arguments2 = "\\\"Paris\\\"}")
	{
		return sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"weather\",\"input\":{}}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"" + arguments1 + "\"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"" + arguments2 + "\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
			+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"output_tokens\":7}}")
			+ sse("message_stop", "{\"type\":\"message_stop\"}");
	}


	[[nodiscard]] std::string thinkingStream()
	{
		return sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"Let me \"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"think.\"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"sig-abc\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"redacted_thinking\",\"data\":\"opaque==\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":1}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"I will check.\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":2}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":3,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_9\",\"name\":\"weather\",\"input\":{}}}")
			+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":3,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"city\\\":\\\"Rome\\\"}\"}}")
			+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":3}")
			+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"output_tokens\":9}}")
			+ sse("message_stop", "{\"type\":\"message_stop\"}");
	}


	[[nodiscard]] CannedServer::Response refused(const std::string& message)
	{
		return CannedServer::makeResponse(400, "application/json", "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"" + message + "\"}}");
	}


	[[nodiscard]] CannedServer::Response answerToValidTools(const std::string& requestBody)
		/// Refuses a tool with a schema whose root the API does not take.
	{
		const Array::Ptr pTools = parse(requestBody)->getArray("tools");
		for (unsigned i = 0; i < pTools->size(); ++i)
		{
			const Object::Ptr pSchema = pTools->getObject(i)->getObject("input_schema");
			if (pSchema->optValue<std::string>("type", "") != "object") return refused("input_schema.type: Input should be 'object'");
			for (const char* keyword: {"oneOf", "anyOf", "allOf"})
			{
				if (pSchema->has(keyword)) return refused("input_schema does not support oneOf, allOf, or anyOf at the top level");
			}
		}
		return CannedServer::makeResponse(200, SSE, textStream());
	}


	[[nodiscard]] CannedServer::Response answerToValidResults(const std::string& requestBody)
		/// Refuses a tool result the API does not take.
	{
		const Array::Ptr pMessages = parse(requestBody)->getArray("messages");
		const Object::Ptr pResult = pMessages->getObject(static_cast<unsigned>(pMessages->size() - 1))->getArray("content")->getObject(0);
		const bool isError = pResult->optValue<bool>("is_error", false);
		const Array::Ptr pContent = pResult->getArray("content");
		bool isEmpty = true;
		for (unsigned i = 0; pContent != nullptr && i < pContent->size(); ++i)
		{
			const Object::Ptr pBlock = pContent->getObject(i);
			const bool isText = pBlock->getValue<std::string>("type") == "text";
			if (isError && !isText) return refused("all content must be type `text` if `is_error` is true");
			if (!isText && pBlock->getObject("source")->getValue<std::string>("data").empty()) return refused("image cannot be empty");
			if (!isText || !pBlock->getValue<std::string>("text").empty()) isEmpty = false;
		}
		if (isError && isEmpty) return refused("content cannot be empty if `is_error` is true");
		return CannedServer::makeResponse(200, SSE, textStream());
	}


	[[nodiscard]] CannedServer::Response answerToCompacted(const std::string& requestBody)
		/// Answers with a compaction of the conversation, until a request
		/// ends with the summary.
	{
		const Array::Ptr pMessages = parse(requestBody)->getArray("messages");
		const Object::Ptr pLast = pMessages->getObject(static_cast<unsigned>(pMessages->size() - 1));
		if (pLast->isArray("content"))
		{
			const Object::Ptr pBlock = pLast->getArray("content")->getObject(0);
			if (pBlock->getValue<std::string>("type") == "compaction" && pBlock->get("content").isString()) return CannedServer::makeResponse(200, SSE, textStream());
		}
		return CannedServer::makeResponse(200, SSE,
			sse("message_start", R"({"type":"message_start","message":{"usage":{"input_tokens":3}}})")
			+ sse("content_block_start", R"({"type":"content_block_start","index":0,"content_block":{"type":"compaction","content":null,"encrypted_content":null}})")
			+ sse("content_block_delta", R"({"type":"content_block_delta","index":0,"delta":{"type":"compaction_delta","content":"The user wants a map.","encrypted_content":"opaque=="}})")
			+ sse("content_block_stop", R"({"type":"content_block_stop","index":0})")
			+ sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":"compaction"},"usage":{"output_tokens":9}})")
			+ sse("message_stop", R"({"type":"message_stop"})"));
	}


	[[nodiscard]] std::string withStopReason(std::string stream, const std::string& reason)
		/// The stream with another stop reason.
	{
		const std::string member = "\"stop_reason\":\"";
		const std::string::size_type begin = stream.find(member) + member.size();
		return stream.replace(begin, stream.find('"', begin) - begin, reason);
	}


	class CancellingSession: public Poco::Net::HTTPClientSession
		/// A session that cancels the call before it connects.
	{
	public:
		CancellingSession() = delete;
		CancellingSession(const Poco::URI& uri, Cancellation& cancellation);

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;

	private:
		Cancellation& _cancellation;
	};


	CancellingSession::CancellingSession(const Poco::URI& uri, Cancellation& cancellation):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_cancellation(cancellation)
	{
	}


	std::ostream& CancellingSession::sendRequest(Poco::Net::HTTPRequest& request)
	{
		_cancellation.cancel();
		return Poco::Net::HTTPClientSession::sendRequest(request);
	}


	class SwappingSession: public Poco::Net::HTTPClientSession
		/// A session that has another socket once it is connected, as one
		/// that goes through a proxy to an https server has.
	{
	public:
		SwappingSession() = delete;
		explicit SwappingSession(const Poco::URI& uri);

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;
	};


	SwappingSession::SwappingSession(const Poco::URI& uri):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort())
	{
		setKeepAlive(true);
	}


	std::ostream& SwappingSession::sendRequest(Poco::Net::HTTPRequest& request)
	{
		Poco::Net::StreamSocket connected;
		connected.connect(Poco::Net::SocketAddress(getHost(), getPort()));
		attachSocket(connected);
		return Poco::Net::HTTPClientSession::sendRequest(request);
	}


	class TimingOutSession: public Poco::Net::HTTPClientSession
		/// A session whose server is not reached before the timeout.
	{
	public:
		using Poco::Net::HTTPClientSession::HTTPClientSession;

		std::ostream& sendRequest(Poco::Net::HTTPRequest&) override;
	};


	std::ostream& TimingOutSession::sendRequest(Poco::Net::HTTPRequest&)
	{
		const Poco::Clock connecting;
		while (!connecting.isElapsed(getTimeout().totalMicroseconds())) Poco::Thread::sleep(1);
		throw Poco::TimeoutException("connect timed out", "192.0.2.1:443");
	}


	struct ChatThread
		/// Runs one chat call on a thread of its own.
	{
		ChatThread() = delete;
		ChatThread(AnthropicProvider& provider, ChatRequest request);
		~ChatThread();

		ChatThread(const ChatThread&) = delete;
		ChatThread(ChatThread&&) = delete;
		ChatThread& operator = (const ChatThread&) = delete;
		ChatThread& operator = (ChatThread&&) = delete;

		void join();
		[[nodiscard]] bool tryJoin(long milliseconds);

		Cancellation cancellation;
		Events events;
		ChatResult result;
		std::string error;
		std::atomic<bool> finished{false};

	private:
		AnthropicProvider& _provider;
		ChatRequest _request;
		Poco::Thread _thread;
	};


	ChatThread::ChatThread(AnthropicProvider& provider, ChatRequest request):
		_provider(provider),
		_request(std::move(request))
	{
		_thread.startFunc([this]()
		{
			try
			{
				result = _provider.chat(_request, events.callback(), cancellation);
			}
			catch (const Poco::Exception& exc)
			{
				error = exc.displayText();
			}
			finished = true;
		});
	}


	ChatThread::~ChatThread()
	{
		cancellation.cancel();
		_thread.join();
	}


	void ChatThread::join()
	{
		_thread.join();
	}


	bool ChatThread::tryJoin(long milliseconds)
	{
		return _thread.tryJoin(milliseconds);
	}


#if defined(POCO_AI_TEST_NETSSL)
	constexpr Poco::Timespan::TimeDiff MAX_WAIT = MAX_WAIT_MILLISECONDS*Poco::Timespan::MILLISECONDS;
		/// MAX_WAIT_MILLISECONDS in microseconds.
	constexpr Poco::Timespan::TimeDiff MAX_CANCEL_TIME = 100*Poco::Timespan::MILLISECONDS;
		/// The most that cancel() itself takes, in microseconds.
	constexpr long MAX_TLS_END_MILLISECONDS = 1000;
		/// The most that a call over TLS goes on after its cancel.


	[[nodiscard]] Poco::Net::Context::Ptr serverContext()
		/// A server context with the test certificate of NetSSL_OpenSSL.
	{
		const std::string pem = Poco::Environment::get("POCO_BASE") + "/NetSSL_OpenSSL/testsuite/any.pem";
		Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_SERVER_USE, "", "", "", Poco::Net::Context::VERIFY_NONE);
		pContext->useCertificate(Poco::Crypto::X509Certificate(pem));
		pContext->usePrivateKey(Poco::Crypto::EVPPKey("", pem, "secret"));
		return pContext;
	}


	[[nodiscard]] SessionFactory httpsSessions()
		/// Makes https sessions without certificate verification.
	{
		Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
		return [pContext](const Poco::URI& uri)
		{
			return std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), pContext);
		};
	}


	class LateSession: public Poco::Net::HTTPSClientSession
		/// A session whose connect begins late, as after a slow lookup of the
		/// host name.
	{
	public:
		LateSession() = delete;
		LateSession(const Poco::URI& uri, std::chrono::milliseconds delay, Poco::Clock& connecting);

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;

	private:
		std::chrono::milliseconds _delay;
		Poco::Clock& _connecting;
			/// Gets the time at which the connect begins.
	};


	LateSession::LateSession(const Poco::URI& uri, std::chrono::milliseconds delay, Poco::Clock& connecting):
		Poco::Net::HTTPSClientSession(uri.getHost(), uri.getPort(), new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE)),
		_delay(delay),
		_connecting(connecting)
	{
	}


	void LateSession::connect(const Poco::Net::SocketAddress& address)
	{
		std::this_thread::sleep_for(_delay);
		_connecting.update();
		Poco::Net::HTTPSClientSession::connect(address);
	}


	[[nodiscard]] AnthropicProvider httpsProvider(Poco::UInt16 port)
		/// A provider for the https server at the loopback port.
	{
		return AnthropicProvider(params("https://127.0.0.1:" + std::to_string(port) + "/v1"), httpsSessions());
	}


	class EventStreamServer: public Poco::Runnable
		/// An https server for one call, in a thread of its own: reads the
		/// request head, sends what its mode says, and records how the client
		/// ends the connection. The destructor waits for the thread.
	{
	public:
		enum class Mode
			/// What the server sends after the request head.
		{
			STREAMING, /// An event stream with a piece of text every 50 milliseconds
			SILENT     /// Nothing, and keeps the connection until join()
		};

		EventStreamServer() = delete;
		explicit EventStreamServer(Mode mode);
		~EventStreamServer() override;

		EventStreamServer(const EventStreamServer&) = delete;
		EventStreamServer(EventStreamServer&&) = delete;
		EventStreamServer& operator = (const EventStreamServer&) = delete;
		EventStreamServer& operator = (EventStreamServer&&) = delete;

		[[nodiscard]] Poco::UInt16 port() const;

		[[nodiscard]] bool waitForRequest(long milliseconds);
			/// Returns true once the server has read the request head.

		void join();
			/// Waits until the server has ended.

		[[nodiscard]] bool closedByAlert() const;
			/// Returns true if the client ended the connection with a
			/// close_notify alert. Valid after join().

		void run() override;

	private:
		[[nodiscard]] static int stream(Poco::Net::SecureStreamSocket& socket);
			/// Sends the event stream, reading between the pieces. Returns the
			/// result of the read that found the end of the connection, or -1
			/// if the client did not end it within 3 seconds.

		[[nodiscard]] static int drain(Poco::Net::SecureStreamSocket& socket);
			/// Reads until the client ends the connection, and returns the
			/// result of the last read.

		Poco::Net::SecureServerSocket _listener;
		Mode _mode;
		Poco::Event _requestRead;
		Poco::Event _joining;
		Poco::Thread _thread;
		bool _joined = false;
		bool _closedByAlert = false;
	};


	EventStreamServer::EventStreamServer(Mode mode):
		_listener(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()),
		_mode(mode)
	{
		_thread.start(*this);
	}


	EventStreamServer::~EventStreamServer()
	{
		try
		{
			join();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	Poco::UInt16 EventStreamServer::port() const
	{
		return _listener.address().port();
	}


	bool EventStreamServer::waitForRequest(long milliseconds)
	{
		return _requestRead.tryWait(milliseconds);
	}


	void EventStreamServer::join()
	{
		_joining.set();
		if (!_joined)
		{
			_thread.join();
			_joined = true;
		}
	}


	bool EventStreamServer::closedByAlert() const
	{
		return _closedByAlert;
	}


	void EventStreamServer::run()
	{
		try
		{
			if (!_listener.poll(MAX_WAIT, Poco::Net::Socket::SELECT_READ)) return;
			Poco::Net::SecureStreamSocket socket(_listener.acceptConnection());
			socket.setReceiveTimeout(MAX_WAIT);
			std::string head;
			char c = 0;
			while (head.find("\r\n\r\n") == std::string::npos && socket.receiveBytes(&c, 1) == 1)
			{
				head += c;
			}
			_requestRead.set();
			if (_mode == Mode::SILENT) _joining.tryWait(MAX_WAIT_MILLISECONDS);
			const int n = _mode == Mode::STREAMING ? stream(socket) : drain(socket);
			// A TCP close also reads as 0; only the client's alert lets shutdown() return 1.
			_closedByAlert = (n == 0 && socket.shutdown() == 1);
		}
		catch (const Poco::Exception&)
		{
			// The client has ended the connection.
		}
	}


	int EventStreamServer::stream(Poco::Net::SecureStreamSocket& socket)
	{
		const std::string start = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
			+ sse("message_start", "{\"type\":\"message_start\",\"message\":{\"id\":\"m1\",\"usage\":{\"input_tokens\":1}}}")
			+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}");
		socket.sendBytes(start.data(), static_cast<int>(start.size()));
		const std::string piece = sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"x\"}}");
		const Poco::Timespan interval(0, 50000);
		const Poco::Clock started;
		char buffer[256];
		while (!started.isElapsed(3 * Poco::Clock::resolution()))
		{
			socket.sendBytes(piece.data(), static_cast<int>(piece.size()));
			if (socket.poll(interval, Poco::Net::Socket::SELECT_READ))
			{
				const int n = socket.receiveBytes(buffer, sizeof(buffer));
				if (n <= 0) return n;
			}
		}
		return -1;
	}


	int EventStreamServer::drain(Poco::Net::SecureStreamSocket& socket)
	{
		char buffer[256];
		int n = 0;
		do
		{
			n = socket.receiveBytes(buffer, sizeof(buffer));
		}
		while (n > 0);
		return n;
	}
#endif
}


AnthropicProviderTest::AnthropicProviderTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


AnthropicProviderTest::~AnthropicProviderTest() = default;


void AnthropicProviderTest::testRequestBody()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Hi", "Be brief.");
	request.tools.push_back(weatherTool());
	Poco::AI::MCP::Tool second = weatherTool();
	second.name = "clock";
	second.description.clear();
	request.tools.push_back(second);
	request.toolChoice = ChatRequest::ToolChoice::NONE;
	Cancellation cancellation;
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));

	assertEqual(std::string("/v1/messages"), server.path());
	assertEqual(std::string("test-key"), server.header("x-api-key"));
	assertEqual(std::string(AnthropicProvider::DEFAULT_API_VERSION), server.header("anthropic-version"));
	Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("test-model"), pBody->getValue<std::string>("model"));
	assertEqual(100, pBody->getValue<int>("max_tokens"));
	assertTrue(pBody->getValue<bool>("stream"));
	Object::Ptr pSystem = pBody->getArray("system")->getObject(0);
	assertEqual(std::string("Be brief."), pSystem->getValue<std::string>("text"));
	assertEqual(std::string("ephemeral"), pSystem->getObject("cache_control")->getValue<std::string>("type"));
	Array::Ptr pTools = pBody->getArray("tools");
	assertEqual(2u, static_cast<unsigned>(pTools->size()));
	assertEqual(std::string("weather"), pTools->getObject(0)->getValue<std::string>("name"));
	assertTrue(pTools->getObject(0)->getObject("input_schema")->isObject("properties"));
	assertTrue(!pTools->getObject(0)->has("cache_control"));
	// The description is optional; the cache marker sits on the last tool.
	assertTrue(!pTools->getObject(1)->has("description"));
	assertTrue(pTools->getObject(1)->has("cache_control"));
	assertEqual(std::string("none"), pBody->getObject("tool_choice")->getValue<std::string>("type"));
	// The last block of the last message carries a cache marker too; the
	// caller's message is not changed for it.
	Object::Ptr pLastBlock = pBody->getArray("messages")->getObject(0)->getArray("content")->getObject(0);
	assertEqual(std::string("Hi"), pLastBlock->getValue<std::string>("text"));
	assertEqual(std::string("ephemeral"), pLastBlock->getObject("cache_control")->getValue<std::string>("type"));
	assertEqual(std::string("Hi"), request.messages.getObject(0)->getValue<std::string>("content"));
	assertEqual(16000, AnthropicProvider::Params().maxTokens);
}


void AnthropicProviderTest::testToolSchemaRoot()
{
	// What the API refuses at the root of a schema goes into the description;
	// the other keywords, and all of them below the root, stay.
	const std::string schema = R"({"not":{"required":["zip"]},"oneOf":[{"required":["city"]}],"properties":{"city":{"anyOf":[{"type":"string"},{"type":"null"}]}}})";
	ChatRequest request = userRequest("Weather?");
	request.tools.push_back(weatherTool());
	request.tools.back().inputSchema = parse(schema);
	request.tools.push_back(Poco::AI::MCP::Tool());
	request.tools.back().name = "now";
	request.tools.push_back(weatherTool());
	request.tools.back().inputSchema = parse(R"({"type":"object"})");
	CannedServer server(answerToValidTools);
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	assertEqual(std::string("Hello"), provider.chat(request, events.callback(), cancellation).text);
	assertTrue(events.firstError() == nullptr);

	const Array::Ptr pTools = parse(server.request())->getArray("tools");
	std::ostringstream first;
	pTools->getObject(0)->stringify(first);
	assertEqual(std::string(R"({"description":"The weather of a city.\nThe input must also match this JSON Schema: {\"oneOf\":[{\"required\":[\"city\"]}]}",)")
		+ R"("input_schema":{"not":{"required":["zip"]},"properties":{"city":{"anyOf":[{"type":"string"},{"type":"null"}]}},"type":"object"},"name":"weather"})", first.str());
	assertTrue(!pTools->getObject(1)->has("description"));
	std::ostringstream second;
	pTools->getObject(1)->getObject("input_schema")->stringify(second);
	assertEqual(std::string(R"({"properties":{},"type":"object"})"), second.str());
	// A schema that names no properties goes on allowing any.
	std::ostringstream third;
	pTools->getObject(2)->getObject("input_schema")->stringify(third);
	assertEqual(std::string(R"({"additionalProperties":true,"properties":{},"type":"object"})"), third.str());

	// The tool itself stays as it is.
	std::ostringstream unchanged;
	request.tools[0].inputSchema->stringify(unchanged);
	assertEqual(schema, unchanged.str());
}


void AnthropicProviderTest::testCacheMarkers()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;

	// On a tool result that ends the conversation.
	ChatRequest request = userRequest("Weather?");
	Object::Ptr pTurn = parse("{\"role\":\"assistant\",\"content\":[{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"weather\",\"input\":{}}]}");
	request.messages.add(pTurn);
	Poco::AI::MCP::ToolResult toolResult;
	toolResult.addText("Sunny");
	provider.appendToolResult(request.messages, "t1", toolResult);
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));
	Array::Ptr pMessages = parse(server.request())->getArray("messages");
	Object::Ptr pResult = pMessages->getObject(2)->getArray("content")->getObject(0);
	assertEqual(std::string("tool_result"), pResult->getValue<std::string>("type"));
	assertTrue(pResult->has("cache_control"));
	assertTrue(!pMessages->getObject(1)->getArray("content")->getObject(0)->has("cache_control"));
	assertTrue(!request.messages.getObject(2)->getArray("content")->getObject(0)->has("cache_control"));

	// Not on a thinking block.
	ChatRequest thinking = userRequest("Hm");
	thinking.messages.add(parse("{\"role\":\"assistant\",\"content\":[{\"type\":\"thinking\",\"thinking\":\"x\",\"signature\":\"s\"}]}"));
	static_cast<void>(provider.chat(thinking, ContentEventCallback(), cancellation));
	Object::Ptr pThinking = parse(server.request())->getArray("messages")->getObject(1)->getArray("content")->getObject(0);
	assertTrue(!pThinking->has("cache_control"));

	// On the last block of a content that an application holds by value.
	Array blocks;
	blocks.add(parse("{\"type\":\"text\",\"text\":\"Rain?\"}"));
	Object::Ptr pByValue = new Object;
	pByValue->set("role", "user");
	pByValue->set("content", blocks);
	ChatRequest byValue;
	byValue.messages.add(pByValue);
	static_cast<void>(provider.chat(byValue, ContentEventCallback(), cancellation));
	assertTrue(parse(server.request())->getArray("messages")->getObject(0)->getArray("content")->getObject(0)->has("cache_control"));
}


void AnthropicProviderTest::testRequestMembersAndHeaders()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.requestMembers = parse("{\"thinking\":{\"type\":\"adaptive\"},\"metadata\":{\"user_id\":\"u1\"}}");
	settings.headers.set("anthropic-beta", "test-beta");
	AnthropicProvider provider(settings);
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("adaptive"), pBody->getObject("thinking")->getValue<std::string>("type"));
	assertEqual(std::string("u1"), pBody->getObject("metadata")->getValue<std::string>("user_id"));
	assertEqual(100, pBody->getValue<int>("max_tokens"));
	assertEqual(std::string("test-beta"), server.header("anthropic-beta"));
	// The settings' object is not the one that went out.
	assertTrue(!settings.requestMembers->has("model"));

	// The members the provider builds itself are refused.
	const std::vector<std::string> built = {"model", "max_tokens", "messages", "system", "stream", "tools", "tool_choice"};
	for (const std::string& name: built)
	{
		AnthropicProvider::Params reserved = params(server.baseUrl());
		reserved.requestMembers = new Object;
		reserved.requestMembers->set(name, 1);
		try
		{
			AnthropicProvider refused(reserved);
			fail("a member the provider builds must be refused: " + name);
		}
		catch (const Poco::InvalidArgumentException& exc)
		{
			assertMessageEqual("The provider builds this request member itself, or cannot work with it: " + name, exc.message());
		}
	}
}


void AnthropicProviderTest::testWithoutKey()
{
	// Without a key there is no header for it, but the one the settings name,
	// as for a gateway with a key of its own.
	CannedServer server(SSE, textStream());
	CannedServer listing("application/json", "{\"data\":[{\"id\":\"m\"}]}");
	Cancellation cancellation;
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.apiKey.clear();
	static_cast<void>(AnthropicProvider(settings).chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	assertTrue(!server.hasHeader("x-api-key"));
	settings.headers.set("x-api-key", "gateway-key");
	static_cast<void>(AnthropicProvider(settings).chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	assertEqual(std::string("gateway-key"), server.header("x-api-key"));

	settings.baseURI = Poco::URI(listing.baseUrl());
	static_cast<void>(AnthropicProvider(settings).listModels(cancellation));
	assertEqual(std::string("gateway-key"), listing.header("x-api-key"));
	settings.headers.clear();
	static_cast<void>(AnthropicProvider(settings).listModels(cancellation));
	assertTrue(!listing.hasHeader("x-api-key"));
}


void AnthropicProviderTest::testEmptySystemPrompt()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	Object::Ptr pBody = parse(server.request());
	assertTrue(!pBody->has("system"));
	assertTrue(!pBody->has("tools"));
	assertTrue(!pBody->has("tool_choice"));
}


void AnthropicProviderTest::testURIJoin()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider provider(params(server.baseUrl() + "/?beta=yes"));
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	assertEqual(std::string("/v1/messages?beta=yes"), server.path());
}


void AnthropicProviderTest::testStreamedText()
{
	CannedServer server(SSE, textStream());
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);

	assertEqual(std::string("Hello"), events.text());
	assertEqual(0, events.errors());
	assertEqual(std::string("Hello"), result.text);
	assertTrue(result.stopReason == StopReason::END_TURN);
	assertEqual(std::string("end_turn"), result.stopDetail);
	assertEqual(static_cast<Poco::UInt64>(14), result.usage.inputTokens);
	assertEqual(static_cast<Poco::UInt64>(4), result.usage.cachedInputTokens);
	assertEqual(static_cast<Poco::UInt64>(5), result.usage.outputTokens);
	assertTrue(result.toolCalls.empty());
	Array::Ptr pContent = result.assistantMessage->getArray("content");
	assertEqual(std::string("assistant"), result.assistantMessage->getValue<std::string>("role"));
	assertEqual(1u, static_cast<unsigned>(pContent->size()));
	assertEqual(std::string("Hello"), pContent->getObject(0)->getValue<std::string>("text"));
}


void AnthropicProviderTest::testStreamedToolUse()
{
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, toolStream());
	response.chunked = true;
	CannedServer server(response);
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);

	assertTrue(result.stopReason == StopReason::TOOL_USE);
	assertEqual(1u, static_cast<unsigned>(result.toolCalls.size()));
	assertEqual(std::string("toolu_1"), result.toolCalls[0].id);
	assertEqual(std::string("weather"), result.toolCalls[0].name);
	assertEqual(std::string("Paris"), result.toolCalls[0].input->getValue<std::string>("city"));
	assertEqual(1u, static_cast<unsigned>(events.events.size()));
	assertTrue(events.events[0].type == ContentEvent::Type::TOOL_USE);
	Object::Ptr pBlock = result.assistantMessage->getArray("content")->getObject(0);
	assertEqual(std::string("tool_use"), pBlock->getValue<std::string>("type"));
	assertEqual(std::string("Paris"), pBlock->getObject("input")->getValue<std::string>("city"));
}


void AnthropicProviderTest::testThinkingRoundTrip()
{
	CannedServer server(SSE, thinkingStream());
	AnthropicProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Weather in Rome?");
	request.tools.push_back(weatherTool());
	Cancellation cancellation;
	ChatResult result = provider.chat(request, ContentEventCallback(), cancellation);

	// The turn holds the blocks in their order, thinking unchanged with its signature.
	Array::Ptr pContent = result.assistantMessage->getArray("content");
	assertEqual(4u, static_cast<unsigned>(pContent->size()));
	assertEqual(std::string("thinking"), pContent->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string("Let me think."), pContent->getObject(0)->getValue<std::string>("thinking"));
	assertEqual(std::string("sig-abc"), pContent->getObject(0)->getValue<std::string>("signature"));
	assertEqual(std::string("redacted_thinking"), pContent->getObject(1)->getValue<std::string>("type"));
	assertEqual(std::string("opaque=="), pContent->getObject(1)->getValue<std::string>("data"));
	assertEqual(std::string("text"), pContent->getObject(2)->getValue<std::string>("type"));
	assertEqual(std::string("tool_use"), pContent->getObject(3)->getValue<std::string>("type"));

	// The next call sends the turn back as it was, followed by the tool result.
	request.messages.add(result.assistantMessage);
	Poco::AI::MCP::ToolResult toolResult;
	toolResult.addText("Sunny");
	provider.appendToolResult(request.messages, "toolu_9", toolResult);
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));
	Array::Ptr pMessages = parse(server.request(1))->getArray("messages");
	assertEqual(3u, static_cast<unsigned>(pMessages->size()));
	Array::Ptr pSent = pMessages->getObject(1)->getArray("content");
	assertEqual(std::string("thinking"), pSent->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string("sig-abc"), pSent->getObject(0)->getValue<std::string>("signature"));
	assertEqual(std::string("opaque=="), pSent->getObject(1)->getValue<std::string>("data"));
	Object::Ptr pToolResult = pMessages->getObject(2)->getArray("content")->getObject(0);
	assertEqual(std::string("tool_result"), pToolResult->getValue<std::string>("type"));
	assertEqual(std::string("toolu_9"), pToolResult->getValue<std::string>("tool_use_id"));
}


void AnthropicProviderTest::testCutStream()
{
	// The server stops after a tool call is complete, before the end of the message.
	std::string stream = toolStream();
	stream = stream.substr(0, stream.find("event: message_delta"));
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);

	assertTrue(result.stopReason == StopReason::FAILURE);
	assertTrue(result.toolCalls.empty());
	assertTrue(result.assistantMessage == nullptr);
	assertEqual(1, events.errors());
	assertTrue(events.error().code == FailureCode::STREAM_INTERRUPTED);
	// No tool call was reported.
	assertEqual(1u, static_cast<unsigned>(events.events.size()));

	// An event that cannot be read would leave a hole in the answer.
	CannedServer brokenServer(SSE, sse("content_block_delta", "{\"type\":") + textStream());
	AnthropicProvider brokenProvider(params(brokenServer.baseUrl()));
	Events broken;
	assertTrue(brokenProvider.chat(userRequest("Hi"), broken.callback(), cancellation).stopReason == StopReason::FAILURE);
	assertTrue(broken.error().code == FailureCode::STREAM_INTERRUPTED);
}


void AnthropicProviderTest::testAnswerSize()
{
	// A stream that never ends its answer fails once more is kept of it than a
	// response may have. What is not kept does not count.
	const std::string piece(40, 'x');
	const auto delta = [](const std::string& members) { return sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":" + members + "}}"); };
	std::string members;
	std::string blocks;
	for (int i = 1; i <= 100; ++i)
	{
		const std::string number = std::to_string(i);
		members += delta("\"compaction_delta\",\"member" + number + "\":\"" + piece + "\"");
		blocks += sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":" + number + ",\"content_block\":{\"type\":\"redacted_thinking\",\"data\":\"" + piece + "\"}}");
	}
	const auto repeated = [](const std::string& event)
	{
		std::string events;
		for (int i = 0; i < 100; ++i) events += event;
		return events;
	};
	const std::string kept[] = {
		repeated(delta("\"text_delta\",\"text\":\"" + piece + "\"")),
		repeated(delta("\"thinking_delta\",\"thinking\":\"" + piece + "\"")),
		repeated(delta("\"signature_delta\",\"signature\":\"" + piece + "\"")),
		repeated(delta("\"input_json_delta\",\"partial_json\":\"" + piece + "\"")),
		repeated(delta("\"citations_delta\",\"citation\":{\"cited_text\":\"" + piece + "\"}")),
		members,
		blocks
	};
	const auto stopReason = [](const std::string& deltas, std::size_t limit, Events& events)
	{
		const std::string stream = textStream();
		const std::string::size_type start = stream.find("event: content_block_delta");
		CannedServer server(SSE, stream.substr(0, start) + deltas + stream.substr(start));
		AnthropicProvider::Params settings = params(server.baseUrl());
		settings.maxResponseSize = limit;
		AnthropicProvider provider(settings);
		Cancellation cancellation;
		return provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason;
	};
	for (const std::string& deltas: kept)
	{
		Events complete;
		assertTrue(stopReason(deltas, 100000, complete) == StopReason::END_TURN);
		Events cut;
		assertTrue(stopReason(deltas, 1000, cut) == StopReason::FAILURE);
		assertTrue(cut.error().code == FailureCode::STREAM_INTERRUPTED);
		assertTrue(cut.text().size() <= 1000);
	}

	// Nor does what takes the place of the same part.
	const std::string notKept[] = {
		repeated(delta("\"other_delta\",\"other\":\"" + piece + "\"")),
		repeated(delta("\"compaction_delta\",\"content\":\"" + piece + "\"")),
		repeated(sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"redacted_thinking\",\"data\":\"" + piece + "\"}}"))
	};
	for (const std::string& deltas: notKept)
	{
		Events events;
		assertTrue(stopReason(deltas, 1000, events) == StopReason::END_TURN);
		assertEqual(std::string("Hello"), events.text());
	}
}


void AnthropicProviderTest::testAnswerSizeOfInputs()
{
	// The values in the input of all calls count together, and no call is
	// reported of an answer that has too many.
	std::string zeros("{\\\"list\\\":[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES/2; ++i) zeros += ",0";
	zeros += "]}";
	std::string blocks;
	for (const std::string index: {"0", "1"})
	{
		blocks += sse("content_block_start", R"({"type":"content_block_start","index":)" + index + R"(,"content_block":{"type":"tool_use","id":"toolu_)" + index + R"(","name":"probe","input":{}}})")
			+ sse("content_block_delta", R"({"type":"content_block_delta","index":)" + index + R"(,"delta":{"type":"input_json_delta","partial_json":")" + zeros + "\"}}");
		CannedServer server(SSE, blocks + sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":5}})") + sse("message_stop", R"({"type":"message_stop"})"));
		AnthropicProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertEqual(static_cast<std::size_t>(1), events.events.size());
		if (index == "0")
		{
			assertTrue(result.stopReason == StopReason::TOOL_USE);
			assertEqual(static_cast<std::size_t>(1), result.toolCalls.size());
		}
		else
		{
			assertTrue(result.stopReason == StopReason::FAILURE);
			assertTrue(events.error().code == FailureCode::STREAM_INTERRUPTED);
		}
	}
}


void AnthropicProviderTest::testErrorEvent()
{
	const std::string stream = sse("message_start", "{\"type\":\"message_start\",\"message\":{}}")
		+ sse("error", "{\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
	assertTrue(result.stopReason == StopReason::FAILURE);
	assertTrue(events.error().code == FailureCode::OVERLOADED);
	assertTrue(events.error().text.find("Overloaded") != std::string::npos);
}


void AnthropicProviderTest::testHttpErrors()
{
	struct Case
	{
		int status;
		FailureCode code;
	};
	constexpr Case CASES[] = {
		{401, FailureCode::UNAUTHENTICATED},
		{403, FailureCode::UNAUTHENTICATED},
		{402, FailureCode::QUOTA_EXCEEDED},
		{429, FailureCode::RATE_LIMITED},
		{503, FailureCode::OVERLOADED},
		{500, FailureCode::SERVER_ERROR},
		{400, FailureCode::REQUEST_REJECTED}
	};
	for (const Case& c: CASES)
	{
		// The excerpt of the body is cut at a character boundary.
		CannedServer::Response response = CannedServer::makeResponse(c.status, "application/json", std::string(499, 'x') + "\xC3\xA9" + "rest");
		response.headers.emplace_back("retry-after", "7");
		response.headers.emplace_back("request-id", "req_123");
		CannedServer server(response);
		AnthropicProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertTrue(result.stopReason == StopReason::FAILURE);
		assertTrue(events.error().code == c.code);
		const std::string text = events.error().text;
		assertTrue(text.find(std::to_string(c.status)) != std::string::npos);
		assertTrue(text.size() >= 502);
		assertTrue(text.ends_with(std::string(499, 'x') + "..."));
		assertTrue(events.error().retryAfter == 7s);
		assertEqual(std::string("req_123"), events.error().requestId);
	}

	// What a server asks to wait is taken up to a day, in seconds and as an
	// HTTP date.
	const auto retryAfter = [](const std::string& value)
	{
		CannedServer::Response response = CannedServer::makeResponse(429, "application/json", "{}");
		response.headers.emplace_back("retry-after", value);
		CannedServer server(response);
		AnthropicProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		static_cast<void>(provider.chat(userRequest("Hi"), events.callback(), cancellation));
		return events.error().retryAfter;
	};
	assertTrue(retryAfter("99999999999999999999") == 0ms);
	assertTrue(retryAfter("9223372036854775807") == 24h);
	assertTrue(retryAfter(Poco::DateTimeFormatter::format(Poco::Timestamp() + 2*Poco::Timespan::HOURS, Poco::DateTimeFormat::HTTP_FORMAT)) > 119min);
	assertTrue(retryAfter(Poco::DateTimeFormatter::format(Poco::DateTime(2999, 1, 1), Poco::DateTimeFormat::HTTP_FORMAT)) == 24h);
	assertTrue(retryAfter(Poco::DateTimeFormatter::format(Poco::DateTime(2000, 1, 1), Poco::DateTimeFormat::HTTP_FORMAT)) == 0ms);

	// The spend cap of the usage tier is a 429 of the type of a rate limit,
	// without retry-after, that fails until the next month: no rate limit,
	// as waiting does not help.
	CannedServer quota(CannedServer::makeResponse(429, "application/json", "{\"type\":\"error\",\"error\":{\"type\":\"rate_limit_error\",\"message\":\"You have reached your API usage limits.\",\"details\":{\"error_code\":\"enforced_spend_limit_reached\"}},\"request_id\":\"req_1\"}"));
	AnthropicProvider quotaProvider(params(quota.baseUrl()));
	Events quotaEvents;
	Cancellation cancellation;
	static_cast<void>(quotaProvider.chat(userRequest("Hi"), quotaEvents.callback(), cancellation));
	assertTrue(quotaEvents.error().code == FailureCode::QUOTA_EXCEEDED);
	assertTrue(quotaEvents.error().retryAfter == 0ms);

	// The same type without the details is a rate limit.
	CannedServer rateLimit(CannedServer::makeResponse(429, "application/json", "{\"type\":\"error\",\"error\":{\"type\":\"rate_limit_error\",\"message\":\"Number of requests has exceeded your rate limit.\"}}"));
	AnthropicProvider rateLimitProvider(params(rateLimit.baseUrl()));
	Events rateLimitEvents;
	Cancellation rateLimitCancellation;
	static_cast<void>(rateLimitProvider.chat(userRequest("Hi"), rateLimitEvents.callback(), rateLimitCancellation));
	assertTrue(rateLimitEvents.error().code == FailureCode::RATE_LIMITED);

	// A spend limit the organization set itself is a 400, a rejected
	// request whose text says why.
	CannedServer ownLimit(CannedServer::makeResponse(400, "application/json", "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"You have reached your specified API usage limits.\"}}"));
	AnthropicProvider ownLimitProvider(params(ownLimit.baseUrl()));
	Events ownLimitEvents;
	Cancellation ownLimitCancellation;
	static_cast<void>(ownLimitProvider.chat(userRequest("Hi"), ownLimitEvents.callback(), ownLimitCancellation));
	assertTrue(ownLimitEvents.error().code == FailureCode::REQUEST_REJECTED);
	assertTrue(ownLimitEvents.error().text.find("You have reached your specified API usage limits.") != std::string::npos);
}


void AnthropicProviderTest::testEarlyRefusal()
{
	// The server refuses a request before it has read all of it, and closes
	// the connection: the refusal counts, not the write that fails.
	// Not on Windows: there a reset discards what has not been read.
#if !defined(POCO_OS_FAMILY_WINDOWS)
	struct Refusal
	{
		int status;
		std::string text;
		FailureCode code;
		Poco::Net::ServerSocket socket;
		SessionFactory sessions;
	};
	const std::string refused("{\"error\":{\"message\":\"No.\"}}");
	// Longer than what a session reads at once; the end tells the quota.
	const std::string quota("{\"error\":{\"message\":\"" + std::string(10000, 'x') + "\",\"type\":\"insufficient_quota\"}}");
	const Poco::Net::SocketAddress address("127.0.0.1", 0);
	std::vector<Refusal> refusals = {
		{401, refused, FailureCode::UNAUTHENTICATED, Poco::Net::ServerSocket(address), SessionFactory()},
		{429, quota, FailureCode::QUOTA_EXCEEDED, Poco::Net::ServerSocket(address), SessionFactory()}
	};
#if defined(POCO_AI_TEST_NETSSL)
	refusals.push_back({413, refused, FailureCode::REQUEST_REJECTED, Poco::Net::SecureServerSocket(address, 64, serverContext()), httpsSessions()});
#endif
	const ChatRequest request = userRequest(std::string(8*1024*1024, 'x'));
	for (const Refusal& refusal: refusals)
	{
		CannedServer::Response response = CannedServer::makeResponse(refusal.status, "application/json", refusal.text);
		response.headers.emplace_back("request-id", "req_123");
		response.answerBeforeBody = true;
		CannedServer server(response, refusal.socket);
		AnthropicProvider provider(params(server.baseUrl()), refusal.sessions);
		Events events;
		Cancellation cancellation;
		assertTrue(provider.chat(request, events.callback(), cancellation).stopReason == StopReason::FAILURE);
		assertEqual(static_cast<std::size_t>(1), events.events.size());
		assertTrue(events.events[0].code == refusal.code);
		assertTrue(Poco::startsWith(events.events[0].text, "Anthropic API error " + std::to_string(refusal.status) + ": {\"error\""));
		assertEqual(std::string("req_123"), events.events[0].requestId);
	}
#endif
}


void AnthropicProviderTest::testRefusalDuringUpload()
{
	// The server refuses a request and takes no more of it, but keeps the
	// connection open: the refusal counts once the write has timed out, also
	// when there is a global proxy, for other servers, that wants a sign-in.
	const GlobalProxyGuard proxy;
	CannedServer::Response response = CannedServer::makeResponse(413, "application/json", "{\"error\":{\"message\":\"No.\"}}");
	response.answerBeforeBody = true;
	response.pauseAt = response.body.size();
	response.hasLength = true;
	CannedServer server(response);
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = SHORT_TIMEOUT;
	AnthropicProvider provider(settings, [](const Poco::URI& uri)
	{
		return std::make_unique<PatientSession>(uri.getHost(), uri.getPort());
	});
	Events events;
	Cancellation cancellation;
	assertTrue(provider.chat(userRequest(std::string(8*1024*1024, 'x')), events.callback(), cancellation).stopReason == StopReason::FAILURE);
	assertEqual(static_cast<std::size_t>(1), events.events.size());
	assertTrue(events.events[0].code == FailureCode::REQUEST_REJECTED);
	assertEqual("Anthropic API error 413: " + response.body, events.events[0].text);
}


void AnthropicProviderTest::testInterimAnswerDuringUpload()
{
	// The server sends an interim answer and takes no more of the request:
	// once the write has timed out, the call does not wait for a read as well.
	CannedServer::Response response;
	response.continueFirst = true;
	response.stallBeforeBody = true;
	CannedServer server(response);
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = 0ms;
	AnthropicProvider provider(settings, [](const Poco::URI& uri)
	{
		auto pSession = std::make_unique<PatientSession>(uri.getHost(), uri.getPort());
		pSession->setTimeout(Poco::Timespan(30, 0), Poco::Timespan(0, 100000), Poco::Timespan(30, 0));
		return pSession;
	});
	Cancellation cancellation;
	const Poco::Timestamp started;
	try
	{
		static_cast<void>(provider.chat(
			userRequest(std::string(8*1024*1024, 'x')), ContentEventCallback(), cancellation));
		fail("a request that does not go out must throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertMessageEqual("Timeout", exc.message());
	}
	assertTrue(started.elapsed() < 20 * Poco::Timestamp::resolution());
}


void AnthropicProviderTest::testMalformedToolInput()
{
	CannedServer server(SSE, toolStream("{\\\"city\\\": ", "["));
	AnthropicProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);
	assertTrue(result.toolCalls.empty());
	assertTrue(events.error().code == FailureCode::MALFORMED_TOOL_INPUT);
	// The turn has the call with an empty input, which the API takes back, so
	// that the model can get an error as its result.
	assertEqual(static_cast<std::size_t>(1), result.malformedToolCalls.size());
	assertEqual(std::string("toolu_1"), result.malformedToolCalls[0].id);
	assertEqual(std::string("weather"), result.malformedToolCalls[0].name);
	const Array::Ptr pContent = result.assistantMessage->getArray("content");
	assertEqual(static_cast<std::size_t>(1), pContent->size());
	assertEqual(std::string("toolu_1"), pContent->getObject(0)->getValue<std::string>("id"));
	assertEqual(static_cast<std::size_t>(0), pContent->getObject(0)->getObject("input")->size());

	// The call of an answer that was cut is not kept.
	const std::string reason = R"("stop_reason":"tool_use")";
	std::string cutStream = toolStream("{\\\"city\\\": ", "\\\"Par");
	cutStream.replace(cutStream.find(reason), reason.size(), R"("stop_reason":"max_tokens")");
	CannedServer cutServer(SSE, cutStream);
	AnthropicProvider cutProvider(params(cutServer.baseUrl()));
	const ChatResult cut = cutProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(cut.stopReason == StopReason::MAX_TOKENS);
	assertTrue(cut.malformedToolCalls.empty());
	assertTrue(cut.assistantMessage == nullptr);
}


void AnthropicProviderTest::testPlacesOfToolCalls()
{
	// Each call says its place among the calls of the answer, also beside one
	// with malformed input.
	std::string stream = sse("message_start", R"({"type":"message_start","message":{"usage":{"input_tokens":3}}})");
	int index = 0;
	for (const std::string input: {"{}", "[", "{}"})
	{
		const std::string place = std::to_string(index++);
		stream += sse("content_block_start", R"({"type":"content_block_start","index":)" + place + R"(,"content_block":{"type":"tool_use","id":"toolu_)" + place + R"(","name":"weather","input":{}}})")
			+ sse("content_block_delta", R"({"type":"content_block_delta","index":)" + place + R"(,"delta":{"type":"input_json_delta","partial_json":")" + input + R"("}})")
			+ sse("content_block_stop", R"({"type":"content_block_stop","index":)" + place + "}");
	}
	stream += sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":7}})")
		+ sse("message_stop", R"({"type":"message_stop"})");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertEqual(static_cast<std::size_t>(2), result.toolCalls.size());
	assertEqual(static_cast<std::size_t>(1), result.malformedToolCalls.size());
	assertEqual(static_cast<std::size_t>(0), result.toolCalls[0].index);
	assertEqual(static_cast<std::size_t>(1), result.malformedToolCalls[0].index);
	assertEqual(static_cast<std::size_t>(2), result.toolCalls[1].index);
}


void AnthropicProviderTest::testEndTurnBesideToolCall()
{
	// A compatible server may say "end_turn" beside a tool call, valid or not.
	// The turn has the call, which waits for its result.
	const std::vector<std::pair<std::string, std::size_t>> cases = {{"\\\"Paris\\\"}", 0}, {"[", 1}};
	for (const auto& [arguments, malformed]: cases)
	{
		CannedServer server(SSE, withStopReason(toolStream("{\\\"city\\\": ", arguments), "end_turn"));
		AnthropicProvider provider(params(server.baseUrl()));
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
		assertTrue(result.stopReason == StopReason::TOOL_USE);
		assertEqual(std::string("end_turn"), result.stopDetail);
		assertEqual(malformed, result.malformedToolCalls.size());
		assertEqual(1 - malformed, result.toolCalls.size());
		assertEqual(static_cast<std::size_t>(1), result.assistantMessage->getArray("content")->size());
	}
}


void AnthropicProviderTest::testAppendToolResult()
{
	const AnthropicProvider provider(params("http://127.0.0.1:1/v1"));
	Array messages;
	Poco::AI::MCP::ToolResult first;
	first.addText("text result").addImage("aW1n", "image/png");
	provider.appendToolResult(messages, "id-1", first);
	provider.appendToolResult(messages, "id-2", Poco::AI::MCP::ToolResult::error("failed"));
	Poco::AI::MCP::ToolResult structured;
	structured.setStructuredContent(Poco::Dynamic::Var(parse("{\"n\":1}")));
	provider.appendToolResult(messages, "id-3", structured);

	// The results of one turn share one user message.
	assertEqual(1u, static_cast<unsigned>(messages.size()));
	Array::Ptr pContent = messages.getObject(0)->getArray("content");
	assertEqual(3u, static_cast<unsigned>(pContent->size()));
	Array::Ptr pFirst = pContent->getObject(0)->getArray("content");
	assertEqual(std::string("text"), pFirst->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string("image"), pFirst->getObject(1)->getValue<std::string>("type"));
	assertEqual(std::string("image/png"), pFirst->getObject(1)->getObject("source")->getValue<std::string>("media_type"));
	assertTrue(!pContent->getObject(0)->has("is_error"));
	assertTrue(pContent->getObject(1)->getValue<bool>("is_error"));
	assertEqual(std::string("{\"n\":1}"), pContent->getObject(2)->getArray("content")->getObject(0)->getValue<std::string>("text"));

	// A message whose content an application holds by value stays as it is.
	Object::Ptr pByValue = new Object;
	pByValue->set("role", "user");
	pByValue->set("content", *pContent);
	Array others;
	others.add(pByValue);
	provider.appendToolResult(others, "id-4", first);
	assertEqual(static_cast<std::size_t>(2), others.size());
	assertEqual(std::string("id-4"), others.getObject(1)->getArray("content")->getObject(0)->getValue<std::string>("tool_use_id"));
}


void AnthropicProviderTest::testStructuredContent()
{
	// The model gets the structured content unless a text block says it.
	const std::string structured = R"({"text":"{\"n\":1}","type":"text"})";
	const std::string image = R"({"source":{"data":"aW1n","media_type":"image/png","type":"base64"},"type":"image"})";
	struct Case
	{
		Poco::AI::MCP::ToolResult result;
		std::string content;
	};
	const Case cases[] = {
		{Poco::AI::MCP::ToolResult(), "[" + structured + "]"},
		{Poco::AI::MCP::ToolResult().addImage("aW1n", "image/png"), "[" + image + "," + structured + "]"},
		{Poco::AI::MCP::ToolResult().addText(""), "[" + structured + "]"},
		{Poco::AI::MCP::ToolResult().addImage("aW1n", "image/png").addText("one"), "[" + image + R"(,{"text":"one","type":"text"}])"}
	};
	AnthropicProvider provider(params("http://127.0.0.1:1/v1"));
	for (const Case& c: cases)
	{
		Poco::AI::MCP::ToolResult result = c.result;
		result.setStructuredContent(Poco::Dynamic::Var(parse(R"({"n":1})")));
		Array messages;
		provider.appendToolResult(messages, "id-1", result);
		std::ostringstream content;
		messages.getObject(0)->getArray("content")->getObject(0)->getArray("content")->stringify(content);
		assertEqual(c.content, content.str());
	}
}


void AnthropicProviderTest::testToolResultContent()
{
	using Poco::AI::MCP::ToolResult;
	const std::string noMessage = R"([{"text":"The tool failed without a message.","type":"text"}])";
	const std::string noImage = R"({"text":"[image image/png of 0 bytes left out]","type":"text"})";
	struct Case
	{
		ToolResult result;
		std::string content;
	};
	const Case cases[] = {
		{ToolResult().setError(), noMessage},
		{ToolResult::error(""), noMessage},
		{ToolResult::error(" \n"), noMessage},
		{ToolResult::error("No such file"), R"([{"text":"No such file","type":"text"}])"},
		{ToolResult::error("No such file").addImage("aW1n", "image/png"), R"([{"text":"No such file","type":"text"},{"text":"[image image/png of 4 bytes left out]","type":"text"}])"},
		{ToolResult().setError().setStructuredContent(Poco::Dynamic::Var(parse(R"({"code":7})"))), R"([{"text":"{\"code\":7}","type":"text"}])"},
		{ToolResult().addText("A map").addImage("", "image/png"), R"([{"text":"A map","type":"text"},)" + noImage + "]"},
		{ToolResult().addImage("", ""), R"([{"text":"[image of 0 bytes left out]","type":"text"}])"},
		{ToolResult().addText(" \n"), R"([{"text":" \n","type":"text"}])"},
		{ToolResult(), "\"\""}
	};
	CannedServer server(answerToValidResults);
	AnthropicProvider provider(params(server.baseUrl()));
	for (const Case& c: cases)
	{
		ChatRequest request = userRequest("Look it up");
		provider.appendToolResult(request.messages, "id-1", c.result);
		Events events;
		Cancellation cancellation;
		assertEqual(std::string("Hello"), provider.chat(request, events.callback(), cancellation).text);
		assertTrue(events.firstError() == nullptr);
		std::ostringstream content;
		Poco::JSON::Stringifier::stringify(request.messages.getObject(1)->getArray("content")->getObject(0)->get("content"), content);
		assertEqual(c.content, content.str());
	}
}


void AnthropicProviderTest::testListModels()
{
	CannedServer server("application/json", "{\"data\":[{\"id\":\"model-b\"},{\"id\":\"model-a\"},{\"type\":\"model\"}],\"has_more\":false}");
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	std::vector<std::string> models = provider.listModels(cancellation);
	assertEqual(2u, static_cast<unsigned>(models.size()));
	assertEqual(std::string("model-b"), models[0]);
	assertEqual(std::string("/v1/models?limit=1000"), server.path());

	CannedServer failing(CannedServer::makeResponse(401, "application/json", "{\"error\":{}}"));
	AnthropicProvider unauthorized(params(failing.baseUrl()));
	try
	{
		static_cast<void>(unauthorized.listModels(cancellation));
		fail("a failed listing must throw");
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		assertEqual(401, exc.code());
	}

	// The answers of a server that has no listing.
	for (const int status: {404, 405, 501})
	{
		CannedServer without(CannedServer::makeResponse(status, "text/plain", "no such route"));
		AnthropicProvider unlisted(params(without.baseUrl()));
		try
		{
			static_cast<void>(unlisted.listModels(cancellation));
			fail("a server without a listing lists no models");
		}
		catch (const Poco::NotImplementedException& exc)
		{
			assertEqual(status, exc.code());
		}
	}
}


void AnthropicProviderTest::testUnreachable()
{
	// A request that does not go out, here as connecting times out, is a
	// network failure; a server that does not answer in time was reached.
	AnthropicProvider::Params brief = params("http://192.0.2.1:443/v1");
	// The timeout has passed when connecting ends.
	brief.timeout = 1ms;
	AnthropicProvider unreachable(brief, [](const Poco::URI& uri)
		{
			return std::make_unique<TimingOutSession>(uri.getHost(), uri.getPort());
		});
	Cancellation cancellation;
	try
	{
		static_cast<void>(unreachable.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
		fail("a request that does not go out must throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertTrue(exc.message().find("connect timed out") != std::string::npos);
	}
	try
	{
		static_cast<void>(unreachable.listModels(cancellation));
		fail("a question that does not go out must throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertTrue(exc.message().find("not reached in time") != std::string::npos);
	}

	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	CannedServer server(response);
	AnthropicProvider::Params slow = params(server.baseUrl());
	slow.timeout = SHORT_TIMEOUT;
	AnthropicProvider slowProvider(slow);
	try
	{
		static_cast<void>(slowProvider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
		fail("a server that does not answer must make the call throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		fail("a server that does not answer in time was reached: " + exc.displayText());
	}
	catch (const Poco::TimeoutException&)
	{
	}
}


void AnthropicProviderTest::testFailedUpload()
{
	// The body of a request does not go out, as the server takes no more of
	// it until the timeout, or as the connection breaks: a network failure,
	// as when connecting fails, whatever exception the socket has for it.
	CannedServer::Response response;
	response.stallBeforeBody = true;
	CannedServer server(response);
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = SHORT_TIMEOUT;
	const SessionFactory breaking = [](const Poco::URI& uri)
	{
		return std::make_unique<BreakingSession>(uri.getHost(), uri.getPort());
	};
	struct Upload
	{
		std::size_t size;
		SessionFactory sessions;
		std::string failure;
	};
	const Upload uploads[] = {{8*1024*1024, SessionFactory(), "Timeout"}, {10000, breaking, "Broken pipe"}};
	for (const Upload& upload: uploads)
	{
		AnthropicProvider provider(settings, upload.sessions);
		Cancellation cancellation;
		try
		{
			static_cast<void>(provider.chat(
				userRequest(std::string(upload.size, 'x')), ContentEventCallback(), cancellation));
			fail("a request that does not go out must throw");
		}
		catch (const Poco::Net::NetException& exc)
		{
			assertMessageEqual(upload.failure, exc.message());
		}
	}
}


void AnthropicProviderTest::testLongestTimeout()
{
	CannedServer server([](const std::string& requestBody)
	{
		// The question for the models has no body.
		return requestBody.empty() ? CannedServer::makeResponse(200, "application/json", "{\"data\":[{\"id\":\"model-a\"}]}") : CannedServer::makeResponse(200, SSE, textStream());
	});
	AnthropicProvider::Params patient = params(server.baseUrl());
	patient.timeout = std::chrono::milliseconds::max();
	AnthropicProvider provider(patient);
	Cancellation cancellation;
	assertTrue(provider.listModels(cancellation) == std::vector<std::string>({"model-a"}));
	assertEqual(std::string("Hello"), provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation).text);

	// Zero or less leaves the timeouts of the session.
	for (const std::chrono::milliseconds timeout: {0ms, -1ms, std::chrono::milliseconds::min()})
	{
		patient.timeout = timeout;
		AnthropicProvider unlimited(patient);
		assertTrue(unlimited.listModels(cancellation) == std::vector<std::string>({"model-a"}));
		assertEqual(std::string("Hello"), unlimited.chat(userRequest("Hi"), ContentEventCallback(), cancellation).text);
	}
}


void AnthropicProviderTest::testFailureWithoutMessage()
{
	// What keeps a request from going out may come without a message, as a
	// timeout during a TLS handshake does: then its name tells what happened.
	AnthropicProvider provider(params("http://127.0.0.1:1/v1"), [](const Poco::URI& uri)
		{
			return std::make_unique<SilentSession>(uri.getHost(), uri.getPort());
		});
	Cancellation cancellation;
	try
	{
		static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
		fail("a request that does not go out must throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertMessageEqual(Poco::TimeoutException().name(), exc.message());
	}
	try
	{
		static_cast<void>(provider.listModels(cancellation));
		fail("a question that does not go out must throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertMessageEqual(Poco::Net::HTTPException().name(), exc.message());
	}
}


void AnthropicProviderTest::testListModelsAfterLateConnect()
{
	// The timeout bounds a listing as a whole but for the lookup of the host
	// name: once it has passed there, the connect and the handshake after it
	// get no time of their own. The server does not answer the handshake.
#if defined(POCO_AI_TEST_NETSSL)
	Poco::Net::ServerSocket listener(Poco::Net::SocketAddress("127.0.0.1", 0));
	AnthropicProvider::Params settings = params("https://127.0.0.1:" + std::to_string(listener.address().port()) + "/v1");
	settings.timeout = 3s;
	Poco::Clock connecting;
	AnthropicProvider provider(settings, [&settings, &connecting](const Poco::URI& uri)
	{
		return std::make_unique<LateSession>(uri, settings.timeout + 100ms, connecting);
	});
	Cancellation cancellation;
	try
	{
		static_cast<void>(provider.listModels(cancellation));
		fail("a server that does not answer must make the listing throw");
	}
	catch (const Poco::Net::NetException& exc)
	{
		assertTrue(exc.message().find("not reached in time") != std::string::npos);
	}
	assertTrue(connecting.elapsed() < 2*Poco::Clock::resolution());
#endif
}


void AnthropicProviderTest::testCancelBeforeHeaders()
{
	// The server is silent and keeps the connection: nothing but the cancel
	// ends the call.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	response.keepConnection = true;
	CannedServer server(response);
	AnthropicProvider provider(params(server.baseUrl()));
	ChatThread chat(provider, userRequest("Hi"));
	assertTrue(server.waitForRequest(MAX_WAIT_MILLISECONDS));
	const Poco::Timestamp cancelled;
	chat.cancellation.cancel();
	chat.join();
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(chat.result.stopReason == StopReason::CANCELLED);
	assertTrue(chat.error.empty());
	assertEqual(0, chat.events.errors());
}


void AnthropicProviderTest::testCancelDuringStream()
{
	// The stream stops after its text and the server keeps the connection: the
	// cancel ends the call, also once the call waits for the rest.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find("event: content_block_stop");
	response.keepConnection = true;
	for (const long delay: CANCEL_DELAYS)
	{
		CannedServer server(response);
		AnthropicProvider provider(params(server.baseUrl()));
		ChatThread chat(provider, userRequest("Hi"));
		assertTrue(chat.events.textArrived.tryWait(MAX_WAIT_MILLISECONDS));
		Poco::Thread::sleep(delay);
		const Poco::Timestamp cancelled;
		chat.cancellation.cancel();
		chat.join();
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
		assertEqual(0, chat.events.errors());
		// What arrived before the cancel stays reported: the first piece at
		// least, the second too if it came before the cancel.
		const std::string text = chat.events.text();
		assertTrue(text == "Hel" || text == "Hello");
	}
}


void AnthropicProviderTest::testCancelDuringErrorText()
{
	// A part of the text of an error has arrived, and the call waits for the
	// rest: the cancel ends it, and nothing is reported as a failure.
	for (const int status: {500, 429})
	{
		CannedServer server(CannedServer::makeCutError(status));
		Poco::Event waiting;
		AnthropicProvider provider(params(server.baseUrl()), WaitingSession::factory([&waiting](WaitingSession&) { waiting.set(); }));
		ChatThread chat(provider, userRequest("Hi"));
		assertTrue(waiting.tryWait(MAX_WAIT_MILLISECONDS));
		const Poco::Timestamp cancelled;
		chat.cancellation.cancel();
		chat.join();
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
		assertTrue(chat.events.events.empty());
	}
}


void AnthropicProviderTest::testCutErrorText()
{
	// The status tells what failed, also when the rest of the text does not
	// come: the server is silent, or the connection breaks.
	constexpr std::pair<int, FailureCode> ERRORS[] = {{500, FailureCode::SERVER_ERROR}, {429, FailureCode::RATE_LIMITED}};
	for (const auto& [status, code]: ERRORS)
	{
		CannedServer server(CannedServer::makeCutError(status));
		for (const auto end: {WaitingSession::timeOut, WaitingSession::breakOff})
		{
			AnthropicProvider provider(params(server.baseUrl()), WaitingSession::factory(end));
			Events events;
			Cancellation cancellation;
			assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason == StopReason::FAILURE);
			assertEqual(static_cast<std::size_t>(1), events.events.size());
			const ContentEvent& failure = events.events[0];
			assertTrue(failure.code == code);
			assertEqual("Anthropic API error " + std::to_string(status) + ": " + CannedServer::CUT_TEXT, failure.text);
			assertTrue(failure.retryAfter == 7s);
			assertEqual(std::string("req_123"), failure.requestId);
		}
	}

	// The timeout of a listing passes while it waits.
	CannedServer server(CannedServer::makeCutError(500));
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = 1s;
	AnthropicProvider provider(settings);
	Cancellation cancellation;
	try
	{
		static_cast<void>(provider.listModels(cancellation));
		fail("an error status must throw");
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		assertEqual(500, exc.code());
		assertMessageEqual(std::string("Anthropic API error 500: ") + CannedServer::CUT_TEXT, exc.message());
	}
}


void AnthropicProviderTest::testCancelDuringUpload()
{
	// The server reads nothing of a large request: the cancel ends the call
	// while it is still sending, also once the buffers are full and a send waits.
	for (const long delay: CANCEL_DELAYS)
	{
		CannedServer::Response response;
		response.stallBeforeBody = true;
		response.keepConnection = true;
		CannedServer server(response);
		AnthropicProvider provider(params(server.baseUrl()));
		ChatThread chat(provider, userRequest(std::string(16*1024*1024, 'x')));
		// The request is serialized before it is sent, which takes a loaded
		// machine a while; only the time after the cancel counts.
		assertTrue(server.waitForRequest(60000));
		Poco::Thread::sleep(delay);
		const Poco::Timestamp cancelled;
		chat.cancellation.cancel();
		chat.join();
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
	}
}


void AnthropicProviderTest::testProxyRefusal()
{
	// A proxy that opens no tunnel answers in place of the server, which was
	// not reached.
#if defined(POCO_AI_TEST_NETSSL)
	CannedServer proxy(CannedServer::makeResponse(502, "text/plain", "no such host"));
	const Poco::UInt16 port = Poco::URI(proxy.baseUrl()).getPort();
	Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
	AnthropicProvider provider(params("https://model.invalid/v1"), [port, pContext](const Poco::URI& uri)
	{
		auto pSession = std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), pContext);
		pSession->setProxy("127.0.0.1", port);
		return pSession;
	});
	Cancellation cancellation;
	std::string failure;
	try
	{
		static_cast<void>(provider.listModels(cancellation));
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		fail("the refusal of a proxy is not an answer of the server: " + exc.displayText());
	}
	catch (const Poco::Net::NetException& exc)
	{
		failure = exc.message();
	}
	assertTrue(failure.find("502") != std::string::npos);
	assertEqual(1, proxy.requests());
#endif
}


void AnthropicProviderTest::testCancelDuringConnect()
{
#if defined(__linux__)
	// A listener whose queue is full drops further connection requests, so
	// a connect to it hangs: the cancel ends it, not the timeout. The queue
	// is filled until a connect to it does hang.
	Poco::Net::ServerSocket listener(Poco::Net::SocketAddress("127.0.0.1", 0), 0);
	std::vector<Poco::Net::StreamSocket> queued;
	bool full = false;
	for (int i = 0; i < 64 && !full; ++i)
	{
		Poco::Net::StreamSocket socket;
		try
		{
			socket.connect(listener.address(), Poco::Timespan(0, 500000));
			queued.push_back(socket);
		}
		catch (const Poco::TimeoutException&)
		{
			full = true;
		}
	}
	assertTrue(full);
	const Poco::UInt16 port = listener.address().port();
	std::vector<std::pair<std::string, SessionFactory>> kinds{{"http", SessionFactory()}};
#if defined(POCO_AI_TEST_NETSSL)
	kinds.emplace_back("https", httpsSessions());
#endif
	for (const auto& [scheme, sessions]: kinds)
	{
		AnthropicProvider::Params settings = params(scheme + "://127.0.0.1:" + std::to_string(port) + "/v1");
		settings.timeout = LONG_TIMEOUT;
		AnthropicProvider provider(settings, sessions);
		ChatThread chat(provider, userRequest("Hi"));
		const Poco::Timestamp started;
		bool hanging = false;
		while (!(hanging = connecting(port)) && started.elapsed() < MAX_WAIT_MILLISECONDS*Poco::Timespan::MILLISECONDS)
		{
			Poco::Thread::sleep(1);
		}
		assertTrue(hanging);
		const Poco::Timestamp cancelled;
		chat.cancellation.cancel();
		chat.join();
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
	}
#endif
}


void AnthropicProviderTest::testCancelBeforeConnection()
{
	// A cancel that comes before the session has connected finds no
	// connection to shut down: it takes effect once the session has one,
	// and the call does not wait for the server. A session that keeps its
	// connection does not send the request again on another one.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	CannedServer server(response);
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = LONG_TIMEOUT;
	for (const bool keepAlive: {false, true})
	{
		Cancellation cancellation;
		AnthropicProvider provider(settings, [&cancellation, keepAlive](const Poco::URI& uri)
		{
			auto pSession = std::make_unique<CancellingSession>(uri, cancellation);
			pSession->setKeepAlive(keepAlive);
			return pSession;
		});
		Events events;
		const Poco::Timestamp started;
		const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertTrue(started.elapsed() < MAX_END_TIME);
		assertTrue(result.stopReason == StopReason::CANCELLED);
		assertEqual(0, events.errors());
	}
}


void AnthropicProviderTest::testCancelAfterSocketChange()
{
	// The cancel shuts down the socket the session has once it is
	// connected, not the one it had when the call began.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	CannedServer server(response);
	AnthropicProvider::Params settings = params(server.baseUrl());
	settings.timeout = LONG_TIMEOUT;
	AnthropicProvider provider(settings, [](const Poco::URI& uri)
	{
		return std::make_unique<SwappingSession>(uri);
	});
	ChatThread chat(provider, userRequest("Hi"));
	assertTrue(server.waitForRequest(MAX_WAIT_MILLISECONDS));
	const Poco::Timestamp cancelled;
	chat.cancellation.cancel();
	chat.join();
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(chat.result.stopReason == StopReason::CANCELLED);
	assertTrue(chat.error.empty());
}


void AnthropicProviderTest::testCancelDuringHandshake()
{
	// Over https a cancel during a handshake the server never answers ends
	// the handshake, not the timeout, and the call ends as cancelled.
#if defined(POCO_AI_TEST_NETSSL)
	Poco::Net::ServerSocket listener(Poco::Net::SocketAddress("127.0.0.1", 0));
	AnthropicProvider::Params settings = params("https://127.0.0.1:" + std::to_string(listener.address().port()) + "/v1");
	settings.timeout = LONG_TIMEOUT;
	AnthropicProvider provider(settings, httpsSessions());
	ChatThread chat(provider, userRequest("Hi"));
	// The server takes the connection and the hello of the client, and does
	// not answer.
	assertTrue(listener.poll(MAX_WAIT, Poco::Net::Socket::SELECT_READ));
	Poco::Net::StreamSocket peer = listener.acceptConnection();
	assertTrue(peer.poll(MAX_WAIT, Poco::Net::Socket::SELECT_READ));
	const Poco::Timestamp cancelled;
	chat.cancellation.cancel();
	chat.join();
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(chat.result.stopReason == StopReason::CANCELLED);
	assertTrue(chat.error.empty());
#endif
}


void AnthropicProviderTest::testCancelInCallbackOverTLS()
{
	// The cancel comes while the callback runs, so that no read holds the TLS connection.
#if defined(POCO_AI_TEST_NETSSL)
	EventStreamServer server(EventStreamServer::Mode::STREAMING);
	AnthropicProvider provider = httpsProvider(server.port());
	Cancellation cancellation;
	Poco::Event inCallback;
	Poco::Event cancelled(Poco::Event::EVENT_MANUALRESET);
	ChatResult result;
	std::string error;
	Poco::Thread chat;
	chat.startFunc([&provider, &cancellation, &inCallback, &cancelled, &result, &error]()
	{
		try
		{
			result = provider.chat(userRequest("Hi"), [&inCallback, &cancelled](const ContentEvent& event)
			{
				if (event.type != ContentEvent::Type::TEXT) return;
				inCallback.set();
				// The callback runs on until the cancel has returned.
				cancelled.tryWait(MAX_WAIT_MILLISECONDS);
			}, cancellation);
		}
		catch (const Poco::Exception& exc)
		{
			error = exc.displayText();
		}
	});
	const bool called = inCallback.tryWait(MAX_WAIT_MILLISECONDS);

	const Poco::Clock start;
	cancellation.cancel();
	const Poco::Timespan elapsed(start.elapsed());
	cancelled.set();
	const bool ended = chat.tryJoin(MAX_TLS_END_MILLISECONDS);
	chat.join();
	server.join();

	assertTrue(called);
	assertTrue(elapsed < MAX_CANCEL_TIME);
	assertTrue(ended);
	assertTrue(result.stopReason == StopReason::CANCELLED);
	assertTrue(error.empty());
	assertFalse(server.closedByAlert());
#endif
}


void AnthropicProviderTest::testCancelBlockedReadOverTLS()
{
	// The cancel ends the read of the answer and does not wait for it, also
	// once the read waits and holds the TLS connection.
#if defined(POCO_AI_TEST_NETSSL)
	for (const long delay: CANCEL_DELAYS)
	{
		EventStreamServer server(EventStreamServer::Mode::SILENT);
		AnthropicProvider provider = httpsProvider(server.port());
		ChatThread chat(provider, userRequest("Hi"));
		const bool requested = server.waitForRequest(MAX_WAIT_MILLISECONDS);
		Poco::Thread::sleep(delay);

		const Poco::Clock start;
		chat.cancellation.cancel();
		const Poco::Timespan elapsed(start.elapsed());
		const bool ended = chat.tryJoin(MAX_TLS_END_MILLISECONDS);
		chat.join();
		server.join();

		assertTrue(requested);
		assertTrue(elapsed < MAX_CANCEL_TIME);
		assertTrue(ended);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
		assertFalse(server.closedByAlert());
	}
#endif
}


void AnthropicProviderTest::testConcurrentCalls()
{
	// Two calls share the provider; cancelling one leaves the other running.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find("event: content_block_stop");
	CannedServer server(response);
	AnthropicProvider provider(params(server.baseUrl()));
	ChatThread first(provider, userRequest("one"));
	ChatThread second(provider, userRequest("two"));
	assertTrue(server.waitForRequests(2, MAX_WAIT_MILLISECONDS));
	first.cancellation.cancel();
	first.join();
	assertTrue(first.result.stopReason == StopReason::CANCELLED);
	assertTrue(!second.finished.load());
	second.cancellation.cancel();
	second.join();
	assertTrue(second.result.stopReason == StopReason::CANCELLED);
}


void AnthropicProviderTest::testCancelStress()
{
	// A cancel that comes at any moment ends the call quietly, whatever
	// phase it hits. The iterations take turns: at once, before the request;
	// once the server has the request, while the call waits for the head;
	// after a little spinning from there, which lands anywhere around the
	// head and the first events; and after the first text, while the call
	// reads the stream.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find("event: content_block_stop");
	CannedServer server(response);
	AnthropicProvider provider(params(server.baseUrl()));
	int afterText = 0;
	for (int i = 0; i < 100; ++i)
	{
		const int requestsBefore = server.requests();
		ChatThread chat(provider, userRequest("Hi"));
		switch (i % 4)
		{
		case 1:
			assertTrue(server.waitForRequests(requestsBefore + 1, MAX_WAIT_MILLISECONDS));
			break;
		case 2:
			{
				assertTrue(server.waitForRequests(requestsBefore + 1, MAX_WAIT_MILLISECONDS));
				volatile unsigned spin = 0;
				for (unsigned j = 0; j < static_cast<unsigned>((i * 7919) % 200000); ++j) spin = spin + 1;
			}
			break;
		case 3:
			assertTrue(chat.events.textArrived.tryWait(MAX_WAIT_MILLISECONDS));
			++afterText;
			break;
		default:
			break;
		}
		chat.cancellation.cancel();
		chat.join();
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
		assertEqual(0, chat.events.errors());
	}
	// Three iterations in four reached the server, a quarter read text first.
	assertTrue(server.requests() >= 75);
	assertEqual(25, afterText);
}


void AnthropicProviderTest::testCutToolCall()
{
	// The token limit cut a tool call before any of its input: the call is
	// returned with no input, and the stop reason says the answer is cut.
	const std::string stream = sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_cut\",\"name\":\"weather\",\"input\":{}}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
		+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"max_tokens\"},\"usage\":{\"output_tokens\":100}}")
		+ sse("message_stop", "{\"type\":\"message_stop\"}");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(result.stopReason == StopReason::MAX_TOKENS);
	assertEqual(1u, static_cast<unsigned>(result.toolCalls.size()));
	assertEqual(0u, static_cast<unsigned>(result.toolCalls[0].input->size()));

	// A context window that ran out cuts the answer as well.
	std::string window = stream;
	window.replace(window.find("max_tokens"), 10, "model_context_window_exceeded");
	CannedServer windowServer(SSE, window);
	AnthropicProvider windowProvider(params(windowServer.baseUrl()));
	assertTrue(windowProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation).stopReason == StopReason::MAX_TOKENS);
}


void AnthropicProviderTest::testThinkingSignatures()
{
	// A thinking block shown with its display omitted has a signature and no
	// text: it is kept. One without a signature is not.
	const std::string stream = sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"sig-only\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"unsigned\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":1}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"Done.\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":2}")
		+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"end_turn\"},\"usage\":{\"output_tokens\":9}}")
		+ sse("message_stop", "{\"type\":\"message_stop\"}");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Think"), ContentEventCallback(), cancellation);
	Array::Ptr pContent = result.assistantMessage->getArray("content");
	assertEqual(2u, static_cast<unsigned>(pContent->size()));
	assertEqual(std::string("thinking"), pContent->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string(""), pContent->getObject(0)->getValue<std::string>("thinking"));
	assertEqual(std::string("sig-only"), pContent->getObject(0)->getValue<std::string>("signature"));
	assertEqual(std::string("text"), pContent->getObject(1)->getValue<std::string>("type"));
}


void AnthropicProviderTest::testBlocksAsTheyCame()
{
	// Citations, a server tool and its result, and the members of a tool
	// input in their order: the turn holds them as they came. A text block
	// with nothing but whitespace is left out, as the API refuses it back.
	const std::string stream = sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"server_tool_use\",\"id\":\"srvtoolu_1\",\"name\":\"web_search\",\"input\":{}}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"query\\\":\\\"poco\\\"}\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"web_search_tool_result\",\"tool_use_id\":\"srvtoolu_1\",\"content\":[{\"type\":\"web_search_result\",\"url\":\"https://pocoproject.org\"}]}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":1}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"text\",\"text\":\"\",\"citations\":[]}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"citations_delta\",\"citation\":{\"type\":\"web_search_result_location\",\"url\":\"https://pocoproject.org\"}}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"POCO\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":2}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":3,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":3,\"delta\":{\"type\":\"text_delta\",\"text\":\" \\n\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":3}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":4,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_2\",\"name\":\"weather\",\"input\":{}}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":4,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"zeta\\\":1,\\\"alpha\\\":2}\"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":4}")
		+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"output_tokens\":9}}")
		+ sse("message_stop", "{\"type\":\"message_stop\"}");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Search"), ContentEventCallback(), cancellation);

	Array::Ptr pContent = result.assistantMessage->getArray("content");
	assertEqual(4u, static_cast<unsigned>(pContent->size()));
	assertEqual(std::string("server_tool_use"), pContent->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string("poco"), pContent->getObject(0)->getObject("input")->getValue<std::string>("query"));
	assertEqual(std::string("web_search_tool_result"), pContent->getObject(1)->getValue<std::string>("type"));
	assertEqual(std::string("https://pocoproject.org"), pContent->getObject(1)->getArray("content")->getObject(0)->getValue<std::string>("url"));
	assertEqual(std::string("POCO"), pContent->getObject(2)->getValue<std::string>("text"));
	assertEqual(1u, static_cast<unsigned>(pContent->getObject(2)->getArray("citations")->size()));
	// Only the tool of the client is a call to run.
	assertEqual(1u, static_cast<unsigned>(result.toolCalls.size()));
	assertEqual(std::string("toolu_2"), result.toolCalls[0].id);
	std::ostringstream sent;
	pContent->getObject(3)->getObject("input")->stringify(sent);
	assertEqual(std::string("{\"zeta\":1,\"alpha\":2}"), sent.str());
}


void AnthropicProviderTest::testCompaction()
{
	// The turn holds the summary as it came. It is no text of the answer.
	CannedServer server(answerToCompacted);
	AnthropicProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Draw a map");
	Events events;
	Cancellation cancellation;
	const ChatResult compacted = provider.chat(request, events.callback(), cancellation);
	assertTrue(compacted.stopReason == StopReason::PAUSED);
	assertTrue(compacted.text.empty());
	assertTrue(events.events.empty());
	std::ostringstream content;
	compacted.assistantMessage->getArray("content")->stringify(content);
	assertEqual(std::string(R"([{"type":"compaction","content":"The user wants a map.","encrypted_content":"opaque=="}])"), content.str());

	request.messages.add(compacted.assistantMessage);
	assertEqual(std::string("Hello"), provider.chat(request, events.callback(), cancellation).text);
}


void AnthropicProviderTest::testRefusal()
{
	// A refused answer is not kept, and the explanation comes with the result.
	const std::string stream = sse("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":3}}}")
		+ sse("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}")
		+ sse("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"Here is how to \"}}")
		+ sse("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}")
		+ sse("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"refusal\",\"stop_details\":{\"type\":\"refusal\",\"explanation\":\"Declined by policy.\"}},\"usage\":{\"output_tokens\":4}}")
		+ sse("message_stop", "{\"type\":\"message_stop\"}");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Something"), ContentEventCallback(), cancellation);
	assertTrue(result.stopReason == StopReason::REFUSAL);
	assertTrue(result.assistantMessage == nullptr);
	assertTrue(result.toolCalls.empty());
	assertEqual(std::string("Declined by policy."), result.explanation);
}


void AnthropicProviderTest::testStopReasons()
{
	// The turn is kept with each of these reasons.
	struct Case
	{
		std::string value;
		StopReason stopReason;
	};
	const Case cases[] = {
		{"end_turn", StopReason::END_TURN},
		{"tool_use", StopReason::TOOL_USE},
		{"max_tokens", StopReason::MAX_TOKENS},
		{"model_context_window_exceeded", StopReason::MAX_TOKENS},
		{"stop_sequence", StopReason::STOP_SEQUENCE},
		{"pause_turn", StopReason::PAUSED},
		{"compaction", StopReason::PAUSED}
	};
	for (const Case& c: cases)
	{
		CannedServer server(SSE, withStopReason(textStream(), c.value));
		AnthropicProvider provider(params(server.baseUrl()));
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation);
		assertTrue(result.stopReason == c.stopReason);
		assertEqual(c.value, result.stopDetail);
		assertEqual(std::string("Hello"), result.assistantMessage->getArray("content")->getObject(0)->getValue<std::string>("text"));
	}
}


void AnthropicProviderTest::testMessageDeltas()
{
	// The reason, then the usage, then neither: each event adds what it has.
	const std::string stream = sse("message_start", R"({"type":"message_start","message":{"usage":{"input_tokens":3}}})")
		+ sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":"refusal","stop_details":{"type":"refusal","explanation":"Declined by policy."}}})")
		+ sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":null,"stop_details":null},"usage":{"output_tokens":50}})")
		+ sse("message_delta", R"({"type":"message_delta","delta":{}})")
		+ sse("message_stop", R"({"type":"message_stop"})");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const ChatResult result = provider.chat(userRequest("Something"), ContentEventCallback(), cancellation);
	assertTrue(result.stopReason == StopReason::REFUSAL);
	assertEqual(std::string("refusal"), result.stopDetail);
	assertEqual(std::string("Declined by policy."), result.explanation);
	assertTrue(result.usage.outputTokens == 50);
}


void AnthropicProviderTest::testUsageDeltas()
{
	// The counts of a message_delta are totals and replace the ones before, as
	// when the API searched the web meanwhile; one that is not there stays.
	const std::string stream = sse("message_start", R"({"type":"message_start","message":{"usage":{"input_tokens":2679,"cache_creation_input_tokens":20,"cache_read_input_tokens":7,"output_tokens":3}}})")
		+ sse("message_delta", R"({"type":"message_delta","delta":{},"usage":{"input_tokens":5000,"cache_creation_input_tokens":null,"output_tokens":400}})")
		+ sse("message_delta", R"({"type":"message_delta","delta":{"stop_reason":"end_turn"},"usage":{"input_tokens":10682,"cache_read_input_tokens":100,"output_tokens":510}})")
		+ sse("message_stop", R"({"type":"message_stop"})");
	CannedServer server(SSE, stream);
	AnthropicProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const ChatResult result = provider.chat(userRequest("Something"), ContentEventCallback(), cancellation);
	assertEqual(static_cast<Poco::UInt64>(10682 + 20 + 100), result.usage.inputTokens);
	assertEqual(static_cast<Poco::UInt64>(100), result.usage.cachedInputTokens);
	assertEqual(static_cast<Poco::UInt64>(510), result.usage.outputTokens);
}


void AnthropicProviderTest::testUnknownStopReason()
{
	// The API may want such an answer discarded: its tool call, though
	// complete, does not run, and no turn goes back.
	for (const char* reason: {"schema_enforcement_failed", "some_other_reason"})
	{
		CannedServer server(SSE, withStopReason(toolStream(), reason));
		AnthropicProvider provider(params(server.baseUrl()));
		ChatRequest request = userRequest("Weather?");
		request.tools.push_back(weatherTool());
		Events events;
		Cancellation cancellation;
		const ChatResult result = provider.chat(request, events.callback(), cancellation);
		assertTrue(result.stopReason == StopReason::UNKNOWN);
		assertEqual(std::string(reason), result.stopDetail);
		assertTrue(result.toolCalls.empty());
		assertTrue(result.assistantMessage == nullptr);
		assertTrue(events.events.empty());
	}
}


void AnthropicProviderTest::setUp()
{
}


void AnthropicProviderTest::tearDown()
{
}


CppUnit::Test* AnthropicProviderTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("AnthropicProviderTest");

	CppUnit_addTest(pSuite, AnthropicProviderTest, testRequestBody);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testToolSchemaRoot);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testEmptySystemPrompt);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testURIJoin);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testStreamedText);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testStreamedToolUse);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testThinkingRoundTrip);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCutStream);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testAnswerSize);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testAnswerSizeOfInputs);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testErrorEvent);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testHttpErrors);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testEarlyRefusal);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testRefusalDuringUpload);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testInterimAnswerDuringUpload);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testMalformedToolInput);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testPlacesOfToolCalls);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testEndTurnBesideToolCall);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testAppendToolResult);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testStructuredContent);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testToolResultContent);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testListModels);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testListModelsAfterLateConnect);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelBeforeHeaders);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelDuringStream);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelDuringErrorText);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCutErrorText);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testConcurrentCalls);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelStress);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCacheMarkers);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testRequestMembersAndHeaders);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testWithoutKey);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelDuringUpload);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelDuringConnect);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelBeforeConnection);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelAfterSocketChange);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelDuringHandshake);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelInCallbackOverTLS);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCancelBlockedReadOverTLS);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCutToolCall);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testThinkingSignatures);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testBlocksAsTheyCame);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testCompaction);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testRefusal);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testStopReasons);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testMessageDeltas);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testUsageDeltas);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testUnknownStopReason);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testUnreachable);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testFailedUpload);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testLongestTimeout);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testFailureWithoutMessage);
	CppUnit_addTest(pSuite, AnthropicProviderTest, testProxyRefusal);

	return pSuite;
}
