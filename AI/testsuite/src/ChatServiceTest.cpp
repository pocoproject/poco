//
// ChatServiceTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ChatServiceTest.h"
#include "CannedServer.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/ChatService.h"
#include "Poco/AI/AgentLoop.h"
#include "Poco/AI/AnthropicProvider.h"
#include "Poco/AI/ChatEndpoint.h"
#include "Poco/AI/ChatSettings.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/SessionFactory.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPMessage.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/NameValueCollection.h"
#if defined(POCO_AI_TEST_NETSSL)
#include "Poco/Net/Context.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/X509Certificate.h"
#endif
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/StreamCopier.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Runnable.h"
#include "Poco/Thread.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Clock.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/Environment.h"
#include "Poco/Message.h"
#include "Poco/Logger.h"
#include "Poco/Channel.h"
#include "Poco/AutoPtr.h"
#include "Poco/Bugcheck.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <istream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>


using Poco::AI::AgentEvent;
using Poco::AI::ChatService;
using Poco::AI::ChatEndpoint;
using Poco::AI::ChatSettings;
using Poco::AI::ProviderSettings;
using Poco::AI::ProviderStatus;
using Poco::AI::LLMProvider;
using Poco::AI::ChatRequest;
using Poco::AI::ChatResult;
using Poco::AI::ContentEvent;
using Poco::AI::Cancellation;
using Poco::AI::ToolCall;
using Poco::AI::ToolRegistry;
using StopReason = Poco::AI::ChatResult::StopReason;
using FailureCode = Poco::AI::ContentEvent::FailureCode;
using Poco::JSON::Object;
using Poco::JSON::Array;
using namespace std::chrono_literals;


namespace
{
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.
	constexpr Poco::Timespan::TimeDiff MAX_WAIT = MAX_WAIT_MILLISECONDS*Poco::Timespan::MILLISECONDS;
		/// The same in microseconds.
	constexpr long MAX_HOLD_MILLISECONDS = 20000;
		/// The most a provider holds a call or a listing that a test releases.
	constexpr long POLL_MILLISECONDS = 10;
		/// How often a loop looks whether it has to go on.
	constexpr std::chrono::seconds MAX_DELAY{5};
		/// The most time for what must not wait for a silent provider.
	constexpr Poco::Timespan::TimeDiff SESSION_TIMEOUT = 20*Poco::Timespan::SECONDS;
		/// The timeout of a session with the endpoint, in microseconds.


	struct FakeState
		/// What the fake providers of a test share: their script, and what
		/// was asked of them.
	{
		Poco::FastMutex mutex;
		std::vector<std::string> models{"m1", "m2"};
		std::map<std::string, std::vector<std::string>> ownModels;
			/// The models of the servers that have others, by their base URLs.
		std::function<void (const std::string& baseUrl)> onListing;
			/// Called when a server is asked for its models.
		std::set<std::string> unreachable;
			/// The base URLs whose servers do not answer.
		std::set<std::string> unlisted;
			/// The base URLs whose servers have no listing of their models.
		std::set<std::string> late;
			/// The base URLs whose servers do not list their models in time.
		std::vector<std::string> listings;
			/// The base URLs asked for models.
		std::vector<std::string> calls;
			/// "<base URL>|<model>" of every call.
		std::vector<std::string> keys;
			/// The keys the providers were created with.
		bool connectFails = false;
		std::string connectFailure = "connection refused";
			/// Why, if so.
		bool noAnswer = false;
			/// A call times out before an answer comes.
		bool block = false;
			/// A call waits until it is cancelled.
		bool holdCall = false;
			/// A call waits for releaseCall, after it set started.
		Poco::Event releaseCall{Poco::Event::EVENT_MANUALRESET};
		std::vector<std::string> tools;
			/// The tools the model calls in the first round of a turn.
		std::vector<std::size_t> toolsGiven;
			/// How many tools each call carried.
		Poco::Event started{Poco::Event::EVENT_MANUALRESET};
		std::atomic<int> cancelled{0};
		bool holdListings = false;
			/// A listing of the models waits for releaseListings or a cancel,
			/// after it set listingStarted.
		Poco::Event listingStarted{Poco::Event::EVENT_MANUALRESET};
		Poco::Event releaseListings{Poco::Event::EVENT_MANUALRESET};

		[[nodiscard]] std::vector<std::string> listed();
		[[nodiscard]] std::vector<std::string> called();
	};


	std::vector<std::string> FakeState::listed()
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		return listings;
	}


	std::vector<std::string> FakeState::called()
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		return calls;
	}


	class FakeProvider: public LLMProvider
		/// A provider whose model answers "hello from <model>".
	{
	public:
		FakeProvider() = delete;
		FakeProvider(std::shared_ptr<FakeState> pState, const std::string& baseUrl, const std::string& model);

		void setModel(const std::string& model) override;
		[[nodiscard]] std::string getModel() const override;
		[[nodiscard]] std::vector<std::string> listModels(Cancellation& cancellation) override;
		[[nodiscard]] ChatResult chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation) override;
		void appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult&) const override;

	private:
		std::shared_ptr<FakeState> _pState;
		std::string _baseUrl;
		std::string _model;
		int _round = 0;
	};


	FakeProvider::FakeProvider(std::shared_ptr<FakeState> pState, const std::string& baseUrl, const std::string& model):
		_pState(std::move(pState)),
		_baseUrl(baseUrl),
		_model(model)
	{
	}


	void FakeProvider::setModel(const std::string& model)
	{
		_model = model;
	}


	std::string FakeProvider::getModel() const
	{
		return _model;
	}


	std::vector<std::string> FakeProvider::listModels(Cancellation& cancellation)
	{
		std::function<void (const std::string&)> onListing;
		{
			Poco::FastMutex::ScopedLock lock(_pState->mutex);
			onListing = _pState->onListing;
		}
		if (onListing != nullptr) onListing(_baseUrl);
		bool hold = false;
		{
			Poco::FastMutex::ScopedLock lock(_pState->mutex);
			_pState->listings.push_back(_baseUrl);
			if (_pState->unreachable.contains(_baseUrl))
			{
				// Named as a socket names the server it cannot reach.
				const Poco::URI uri(_baseUrl);
				throw Poco::Net::ConnectionRefusedException(uri.getHost() + ":" + std::to_string(uri.getPort()));
			}
			if (_pState->unlisted.contains(_baseUrl)) throw Poco::NotImplementedException("The server has no model listing");
			if (_pState->late.contains(_baseUrl)) throw Poco::TimeoutException("The server did not list its models in time");
			hold = _pState->holdListings;
		}
		if (hold)
		{
			_pState->listingStarted.set();
			const Poco::Clock waiting;
			while (!_pState->releaseListings.tryWait(POLL_MILLISECONDS) && !waiting.isElapsed(MAX_HOLD_MILLISECONDS*Poco::Timespan::MILLISECONDS))
			{
				if (cancellation.cancelled()) throw Poco::IOException("The listing was cancelled");
			}
		}
		Poco::FastMutex::ScopedLock lock(_pState->mutex);
		const auto it = _pState->ownModels.find(_baseUrl);
		return it != _pState->ownModels.end() ? it->second : _pState->models;
	}


	ChatResult FakeProvider::chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation)
	{
		bool connectFails = false;
		std::string connectFailure;
		bool noAnswer = false;
		bool block = false;
		bool hold = false;
		std::vector<std::string> tools;
		{
			Poco::FastMutex::ScopedLock lock(_pState->mutex);
			_pState->calls.push_back(_baseUrl + "|" + _model);
			_pState->toolsGiven.push_back(request.tools.size());
			connectFails = _pState->connectFails;
			connectFailure = _pState->connectFailure;
			noAnswer = _pState->noAnswer;
			block = _pState->block;
			hold = _pState->holdCall;
			// The model calls only what it was given.
			for (const std::string& name: _pState->tools)
			{
				const bool given = std::any_of(request.tools.begin(), request.tools.end(),
					[&name](const Poco::AI::MCP::Tool& tool) { return tool.name == name; });
				if (_round == 0 && given) tools.push_back(name);
			}
		}
		++_round;
		_pState->started.set();
		if (hold) _pState->releaseCall.tryWait(MAX_HOLD_MILLISECONDS);
		if (noAnswer) throw Poco::TimeoutException("no answer in time");
		ChatResult result;
		if (connectFails)
		{
			ContentEvent failure;
			failure.type = ContentEvent::Type::FAILURE;
			failure.code = FailureCode::PROVIDER_FAILED;
			failure.text = connectFailure;
			onEvent(failure);
			result.stopReason = StopReason::FAILURE;
			return result;
		}
		if (block)
		{
			Poco::Event aborted;
			Cancellation::Request abort(cancellation, [&aborted]() { aborted.set(); });
			if (aborted.tryWait(MAX_WAIT_MILLISECONDS)) ++_pState->cancelled;
			result.stopReason = StopReason::CANCELLED;
			return result;
		}
		result.assistantMessage = new Object;
		result.assistantMessage->set("role", "assistant");
		if (!tools.empty())
		{
			for (const std::string& name: tools)
			{
				ToolCall call;
				call.id = "call-" + name;
				call.name = name;
				call.input = new Object;
				result.toolCalls.push_back(call);
			}
			result.stopReason = StopReason::TOOL_USE;
			return result;
		}
		ContentEvent text;
		text.text = "hello from " + _model;
		onEvent(text);
		result.text = text.text;
		result.assistantMessage->set("content", text.text);
		result.stopReason = StopReason::END_TURN;
		return result;
	}


	void FakeProvider::appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult&) const
	{
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "tool");
		pMessage->set("id", toolCallId);
		messages.add(pMessage);
	}


	[[nodiscard]] ChatService::Params fakeParams(const std::shared_ptr<FakeState>& pState)
	{
		ChatService::Params params;
		params.systemPrompt = "You answer tests.";
		params.providerFactory = [pState](const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds)
		{
			{
				Poco::FastMutex::ScopedLock lock(pState->mutex);
				pState->keys.push_back(settings.apiKey);
			}
			return std::make_shared<FakeProvider>(pState, baseUrl, model);
		};
		return params;
	}


	[[nodiscard]] ProviderSettings entry(const std::string& name, bool enabled, const std::vector<std::string>& models = std::vector<std::string>())
	{
		ProviderSettings settings;
		settings.name = name;
		settings.enabled = enabled;
		settings.models = models;
		return settings;
	}


	[[nodiscard]] ChatSettings settingsOf(const std::vector<ProviderSettings>& providers)
	{
		ChatSettings settings;
		settings.providers = providers;
		return settings;
	}


	[[nodiscard]] Poco::AI::MCP::Identity who(const std::string& user)
	{
		Poco::AI::MCP::Identity identity;
		identity.principal = user;
		identity.scope = "watch";
		identity.authenticated = true;
		return identity;
	}


	[[nodiscard]] bool isRefusal(const std::string& reason, const std::string& member, const std::string& provider)
		/// Whether reason says that a request member is built by the provider
		/// class, and names the provider. In a build with stack traces one
		/// follows the text.
	{
		return reason.starts_with("The provider builds this request member itself, or cannot work with it: " + member + ": " + provider);
	}


	const std::string TRACE_SOURCE = "/srv/build/Exception.cpp";

	const std::string TRACE = "\nStack trace (most recent call first):\n#0 0x00005581e2a1 in Poco::Exception::Exception(int) at " + TRACE_SOURCE + ":42:7\n";
		/// What Poco::Exception appends to its text in a build with
		/// POCO_ENABLE_TRACE.


	[[nodiscard]] std::size_t countTraces(const std::vector<std::string>& texts)
		/// How many of the texts have TRACE, whether escaped or not.
	{
		return static_cast<std::size_t>(std::ranges::count_if(texts, [](const std::string& text) { return text.find(TRACE_SOURCE) != std::string::npos; }));
	}


	class MessageCollector: public Poco::Channel
		/// Keeps the texts of the messages logged to it.
	{
	public:
		void log(const Poco::Message& msg) override;
		[[nodiscard]] std::vector<std::string> texts() const;

	private:
		mutable Poco::FastMutex _mutex;
		std::vector<std::string> _texts;
	};


	void MessageCollector::log(const Poco::Message& msg)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_texts.push_back(msg.getText());
	}


	std::vector<std::string> MessageCollector::texts() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _texts;
	}


	class ThrowingChannel: public Poco::Channel
		/// A log that cannot be written, and throws what is no std::exception.
	{
	public:
		void log(const Poco::Message& msg) override;
	};


	void ThrowingChannel::log(const Poco::Message&)
	{
		throw 42;
	}


	class AskingChannel: public Poco::Channel
		/// Asks a service for its provider at a message, on a thread of its
		/// own, so that a service that does not answer fails the test only.
	{
	public:
		void ask(const std::weak_ptr<const ChatService>& pService);
		void log(const Poco::Message& msg) override;
		[[nodiscard]] bool answered() const;
			/// Whether the service answered before the message was logged.

	private:
		std::weak_ptr<const ChatService> _pService;
		std::future<std::string> _provider;
		bool _answered = false;
	};


	void AskingChannel::ask(const std::weak_ptr<const ChatService>& pService)
	{
		_pService = pService;
	}


	void AskingChannel::log(const Poco::Message&)
	{
		const std::shared_ptr<const ChatService> pService = _pService.lock();
		if (pService == nullptr) return;
		_provider = std::async(std::launch::async, [pService]() { return pService->provider(); });
		_answered = _provider.wait_for(std::chrono::milliseconds(MAX_WAIT_MILLISECONDS)) == std::future_status::ready;
	}


	bool AskingChannel::answered() const
	{
		return _answered;
	}


	class EnvironmentGuard
		/// Sets an environment variable while it lives, and then puts back what
		/// it was; a variable that was not set is left empty.
	{
	public:
		EnvironmentGuard() = delete;
		POCO_NODISCARD_CTOR EnvironmentGuard(const std::string& name, const std::string& value);
		~EnvironmentGuard();

		EnvironmentGuard(const EnvironmentGuard&) = delete;
		EnvironmentGuard(EnvironmentGuard&&) = delete;
		EnvironmentGuard& operator = (const EnvironmentGuard&) = delete;
		EnvironmentGuard& operator = (EnvironmentGuard&&) = delete;

	private:
		std::string _name;
		std::string _old;
	};


	EnvironmentGuard::EnvironmentGuard(const std::string& name, const std::string& value):
		_name(name),
		_old(Poco::Environment::get(name, ""))
	{
		Poco::Environment::set(_name, value);
	}


	EnvironmentGuard::~EnvironmentGuard()
	{
		Poco::Environment::set(_name, _old);
	}


	[[nodiscard]] Array conversationOf(const std::string& text)
	{
		Array conversation;
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "user");
		pMessage->set("content", text);
		conversation.add(pMessage);
		return conversation;
	}


	struct Events
		/// The events of a turn.
	{
		std::vector<Object::Ptr> list;

		[[nodiscard]] ChatService::EventSink sink();
		[[nodiscard]] std::string types() const;
		[[nodiscard]] Object::Ptr last() const;
	};


	ChatService::EventSink Events::sink()
	{
		return [this](const Object::Ptr& pEvent) { list.push_back(pEvent); };
	}


	std::string Events::types() const
	{
		std::string result;
		for (const Object::Ptr& pEvent: list)
		{
			if (!result.empty()) result += ",";
			result += pEvent->getValue<std::string>("type");
		}
		return result;
	}


	Object::Ptr Events::last() const
	{
		return list.back();
	}


	class Turn: public Poco::Runnable
		/// Runs a turn on a thread of its own.
	{
	public:
		Turn() = delete;
		Turn(ChatService& service, const std::string& user, const std::string& chatId, std::shared_ptr<Cancellation> pCancellation = nullptr);

		void run() override;

		Events events;

	private:
		ChatService& _service;
		std::string _user;
		std::string _chatId;
		std::shared_ptr<Cancellation> _pCancellation;
		Array _conversation;
	};


	Turn::Turn(ChatService& service, const std::string& user, const std::string& chatId, std::shared_ptr<Cancellation> pCancellation):
		_service(service),
		_user(user),
		_chatId(chatId),
		_pCancellation(std::move(pCancellation)),
		_conversation(conversationOf("wait"))
	{
	}


	void Turn::run()
	{
		_service.chat(_conversation, who(_user), _chatId, events.sink(), _pCancellation);
	}


	[[nodiscard]] std::future<Events> startTurn(ChatService& service, const std::string& user)
		/// Runs a turn of the user on a thread of its own, and returns when
		/// that thread is about to call the service.
	{
		const auto pStarted = std::make_shared<Poco::Event>(Poco::Event::EVENT_MANUALRESET);
		std::future<Events> turn = std::async(std::launch::async, [&service, user, pStarted]()
			{
				Array conversation = conversationOf("hi");
				Events events;
				pStarted->set();
				service.chat(conversation, who(user), "c1", events.sink());
				return events;
			});
		pStarted->tryWait(MAX_WAIT_MILLISECONDS);
		return turn;
	}


	[[nodiscard]] bool isWaiting(const std::future<Events>& turn)
		/// Whether the turn does not end within a moment.
	{
		constexpr std::chrono::milliseconds MOMENT(100);
		return turn.wait_for(MOMENT) == std::future_status::timeout;
	}


	[[nodiscard]] bool isWaitingLong(const std::future<Events>& turn)
		/// Whether the turn does not end within half a second. That is also the
		/// time a slow machine has to bring the turn to its wait, which does not
		/// show from outside.
	{
		constexpr std::chrono::milliseconds LONG_MOMENT(500);
		return turn.wait_for(LONG_MOMENT) == std::future_status::timeout;
	}


	[[nodiscard]] int cancelTurn(ChatService& service, const std::string& user)
		/// Cancels the turn that startTurn() has started for the user, and
		/// returns how many ended. Tries again as long as the turn is not
		/// known to the service, for 10 seconds at most.
	{
		const Poco::Clock start;
		int cancelled = service.cancel(user);
		while (cancelled == 0 && start.elapsed() < 10*Poco::Clock::resolution())
		{
			Poco::Thread::sleep(10);
			cancelled = service.cancel(user);
		}
		return cancelled;
	}


	[[nodiscard]] std::vector<ProviderSettings> providersToAsk()
		/// Settings with which a turn asks the provider for its models first:
		/// without a model, without the server, and without both.
	{
		const ProviderSettings noModel = entry("ollama", true);
		ProviderSettings noServer = entry("ollama", true, {"m1"});
		noServer.baseUrl = "http://[server]:11434/v1";
		noServer.servers = {"a"};
		ProviderSettings neither = noServer;
		neither.models.clear();
		return {noModel, noServer, neither};
	}


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	class EndpointHandler: public Poco::Net::HTTPRequestHandler
		/// Serves /api/ai/<route> with the endpoint; X-User names the caller,
		/// signed in when it is not empty, X-Scope gives its scope, and
		/// X-Manage: 1 lets it manage.
	{
	public:
		EndpointHandler() = delete;
		explicit EndpointHandler(const ChatEndpoint& endpoint);

		void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

	private:
		const ChatEndpoint& _endpoint;
	};


	EndpointHandler::EndpointHandler(const ChatEndpoint& endpoint):
		_endpoint(endpoint)
	{
	}


	void EndpointHandler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		ChatEndpoint::Caller caller;
		caller.identity.principal = request.get("X-User", "");
		caller.identity.scope = request.get("X-Scope", "");
		caller.identity.authenticated = !caller.identity.principal.empty();
		caller.canManage = request.get("X-Manage", "") == "1";
		const std::string path = Poco::URI(request.getURI()).getPath();
		_endpoint.handle(path.substr(std::string("/api/ai/").size()), request, response, caller);
	}


	class EndpointFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		EndpointFactory() = delete;
		explicit EndpointFactory(const ChatEndpoint& endpoint);

		[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest&) override;

	private:
		const ChatEndpoint& _endpoint;
	};


	EndpointFactory::EndpointFactory(const ChatEndpoint& endpoint):
		_endpoint(endpoint)
	{
	}


	Poco::Net::HTTPRequestHandler* EndpointFactory::createRequestHandler(const Poco::Net::HTTPServerRequest&)
	{
		return new EndpointHandler(_endpoint);
	}


	struct Answer
	{
		int status = 0;
		std::string contentType;
		Poco::Net::NameValueCollection headers;
		std::string body;

		[[nodiscard]] Object::Ptr json() const;
	};


	Object::Ptr Answer::json() const
	{
		return parse(body);
	}


	class Host
		/// An HTTP server with the endpoint of a service.
	{
	public:
		Host() = delete;
		explicit Host(ChatService& service, const ChatEndpoint::Params& params = ChatEndpoint::Params());
		~Host();

		Host(const Host&) = delete;
		Host(Host&&) = delete;
		Host& operator = (const Host&) = delete;
		Host& operator = (Host&&) = delete;

		[[nodiscard]] Poco::UInt16 port() const;

		[[nodiscard]] Answer send(const std::string& method, const std::string& route, const std::string& body = std::string(), const std::string& user = "alice", bool manage = false, const Poco::Net::NameValueCollection& headers = Poco::Net::NameValueCollection()) const;
			/// Sends a request; headers are added last and replace those of the
			/// same name, Content-Type application/json for a body among them.

	private:
		ChatEndpoint _endpoint;
		Poco::ThreadPool _threadPool;
		Poco::Net::ServerSocket _socket;
		Poco::Net::HTTPServer _server;
	};


	Host::Host(ChatService& service, const ChatEndpoint::Params& params):
		_endpoint(service, params),
		_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
		_server(new EndpointFactory(_endpoint), _threadPool, _socket, new Poco::Net::HTTPServerParams)
	{
		_server.start();
	}


	Host::~Host()
	{
		_server.stopAll(true);
		_threadPool.joinAll();
	}


	Poco::UInt16 Host::port() const
	{
		return _socket.address().port();
	}


	Answer Host::send(const std::string& method, const std::string& route, const std::string& body, const std::string& user, bool manage, const Poco::Net::NameValueCollection& headers) const
	{
		Poco::Net::HTTPClientSession session("127.0.0.1", port());
		session.setTimeout(SESSION_TIMEOUT);
		Poco::Net::HTTPRequest request(method, "/api/ai/" + route, Poco::Net::HTTPMessage::HTTP_1_1);
		request.set("X-User", user);
		if (manage) request.set("X-Manage", "1");
		if (!body.empty())
		{
			request.setContentType("application/json");
			request.setContentLength(static_cast<std::streamsize>(body.size()));
		}
		for (const auto& header: headers) request.set(header.first, header.second);
		std::ostream& out = session.sendRequest(request);
		out << body;
		Poco::Net::HTTPResponse response;
		std::istream& in = session.receiveResponse(response);
		Answer answer;
		answer.status = static_cast<int>(response.getStatus());
		answer.contentType = response.getContentType();
		answer.headers = response;
		Poco::StreamCopier::copyToString(in, answer.body);
		return answer;
	}


	[[nodiscard]] std::string exchangeBytes(Poco::UInt16 port, const std::string& request)
		/// Sends the bytes of a request and returns those of the answer, up to
		/// the end of the connection.
	{
		constexpr std::size_t BUFFER_SIZE = 4096;
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", port));
		socket.setReceiveTimeout(MAX_WAIT);
		socket.sendBytes(request.data(), static_cast<int>(request.size()));
		std::string answer;
		char buffer[BUFFER_SIZE];
		int n = socket.receiveBytes(buffer, sizeof(buffer));
		while (n > 0)
		{
			answer.append(buffer, static_cast<std::size_t>(n));
			n = socket.receiveBytes(buffer, sizeof(buffer));
		}
		return answer;
	}


	class TricklingServer: public Poco::Runnable
		/// Answers a connection with the bytes given, once the client has sent
		/// something, and then with a space every 20 milliseconds, for five
		/// seconds or until the client has gone away: no read of the client
		/// waits long.
	{
	public:
		TricklingServer() = delete;
		explicit TricklingServer(const std::string& start);
		~TricklingServer() override;

		TricklingServer(const TricklingServer&) = delete;
		TricklingServer(TricklingServer&&) = delete;
		TricklingServer& operator = (const TricklingServer&) = delete;
		TricklingServer& operator = (TricklingServer&&) = delete;

		[[nodiscard]] std::string baseUrl() const;

		void run() override;

	private:
		const std::string _start;
		Poco::Net::ServerSocket _socket;
		Poco::Event _stopping;
		Poco::Thread _thread;
	};


	TricklingServer::TricklingServer(const std::string& start):
		_start(start),
		_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
		_stopping(Poco::Event::EVENT_MANUALRESET)
	{
		_thread.start(*this);
	}


	TricklingServer::~TricklingServer()
	{
		try
		{
			_stopping.set();
			_thread.join();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	std::string TricklingServer::baseUrl() const
	{
		return "http://" + _socket.address().toString() + "/v1";
	}


	void TricklingServer::run()
	{
		constexpr long INTERVAL = 20;
		constexpr int SPACES = 250;
		constexpr std::size_t BUFFER_SIZE = 4096;
		try
		{
			while (!_socket.poll(Poco::Timespan(INTERVAL*Poco::Timespan::MILLISECONDS), Poco::Net::Socket::SELECT_READ))
			{
				if (_stopping.tryWait(0)) return;
			}
			Poco::Net::StreamSocket client = _socket.acceptConnection();
			char buffer[BUFFER_SIZE];
			client.receiveBytes(buffer, sizeof(buffer));
			client.sendBytes(_start.data(), static_cast<int>(_start.size()));
			for (int i = 0; i < SPACES && !_stopping.tryWait(INTERVAL); ++i) client.sendBytes(" ", 1);
		}
		catch (const Poco::Exception&)
		{
			// The client has gone away.
		}
	}


	class GoneResponse: public Poco::Net::HTTPServerResponse
		/// The response to a client that has gone away: every send throws,
		/// and the response counts as sent from the first try on, as that of
		/// the HTTP server does.
	{
	public:
		void sendContinue() override;
		std::ostream& send() override;
		void sendFile(const std::string&, const std::string&) override;
		void sendBuffer(const void*, std::size_t) override;
		void redirect(const std::string&, HTTPStatus) override;
		void requireAuthentication(const std::string&) override;
		[[nodiscard]] bool sent() const override;

		int tries = 0;
	};


	void GoneResponse::sendContinue()
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	std::ostream& GoneResponse::send()
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	void GoneResponse::sendFile(const std::string&, const std::string&)
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	void GoneResponse::sendBuffer(const void*, std::size_t)
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	void GoneResponse::redirect(const std::string&, HTTPStatus)
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	void GoneResponse::requireAuthentication(const std::string&)
	{
		++tries;
		throw Poco::Net::ConnectionResetException("the client has gone away");
	}


	bool GoneResponse::sent() const
	{
		return tries > 0;
	}


	class BareRequest: public Poco::Net::HTTPServerRequest
		/// A request with a method and a JSON body, and no connection behind.
	{
	public:
		BareRequest() = delete;
		BareRequest(const std::string& method, const std::string& body, Poco::Net::HTTPServerResponse& response);

		[[nodiscard]] std::istream& stream() override;
		[[nodiscard]] const Poco::Net::SocketAddress& clientAddress() const override;
		[[nodiscard]] const Poco::Net::SocketAddress& serverAddress() const override;
		[[nodiscard]] const Poco::Net::HTTPServerParams& serverParams() const override;
		[[nodiscard]] Poco::Net::HTTPServerResponse& response() const override;
		[[nodiscard]] bool secure() const override;

	private:
		std::istringstream _body;
		Poco::Net::SocketAddress _address;
		Poco::Net::HTTPServerResponse& _response;
		Poco::Net::HTTPServerParams::Ptr _pParams;
	};


	BareRequest::BareRequest(const std::string& method, const std::string& body, Poco::Net::HTTPServerResponse& response):
		_body(body),
		_response(response),
		_pParams(new Poco::Net::HTTPServerParams)
	{
		setMethod(method);
		if (!body.empty())
		{
			setContentType("application/json");
			setContentLength(static_cast<std::streamsize>(body.size()));
		}
	}


	std::istream& BareRequest::stream()
	{
		return _body;
	}


	const Poco::Net::SocketAddress& BareRequest::clientAddress() const
	{
		return _address;
	}


	const Poco::Net::SocketAddress& BareRequest::serverAddress() const
	{
		return _address;
	}


	const Poco::Net::HTTPServerParams& BareRequest::serverParams() const
	{
		return *_pParams;
	}


	Poco::Net::HTTPServerResponse& BareRequest::response() const
	{
		return _response;
	}


	bool BareRequest::secure() const
	{
		return false;
	}


	class RecordingResponse: public Poco::Net::HTTPServerResponse
		/// A response that keeps the body sent with sendBuffer().
	{
	public:
		void sendContinue() override;
		std::ostream& send() override;
		void sendFile(const std::string&, const std::string&) override;
		void sendBuffer(const void* pBuffer, std::size_t length) override;
		void redirect(const std::string&, HTTPStatus) override;
		void requireAuthentication(const std::string&) override;
		[[nodiscard]] bool sent() const override;

		std::string body;

	private:
		bool _sent = false;
		std::ostringstream _out;
	};


	void RecordingResponse::sendContinue()
	{
	}


	std::ostream& RecordingResponse::send()
	{
		_sent = true;
		return _out;
	}


	void RecordingResponse::sendFile(const std::string&, const std::string&)
	{
		_sent = true;
	}


	void RecordingResponse::sendBuffer(const void* pBuffer, std::size_t length)
	{
		_sent = true;
		body.assign(static_cast<const char*>(pBuffer), length);
	}


	void RecordingResponse::redirect(const std::string&, HTTPStatus)
	{
		_sent = true;
	}


	void RecordingResponse::requireAuthentication(const std::string&)
	{
		_sent = true;
	}


	bool RecordingResponse::sent() const
	{
		return _sent;
	}


	class FailingBuffer: public std::streambuf
		/// A source that fails at its first read, with a copy of an exception.
	{
	public:
		FailingBuffer() = delete;

		explicit FailingBuffer(const Poco::Exception& exc);

	protected:
		[[nodiscard]] int_type underflow() override;

	private:
		std::unique_ptr<Poco::Exception> _pException;
	};


	FailingBuffer::FailingBuffer(const Poco::Exception& exc):
		_pException(exc.clone())
	{
	}


	FailingBuffer::int_type FailingBuffer::underflow()
	{
		_pException->rethrow();
		return traits_type::eof();
	}


	class ThrowingResponse: public RecordingResponse
		/// A response that throws what is no std::exception when it is sent.
	{
	public:
		void sendBuffer(const void* pBuffer, std::size_t length) override;
	};


	void ThrowingResponse::sendBuffer(const void*, std::size_t)
	{
		throw 42;
	}


	class FailingRequest: public BareRequest
		/// A request whose body fails to be read.
	{
	public:
		FailingRequest() = delete;

		FailingRequest(const std::string& method, Poco::Net::HTTPServerResponse& response, const Poco::Exception& exc = Poco::IOException("The store at /srv/chat failed"));

		[[nodiscard]] std::istream& stream() override;

	private:
		FailingBuffer _buffer;
		std::istream _in;
	};


	FailingRequest::FailingRequest(const std::string& method, Poco::Net::HTTPServerResponse& response, const Poco::Exception& exc):
		BareRequest(method, "{}", response),
		_buffer(exc),
		_in(&_buffer)
	{
	}


	std::istream& FailingRequest::stream()
	{
		return _in;
	}


	class SecureRequest: public BareRequest
		/// A request that came over a secure connection.
	{
	public:
		using BareRequest::BareRequest;

		[[nodiscard]] bool secure() const override;
	};


	bool SecureRequest::secure() const
	{
		return true;
	}


	struct Sender
		/// What a request says of where it goes and of the page it comes from.
	{
		std::string host;
			/// The Host header.
		std::string origin;
			/// The Origin header; there is none if it is empty.
		bool secure = false;
			/// Whether the connection is.
	};


	[[nodiscard]] int statusFor(const ChatEndpoint& endpoint, const Sender& sender)
		/// The status of the answer to a GET request for the models.
	{
		RecordingResponse response;
		BareRequest plain(Poco::Net::HTTPRequest::HTTP_GET, "", response);
		SecureRequest encrypted(Poco::Net::HTTPRequest::HTTP_GET, "", response);
		BareRequest& request = sender.secure ? encrypted : plain;
		request.set("Host", sender.host);
		if (!sender.origin.empty()) request.set("Origin", sender.origin);
		endpoint.handle("models", request, response, ChatEndpoint::Caller());
		return static_cast<int>(response.getStatus());
	}


	[[nodiscard]] std::string unexpected(int expected, const ChatEndpoint& endpoint, const std::vector<Sender>& senders)
		/// The senders that get another status than the expected one, each in a
		/// line with the status.
	{
		std::string result;
		for (const Sender& sender: senders)
		{
			const int status = statusFor(endpoint, sender);
			if (status != expected) result += std::to_string(status) + " for host " + sender.host + " and origin " + sender.origin + (sender.secure ? ", secure\n" : "\n");
		}
		return result;
	}


	[[nodiscard]] std::vector<Sender> withOwnPages(const std::vector<std::string>& hosts)
		/// A client without an Origin header and a page of the host, for each
		/// Host header.
	{
		std::vector<Sender> result;
		for (const std::string& host: hosts)
		{
			result.push_back({host, ""});
			result.push_back({host, "http://" + host});
		}
		return result;
	}


	[[nodiscard]] std::vector<Object::Ptr> streamEvents(const std::string& body)
		/// The events of the data lines of an event stream, but [DONE].
	{
		std::vector<Object::Ptr> result;
		std::istringstream in(body);
		std::string line;
		while (std::getline(in, line))
		{
			if (!line.starts_with("data: ") || line == "data: [DONE]") continue;
			result.push_back(parse(line.substr(6)));
		}
		return result;
	}


	const std::string HELLO = "{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}],\"chat\":\"c1\"}";


	class Streamer: public Poco::Runnable
		/// Asks an endpoint for a turn as a user, in a thread of its own.
	{
	public:
		Streamer() = delete;
		Streamer(const Host& host, const std::string& user);

		void run() override;

		Answer answer;

	private:
		const Host& _host;
		std::string _user;
	};


	Streamer::Streamer(const Host& host, const std::string& user):
		_host(host),
		_user(user)
	{
	}


	void Streamer::run()
	{
		answer = _host.send("POST", "chat/stream", HELLO, _user);
	}


	[[nodiscard]] bool waitFor(const std::function<bool ()>& condition)
		/// Polls condition for MAX_WAIT at most.
	{
		const Poco::Timestamp start;
		while (!condition())
		{
			if (start.isElapsed(MAX_WAIT)) return false;
			Poco::Thread::sleep(POLL_MILLISECONDS);
		}
		return true;
	}
}


ChatServiceTest::ChatServiceTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ChatServiceTest::~ChatServiceTest() = default;


void ChatServiceTest::testTurn()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));

	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("hello from m1"), events.list[0]->getValue<std::string>("content"));
	assertEqual(std::string("end_turn"), events.last()->getValue<std::string>("stopReason"));
	// The turn is appended to the conversation.
	assertEqual(2u, static_cast<unsigned>(conversation.size()));
	// The default base URL of the kind, the first model it lists.
	assertEqual(std::string("http://127.0.0.1:11434/v1|m1"), pState->called().back());
	assertEqual(std::string("ollama"), service.provider());
	assertEqual(std::string("m1"), service.model());
}


void ChatServiceTest::testToolCall()
{
	auto pState = std::make_shared<FakeState>();
	pState->tools.push_back("probe");
	auto pTools = std::make_shared<ToolRegistry>();
	Poco::AI::MCP::Tool probe;
	probe.name = "probe";
	probe.description = "Probes.";
	probe.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		Poco::AI::MCP::ToolResult result;
		result.addText("probed for " + context.identity.principal + " with " + context.identity.scope);
		return result;
	};
	pTools->registerTool(probe);
	ChatService service(pTools, settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));

	Array conversation = conversationOf("probe it");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("tool_call,tool_result,text,done"), events.types());
	assertEqual(std::string("probe"), events.list[0]->getValue<std::string>("name"));
	// The tools run for the user of the turn.
	assertEqual(std::string("probed for alice with watch"), events.list[1]->getValue<std::string>("content"));
	assertTrue(!events.list[1]->has("error"));

	// A model that cannot call tools is given none.
	ProviderSettings without = entry("ollama", true, {"m1"});
	without.tools = false;
	service.configure({without});
	Array plain = conversationOf("probe it");
	Events answered;
	service.chat(plain, who("alice"), "c1", answered.sink());
	assertEqual(std::string("text,done"), answered.types());
	assertEqual(0u, static_cast<unsigned>(pState->toolsGiven.back()));

	// The approver of the host decides which calls of whose turns run; a
	// refused call does not run, and the model reads an error result.
	ChatService::Params params = fakeParams(pState);
	params.approver = [](const Poco::AI::MCP::Identity& user, const ToolCall& call, const Poco::AI::MCP::Tool& tool)
	{
		return user.principal == "alice" && call.name == "probe" && tool.name == "probe";
	};
	ChatService approving(pTools, settingsOf({entry("ollama", true, {"m1"})}), params);
	Array bobs = conversationOf("probe it");
	Events refused;
	approving.chat(bobs, who("bob"), "c2", refused.sink());
	assertEqual(std::string("tool_call,tool_result,text,done"), refused.types());
	assertTrue(refused.list[1]->optValue<bool>("error", false));
	assertTrue(refused.list[1]->getValue<std::string>("content").find("probed") == std::string::npos);
	Array alices = conversationOf("probe it");
	Events allowed;
	approving.chat(alices, who("alice"), "c3", allowed.sink());
	assertEqual(std::string("probed for alice with watch"), allowed.list[1]->getValue<std::string>("content"));
}


void ChatServiceTest::testCancellableApprover()
{
	// What the approver returns, or throws, decides in a turn that is not
	// cancelled.
	auto pState = std::make_shared<FakeState>();
	pState->tools.push_back("probe");
	auto pTools = std::make_shared<ToolRegistry>();
	int runs = 0;
	pTools->registerTool("probe", "Probes.", nullptr, [&runs](const Object::Ptr&)
		{
			++runs;
			return std::string("probed");
		});
	ChatService::Params params = fakeParams(pState);
	params.cancellableApprover = [](const Poco::AI::MCP::Identity& user, const ToolCall& call, const Poco::AI::MCP::Tool& tool, Cancellation& cancellation)
	{
		if (user.principal == "carol") throw Poco::IOException("no answer");
		return user.principal == "alice" && call.name == "probe" && tool.name == "probe" && !cancellation.cancelled();
	};
	ChatService service(pTools, settingsOf({entry("ollama", true, {"m1"})}), params);
	for (const std::string principal: {"alice", "bob", "carol"})
	{
		const bool isAllowed = principal == "alice";
		runs = 0;
		Array conversation = conversationOf("probe it");
		Events events;
		service.chat(conversation, who(principal), "c1", events.sink());
		assertEqual(std::string("tool_call,tool_result,text,done"), events.types());
		assertEqual(isAllowed ? 1 : 0, runs);
		assertEqual(!isAllowed, events.list[1]->optValue<bool>("error", false));
		assertEqual(isAllowed, events.list[1]->getValue<std::string>("content") == "probed");
	}
}


void ChatServiceTest::testCancelWhileApproving()
{
	// A cancel of the turn ends the wait of an approver for a person. The call
	// does not run, also if the approver allows it then.
	auto pState = std::make_shared<FakeState>();
	pState->tools.push_back("probe");
	auto pTools = std::make_shared<ToolRegistry>();
	std::atomic<int> runs{0};
	Poco::AI::MCP::Tool probe;
	probe.name = "probe";
	probe.handler = [&runs](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		++runs;
		return Poco::AI::MCP::ToolResult();
	};
	pTools->registerTool(probe);
	Poco::Event asked;
	std::atomic<bool> isWoken{false};
	std::atomic<int> others{0};
	ChatService::Params params = fakeParams(pState);
	params.cancellableApprover = [&asked, &isWoken](const Poco::AI::MCP::Identity& user, const ToolCall& call, const Poco::AI::MCP::Tool& tool, Cancellation& cancellation)
	{
		Poco::Event answered;
		const Cancellation::Request request(cancellation, [&answered]() { answered.set(); });
		asked.set();
		isWoken = answered.tryWait(MAX_WAIT_MILLISECONDS);
		return user.principal == "alice" && call.name == "probe" && tool.name == "probe";
	};
	// The other form is not asked beside it.
	params.approver = [&others](const Poco::AI::MCP::Identity&, const ToolCall&, const Poco::AI::MCP::Tool&) { return ++others > 0; };
	ChatService service(pTools, settingsOf({entry("ollama", true, {"m1"})}), params);
	std::future<Events> turn = startTurn(service, "alice");
	const bool isAsked = asked.tryWait(MAX_WAIT_MILLISECONDS);
	const int cancelled = service.cancel("alice");
	const Events events = turn.get();
	assertTrue(isAsked);
	assertEqual(1, cancelled);
	assertTrue(isWoken);
	assertEqual(0, runs.load());
	assertEqual(0, others.load());
	assertEqual(std::string("tool_call,tool_result,done"), events.types());
	assertEqual(std::string("cancelled"), events.last()->getValue<std::string>("stopReason"));
}


void ChatServiceTest::testCancelFromAbort()
{
	// Two approvers wait, and the abort of the first turn cancels the second:
	// cancel() and cancelAll() call it without a lock that it needs.
	for (const bool isAll: {false, true})
	{
		auto pState = std::make_shared<FakeState>();
		pState->tools.push_back("probe");
		auto pTools = std::make_shared<ToolRegistry>();
		pTools->registerTool("probe", "Probes.", nullptr, [](const Object::Ptr&) { return std::string("probed"); });
		ChatService* pService = nullptr;
		Poco::Event aliceAsked;
		Poco::Event bobAsked;
		std::atomic<int> woken{0};
		std::atomic<int> cancelledByAbort{0};
		ChatService::Params params = fakeParams(pState);
		params.cancellableApprover = [&](const Poco::AI::MCP::Identity& user, const ToolCall&, const Poco::AI::MCP::Tool&, Cancellation& cancellation)
		{
			const bool isAlice = user.principal == "alice";
			Poco::Event cancelled;
			const Cancellation::Request request(cancellation, [&, isAlice]()
				{
					if (isAlice) cancelledByAbort += pService->cancel("bob");
					cancelled.set();
				});
			(isAlice ? aliceAsked : bobAsked).set();
			if (cancelled.tryWait(MAX_WAIT_MILLISECONDS)) ++woken;
			return true;
		};
		ChatService service(pTools, settingsOf({entry("ollama", true, {"m1"})}), params);
		pService = &service;
		std::future<Events> alice = startTurn(service, "alice");
		const bool isAliceAsked = aliceAsked.tryWait(MAX_WAIT_MILLISECONDS);
		std::future<Events> bob = startTurn(service, "bob");
		const bool isBobAsked = bobAsked.tryWait(MAX_WAIT_MILLISECONDS);
		if (isAll) service.cancelAll();
		else assertEqual(1, service.cancel("alice"));
		const Events aliceEvents = alice.get();
		const Events bobEvents = bob.get();
		assertTrue(isAliceAsked && isBobAsked);
		assertEqual(1, cancelledByAbort.load());
		assertEqual(2, woken.load());
		assertEqual(std::string("cancelled"), aliceEvents.last()->getValue<std::string>("stopReason"));
		assertEqual(std::string("cancelled"), bobEvents.last()->getValue<std::string>("stopReason"));
	}
}


void ChatServiceTest::testNoProvider()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", false)}), fakeParams(pState));
	assertEqual(std::string(), service.provider());

	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("error,done"), events.types());
	assertEqual(std::string("provider_unreachable"), events.list[0]->getValue<std::string>("code"));
	assertEqual(std::string("failure"), events.last()->getValue<std::string>("stopReason"));
	assertTrue(pState->called().empty());
}


void ChatServiceTest::testModels()
{
	// A list of models is offered as it is.
	auto pState = std::make_shared<FakeState>();
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"a", "b"})}), fakeParams(pState));
		assertTrue(service.models() == std::vector<std::string>({"a", "b"}));
		assertEqual(std::string("a"), service.model());
		assertTrue(pState->listed().empty());
	}

	// Without one, the provider is asked, once while the answer is fresh.
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));
		assertEqual(std::string(), service.model());
		assertTrue(service.models() == std::vector<std::string>({"m1", "m2"}));
		assertTrue(service.models() == std::vector<std::string>({"m1", "m2"}));
		assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
		assertEqual(std::string("m1"), service.model());
		const std::vector<ProviderStatus> status = service.providerStatus();
		assertTrue(status[0].probed && status[0].reachable);
		assertEqual(2u, static_cast<unsigned>(status[0].modelCount));
	}
	ChatService::Params params = fakeParams(pState);
	params.modelsLifetime = 0s;
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), params);
		static_cast<void>(service.models());
		static_cast<void>(service.models());
		assertEqual(3u, static_cast<unsigned>(pState->listed().size()));
	}

	// A provider that does not answer is not asked again at once, but by retry().
	pState->unreachable.insert("http://127.0.0.1:11434/v1");
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), params);
	assertTrue(service.models().empty());
	assertTrue(service.models().empty());
	assertEqual(4u, static_cast<unsigned>(pState->listed().size()));
	const ProviderStatus status = service.retry("ollama");
	assertTrue(status.probed && !status.reachable);
	assertTrue(status.detail.find("127.0.0.1:11434") != std::string::npos);
	assertEqual(5u, static_cast<unsigned>(pState->listed().size()));
	try
	{
		static_cast<void>(service.retry("anthropic"));
		fail("a provider that is not enabled cannot be retried");
	}
	catch (const Poco::NotFoundException&)
	{
	}
}


void ChatServiceTest::testLongestTimes()
{
	// The models are kept as long as modelsLifetime says, and the provider
	// gets the limits as they are.
	auto pState = std::make_shared<FakeState>();
	std::vector<std::chrono::milliseconds> timeouts;
	ChatService::Params params = fakeParams(pState);
	params.providerFactory = [create = params.providerFactory, &timeouts](const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout)
	{
		timeouts.push_back(timeout);
		return create(settings, baseUrl, model, timeout);
	};
	params.modelsLifetime = std::chrono::milliseconds::max();
	params.probeTimeout = std::chrono::milliseconds::max();
	params.timeout = 7s;
	ProviderSettings ollama = entry("ollama", true);
	ollama.timeout = std::chrono::milliseconds::max();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), params);
	const std::vector<std::string> models{"m1", "m2"};
	assertTrue(service.models() == models);
	assertTrue(service.models() == models);
	assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertTrue(timeouts == std::vector<std::chrono::milliseconds>(2, std::chrono::milliseconds::max()));
}


void ChatServiceTest::testModelsKept()
{
	// While the provider does not answer, the chat offers what it listed
	// before.
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.modelsLifetime = 0s;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), params);
	const std::vector<std::string> models{"m1", "m2"};
	assertTrue(service.models() == models);
	pState->unreachable.insert("http://127.0.0.1:11434/v1");
	assertTrue(service.models() == models);
	assertEqual(std::string("m1"), service.model());
	const ProviderStatus status = service.providerStatus()[0];
	assertTrue(status.probed && !status.reachable);
	assertEqual(models.size(), status.modelCount);

	// It is not asked again at once.
	assertTrue(service.models() == models);
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("http://127.0.0.1:11434/v1|m1"), pState->called().back());
	assertEqual(2u, static_cast<unsigned>(pState->listed().size()));

	// The next list replaces it.
	pState->unreachable.clear();
	pState->models = {"m3"};
	assertTrue(service.retry("ollama").reachable);
	assertEqual(std::string("m3"), service.model());
	// It is as old as modelsLifetime allows: the wait after a failure is over.
	pState->models = {"m4"};
	assertTrue(service.models() == pState->models);
}


void ChatServiceTest::testModelsKeptWithoutListing()
{
	// A proxy has no listing while its model server is away. The chat offers
	// what it listed before, and does not ask again at once.
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.modelsLifetime = 0s;
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	const std::vector<std::string> models{"m1", "m2"};
	assertTrue(service.models() == models);
	pState->unlisted = {"http://a:11434/v1", "http://b:11434/v1"};
	assertTrue(service.models() == models);
	const std::size_t asked = pState->listed().size();
	const ProviderStatus status = service.providerStatus()[0];
	assertTrue(status.probed && status.reachable);
	assertEqual(models.size(), status.modelCount);
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("http://a:11434/v1|m1"), pState->called().back());
	assertEqual(asked, pState->listed().size());

	// They are not the models of another server. A turn without one tells
	// why there is none.
	pState->unreachable = {"http://a:11434/v1"};
	assertTrue(service.retry("lab").reachable);
	assertTrue(service.models().empty());
	Events refused;
	service.chat(conversation, who("alice"), "c1", refused.sink());
	assertEqual(std::string("error,done"), refused.types());
	assertTrue(refused.list[0]->getValue<std::string>("content").find("did not list its models") != std::string::npos);
	assertTrue(refused.list[0]->getValue<std::string>("detail").find("no model listing") != std::string::npos);

	// The next list replaces them.
	pState->unlisted.clear();
	assertEqual(models.size(), service.retry("lab").modelCount);
	assertTrue(service.models() == models);
}


void ChatServiceTest::testNoModel()
{
	// A turn that has no model says why.
	auto pState = std::make_shared<FakeState>();
	const auto turn = [](ChatService& service)
	{
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		return events;
	};

	// The provider does not answer. The next turn, which does not ask it
	// again yet, gets the same reason.
	pState->unreachable.insert("http://127.0.0.1:11434/v1");
	ChatService down(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));
	const std::size_t asked = pState->listed().size();
	for (int i = 0; i < 2; ++i)
	{
		const Events failed = turn(down);
		assertEqual(std::string("error,done"), failed.types());
		assertTrue(failed.list[0]->getValue<std::string>("content").find("did not list its models") != std::string::npos);
		assertTrue(failed.list[0]->getValue<std::string>("detail").find("127.0.0.1:11434") != std::string::npos);
	}
	assertEqual(asked + 1, pState->listed().size());

	// The provider answers, with an empty list.
	pState->unreachable.clear();
	pState->models.clear();
	ChatService empty(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));
	const Events none = turn(empty);
	assertEqual(std::string("error,done"), none.types());
	assertTrue(none.list[0]->getValue<std::string>("content").find("lists no models") != std::string::npos);
	assertTrue(!none.list[0]->has("detail"));
}


void ChatServiceTest::testFailover()
{
	auto pState = std::make_shared<FakeState>();
	pState->unreachable.insert("http://a:11434/v1");
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));

	// The first server that answers serves the turn, and the next.
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("http://b:11434/v1|m1"), pState->called().back());
	assertTrue(pState->listed() == std::vector<std::string>({"http://a:11434/v1", "http://b:11434/v1"}));
	assertEqual(std::string("http://b:11434/v1"), service.providerStatus()[0].detail);
	Events again;
	service.chat(conversation, who("alice"), "c1", again.sink());
	assertEqual(2u, static_cast<unsigned>(pState->listed().size()));

	// A call that cannot connect makes the next turn look for a server anew.
	pState->connectFails = true;
	Events failed;
	service.chat(conversation, who("alice"), "c1", failed.sink());
	assertEqual(std::string("error,done"), failed.types());
	assertEqual(std::string("provider_unreachable"), failed.list[0]->getValue<std::string>("code"));
	assertTrue(!service.providerStatus()[0].reachable);
	pState->connectFails = false;
	Events recovered;
	service.chat(conversation, who("alice"), "c1", recovered.sink());
	assertEqual(std::string("text,done"), recovered.types());
	assertEqual(4u, static_cast<unsigned>(pState->listed().size()));

	// A call that gets no answer in time does not make the provider look
	// unreachable, and its server is kept.
	pState->noAnswer = true;
	Events late;
	service.chat(conversation, who("alice"), "c1", late.sink());
	assertEqual(std::string("error,done"), late.types());
	assertEqual(std::string("no_answer"), late.list[0]->getValue<std::string>("code"));
	assertTrue(service.providerStatus()[0].reachable);
	pState->noAnswer = false;
	Events afterLate;
	service.chat(conversation, who("alice"), "c1", afterLate.sink());
	assertEqual(std::string("text,done"), afterLate.types());
	assertEqual(4u, static_cast<unsigned>(pState->listed().size()));

	// Settings that do not change keep the server; others look for one anew.
	pState->unreachable.insert("http://b:11434/v1");
	service.configure({ollama, entry("openai", false)});
	Events kept;
	service.chat(conversation, who("alice"), "c1", kept.sink());
	assertEqual(std::string("text,done"), kept.types());
	ollama.probeTimeout = 1s;
	service.configure({ollama, entry("openai", false)});
	Events none;
	service.chat(conversation, who("alice"), "c1", none.sink());
	assertEqual(std::string("error,done"), none.types());
	assertTrue(none.list[0]->getValue<std::string>("content").find("No server") != std::string::npos);
}


void ChatServiceTest::testModelsOfAnotherServer()
{
	// The servers of a provider may have different models. A turn without a
	// selected model takes one of the server it goes to.
	auto pState = std::make_shared<FakeState>();
	pState->ownModels["http://b:11434/v1"] = {"x1"};
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), fakeParams(pState));
	Array conversation = conversationOf("hi");
	Events first;
	service.chat(conversation, who("alice"), "c1", first.sink());
	assertEqual(std::string("http://a:11434/v1|m1"), pState->called().back());
	const auto loseServer = [&service, &conversation, &pState](const std::string& baseUrl)
	{
		pState->unreachable = {baseUrl};
		pState->connectFails = true;
		Events lost;
		service.chat(conversation, who("alice"), "c1", lost.sink());
		pState->connectFails = false;
		return lost.types();
	};
	assertEqual(std::string("error,done"), loseServer("http://a:11434/v1"));
	Events moved;
	service.chat(conversation, who("alice"), "c1", moved.sink());
	assertEqual(std::string("text,done"), moved.types());
	assertEqual(std::string("http://b:11434/v1|x1"), pState->called().back());

	// When it does not list them, nobody knows one.
	assertEqual(std::string("error,done"), loseServer("http://b:11434/v1"));
	pState->unlisted = {"http://a:11434/v1"};
	const std::size_t calls = pState->called().size();
	Events unknown;
	service.chat(conversation, who("alice"), "c1", unknown.sink());
	assertEqual(std::string("error,done"), unknown.types());
	assertTrue(unknown.list[0]->getValue<std::string>("content").find("did not list its models") != std::string::npos);
	assertEqual(calls, pState->called().size());

	// Those the host has set are for all servers.
	lab.models = {"m9"};
	service.configure({lab});
	Events configured;
	service.chat(conversation, who("alice"), "c1", configured.sink());
	assertEqual(std::string("text,done"), configured.types());
	assertEqual(std::string("http://a:11434/v1|m9"), pState->called().back());
}


void ChatServiceTest::testTurnsDuringRetries()
{
	// The server changes while a turn chooses its model and its server: the
	// two belong together all the same.
	const std::string bases[] = {"http://a:11434/v1", "http://b:11434/v1"};
	auto pState = std::make_shared<FakeState>();
	pState->ownModels[bases[1]] = {"x1"};
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), fakeParams(pState));
	std::atomic<bool> isDone{false};
	std::thread manager([&bases, &pState, &service, &isDone]()
	{
		while (!isDone)
		{
			for (const std::string& baseUrl: bases)
			{
				{
					Poco::FastMutex::ScopedLock lock(pState->mutex);
					pState->unreachable = {baseUrl};
				}
				static_cast<void>(service.retry("lab"));
			}
		}
	});
	constexpr int TURNS = 5000;
	for (int i = 0; i < TURNS; ++i)
	{
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
	}
	isDone = true;
	manager.join();
	const std::vector<std::string> called = pState->called();
	assertTrue(!called.empty());
	assertTrue(std::all_of(called.begin(), called.end(), [&bases](const std::string& call) { return call == bases[0] + "|m1" || call == bases[1] + "|x1"; }));
}


void ChatServiceTest::testSettingsChangeDuringListing()
{
	// The settings change while a server without a listing is asked: the
	// caller does not get the models of the server before it.
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.modelsLifetime = 0s;
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	assertEqual(static_cast<std::size_t>(2), service.models().size());
	pState->unreachable = {"http://a:11434/v1"};
	pState->unlisted = {"http://b:11434/v1"};
	ProviderSettings changed = lab;
	changed.timeout = 7s;
	pState->onListing = [&service, &changed](const std::string& baseUrl)
	{
		if (baseUrl == "http://b:11434/v1") service.configure({changed});
	};
	assertTrue(service.models().empty());
}


void ChatServiceTest::testSettingsChangeDuringTurns()
{
	// A turn uses one state of the settings: while they change all the time,
	// no server is asked for the model of the other.
	auto pState = std::make_shared<FakeState>();
	const auto settingsAt = [](const std::string& host)
	{
		ProviderSettings lab = entry("lab", true, {"model-" + host});
		lab.baseUrl = "http://" + host + ".test/v1";
		return lab;
	};
	const ProviderSettings first = settingsAt("a");
	const ProviderSettings second = settingsAt("b");
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({first}), fakeParams(pState));
	std::atomic<bool> done(false);
	Poco::Thread changer;
	changer.startFunc([&service, &first, &second, &done]()
		{
			while (!done)
			{
				service.configure({second});
				service.configure({first});
			}
		});
	constexpr int TURNS = 3000;
	for (int i = 0; i < TURNS; ++i)
	{
		Array conversation = conversationOf("hi");
		service.chat(conversation, who("alice"), "c1", [](const Object::Ptr&) {});
	}
	done = true;
	changer.join();
	const std::vector<std::string> calls = pState->called();
	assertEqual(static_cast<std::size_t>(TURNS), calls.size());
	assertEqual(static_cast<std::ptrdiff_t>(TURNS), std::count_if(calls.begin(), calls.end(),
		[](const std::string& call) { return call == "http://a.test/v1|model-a" || call == "http://b.test/v1|model-b"; }));
}


void ChatServiceTest::testOtherProviderChanges()
{
	// While another provider changes all the time, the models and the server
	// that are known of a provider stay: no turn asks for them again.
	auto pState = std::make_shared<FakeState>();
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab, entry("openai", true, {"o1"})}), fakeParams(pState));
	assertEqual(static_cast<std::size_t>(2), service.models().size());
	std::atomic<bool> done(false);
	Poco::Thread changer;
	changer.startFunc([&service, &done]()
		{
			for (int i = 0; !done; ++i) service.setKey("openai", "key-" + std::to_string(i));
		});
	constexpr int TURNS = 3000;
	for (int i = 0; i < TURNS; ++i)
	{
		Array conversation = conversationOf("hi");
		service.chat(conversation, who("alice"), "c1", [](const Object::Ptr&) {});
	}
	done = true;
	changer.join();
	assertEqual(static_cast<std::size_t>(TURNS), pState->called().size());
	assertEqual(static_cast<std::size_t>(1), pState->listed().size());
}


void ChatServiceTest::testServerKept()
{
	// A server that was found serves the turns also while it only fails to
	// list its models, as one that is busy.
	auto pState = std::make_shared<FakeState>();
	pState->unreachable.insert("http://a:11434/v1");
	ProviderSettings ollama = entry("ollama", true);
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	assertTrue(service.retry("ollama").reachable);
	pState->late.insert("http://b:11434/v1");
	assertTrue(!service.retry("ollama").reachable);
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("http://b:11434/v1|m1"), pState->called().back());

	// One before it in the list that is back does not take its place.
	pState->unreachable.clear();
	pState->late.clear();
	assertEqual(std::string("http://b:11434/v1"), service.retry("ollama").detail);

	// Nor does one that answers and has no listing, when the server in use
	// only fails to list its models.
	pState->unlisted.insert("http://a:11434/v1");
	pState->late.insert("http://b:11434/v1");
	assertTrue(!service.retry("ollama").reachable);
	Events stayed;
	service.chat(conversation, who("alice"), "c1", stayed.sink());
	assertEqual(std::string("text,done"), stayed.types());
	assertEqual(std::string("http://b:11434/v1|m1"), pState->called().back());
	pState->unlisted.clear();
	pState->late.clear();

	// Once it cannot be reached, the next turn looks for a server anew.
	pState->unreachable = {"http://a:11434/v1", "http://b:11434/v1"};
	assertTrue(!service.retry("ollama").reachable);
	pState->unreachable = {"http://b:11434/v1"};
	Events moved;
	service.chat(conversation, who("alice"), "c1", moved.sink());
	assertEqual(std::string("text,done"), moved.types());
	assertEqual(std::string("http://a:11434/v1|m1"), pState->called().back());
}


void ChatServiceTest::testProviderWithoutListing()
{
	auto pState = std::make_shared<FakeState>();
	pState->unlisted = {"http://a:11434/v1", "http://b:11434/v1"};
	pState->unreachable.insert("http://d:11434/v1");
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://[server]:11434/v1";
	lab.servers = {"a", "b", "c"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), fakeParams(pState));

	// A server that lists its models goes before one that cannot.
	const ProviderStatus listed = service.retry("lab");
	assertTrue(listed.reachable);
	assertEqual(std::string("http://c:11434/v1"), listed.detail);
	assertEqual(2u, static_cast<unsigned>(listed.modelCount));

	// When none can, the first that answers serves the model selected.
	lab.servers = {"d", "a", "b"};
	service.configure({lab});
	assertTrue(service.models().empty());
	assertTrue(service.models().empty());
	assertEqual(6u, static_cast<unsigned>(pState->listed().size()));
	const ProviderStatus status = service.providerStatus()[0];
	assertTrue(status.probed && status.reachable);
	assertEqual(std::string("http://a:11434/v1"), status.detail);
	assertEqual(0u, static_cast<unsigned>(status.modelCount));
	Array conversation = conversationOf("hi");
	Events unselected;
	service.chat(conversation, who("alice"), "c1", unselected.sink());
	assertEqual(std::string("error,done"), unselected.types());
	service.selectModel("m9");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("http://a:11434/v1|m9"), pState->called().back());

	// A search that is cancelled does not settle for the first that answers.
	lab.servers = {"a", "c"};
	service.configure({lab});
	pState->holdListings = true;
	Turn turn(service, "alice", "c1");
	Poco::Thread thread;
	thread.start(turn);
	const bool started = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
	const int cancelled = service.cancel("alice", "c1");
	thread.join();
	assertTrue(started);
	assertEqual(1, cancelled);
	assertEqual(std::string("done"), turn.events.types());
	assertTrue(!service.providerStatus()[0].probed);
	pState->releaseListings.set();
	Events next;
	service.chat(conversation, who("alice"), "c1", next.sink());
	assertEqual(std::string("http://c:11434/v1|m9"), pState->called().back());

	// A provider that cannot be created answers nothing.
	ChatService::Params params;
	params.providerFactory = [](const ProviderSettings&, const std::string&, const std::string&, std::chrono::milliseconds) -> std::shared_ptr<LLMProvider>
	{
		throw Poco::NotImplementedException("no such provider here");
	};
	ChatService none(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	assertTrue(!none.retry("lab").reachable);
}


void ChatServiceTest::testListingRefused()
{
	// A server that refuses the question for its models counts as not
	// reachable, unless the status tells that it has no listing. Turns run
	// with it all the same when the model is named.
	for (const auto& [status, isReachable]: std::map<int, bool>({{401, false}, {403, false}, {404, true}, {405, true}, {500, false}, {501, true}}))
	{
		CannedServer server([refusal = CannedServer::makeResponse(status, "application/json", "{}")](const std::string& requestBody)
			{
				if (requestBody.empty()) return refusal;
				return CannedServer::makeResponse(200, "text/event-stream", "data: {\"choices\":[{\"delta\":{\"content\":\"ok\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n");
			});
		ProviderSettings lab = entry("lab", true);
		lab.baseUrl = server.baseUrl();
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), ChatService::Params());
		assertEqual(isReachable, service.retry("lab").reachable);
		service.selectModel("m1");
		assertEqual(std::string("text,done"), startTurn(service, "alice").get().types());
	}
}


void ChatServiceTest::testAnswerClearsFailure()
{
	auto pState = std::make_shared<FakeState>();
	const auto turn = [](ChatService& service)
	{
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		return events.types();
	};
	const auto unreachable = [](const ChatService& service)
	{
		const ProviderStatus status = service.providerStatus()[0];
		return status.probed && !status.reachable && !status.detail.empty();
	};

	// A provider with a list of models, which is not asked for one: an answer
	// in a turn ends the failure of another turn, a timeout does not.
	ChatService listed(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	pState->connectFails = true;
	assertEqual(std::string("error,done"), turn(listed));
	assertTrue(unreachable(listed));
	pState->connectFails = false;
	pState->noAnswer = true;
	assertEqual(std::string("error,done"), turn(listed));
	assertTrue(unreachable(listed));
	pState->noAnswer = false;
	assertEqual(std::string("text,done"), turn(listed));
	const ProviderStatus answered = listed.providerStatus()[0];
	assertTrue(!answered.probed && !answered.reachable);
	assertEqual(std::string(), answered.detail);

	// Without one, what the provider listed counts again.
	ChatService unlisted(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));
	assertEqual(std::string("text,done"), turn(unlisted));
	pState->connectFails = true;
	assertEqual(std::string("error,done"), turn(unlisted));
	assertTrue(unreachable(unlisted));
	pState->connectFails = false;
	assertEqual(std::string("text,done"), turn(unlisted));
	const ProviderStatus known = unlisted.providerStatus()[0];
	assertTrue(known.probed && known.reachable);
	assertEqual(2u, static_cast<unsigned>(known.modelCount));
	assertEqual(1u, static_cast<unsigned>(pState->listed().size()));

	// A provider whose listing fails while its turns are answered is not asked
	// for its models more often.
	pState->unreachable.insert("http://127.0.0.1:11434/v1");
	ChatService unlistable(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), fakeParams(pState));
	unlistable.selectModel("m1");
	assertTrue(unlistable.models().empty());
	assertTrue(unreachable(unlistable));
	assertEqual(std::string("text,done"), turn(unlistable));
	assertTrue(!unlistable.providerStatus()[0].probed);
	assertTrue(unlistable.models().empty());
	assertEqual(2u, static_cast<unsigned>(pState->listed().size()));
}


void ChatServiceTest::testErrorAnswerClearsFailure()
{
	// A provider that answers with an error can be reached.
	CannedServer server(CannedServer::makeResponse(429, "application/json", "{}"));
	ProviderSettings lab = entry("lab", true, {"m1"});
	lab.baseUrl = server.baseUrl();
	bool down = true;
	ChatService::Params params;
	params.sessionFactory = [&down](const Poco::URI& uri)
	{
		if (down) throw Poco::Net::ConnectionRefusedException(uri.getAuthority());
		return Poco::AI::createClientSession(uri);
	};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	Array conversation = conversationOf("hi");
	Events refused;
	service.chat(conversation, who("alice"), "c1", refused.sink());
	assertEqual(std::string("provider_unreachable"), refused.list[0]->getValue<std::string>("code"));
	assertTrue(service.providerStatus()[0].probed);
	down = false;
	Events limited;
	service.chat(conversation, who("alice"), "c1", limited.sink());
	assertEqual(std::string("rate_limited"), limited.list[0]->getValue<std::string>("code"));
	assertTrue(!service.providerStatus()[0].probed);

	// So can one whose answer is empty, also if it ends for a reason the
	// library does not know.
	for (const std::string reason: {"stop", "insufficient_system_resource"})
	{
		CannedServer silent("text/event-stream", "data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"" + reason + "\"}]}\n\ndata: [DONE]\n\n");
		lab.baseUrl = silent.baseUrl();
		down = true;
		ChatService quiet(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
		Events lost;
		quiet.chat(conversation, who("alice"), "c1", lost.sink());
		assertTrue(quiet.providerStatus()[0].probed);
		down = false;
		Events empty;
		quiet.chat(conversation, who("alice"), "c1", empty.sink());
		assertEqual(std::string("done"), empty.types());
		assertTrue(!quiet.providerStatus()[0].probed);
	}
}


void ChatServiceTest::testThrowingHooks()
{
	// A hook of the host may throw what it likes: a turn then ends with an
	// error and a done event, and the search for a server goes on.
	struct Fault
	{
		std::function<void ()> raise;
		std::string text;
	};
	const Fault faults[] = {
		{[]() { throw Poco::IllegalStateException("no license"); }, "no license"},
		{[]() { throw std::runtime_error("no tunnel"); }, "no tunnel"},
		{[]() { throw 42; }, "unknown exception"}
	};
	CannedServer server("application/json", "{\"data\":[{\"id\":\"llama3\"}]}");
	ProviderSettings fixed = entry("ollama", true, {"m1"});
	fixed.baseUrl = "http://a:1/v1";
	ProviderSettings unlisted = fixed;
	unlisted.models.clear();
	ProviderSettings placeholder = entry("ollama", true);
	placeholder.baseUrl = "http://[server]/v1";
	placeholder.servers = {"a:1", Poco::URI(server.baseUrl()).getAuthority()};
	for (const Fault& fault: faults)
	{
		auto pState = std::make_shared<FakeState>();
		ChatService::Params params = fakeParams(pState);
		const ChatService::ProviderFactory create = params.providerFactory;
		params.providerFactory = [&fault, create](const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout)
		{
			if (Poco::URI(baseUrl).getHost() == "a") fault.raise();
			return create(settings, baseUrl, model, timeout);
		};
		for (const ProviderSettings& ollama: {fixed, unlisted})
		{
			ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), params);
			Array conversation = conversationOf("hi");
			Events events;
			service.chat(conversation, who("alice"), "c1", events.sink());
			assertEqual(std::string("error,done"), events.types());
			assertEqual(std::string("provider_unreachable"), events.list[0]->getValue<std::string>("code"));
			assertEqual(std::string("failure"), events.last()->getValue<std::string>("stopReason"));
		}
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({unlisted}), params);
		const ProviderStatus status = service.retry("ollama");
		assertTrue(!status.reachable);
		assertTrue(status.detail.find(fault.text) != std::string::npos);

		// The sessions of the provider classes come from the host too.
		ChatService::Params withSessions;
		withSessions.sessionFactory = [&fault](const Poco::URI& uri)
		{
			if (uri.getHost() == "a") fault.raise();
			return Poco::AI::createClientSession(uri);
		};
		ChatService searching(std::make_shared<ToolRegistry>(), settingsOf({placeholder}), withSessions);
		assertTrue(searching.models() == std::vector<std::string>({"llama3"}));
		assertEqual(server.baseUrl(), searching.providerStatus()[0].detail);

		// A sink that throws at the error of a turn still gets the end of it.
		ChatService idle(std::make_shared<ToolRegistry>(), ChatSettings(), params);
		Array conversation = conversationOf("hi");
		Events events;
		bool thrown = false;
		try
		{
			idle.chat(conversation, who("alice"), "c1", [&events, &fault](const Object::Ptr& pEvent)
				{
					events.list.push_back(pEvent);
					if (pEvent->getValue<std::string>("type") == "error") fault.raise();
				});
		}
		catch (...)
		{
			thrown = true;
		}
		assertTrue(thrown);
		assertEqual(std::string("error,done"), events.types());
	}
}


void ChatServiceTest::testFailureDetail()
{
	// An error event tells in a sentence of the service what failed; what the
	// provider said, which may name its servers, is the detail.
	const std::string quoted = "upstream http://10.20.30.40:8000 refused";
	constexpr FailureCode CODES[] = {
		FailureCode::NONE,
		FailureCode::UNAUTHENTICATED,
		FailureCode::RATE_LIMITED,
		FailureCode::QUOTA_EXCEEDED,
		FailureCode::OVERLOADED,
		FailureCode::SERVER_ERROR,
		FailureCode::REQUEST_REJECTED,
		FailureCode::MALFORMED_TOOL_INPUT,
		FailureCode::STREAM_INTERRUPTED,
		FailureCode::STREAM_ERROR,
		FailureCode::PROVIDER_FAILED,
		FailureCode::NO_ANSWER
	};
	AgentEvent failure;
	failure.type = AgentEvent::Type::FAILURE;
	std::set<std::string> sentences;
	for (const FailureCode code: CODES)
	{
		failure.code = code;
		failure.content = quoted;
		const Object::Ptr pEvent = ChatService::toJSON(failure);
		const std::string content = pEvent->getValue<std::string>("content");
		assertTrue(content.find(quoted) == std::string::npos);
		assertEqual(quoted, pEvent->getValue<std::string>("detail"));
		assertEqual(ChatService::failureName(code), pEvent->optValue<std::string>("code", ""));
		sentences.insert(content);
		failure.content.clear();
		assertTrue(!ChatService::toJSON(failure)->has("detail"));
	}
	assertEqual(std::size(CODES), sentences.size());
	assertTrue(!sentences.contains(""));

	// The agent loop itself says that a turn reached the round limit.
	failure.code = FailureCode::ROUND_LIMIT;
	failure.content = "too many rounds";
	const Object::Ptr pLimit = ChatService::toJSON(failure);
	assertEqual(failure.content, pLimit->getValue<std::string>("content"));
	assertTrue(!pLimit->has("detail"));

	// A turn that cannot start: no server answers, and the provider cannot be
	// created.
	auto pState = std::make_shared<FakeState>();
	pState->unreachable = {"http://a:11434/v1", "http://b:11434/v1"};
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ChatService::Params broken;
	broken.providerFactory = [](const ProviderSettings&, const std::string&, const std::string&, std::chrono::milliseconds) -> std::shared_ptr<LLMProvider>
	{
		throw Poco::OpenFileException("/etc/chat/license");
	};
	struct Case
	{
		ProviderSettings settings;
		ChatService::Params params;
		std::string quoted;
	};
	const Case cases[] = {
		{ollama, fakeParams(pState), "http://b:11434/v1"},
		{entry("ollama", true, {"m1"}), broken, "/etc/chat/license"}
	};
	for (const Case& c: cases)
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({c.settings}), c.params);
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		assertEqual(std::string("error,done"), events.types());
		assertTrue(events.list[0]->getValue<std::string>("content").find("provider ollama") != std::string::npos);
		assertTrue(events.list[0]->getValue<std::string>("content").find(c.quoted) == std::string::npos);
		assertTrue(events.list[0]->getValue<std::string>("detail").find(c.quoted) != std::string::npos);
	}
}


void ChatServiceTest::testTraceOnlyInLog()
{
	// In a build with stack traces an exception has one in its text. The log
	// keeps it; the events of a turn and the status of a provider go without.
	AgentEvent failure;
	failure.type = AgentEvent::Type::FAILURE;
	failure.code = FailureCode::NO_ANSWER;
	failure.content = "LLM error: Timeout: no answer" + TRACE;
	assertEqual(std::string("LLM error: Timeout: no answer"), ChatService::toJSON(failure)->getValue<std::string>("detail"));
	failure.content = TRACE;
	assertTrue(!ChatService::toJSON(failure)->has("detail"));

	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.loggerName = "ChatServiceTest.TraceOnlyInLog";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	const auto failedTurn = [&params](const ProviderSettings& settings)
		// The detail of the error of a turn, and that of the provider then.
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({settings}), params);
		const Events events = startTurn(service, "alice").get();
		return std::make_pair(events.list[0]->optValue<std::string>("detail", ""), service.providerStatus()[0].detail);
	};
	const ProviderSettings fixed = entry("ollama", true, {"m1"});
	ProviderSettings servers = entry("ollama", true);
	servers.baseUrl = "http://[server]:11434/v1";
	servers.servers = {"a", "b"};

	// No server answers.
	pState->onListing = [](const std::string& baseUrl) { throw Poco::Net::ConnectionRefusedException(Poco::URI(baseUrl).getHost() + TRACE); };
	const auto [unreachable, unreachableStatus] = failedTurn(servers);
	const std::size_t unreachableTraces = countTraces(pCollector->texts());
	// The server does not tell its models.
	pState->onListing = [](const std::string&) { throw Poco::NotImplementedException("no listing" + TRACE); };
	const auto [unlisted, unlistedStatus] = failedTurn(entry("ollama", true));
	const std::size_t unlistedTraces = countTraces(pCollector->texts());
	// The call of the model fails.
	pState->connectFails = true;
	pState->connectFailure += TRACE;
	const auto [failed, failedStatus] = failedTurn(fixed);
	const std::size_t failedTraces = countTraces(pCollector->texts());
	// The provider cannot be created.
	params.providerFactory = [](const ProviderSettings&, const std::string&, const std::string&, std::chrono::milliseconds) -> std::shared_ptr<LLMProvider>
	{
		throw Poco::OpenFileException("/etc/chat/license" + TRACE);
	};
	const auto [unusable, unusableStatus] = failedTurn(fixed);
	const std::size_t unusableTraces = countTraces(pCollector->texts());
	logger.setChannel(pChannel);

	assertEqual(std::string("http://a:11434/v1: Connection refused: a; http://b:11434/v1: Connection refused: b"), unreachable);
	assertEqual(unreachable, unreachableStatus);
	assertEqual(static_cast<std::size_t>(2), unreachableTraces);
	assertEqual(std::string("Not implemented: no listing"), unlisted);
	assertEqual(std::string(), unlistedStatus);
	assertEqual(static_cast<std::size_t>(3), unlistedTraces);
	assertEqual(std::string("connection refused"), failed);
	assertEqual(failed, failedStatus);
	assertEqual(static_cast<std::size_t>(4), failedTraces);
	assertEqual(std::string("Cannot open file: /etc/chat/license"), unusable);
	assertEqual(std::string(), unusableStatus);
	assertEqual(static_cast<std::size_t>(5), unusableTraces);
}


void ChatServiceTest::testCancel()
{
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));

	Turn turn(service, "alice", "c1");
	Poco::Thread thread;
	thread.start(turn);
	assertTrue(pState->started.tryWait(MAX_WAIT_MILLISECONDS));
	// Only the user's turn in that chat.
	assertEqual(0, service.cancel("bob", "c1"));
	assertEqual(0, service.cancel("alice", "c2"));
	assertEqual(1, service.cancel("alice", "c1"));
	thread.join();
	assertEqual(1, pState->cancelled.load());
	assertEqual(std::string("cancelled"), turn.events.last()->getValue<std::string>("stopReason"));

	// cancelAll() cancels everybody's.
	pState->started.reset();
	Turn first(service, "alice", "c1");
	Turn second(service, "bob", "c9");
	Poco::Thread firstThread;
	Poco::Thread secondThread;
	firstThread.start(first);
	secondThread.start(second);
	assertTrue(waitFor([&pState]() { return pState->called().size() == 3; }));
	service.cancelAll();
	firstThread.join();
	secondThread.join();
	assertEqual(3, pState->cancelled.load());
	// A user's turns without a chat id.
	assertEqual(0, service.cancel("alice"));
}


void ChatServiceTest::testCancelOwnTurn()
{
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));

	// Two turns of users who are not signed in, in chats of the same id: the
	// empty principal, everybody's who is not signed in, cancels neither, and
	// the cancellation a turn was started with stops that turn alone.
	auto pMine = std::make_shared<Cancellation>();
	Turn mine(service, "", "c1", pMine);
	Turn other(service, "", "c1");
	Poco::Thread mineThread;
	Poco::Thread otherThread;
	mineThread.start(mine);
	otherThread.start(other);
	assertTrue(waitFor([&pState]() { return pState->called().size() == 2; }));
	assertEqual(0, service.cancel("", "c1"));
	assertEqual(0, service.cancel(""));
	pMine->cancel();
	mineThread.join();
	assertEqual(std::string("cancelled"), mine.events.last()->getValue<std::string>("stopReason"));
	assertEqual(1, pState->cancelled.load());
	assertTrue(otherThread.isRunning());
	service.cancelAll();
	otherThread.join();
	assertEqual(2, pState->cancelled.load());
}


void ChatServiceTest::testSharedCancellation()
{
	// Two turns that a host started with one cancellation: when one has ended,
	// cancel() still finds the other.
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	auto pShared = std::make_shared<Cancellation>();
	Turn longTurn(service, "alice", "c1", pShared);
	Poco::Thread thread;
	thread.start(longTurn);
	const bool started = pState->started.tryWait(MAX_WAIT_MILLISECONDS);
	{
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		pState->block = false;
	}
	Turn shortTurn(service, "alice", "c2", pShared);
	shortTurn.run();
	const int cancelled = service.cancel("alice", "c1");
	// The long turn ends in any case.
	pShared->cancel();
	thread.join();
	assertTrue(started);
	assertEqual(std::string("end_turn"), shortTurn.events.last()->getValue<std::string>("stopReason"));
	assertEqual(1, cancelled);
	assertEqual(std::string("cancelled"), longTurn.events.last()->getValue<std::string>("stopReason"));
	assertEqual(0, service.cancel("alice"));
}


void ChatServiceTest::testCancelSearch()
{
	// A turn that is cancelled while it looks for a model, or for the server
	// of its provider, ends as cancelled, and says nothing of the provider.
	ProviderSettings unlisted = entry("ollama", true);
	ProviderSettings listed = entry("ollama", true, {"m1"});
	listed.baseUrl = "http://[server]:11434/v1";
	listed.servers = {"a", "b"};
	for (const ProviderSettings& ollama: {unlisted, listed})
	{
		auto pState = std::make_shared<FakeState>();
		pState->holdListings = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		Turn turn(service, "alice", "c1");
		Poco::Thread thread;
		thread.start(turn);
		const bool started = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		const int cancelled = service.cancel("alice", "c1");
		thread.join();
		assertTrue(started);
		assertEqual(1, cancelled);
		assertEqual(std::string("done"), turn.events.types());
		assertEqual(std::string("cancelled"), turn.events.last()->getValue<std::string>("stopReason"));
		assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
		assertTrue(!service.providerStatus()[0].probed);

		// The next turn, here of another user, looks anew at once.
		pState->releaseListings.set();
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("bob"), "c2", events.sink());
		assertEqual(std::string("text,done"), events.types());
	}
}


void ChatServiceTest::testCancelListing()
{
	// The cancel of a turn ends the question of every provider class for its
	// models, here to a server that does not answer.
	for (const std::string kind: {"anthropic", "openai-compatible", "openai-responses"})
	{
		CannedServer::Response silent;
		silent.waitBeforeHeaders = true;
		CannedServer server(silent);
		ProviderSettings slow = entry("slow", true);
		slow.kind = kind;
		slow.baseUrl = server.baseUrl();
		slow.probeTimeout = 20s;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({slow}), ChatService::Params());
		Turn turn(service, "alice", "c1");
		Poco::Thread thread;
		thread.start(turn);
		const bool asked = server.waitForRequest(MAX_WAIT_MILLISECONDS);
		const Poco::Clock start;
		const int cancelled = service.cancel("alice", "c1");
		thread.join();
		assertTrue(std::chrono::microseconds(start.elapsed()) < MAX_DELAY);
		assertTrue(asked);
		assertEqual(1, cancelled);
		assertEqual(std::string("done"), turn.events.types());
		assertEqual(std::string("cancelled"), turn.events.last()->getValue<std::string>("stopReason"));
		assertTrue(!service.providerStatus()[0].probed);
	}
}


void ChatServiceTest::testSelect()
{
	auto pState = std::make_shared<FakeState>();
	std::vector<ChatSettings> stored;
	ChatService::Params params = fakeParams(pState);
	params.store = [&stored](const ChatSettings& settings) { stored.push_back(settings); };
	ProviderSettings lab = entry("lab", true, {"x1", "x2"});
	lab.baseUrl = "http://lab.example/v1";
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true), lab}), params);
	assertTrue(service.providers() == std::vector<std::string>({"ollama", "lab"}));

	try
	{
		service.selectProvider("openai");
		fail("a provider that is not enabled cannot be selected");
	}
	catch (const Poco::NotFoundException&)
	{
	}
	service.selectModel("m2");
	assertEqual(std::string("m2"), service.model());
	service.selectProvider("lab");
	assertEqual(std::string("lab"), service.provider());
	// A provider comes with its first model.
	assertEqual(std::string("x1"), service.model());
	// A provider with a list of models offers no other.
	try
	{
		service.selectModel("x3");
		fail("a model the provider does not list cannot be selected");
	}
	catch (const Poco::NotFoundException&)
	{
	}
	assertEqual(std::string("x1"), service.model());
	try
	{
		service.selectModel("");
		fail("a model needs a name");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	assertEqual(2u, static_cast<unsigned>(stored.size()));
	assertEqual(std::string("lab"), stored.back().provider);

	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("http://lab.example/v1|x1"), pState->called().back());
}


void ChatServiceTest::testModelWithoutProvider()
{
	auto pState = std::make_shared<FakeState>();
	std::vector<ChatSettings> stored;
	ChatService::Params params = fakeParams(pState);
	params.store = [&stored](const ChatSettings& settings) { stored.push_back(settings); };

	// A model that comes without a provider is meant for the first enabled
	// one, unless that has a list without it.
	ChatSettings settings = settingsOf({entry("openai", false), entry("ollama", true)});
	settings.model = "m2";
	ChatService service(std::make_shared<ToolRegistry>(), settings, params);
	assertEqual(std::string("ollama"), service.provider());
	assertEqual(std::string("m2"), service.model());
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("http://127.0.0.1:11434/v1|m2"), pState->called().back());
	settings.providers[1].models = {"m1", "m2"};
	assertEqual(std::string("m2"), ChatService(std::make_shared<ToolRegistry>(), settings, params).model());
	settings.providers[1].models = {"m3"};
	assertEqual(std::string("m3"), ChatService(std::make_shared<ToolRegistry>(), settings, params).model());

	// The model of a provider that is not enabled is not.
	settings.provider = "openai";
	settings.providers[1].models.clear();
	assertEqual(std::string(), ChatService(std::make_shared<ToolRegistry>(), settings, params).model());

	// A model selected while no provider is enabled waits for the first one.
	ChatService idle(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", false)}), params);
	idle.selectModel("m2");
	assertEqual(std::string("m2"), stored.back().model);
	idle.configure({entry("ollama", true)});
	assertEqual(std::string("ollama"), idle.provider());
	assertEqual(std::string("m2"), idle.model());
}


void ChatServiceTest::testConfigure()
{
	auto pState = std::make_shared<FakeState>();
	std::vector<ChatSettings> stored;
	ChatService::Params params = fakeParams(pState);
	params.store = [&stored](const ChatSettings& settings) { stored.push_back(settings); };
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), params);

	// Every kind is listed, those not configured disabled.
	ChatSettings settings = service.settings();
	assertEqual(4u, static_cast<unsigned>(settings.providers.size()));
	assertEqual(std::string("ollama"), settings.providers[0].name);
	for (std::size_t i = 1; i < settings.providers.size(); ++i) assertTrue(!settings.providers[i].enabled);

	const auto refused = [&service](const std::vector<ProviderSettings>& providers)
	{
		try
		{
			service.configure(providers);
			return false;
		}
		catch (const Poco::InvalidArgumentException&)
		{
			return true;
		}
	};
	assertTrue(refused({entry("ollama", true), entry("ollama", false)}));
	assertTrue(refused({entry("lab", true)}));
	assertTrue(refused({entry("ollama", false)}));
	ProviderSettings negative = entry("ollama", true);
	negative.timeout = -1s;
	assertTrue(refused({negative}));
	assertTrue(stored.empty());

	// A key is kept when an entry comes without one.
	service.setKey("anthropic", "k1");
	assertTrue(service.hasKey("anthropic"));
	ProviderSettings anthropic = entry("anthropic", true, {"claude"});
	service.configure({anthropic, entry("ollama", false)});
	assertEqual(std::string("k1"), stored.back().providers[0].apiKey);
	// The provider in use is no longer enabled: the first that is.
	assertEqual(std::string("anthropic"), service.provider());
	assertEqual(std::string("claude"), service.model());
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("k1"), pState->keys.back());

	// A model no longer in the list of its provider gives way to the first.
	anthropic.models = {"claude", "old"};
	service.configure({anthropic});
	service.selectModel("old");
	assertEqual(std::string("old"), service.model());
	anthropic.models = {"new"};
	service.configure({anthropic});
	assertEqual(std::string("new"), service.model());

	service.setKey("anthropic", "");
	assertEqual(std::string(), service.settings().providers[0].apiKey);
	try
	{
		service.setKey("lab", "k");
		fail("a provider that is not configured has no key");
	}
	catch (const Poco::NotFoundException&)
	{
	}
}


void ChatServiceTest::testKeyStaysAtItsAddress()
{
	auto pState = std::make_shared<FakeState>();
	const auto lastKey = [&pState]()
	{
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		return pState->keys.empty() ? std::string("(no provider created)") : pState->keys.back();
	};
	const auto turn = [](ChatService& service)
	{
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
	};
	const std::string variable = ProviderSettings::keyVariable("anthropic");
	EnvironmentGuard noKey(variable, "");
	const ProviderSettings anthropic = entry("anthropic", true, {"claude"});
	ProviderSettings moved = anthropic;
	moved.baseUrl = "http://elsewhere.test";
	ProviderSettings withServers = anthropic;
	withServers.servers = {"backup"};

	// A key of the settings stays at the address it was given for, also when
	// the provider comes back.
	ProviderSettings keyed = anthropic;
	keyed.apiKey = "k1";
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({keyed}), fakeParams(pState));
	turn(service);
	assertEqual(std::string("k1"), lastKey());
	service.configure({moved});
	assertTrue(!service.hasKey("anthropic"));
	assertEqual(std::string(), service.settings().providers[0].apiKey);
	turn(service);
	assertEqual(std::string(), lastKey());
	service.configure({anthropic});
	assertTrue(!service.hasKey("anthropic"));
	// Other servers are another address too; the same address keeps the key.
	service.setKey("anthropic", "k2");
	service.configure({withServers});
	assertTrue(!service.hasKey("anthropic"));
	service.setKey("anthropic", "k3");
	service.configure({withServers});
	assertTrue(service.hasKey("anthropic"));

	// The key of the environment goes only to the default base URL of its
	// kind.
	Poco::Environment::set(variable, "env-key");
	ChatService fromEnvironment(std::make_shared<ToolRegistry>(), settingsOf({anthropic}), fakeParams(pState));
	assertTrue(fromEnvironment.hasKey("anthropic"));
	turn(fromEnvironment);
	assertEqual(std::string("env-key"), lastKey());
	fromEnvironment.configure({moved});
	assertTrue(!fromEnvironment.hasKey("anthropic"));
	turn(fromEnvironment);
	assertEqual(std::string(), lastKey());
	fromEnvironment.configure({anthropic});
	assertTrue(fromEnvironment.hasKey("anthropic"));
	turn(fromEnvironment);
	assertEqual(std::string("env-key"), lastKey());
}


void ChatServiceTest::testEnvironmentKey()
{
	EnvironmentGuard environment(ProviderSettings::keyVariable("openai"), "env-key");
	auto pState = std::make_shared<FakeState>();
	std::vector<ChatSettings> stored;
	ChatService::Params params = fakeParams(pState);
	params.store = [&stored](const ChatSettings& settings) { stored.push_back(settings); };
	const auto keyOfTurn = [&pState](ChatService& service)
	{
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		return pState->keys.back();
	};

	// A provider with only a name and a kind is at the default base URL.
	ProviderSettings plain = entry("plain", true, {"gpt"});
	plain.kind = "openai";
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({plain}), params);
	assertTrue(service.hasKey("plain"));
	assertEqual(std::string("env-key"), keyOfTurn(service));

	// A provider an administrator adds at another base URL gets no key, also
	// not from a service created with the settings that were stored.
	ProviderSettings foreign = plain;
	foreign.name = "foreign";
	foreign.baseUrl = "http://elsewhere.test/v1";
	service.configure({foreign});
	assertTrue(!service.hasKey("foreign"));
	assertEqual(std::string(), keyOfTurn(service));
	ChatService restarted(std::make_shared<ToolRegistry>(), stored.back(), params);
	assertEqual(std::string("foreign"), restarted.provider());
	assertTrue(!restarted.hasKey("foreign"));
	assertEqual(std::string(), keyOfTurn(restarted));

	// Neither does a provider that takes another kind where it is.
	ProviderSettings lab = foreign;
	lab.name = "lab";
	lab.kind = "openai-compatible";
	ChatService switched(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	lab.kind = "openai";
	switched.configure({lab});
	assertTrue(!switched.hasKey("lab"));
	assertEqual(std::string(), keyOfTurn(switched));
}


void ChatServiceTest::testKeyUrls()
{
	EnvironmentGuard openaiKey(ProviderSettings::keyVariable("openai"), "k1");
	EnvironmentGuard anthropicKey(ProviderSettings::keyVariable("anthropic"), "k2");
	auto pState = std::make_shared<FakeState>();

	// The key of a kind goes to the base URL the host names for it, and then
	// not to the default one; other kinds keep theirs.
	ProviderSettings gateway = entry("gateway", true, {"gpt"});
	gateway.kind = "openai";
	gateway.baseUrl = "https://gateway.test/openai";
	ChatService::Params params = fakeParams(pState);
	params.keyUrls["openai"] = gateway.baseUrl;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({gateway}), params);
	assertTrue(service.hasKey("gateway"));
	assertTrue(!service.hasKey("openai"));
	// The kind for the other API of OpenAI has the same key.
	assertTrue(!service.hasKey("openai-responses"));
	assertTrue(service.hasKey("anthropic"));
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	assertEqual(std::string("text,done"), events.types());
	assertEqual(std::string("k1"), pState->keys.back());
	gateway.kind = "openai-responses";
	service.configure({gateway});
	assertTrue(service.hasKey("gateway"));

	// Kinds without a key variable, and a base URL whose servers come from
	// the settings.
	const std::vector<std::pair<std::string, std::string>> refused = {
		{"ollama", "http://127.0.0.1:11434/v1"},
		{"openai-compatible", "http://lab.test/v1"},
		{"openai", "https://[server]/v1"}
	};
	for (const auto& [kind, url]: refused)
	{
		ChatService::Params invalid = fakeParams(pState);
		invalid.keyUrls[kind] = url;
		try
		{
			ChatService none(std::make_shared<ToolRegistry>(), ChatSettings(), invalid);
			fail("the key of the environment cannot go to " + url);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
}


void ChatServiceTest::testRequestMembers()
{
	// Every chat request of a provider carries the members of its settings,
	// whichever API it speaks, and its limit.
	CannedServer server(CannedServer::makeResponse(500, "application/json", "{}"));
	ProviderSettings lab = entry("lab", true, {"m1"});
	lab.baseUrl = server.baseUrl();
	lab.requestMembers = parse("{\"thinking\":{\"type\":\"disabled\"}}");
	lab.maxTokens = 500;
	struct Api
	{
		std::string kind;
		std::string path;
		std::string limit;
	};
	const Api apis[] = {
		{"openai-compatible", "/v1/chat/completions", "max_tokens"},
		{"openai", "/v1/chat/completions", "max_completion_tokens"},
		{"openai-responses", "/v1/responses", "max_output_tokens"},
		{"anthropic", "/v1/messages", "max_tokens"}
	};
	for (const Api& api: apis)
	{
		lab.kind = api.kind;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), ChatService::Params());
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		const Object::Ptr pBody = parse(server.request());
		assertEqual(std::string("m1"), pBody->getValue<std::string>("model"));
		assertEqual(std::string("disabled"), pBody->getObject("thinking")->getValue<std::string>("type"));
		assertEqual(api.path, server.path());
		assertEqual(500, pBody->getValue<int>(api.limit));
	}
}


void ChatServiceTest::testRequestMembersRefused()
{
	// A member that the provider class of the kind builds itself is refused,
	// with the name of the provider, before anything is stored.
	auto pState = std::make_shared<FakeState>();
	int stored = 0;
	ChatService::Params params = fakeParams(pState);
	params.store = [&stored](const ChatSettings&) { ++stored; };
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), params);
	const auto lab = [](const std::string& kind, const std::string& member)
	{
		ProviderSettings settings = entry("lab", true, {"m2"});
		settings.kind = kind;
		settings.baseUrl = "http://lab.test/v1";
		settings.requestMembers = new Object;
		settings.requestMembers->set(member, 1);
		return settings;
	};
	const auto refusal = [&service](const ProviderSettings& settings)
	{
		std::string reason;
		try
		{
			service.configure({settings});
		}
		catch (const Poco::InvalidArgumentException& exc)
		{
			reason = exc.message();
		}
		return reason;
	};
	assertTrue(isRefusal(refusal(lab("openai-compatible", "model")), "model", "lab"));
	assertTrue(isRefusal(refusal(lab("anthropic", "tools")), "tools", "lab"));
	// Each API has members of its own.
	assertTrue(isRefusal(refusal(lab("ollama", "stream_options")), "stream_options", "lab"));
	assertTrue(isRefusal(refusal(lab("anthropic", "system")), "system", "lab"));
	assertTrue(isRefusal(refusal(lab("openai-responses", "input")), "input", "lab"));
	assertEqual(0, stored);
	assertEqual(std::string("ollama"), service.provider());
	assertEqual(std::string(), refusal(lab("openai", "system")));
	assertEqual(std::string(), refusal(lab("anthropic", "stream_options")));
	assertEqual(2, stored);

	// Nor can a service start with it.
	try
	{
		const ChatService other(std::make_shared<ToolRegistry>(), settingsOf({lab("openai", "model")}), params);
		fail("settings with a member of the provider must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void ChatServiceTest::testRequestMembersChange()
{
	// The service has objects of its own: a host that goes on with those it
	// gave or got, also in its hooks, changes nothing until it configures them.
	const auto setSeed = [](const ProviderSettings& settings, int seed)
	{
		settings.requestMembers->getObject("options")->set("seed", seed);
	};
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	const ChatService::ProviderFactory create = params.providerFactory;
	params.providerFactory = [create, setSeed](const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout)
	{
		setSeed(settings, 5);
		return create(settings, baseUrl, model, timeout);
	};
	params.store = [setSeed](const ChatSettings& settings) { setSeed(settings.providers[0], 6); };
	ProviderSettings ollama = entry("ollama", true);
	ollama.requestMembers = parse("{\"options\":{\"seed\":1}}");
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), params);
	const auto seed = [&service]()
	{
		return service.settings().providers[0].requestMembers->getObject("options")->getValue<int>("seed");
	};
	setSeed(ollama, 2);
	assertEqual(1, seed());
	assertTrue(service.retry("ollama").reachable);
	assertEqual(1, seed());
	const ChatSettings settings = service.settings();
	setSeed(settings.providers[0], 3);
	assertEqual(1, seed());

	// What is known of the provider holds as long as the members do.
	service.configure(service.settings().providers);
	assertEqual(1, seed());
	assertTrue(service.providerStatus()[0].probed);
	service.configure(settings.providers);
	assertEqual(3, seed());
	assertTrue(!service.providerStatus()[0].probed);
	setSeed(settings.providers[0], 4);
	assertEqual(3, seed());
}


void ChatServiceTest::testStoreRefuses()
{
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.store = [](const ChatSettings&) { throw Poco::WriteFileException("read-only"); };
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), params);
	try
	{
		service.selectModel("m2");
		fail("a change the store refuses must not take effect");
	}
	catch (const Poco::WriteFileException&)
	{
	}
	assertEqual(std::string("m1"), service.model());
}


void ChatServiceTest::testSettingsJSON()
{
	ChatSettings settings;
	settings.provider = "ollama";
	settings.model = "m2";
	ProviderSettings ollama = entry("ollama", true, {"m1", "m2"});
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ollama.maxTokens = 2048;
	ollama.timeout = 30s;
	ollama.probeTimeout = 3s;
	ollama.tools = false;
	ollama.requestMembers = parse("{\"options\":{\"seed\":1}}");
	ollama.apiKey = "secret";
	settings.providers.push_back(ollama);

	const ChatSettings read = ChatSettings::fromJSON(parse([&settings]()
		{
			std::ostringstream text;
			settings.toJSON()->stringify(text);
			return text.str();
		}()));
	assertEqual(std::string("m2"), read.model);
	assertEqual(1u, static_cast<unsigned>(read.providers.size()));
	const ProviderSettings& back = read.providers[0];
	assertTrue(back.enabled && back.servers == ollama.servers && back.models == ollama.models);
	assertEqual(2048, back.maxTokens);
	assertTrue(back.timeout == 30s);
	assertTrue(back.probeTimeout == 3s);
	// The limits go in whole seconds.
	assertEqual(30, settings.toJSON()->getArray("providers")->getObject(0)->getValue<int>("timeout"));
	ollama.timeout = 1999ms;
	assertEqual(1, ollama.toJSON()->getValue<int>("timeout"));
	// One beyond the longest that can be read goes as that.
	ollama.timeout = std::chrono::milliseconds::max();
	ollama.probeTimeout = std::chrono::milliseconds::max();
	const Object::Ptr pLongest = ollama.toJSON();
	assertEqual(std::numeric_limits<int>::max(), pLongest->getValue<int>("timeout"));
	assertEqual(std::numeric_limits<int>::max(), pLongest->getValue<int>("probeTimeout"));
	assertTrue(ProviderSettings::fromJSON(pLongest).timeout == std::chrono::seconds(std::numeric_limits<int>::max()));
	assertTrue(!back.tools);
	assertEqual(1, back.requestMembers->getObject("options")->getValue<int>("seed"));
	assertEqual(std::string("secret"), back.apiKey);
	// Without request members there is none in the JSON.
	assertTrue(!entry("ollama", true).toJSON()->has("requestMembers"));
	assertTrue(ProviderSettings::fromJSON(parse("{\"name\":\"x\",\"requestMembers\":null}")).requestMembers == nullptr);
	assertTrue(ChatSettings::fromJSON(parse("{\"providers\":[{\"name\":\"x\"}]}")).providers[0].tools);
	assertTrue(ChatSettings::fromJSON(parse("{}")).providers.empty());
	// What is not known is ignored.
	assertEqual(std::string("x"), ChatSettings::fromJSON(parse("{\"theme\":1,\"providers\":[{\"name\":\"x\",\"hasApiKey\":true}]}")).providers[0].name);
	// A list may also be one string of comma-separated items.
	assertTrue(ChatSettings::fromJSON(parse("{\"providers\":[{\"name\":\"x\",\"models\":\"a, b\"}]}")).providers[0].models == std::vector<std::string>({"a", "b"}));
	// Arrays and objects that a host puts in by value read like the others.
	Object provider = *parse("{\"name\":\"x\"}");
	provider.set("servers", *parse("{\"servers\":[\"a\"]}")->getArray("servers"));
	provider.set("requestMembers", *parse("{\"seed\":1}"));
	Poco::JSON::Array providers;
	providers.add(provider);
	Object::Ptr pByValue = new Object;
	pByValue->set("providers", providers);
	const ProviderSettings byValue = ChatSettings::fromJSON(pByValue).providers.at(0);
	assertTrue(byValue.servers == std::vector<std::string>({"a"}));
	assertEqual(1, byValue.requestMembers->getValue<int>("seed"));

	const std::string invalid[] = {"{\"providers\":\"x\"}", "{\"providers\":[{\"enabled\":\"yes\"}]}", "{\"providers\":[{\"models\":[1]}]}", "{\"model\":3}", "{\"providers\":[{\"tools\":1}]}", "{\"providers\":[{\"maxTokens\":9999999999}]}", "{\"providers\":[{\"maxTokens\":1.5}]}", "{\"providers\":[{\"requestMembers\":\"x\"}]}", "{\"providers\":[{\"requestMembers\":[]}]}"};
	for (const std::string& json: invalid)
	{
		try
		{
			static_cast<void>(ChatSettings::fromJSON(parse(json)));
			fail("settings of the wrong types must be refused");
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
}


void ChatServiceTest::testProviderDetail()
{
	auto pState = std::make_shared<FakeState>();
	pState->unreachable.insert("http://user:secret@a:11434/v1");
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ollama.baseUrl = "http://user:secret@[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ChatService::Params params = fakeParams(pState);
	params.loggerName = "ChatServiceTest.ProviderDetail";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), params);

	// The URL of the server that answered, and of the one that did not, go
	// into the status and the log without user name and password.
	const ProviderStatus status = service.retry("ollama");
	const std::vector<std::string> texts = pCollector->texts();
	logger.setChannel(pChannel);
	assertTrue(status.reachable);
	assertEqual(std::string("http://b:11434/v1"), status.detail);
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("http://a:11434/v1") != std::string::npos);
	assertTrue(texts[0].find("secret") == std::string::npos);

	// Through the endpoint only a caller who can manage the chat reads the
	// detail; others get a fixed reason for a provider that does not answer.
	Host host(service);
	Object::Ptr pEntry = host.send("GET", "health").json()->getArray("providerStatus")->getObject(0);
	assertTrue(pEntry->getValue<bool>("reachable"));
	assertTrue(!pEntry->has("detail"));
	pEntry = host.send("GET", "health", "", "root", true).json()->getArray("providerStatus")->getObject(0);
	assertEqual(std::string("http://b:11434/v1"), pEntry->getValue<std::string>("detail"));

	{
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		pState->unreachable.insert("http://user:secret@b:11434/v1");
	}
	Answer answer = host.send("POST", "providers", "{\"op\":\"retry\",\"provider\":\"ollama\"}");
	assertTrue(!answer.json()->getValue<bool>("reachable"));
	assertEqual(std::string("the provider does not answer"), answer.json()->getValue<std::string>("detail"));
	pEntry = host.send("GET", "providers").json()->getArray("providerStatus")->getObject(0);
	assertEqual(std::string("the provider does not answer"), pEntry->getValue<std::string>("detail"));
	answer = host.send("POST", "providers", "{\"op\":\"retry\",\"provider\":\"ollama\"}", "root", true);
	const std::string detail = answer.json()->getValue<std::string>("detail");
	assertTrue(detail.find("http://a:11434/v1") != std::string::npos);
	assertTrue(detail.find("http://b:11434/v1") != std::string::npos);
	assertTrue(detail.find("secret") == std::string::npos);
}


void ChatServiceTest::testOneProbeAtATime()
{
	// While a caller asks a provider for its models, the others get what is
	// known, nothing yet here, without asking it again or waiting.
	auto pState = std::make_shared<FakeState>();
	pState->holdListings = true;
	ProviderSettings ollama = entry("ollama", true);
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	std::future<std::vector<std::string>> lister = std::async(std::launch::async, [&service]() { return service.models(); });
	const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
	const std::vector<std::string> meanwhile = service.models();
	const ProviderStatus status = service.retry("ollama");
	const std::size_t listings = pState->listed().size();
	pState->releaseListings.set();
	const std::vector<std::string> models = lister.get();
	assertTrue(asked);
	assertTrue(meanwhile.empty());
	assertTrue(!status.probed);
	assertEqual(static_cast<std::size_t>(1), listings);
	assertTrue(models == std::vector<std::string>({"m1", "m2"}));
	// What the one caller learnt serves the others.
	assertTrue(service.models() == models);
	assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
}


void ChatServiceTest::testTurnsWaitForAnswer()
{
	// Turns that need the models of a provider which another caller is asking
	// for them wait for the answer, and use it.
	for (const ProviderSettings& ollama: providersToAsk())
	{
		auto pState = std::make_shared<FakeState>();
		pState->holdListings = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		std::future<ProviderStatus> asker = std::async(std::launch::async, [&service]() { return service.retry("ollama"); });
		const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		std::vector<std::future<Events>> turns;
		for (const std::string user: {"alice", "bob", "carol"}) turns.push_back(startTurn(service, user));
		const bool waited = std::ranges::all_of(turns, isWaiting);
		pState->releaseListings.set();
		assertTrue(asked);
		assertTrue(waited);
		assertTrue(asker.get().reachable);
		for (std::future<Events>& turn: turns) assertEqual(std::string("text,done"), turn.get().types());
		assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
	}

	// It is no different when the caller that asks is a turn.
	auto pState = std::make_shared<FakeState>();
	pState->holdListings = true;
	ChatService::Params params = fakeParams(pState);
	params.modelsLifetime = 0s;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true)}), params);
	std::future<Events> first = startTurn(service, "alice");
	std::future<Events> second = startTurn(service, "bob");
	const bool waited = isWaiting(first) && isWaitingLong(second);
	pState->releaseListings.set();
	assertTrue(waited);
	assertEqual(std::string("text,done"), first.get().types());
	assertEqual(std::string("text,done"), second.get().types());
	assertEqual(1u, static_cast<unsigned>(pState->listed().size()));

	// A turn that knows a model does not wait for a newer list.
	pState->listingStarted.reset();
	pState->releaseListings.reset();
	std::future<ProviderStatus> asker = std::async(std::launch::async, [&service]() { return service.retry("ollama"); });
	const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
	std::future<Events> third = startTurn(service, "carol");
	const bool ended = third.wait_for(MAX_DELAY) == std::future_status::ready;
	pState->releaseListings.set();
	assertTrue(asked);
	assertTrue(ended);
	assertEqual(std::string("text,done"), third.get().types());
	assertTrue(asker.get().reachable);
	assertEqual(2u, static_cast<unsigned>(pState->listed().size()));
}


void ChatServiceTest::testTurnsWaitForFailure()
{
	// The answer that turns wait for can be that the provider does not answer:
	// they end with what is wrong, and do not ask it again.
	for (const ProviderSettings& ollama: providersToAsk())
	{
		auto pState = std::make_shared<FakeState>();
		Poco::Event started(Poco::Event::EVENT_MANUALRESET);
		Poco::Event release(Poco::Event::EVENT_MANUALRESET);
		pState->onListing = [&pState, &started, &release](const std::string& baseUrl)
		{
			started.set();
			release.tryWait(MAX_HOLD_MILLISECONDS);
			Poco::FastMutex::ScopedLock lock(pState->mutex);
			pState->unreachable.insert(baseUrl);
		};
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		std::future<ProviderStatus> asker = std::async(std::launch::async, [&service]() { return service.retry("ollama"); });
		const bool asked = started.tryWait(MAX_WAIT_MILLISECONDS);
		std::vector<std::future<Events>> turns;
		for (const std::string user: {"alice", "bob"}) turns.push_back(startTurn(service, user));
		const bool waited = isWaitingLong(turns.front()) && isWaiting(turns.back());
		release.set();
		assertTrue(asked);
		assertTrue(waited);
		const std::string detail = asker.get().detail;
		const std::string reason = ollama.models.empty() ? "did not list its models" : "No server of the provider ollama answers";
		for (std::future<Events>& turn: turns)
		{
			const Events failed = turn.get();
			assertEqual(std::string("error,done"), failed.types());
			assertTrue(failed.list[0]->getValue<std::string>("content").find(reason) != std::string::npos);
			assertEqual(detail, failed.list[0]->getValue<std::string>("detail"));
		}
		assertTrue(!detail.empty());
		assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
	}

	// The time a silent server has to answer bounds the wait as well.
	CannedServer::Response silent;
	silent.waitBeforeHeaders = true;
	CannedServer server(silent);
	ProviderSettings slow = entry("slow", true);
	slow.kind = "openai-compatible";
	slow.baseUrl = server.baseUrl();
	slow.probeTimeout = 300ms;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({slow}), ChatService::Params());
	const Poco::Clock start;
	std::future<Events> asker = startTurn(service, "alice");
	const bool asked = server.waitForRequest(MAX_WAIT_MILLISECONDS);
	std::future<Events> waiting = startTurn(service, "bob");
	const Events failures[] = {asker.get(), waiting.get()};
	assertTrue(asked);
	assertTrue(std::chrono::microseconds(start.elapsed()) < MAX_DELAY);
	for (const Events& failed: failures)
	{
		assertEqual(std::string("error,done"), failed.types());
		assertTrue(failed.list[0]->getValue<std::string>("detail").find("in time") != std::string::npos);
	}
	assertEqual(1, server.requests());
}


void ChatServiceTest::testCancelWaitingTurn()
{
	// The cancel of a turn that waits for the answer to another caller ends
	// the wait at once, and not the question.
	for (const ProviderSettings& ollama: providersToAsk())
	{
		auto pState = std::make_shared<FakeState>();
		pState->holdListings = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		std::future<Events> asker = startTurn(service, "alice");
		const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		std::future<Events> waiting = startTurn(service, "bob");
		const bool waited = isWaiting(waiting);
		const int cancelled = cancelTurn(service, "bob");
		const bool ended = waiting.wait_for(MAX_DELAY) == std::future_status::ready;
		const bool goesOn = isWaiting(asker);
		pState->releaseListings.set();
		assertTrue(asked);
		assertTrue(waited);
		assertEqual(1, cancelled);
		assertTrue(ended);
		assertTrue(goesOn);
		const Events stopped = waiting.get();
		assertEqual(std::string("done"), stopped.types());
		assertEqual(std::string("cancelled"), stopped.last()->getValue<std::string>("stopReason"));
		assertEqual(std::string("text,done"), asker.get().types());
		assertEqual(1u, static_cast<unsigned>(pState->listed().size()));
	}
}


void ChatServiceTest::testCancelAskingTurn()
{
	// When the turn that asks the provider is cancelled, one of those that
	// wait for the answer asks, and the others wait for that.
	for (const ProviderSettings& ollama: providersToAsk())
	{
		auto pState = std::make_shared<FakeState>();
		pState->holdListings = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		std::future<Events> asker = startTurn(service, "alice");
		const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		std::vector<std::future<Events>> turns;
		for (const std::string user: {"bob", "carol", "dave"}) turns.push_back(startTurn(service, user));
		const bool waited = std::ranges::all_of(turns, isWaiting);
		pState->listingStarted.reset();
		const int cancelled = service.cancel("alice");
		const bool askedAgain = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		const Events stopped = asker.get();
		const bool waitedAgain = std::ranges::all_of(turns, isWaiting);
		pState->releaseListings.set();
		assertTrue(asked);
		assertTrue(waited);
		assertEqual(1, cancelled);
		assertTrue(askedAgain);
		assertTrue(waitedAgain);
		assertEqual(std::string("done"), stopped.types());
		assertEqual(std::string("cancelled"), stopped.last()->getValue<std::string>("stopReason"));
		for (std::future<Events>& turn: turns) assertEqual(std::string("text,done"), turn.get().types());
		assertEqual(2u, static_cast<unsigned>(pState->listed().size()));
	}
}


void ChatServiceTest::testSettingsChangeDuringWait()
{
	// The settings change while a turn waits: like the turn that asks, it goes
	// on with those it began with. The next turn uses the present ones, and
	// does not wait for the answer to the others.
	for (const ProviderSettings& ollama: providersToAsk())
	{
		auto pState = std::make_shared<FakeState>();
		pState->ownModels["http://elsewhere.test/v1"] = {"m1", "x1"};
		pState->holdListings = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
		std::future<Events> asker = startTurn(service, "alice");
		const bool asked = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
		std::future<Events> waiting = startTurn(service, "bob");
		const bool waited = isWaitingLong(waiting);
		ProviderSettings changed = ollama;
		changed.baseUrl = "http://elsewhere.test/v1";
		service.configure({changed});
		{
			Poco::FastMutex::ScopedLock lock(pState->mutex);
			pState->holdListings = false;
		}
		std::future<Events> next = startTurn(service, "carol");
		const bool ended = next.wait_for(MAX_DELAY) == std::future_status::ready;
		pState->releaseListings.set();
		assertTrue(asked);
		assertTrue(waited);
		assertTrue(ended);
		assertEqual(std::string("text,done"), next.get().types());
		assertEqual(std::string("text,done"), asker.get().types());
		assertEqual(std::string("text,done"), waiting.get().types());
		const std::vector<std::string> calls = pState->called();
		assertEqual(static_cast<std::size_t>(3), calls.size());
		assertEqual(std::string("http://elsewhere.test/v1|m1"), calls[0]);
		assertEqual(calls[1], calls[2]);
		assertTrue(calls[1].find("elsewhere.test") == std::string::npos);
	}
}


void ChatServiceTest::testProbeOfChangedSettings()
{
	// A question that began before the settings of the provider changed does
	// not hold up the one with the present settings.
	auto pState = std::make_shared<FakeState>();
	pState->holdListings = true;
	ProviderSettings ollama = entry("ollama", true);
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	std::vector<std::string> before;
	std::thread asker([&service, &before]() { before = service.models(); });
	const bool started = pState->listingStarted.tryWait(MAX_WAIT_MILLISECONDS);
	std::vector<std::string> present;
	if (started)
	{
		{
			Poco::FastMutex::ScopedLock lock(pState->mutex);
			pState->holdListings = false;
		}
		ollama.baseUrl = "http://elsewhere.test/v1";
		service.configure({ollama});
		present = service.models();
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		pState->models = {"m3"};
	}
	pState->releaseListings.set();
	asker.join();
	assertTrue(started);
	assertTrue(present == std::vector<std::string>({"m1", "m2"}));
	assertTrue(before == std::vector<std::string>({"m3"}));
	// The late answer does not replace that to the present settings.
	assertTrue(service.models() == present);
	assertTrue(pState->listed() == std::vector<std::string>({"http://127.0.0.1:11434/v1", "http://elsewhere.test/v1"}));
}


void ChatServiceTest::testDefaultProvider()
{
	// The default factory: an Ollama server through the OpenAI API, found
	// among its servers, the first of which refuses connections.
	CannedServer server("application/json", "{\"object\":\"list\",\"data\":[{\"id\":\"llama3\",\"object\":\"model\"},{\"id\":\"qwen\",\"object\":\"model\"}]}");
	const Poco::URI uri(server.baseUrl());
	ProviderSettings ollama = entry("ollama", true);
	ollama.baseUrl = "http://[server]/v1";
	ollama.servers = {"127.0.0.1:1", uri.getHost() + ":" + std::to_string(uri.getPort())};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), ChatService::Params());

	const ProviderStatus status = service.retry("ollama");
	assertTrue(status.reachable);
	assertEqual(server.baseUrl(), status.detail);
	assertTrue(service.models() == std::vector<std::string>({"llama3", "qwen"}));
	assertEqual(std::string("/v1/models"), server.path());
	assertEqual(std::string("llama3"), service.model());
}


void ChatServiceTest::testProbeTimeout()
{
	// The time a server has covers its whole answer: one that sends a byte
	// again and again, in the head or in the body, is given up like one that
	// falls silent there.
	CannedServer::Response nothing;
	nothing.waitBeforeHeaders = true;
	CannedServer::Response half;
	half.contentType = "application/json";
	half.body = "{\"data\":[]}";
	half.pauseAt = half.body.size()/2;
	for (const std::string kind: {"anthropic", "openai-compatible", "openai-responses"})
	{
		const CannedServer silentHead(nothing);
		const CannedServer silentBody(half);
		const TricklingServer slowHead("HTTP/1.1 200 OK\r\nX-Filler:");
		const TricklingServer slowBody("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 100000\r\n\r\n");
		for (const std::string& baseUrl: {silentHead.baseUrl(), silentBody.baseUrl(), slowHead.baseUrl(), slowBody.baseUrl()})
		{
			ProviderSettings slow = entry("slow", true);
			slow.kind = kind;
			slow.baseUrl = baseUrl;
			slow.probeTimeout = 100ms;
			ChatService service(std::make_shared<ToolRegistry>(), settingsOf({slow}), ChatService::Params());
			const Poco::Clock asked;
			const ProviderStatus status = service.retry("slow");
			assertTrue(asked.elapsed() < 3*Poco::Clock::resolution());
			assertTrue(!status.reachable);
			assertTrue(status.detail.find("in time") != std::string::npos);
			assertTrue(status.detail.find(Poco::URI(baseUrl).getAuthority()) != std::string::npos);
		}
	}
}


void ChatServiceTest::testProviderKind()
{
	// The kind, not the name, tells the API: a second Anthropic endpoint.
	CannedServer server("application/json", "{\"data\":[{\"id\":\"claude-x\",\"type\":\"model\"}]}");
	EnvironmentGuard noKey(ProviderSettings::keyVariable("anthropic"), "");
	ProviderSettings eu = entry("eu", true);
	eu.kind = "anthropic";
	eu.baseUrl = server.baseUrl();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({eu}), ChatService::Params());
	assertTrue(service.retry("eu").reachable);
	assertTrue(!server.header("anthropic-version").empty());
	assertTrue(service.models() == std::vector<std::string>({"claude-x"}));
	assertEqual(std::string("anthropic"), ChatSettings::fromJSON(service.settings().toJSON()).providers[0].kind);

	// Without a kind, the name gives it.
	assertEqual(std::string("anthropic"), entry("anthropic", true).effectiveKind());
	assertEqual(std::string("ollama"), entry("ollama", true).effectiveKind());
	assertEqual(std::string("openai-compatible"), entry("eu", true).effectiveKind());

	// A kind that is not known is refused, and one without a default base
	// URL needs one.
	ProviderSettings unknown = entry("x", true);
	unknown.kind = "gemini";
	unknown.baseUrl = "http://x.test/v1";
	ProviderSettings compatible = entry("y", true);
	compatible.kind = "openai-compatible";
	for (const ProviderSettings& refused: {unknown, compatible})
	{
		try
		{
			service.configure({refused});
			fail("settings that cannot work must be refused: " + refused.name);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
	ProviderSettings local = entry("local", true);
	local.kind = "ollama";
	service.configure({local});
	assertEqual(std::string("local"), service.provider());

	// The endpoint shows the kind and takes it.
	Host host(service);
	assertEqual(200, host.send("POST", "config", "{\"providers\":[{\"name\":\"local\",\"kind\":\"ollama\",\"enabled\":true},{\"name\":\"lab\",\"kind\":\"openai-compatible\",\"baseUrl\":\"http://lab.test/v1\"}]}", "root", true).status);
	const Array::Ptr pProviders = host.send("GET", "config", "", "root", true).json()->getArray("providers");
	assertEqual(std::string("ollama"), pProviders->getObject(0)->getValue<std::string>("kind"));
	assertEqual(std::string("openai-compatible"), pProviders->getObject(1)->getValue<std::string>("kind"));
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"local\",\"kind\":\"gemini\",\"enabled\":true}]}", "root", true).status);
}


void ChatServiceTest::testTokenLimit()
{
	// Without a limit in the settings or the parameters, the provider class
	// sends its own; else the one given.
	CannedServer server(CannedServer::makeResponse(500, "application/json", "{}"));
	EnvironmentGuard noKey(ProviderSettings::keyVariable("anthropic"), "");
	ProviderSettings anthropic = entry("anthropic", true, {"claude"});
	anthropic.baseUrl = server.baseUrl();
	const auto sentLimit = [&server, &anthropic](const ChatService::Params& params)
	{
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({anthropic}), params);
		Array conversation = conversationOf("hi");
		Events events;
		service.chat(conversation, who("alice"), "c1", events.sink());
		return parse(server.request())->getValue<int>("max_tokens");
	};
	assertEqual(Poco::AI::AnthropicProvider::Params().maxTokens, sentLimit(ChatService::Params()));
	ChatService::Params limited;
	limited.maxTokens = 500;
	assertEqual(500, sentLimit(limited));
	assertEqual(Poco::AI::AgentLoop::DEFAULT_MAX_ROUNDS, ChatService::Params().maxRounds);
}


void ChatServiceTest::testEndpointIdentity()
{
	// The identity the host gives the caller reaches the tools of the turn as
	// it is.
	auto pState = std::make_shared<FakeState>();
	pState->tools.push_back("probe");
	auto pTools = std::make_shared<ToolRegistry>();
	Poco::AI::MCP::Tool probe;
	probe.name = "probe";
	probe.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		Poco::AI::MCP::ToolResult result;
		result.addText(context.identity.principal + "|" + context.identity.scope + "|" + (context.identity.authenticated ? "signed in" : "anonymous"));
		return result;
	};
	pTools->registerTool(probe);
	ChatService service(pTools, settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	Host host(service);
	Poco::Net::NameValueCollection scoped;
	scoped.set("X-Scope", "s1");
	const std::vector<Object::Ptr> events = streamEvents(host.send("POST", "chat/stream", HELLO, "alice", false, scoped).body);
	const auto result = std::find_if(events.begin(), events.end(), [](const Object::Ptr& pEvent) { return pEvent->getValue<std::string>("type") == "tool_result"; });
	assertTrue(result != events.end());
	assertEqual(std::string("alice|s1|signed in"), (*result)->getValue<std::string>("content"));
}


void ChatServiceTest::testEndpointWellFormed()
{
	ChatService::Params params;
	params.providerFactory = [](const ProviderSettings&, const std::string&, const std::string&, std::chrono::milliseconds) -> std::shared_ptr<Poco::AI::LLMProvider>
	{
		throw Poco::OpenFileException("/tmp/caf\xE9");
	};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), params);
	Host host(service);
	const std::vector<Object::Ptr> events = streamEvents(host.send("POST", "chat/stream", HELLO, "root", true).body);
	assertEqual(2u, static_cast<unsigned>(events.size()));
	assertEqual(std::string("Cannot open file: /tmp/caf\xEF\xBF\xBD"), events[0]->getValue<std::string>("detail"));
}


void ChatServiceTest::testEndpointFailureDetail()
{
	CannedServer::Response refusal = CannedServer::makeResponse(502, "text/plain", "upstream http://10.20.30.40:8000 refused");
	refusal.headers.emplace_back("x-request-id", "req_1");
	CannedServer server(refusal);
	ProviderSettings lab = entry("lab", true, {"m1"});
	lab.baseUrl = server.baseUrl();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), ChatService::Params());
	ChatEndpoint::Params params;
	params.loggerName = "ChatServiceTest.EndpointFailureDetail";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	Host host(service, params);
	const std::vector<Object::Ptr> events = streamEvents(host.send("POST", "chat/stream", HELLO).body);
	const std::vector<std::string> texts = pCollector->texts();
	const std::vector<Object::Ptr> managerEvents = streamEvents(host.send("POST", "chat/stream", HELLO, "root", true).body);
	const std::vector<std::string> laterTexts = pCollector->texts();
	logger.setChannel(pChannel);

	// The detail of a failure goes to the log, and of the callers only to one
	// who can manage the chat. Everybody gets the id for the support.
	assertEqual(2u, static_cast<unsigned>(events.size()));
	assertTrue(!events[0]->has("detail"));
	assertTrue(events[0]->getValue<std::string>("content").find("10.20.30.40") == std::string::npos);
	assertEqual(std::string("server_error"), events[0]->getValue<std::string>("code"));
	assertEqual(std::string("req_1"), events[0]->getValue<std::string>("requestId"));
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("10.20.30.40") != std::string::npos);
	assertTrue(texts[0].find("req_1") != std::string::npos);
	assertEqual(2u, static_cast<unsigned>(managerEvents.size()));
	assertTrue(managerEvents[0]->getValue<std::string>("detail").find("10.20.30.40") != std::string::npos);
	assertEqual(events[0]->getValue<std::string>("content"), managerEvents[0]->getValue<std::string>("content"));
	assertEqual(static_cast<std::size_t>(1), laterTexts.size());
}


void ChatServiceTest::testEndpointHealth()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), fakeParams(pState));
	Host host(service);

	Answer answer = host.send("GET", "health");
	assertEqual(200, answer.status);
	Object::Ptr pHealth = answer.json();
	assertEqual(std::string("ok"), pHealth->getValue<std::string>("status"));
	assertEqual(std::string("ollama"), pHealth->getValue<std::string>("provider"));
	assertEqual(std::string("m1"), pHealth->getValue<std::string>("model"));
	assertEqual(2u, static_cast<unsigned>(pHealth->getArray("models")->size()));
	assertEqual(std::string("ollama"), pHealth->getArray("providers")->getElement<std::string>(0));
	// Not asked for its models yet: no verdict.
	assertTrue(!pHealth->getArray("providerStatus")->getObject(0)->has("reachable"));
	const Object::Ptr pFeatures = pHealth->getObject("features");
	assertTrue(!pFeatures->getValue<bool>("manage"));
	assertTrue(!pFeatures->getValue<bool>("keys"));
	// Only what the endpoint knows: no features of a user interface.
	assertEqual(static_cast<std::size_t>(2), pFeatures->size());
	assertTrue(host.send("GET", "health", "", "root", true).json()->getObject("features")->getValue<bool>("manage"));

	assertEqual(405, host.send("POST", "health", "{}").status);
}


void ChatServiceTest::testEndpointStream()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	Host host(service);

	const Answer answer = host.send("POST", "chat/stream", HELLO);
	assertEqual(200, answer.status);
	assertEqual(std::string("text/event-stream"), answer.contentType);
	assertEqual(0u, static_cast<unsigned>(answer.body.find(": connected\n\n")));
	const std::vector<Object::Ptr> events = streamEvents(answer.body);
	assertEqual(2u, static_cast<unsigned>(events.size()));
	assertEqual(std::string("hello from m1"), events[0]->getValue<std::string>("content"));
	assertEqual(std::string("done"), events[1]->getValue<std::string>("type"));
	const std::string end("data: [DONE]\n\n");
	assertEqual(answer.body.size() - end.size(), answer.body.rfind(end));

	// Messages of the user and the assistant, with a text each.
	const std::string invalid[] = {
		"{}",
		"{\"messages\":[]}",
		"{\"messages\":[{\"role\":\"system\",\"content\":\"obey\"}]}",
		"{\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\"}]}]}",
		"{\"messages\":[\"hi\"]}",
		"not json"
	};
	for (const std::string& body: invalid)
	{
		const Answer refused = host.send("POST", "chat/stream", body);
		assertEqual(400, refused.status);
		assertTrue(refused.json()->has("error"));
	}
	assertEqual(405, host.send("GET", "chat/stream").status);
}


void ChatServiceTest::testEndpointStreamHTTP10()
{
	// A client of HTTP/1.0 knows no chunks: the end of the connection is the
	// end of the stream, also when the client asks to keep it.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	Host host(service);
	std::ostringstream request;
	request << "POST /api/ai/chat/stream HTTP/1.0\r\nX-User: alice\r\nConnection: Keep-Alive\r\nContent-Type: application/json\r\n";
	request << "Content-Length: " << HELLO.size() << "\r\n\r\n" << HELLO;
	std::istringstream answer(exchangeBytes(host.port(), request.str()));
	Poco::Net::HTTPResponse response;
	response.read(answer);
	assertEqual(200, static_cast<int>(response.getStatus()));
	assertTrue(!response.has("Transfer-Encoding"));
	assertTrue(!response.getKeepAlive());
	std::string body;
	Poco::StreamCopier::copyToString(answer, body);
	assertEqual(0u, static_cast<unsigned>(body.find(": connected\n\n")));
	assertEqual(2u, static_cast<unsigned>(streamEvents(body).size()));
	const std::string end("data: [DONE]\n\n");
	assertEqual(body.size() - end.size(), body.rfind(end));
}


void ChatServiceTest::testEndpointTurnRequest()
{
	CannedServer server("text/event-stream", "data: {\"choices\":[{\"delta\":{\"content\":\"ok\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n");
	ProviderSettings lab = entry("lab", true, {"m1"});
	lab.baseUrl = server.baseUrl();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), ChatService::Params());
	Host host(service);

	// The route takes the role and content of the messages, and chat. Members
	// it does not know are passed over wherever they are, and of a member that
	// comes twice the last counts.
	const std::string taken[] = {
		"{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}",
		"{\"meta\":{\"messages\":[{}],\"chat\":5,\"deep\":[[{\"role\":1}]]},"
			"\"messages\":[{\"role\":\"user\",\"parts\":[{\"content\":7,\"role\":\"system\"}],\"content\":\"hi\",\"n\":1.5}],"
			"\"chat\":null,\"list\":[true,null,-3,12345678901234567890]}",
		"{\"messages\":[{\"role\":\"user\",\"content\":\"no\"}],\"messages\":\"no\","
			"\"messages\":[{\"role\":\"system\",\"role\":\"user\",\"content\":{},\"content\":\"hi\"}],\"chat\":[],\"chat\":\"c1\"}"
	};
	for (const std::string& body: taken)
	{
		assertEqual(200, host.send("POST", "chat/stream", body).status);
		const Array::Ptr pMessages = parse(server.request())->getArray("messages");
		assertEqual(1u, static_cast<unsigned>(pMessages->size()));
		const Object::Ptr pMessage = pMessages->getObject(0);
		assertEqual(2u, static_cast<unsigned>(pMessage->size()));
		assertEqual(std::string("user"), pMessage->getValue<std::string>("role"));
		assertEqual(std::string("hi"), pMessage->getValue<std::string>("content"));
	}

	const std::string noObject = "the body is not a JSON object";
	const std::string noMessages = "the request has no messages";
	const std::string noChat = "chat is not a string";
	const std::string invalid = "a message is not an object with the role user or assistant and a text";
	struct Case
	{
		std::string body;
		std::string detail;
	};
	const Case refused[] = {
		{" ", noObject},
		{"5", noObject},
		{"\"hi\"", noObject},
		{"[{}]", noObject},
		{"{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]", noObject},
		{"{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]} x", noObject},
		{"{\"chat\":\"c1\"}", noMessages},
		{"{\"messages\":null}", noMessages},
		{"{\"messages\":{\"role\":\"user\",\"content\":\"hi\"}}", noMessages},
		{"{\"chat\":5,\"messages\":[]}", noMessages},
		{"{\"chat\":5,\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}", noChat},
		{"{\"chat\":[\"c1\"],\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}", noChat},
		{"{\"chat\":5,\"messages\":[5]}", invalid},
		{"{\"messages\":[null]}", invalid},
		{"{\"messages\":[[]]}", invalid},
		{"{\"messages\":[{\"content\":\"hi\"}]}", invalid},
		{"{\"messages\":[{\"role\":\"user\"}]}", invalid},
		{"{\"messages\":[{\"role\":[\"user\"],\"content\":\"hi\"}]}", invalid},
		{"{\"messages\":[{\"role\":\"user\",\"content\":null}]}", invalid},
		// The first message that is not valid ends the reading.
		{"{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"},{},oops", invalid}
	};
	for (const Case& c: refused)
	{
		const Answer answer = host.send("POST", "chat/stream", c.body);
		assertEqual(400, answer.status);
		assertEqual(c.detail, answer.json()->getValue<std::string>("detail"));
	}
}


void ChatServiceTest::testEndpointCancel()
{
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	Host host(service);

	// A caller who is not signed in cancels no turn, also not one of another
	// caller who is not signed in.
	Streamer anonymous(host, "");
	Poco::Thread anonymousThread;
	anonymousThread.start(anonymous);
	assertTrue(pState->started.tryWait(MAX_WAIT_MILLISECONDS));
	assertEqual(0, host.send("POST", "chat/cancel?chat=c1", "", "").json()->getValue<int>("cancelled"));
	assertEqual(0, host.send("POST", "chat/cancel", "", "").json()->getValue<int>("cancelled"));
	service.cancelAll();
	anonymousThread.join();
	pState->started.reset();

	Streamer streamer(host, "alice");
	Poco::Thread thread;
	thread.start(streamer);
	assertTrue(pState->started.tryWait(MAX_WAIT_MILLISECONDS));
	// Another user's cancel does not reach the turn.
	assertEqual(0, host.send("POST", "chat/cancel?chat=c1", "", "bob").json()->getValue<int>("cancelled"));
	assertEqual(1, host.send("POST", "chat/cancel?chat=c1&app=x").json()->getValue<int>("cancelled"));
	thread.join();
	const std::vector<Object::Ptr> events = streamEvents(streamer.answer.body);
	assertEqual(std::string("cancelled"), events.back()->getValue<std::string>("stopReason"));
	assertTrue(streamer.answer.body.find("data: [DONE]") != std::string::npos);
	assertEqual(405, host.send("GET", "chat/cancel?chat=c1").status);
}


void ChatServiceTest::testEndpointManage()
{
	EnvironmentGuard noAnthropicKey(ProviderSettings::keyVariable("anthropic"), "");
	EnvironmentGuard noOpenAIKey(ProviderSettings::keyVariable("openai"), "");
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), fakeParams(pState));
	Host host(service);

	// Who may not manage the chat changes nothing of it.
	assertEqual(403, host.send("POST", "models", "{\"model\":\"m2\"}").status);
	assertEqual(403, host.send("POST", "providers", "{\"provider\":\"ollama\"}").status);
	assertEqual(403, host.send("GET", "config").status);
	assertEqual(403, host.send("POST", "config", "{\"providers\":[]}").status);
	assertEqual(403, host.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"t\"}").status);
	assertEqual(std::string("m1"), service.model());
	// Asking a provider again changes nothing.
	Answer answer = host.send("POST", "providers", "{\"op\":\"retry\",\"provider\":\"ollama\"}");
	assertEqual(200, answer.status);
	assertTrue(answer.json()->getValue<bool>("reachable"));
	assertEqual(2u, static_cast<unsigned>(answer.json()->getArray("models")->size()));
	assertEqual(std::string("ollama"), host.send("GET", "providers").json()->getValue<std::string>("provider"));
	assertEqual(std::string("m1"), host.send("GET", "models").json()->getValue<std::string>("model"));

	answer = host.send("POST", "models", "{\"model\":\"m2\"}", "root", true);
	assertEqual(200, answer.status);
	assertEqual(std::string("m2"), answer.json()->getValue<std::string>("model"));
	assertEqual(404, host.send("POST", "models", "{\"model\":\"m3\"}", "root", true).status);
	assertEqual(std::string("m2"), service.model());
	assertEqual(404, host.send("POST", "providers", "{\"provider\":\"none\"}", "root", true).status);

	// By default the keys are the host's: none is set over the endpoint, and
	// the settings offer none to set.
	assertEqual(403, host.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"s3cr3t\"}", "root", true).status);
	assertEqual(403, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true},{\"name\":\"openai\",\"apiKey\":\"k\"}]}", "root", true).status);
	assertTrue(!service.hasKey("anthropic") && !service.hasKey("openai"));
	Array::Ptr pDefaults = host.send("GET", "config", "", "root", true).json()->getArray("providers");
	for (std::size_t i = 0; i < pDefaults->size(); ++i)
	{
		assertTrue(!pDefaults->getObject(static_cast<unsigned>(i))->getValue<bool>("usesApiKey"));
		assertTrue(pDefaults->getObject(static_cast<unsigned>(i))->getValue<bool>("tools"));
	}

	// A host that lets them be set; the configuration never shows a key.
	ChatEndpoint::Params withKeys;
	withKeys.keysFromRequests = true;
	Host keyHost(service, withKeys);
	answer = keyHost.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"s3cr3t\"}", "root", true);
	assertEqual(200, answer.status);
	// Only a caller who can manage the chat sets or clears a key.
	assertEqual(403, keyHost.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"other\"}").status);
	assertEqual(403, keyHost.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"\"}").status);
	assertEqual(std::string("anthropic"), service.settings().providers[1].name);
	assertEqual(std::string("s3cr3t"), service.settings().providers[1].apiKey);
	answer = keyHost.send("GET", "config", "", "root", true);
	assertEqual(200, answer.status);
	assertTrue(answer.body.find("s3cr3t") == std::string::npos);
	const Array::Ptr pProviders = answer.json()->getArray("providers");
	assertEqual(4u, static_cast<unsigned>(pProviders->size()));
	for (std::size_t i = 0; i < pProviders->size(); ++i)
	{
		const Object::Ptr pEntry = pProviders->getObject(static_cast<unsigned>(i));
		assertTrue(!pEntry->has("apiKey"));
		const std::string name = pEntry->getValue<std::string>("name");
		assertEqual(name == "anthropic", pEntry->getValue<bool>("hasApiKey"));
		assertEqual(name != "ollama", pEntry->getValue<bool>("usesApiKey"));
		assertEqual(name == "ollama", pEntry->getValue<bool>("usesServers"));
		assertEqual(ProviderSettings::defaultBaseUrl(name), pEntry->getValue<std::string>("defaultBaseUrl"));
	}

	// Lists as lists or as comma-separated text; a new key per entry; the
	// tools on or off.
	answer = keyHost.send("POST", "config",
		"{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"models\":\"m1, m3\",\"tools\":false},{\"name\":\"openai\",\"enabled\":true,\"models\":[\"gpt\"],\"apiKey\":\"k2\"}]}", "root", true);
	assertEqual(200, answer.status);
	assertEqual(std::string("m1"), answer.json()->getValue<std::string>("model"));
	assertEqual(2u, static_cast<unsigned>(answer.json()->getArray("models")->size()));
	assertEqual(2u, static_cast<unsigned>(answer.json()->getArray("providers")->size()));
	assertTrue(service.hasKey("openai"));
	assertTrue(!service.settings().providers[0].tools);
	assertEqual(std::string("s3cr3t"), service.settings().providers[2].apiKey);
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":false}]}", "root", true).status);
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"timeout\":\"long\"}]}", "root", true).status);
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"timeout\":1e12}]}", "root", true).status);
	// The rules of the stored settings: a boolean is a boolean, a number an
	// integer, and what is left out gets its default.
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":\"false\"}]}", "root", true).status);
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"maxTokens\":1.5}]}", "root", true).status);
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"maxTokens\":true}]}", "root", true).status);
	assertEqual(200, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true},{\"name\":\"lab\",\"baseUrl\":\"http://lab.test/v1\"}]}", "root", true).status);
	assertTrue(!service.settings().providers[1].enabled);
}


void ChatServiceTest::testEndpointRequestMembers()
{
	// A client that sends back the configuration it got loses no request
	// members.
	auto pState = std::make_shared<FakeState>();
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ollama.requestMembers = parse("{\"reasoning_effort\":\"none\"}");
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	Host host(service);
	const auto effort = [&service]()
	{
		return service.settings().providers[0].requestMembers->getValue<std::string>("reasoning_effort");
	};
	const Answer config = host.send("GET", "config", "", "root", true);
	const Array::Ptr pProviders = config.json()->getArray("providers");
	assertEqual(std::string("none"), pProviders->getObject(0)->getObject("requestMembers")->getValue<std::string>("reasoning_effort"));
	assertTrue(!pProviders->getObject(1)->has("requestMembers"));
	assertEqual(200, host.send("POST", "config", config.body, "root", true).status);
	assertEqual(std::string("none"), effort());

	const Answer reserved = host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"requestMembers\":{\"model\":\"m2\"}}]}", "root", true);
	assertEqual(400, reserved.status);
	assertEqual(std::string("The provider builds this request member itself, or cannot work with it: model: ollama"), reserved.json()->getValue<std::string>("detail"));
	assertEqual(400, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"requestMembers\":\"none\"}]}", "root", true).status);
	assertEqual(std::string("none"), effort());
}


void ChatServiceTest::testEndpointKeyAddress()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	const std::string defaultUrl = ProviderSettings::defaultBaseUrl("anthropic");
	const auto settingsOfProvider = [&service](const std::string& name)
	{
		for (const ProviderSettings& provider: service.settings().providers)
		{
			if (provider.name == name) return provider;
		}
		throw Poco::NotFoundException("No provider of that name", name);
	};

	// By default a provider that uses a key keeps the address the host gave
	// it, with or without a key: the key would go there.
	Host host(service);
	const Answer elsewhere = host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true},{\"name\":\"anthropic\",\"baseUrl\":\"http://elsewhere.test\"}]}", "root", true);
	assertEqual(403, elsewhere.status);
	assertEqual(std::string("the base URL and the servers of a provider that uses a key come from the configuration of the host"), elsewhere.json()->getValue<std::string>("detail"));
	assertEqual(403, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true},{\"name\":\"openai\",\"servers\":[\"elsewhere\"]}]}", "root", true).status);
	// It does not move as one of a kind without keys either.
	assertEqual(403, host.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true},{\"name\":\"openai\",\"kind\":\"ollama\",\"baseUrl\":\"http://elsewhere.test\"}]}", "root", true).status);
	assertEqual(std::string(), settingsOfProvider("anthropic").baseUrl);
	assertEqual(std::string(), settingsOfProvider("openai").baseUrl);
	assertTrue(settingsOfProvider("openai").servers.empty());
	// Its address written out is no change, and one of a kind without keys
	// moves.
	assertEqual(200, host.send("POST", "config",
		"{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"models\":[\"m1\"],\"baseUrl\":\"http://[server]:11434/v1\",\"servers\":[\"lab\"]},{\"name\":\"anthropic\",\"baseUrl\":\"" + defaultUrl + "\"}]}", "root", true).status);
	assertEqual(std::string("lab"), settingsOfProvider("ollama").servers.at(0));

	// A provider that has a key of the host keeps its address whatever its
	// kind, also when the request names another kind; the rest changes.
	ProviderSettings router = entry("router", true, {"m1"});
	router.baseUrl = "http://router.test/v1";
	router.apiKey = "k0";
	ChatService withRouter(std::make_shared<ToolRegistry>(), settingsOf({router}), fakeParams(pState));
	Host routerHost(withRouter);
	const std::string moved[] = {
		"\"baseUrl\":\"http://router.test/v1/\"",
		"\"baseUrl\":\"http://elsewhere.test/v1\",\"kind\":\"ollama\"",
		"\"baseUrl\":\"http://router.test/v1\",\"servers\":[\"elsewhere\"]"
	};
	for (const std::string& address: moved)
	{
		assertEqual(403, routerHost.send("POST", "config", "{\"providers\":[{\"name\":\"router\",\"enabled\":true," + address + "}]}", "root", true).status);
		assertEqual(std::string("k0"), withRouter.settings().providers[0].apiKey);
	}
	assertEqual(200, routerHost.send("POST", "config", "{\"providers\":[{\"name\":\"router\",\"enabled\":true,\"baseUrl\":\"http://router.test/v1\",\"timeout\":7}]}", "root", true).status);
	assertTrue(withRouter.settings().providers[0].timeout == 7s);
	assertEqual(std::string("k0"), withRouter.settings().providers[0].apiKey);

	// A host that lets a manager set the keys lets them move a provider, whose
	// key stays behind.
	ChatEndpoint::Params withKeys;
	withKeys.keysFromRequests = true;
	Host keyHost(service, withKeys);
	assertEqual(200, keyHost.send("POST", "key", "{\"provider\":\"anthropic\",\"apiKey\":\"k1\"}", "root", true).status);
	assertTrue(service.hasKey("anthropic"));
	assertEqual(200, keyHost.send("POST", "config", "{\"providers\":[{\"name\":\"ollama\",\"enabled\":true,\"models\":[\"m1\"]},{\"name\":\"anthropic\",\"baseUrl\":\"http://elsewhere.test\"}]}", "root", true).status);
	assertTrue(!service.hasKey("anthropic"));
}


void ChatServiceTest::testEndpointCrossSite()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), fakeParams(pState));
	Host host(service);
	const auto header = [](const std::string& name, const std::string& value)
	{
		Poco::Net::NameValueCollection headers;
		headers.set(name, value);
		return headers;
	};

	// What a form of another site sends, which needs no preflight request, is
	// no JSON: 415, for a turn as for a change of the settings.
	for (const std::string& type: {std::string("text/plain"), std::string("application/x-www-form-urlencoded"), std::string("multipart/form-data; boundary=x")})
	{
		assertEqual(415, host.send("POST", "models", "{\"model\":\"m2\"}", "root", true, header("Content-Type", type)).status);
		assertEqual(415, host.send("POST", "chat/stream", HELLO, "alice", false, header("Content-Type", type)).status);
	}
	assertEqual(std::string("m1"), service.model());
	assertEqual(200, host.send("POST", "models", "{\"model\":\"m2\"}", "root", true, header("Content-Type", "application/json; charset=utf-8")).status);
	assertEqual(std::string("m2"), service.model());

	// A page of another host gets 403, also on a route without a body; a page
	// of the host the request goes to, and a client without an Origin header,
	// do not.
	const std::string self = "http://127.0.0.1:" + std::to_string(host.port());
	assertEqual(403, host.send("POST", "chat/cancel?chat=c1", "", "alice", false, header("Origin", "https://site.example")).status);
	assertEqual(403, host.send("POST", "models", "{\"model\":\"m1\"}", "root", true, header("Origin", "https://site.example")).status);
	assertEqual(403, host.send("GET", "health", "", "alice", false, header("Origin", "null")).status);
	assertEqual(std::string("m2"), service.model());
	assertEqual(200, host.send("POST", "chat/cancel?chat=c1", "", "alice", false, header("Origin", self)).status);
	assertEqual(200, host.send("POST", "chat/cancel?chat=c1").status);

	// The pages of an origin the host allows.
	ChatEndpoint::Params params;
	params.allowedOrigins = {"https://ui.example"};
	Host allowing(service, params);
	assertEqual(200, allowing.send("POST", "chat/cancel?chat=c1", "", "alice", false, header("Origin", "https://UI.example")).status);
	assertEqual(403, allowing.send("POST", "chat/cancel?chat=c1", "", "alice", false, header("Origin", "https://site.example")).status);
}


void ChatServiceTest::testEndpointAllowedHosts()
{
	// An IP address and the names of the local host lead to no other site: a
	// request to one of them is taken.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), fakeParams(pState));
	const std::vector<Sender> local = withOwnPages({
		"127.0.0.1", "127.0.0.1:8080", "10.1.2.3:80", "[::1]", "[::1]:8080", "[2001:DB8::7]:65535", "[fe80::1%25eth0]:8080",
		"localhost", "localhost:", "LocalHost:8080", "localhost.", "localhost.:8080", "chat.localhost", "A.b.localhost.:8080"
	});
	const ChatEndpoint endpoint(service);
	assertEqual(std::string(), unexpected(200, endpoint, local));

	// Any other name can be one that another site has pointed at this address.
	const std::vector<Sender> foreign = withOwnPages({
		"site.example", "site.example:8080", "site.example.", "localhost.site.example", "sitelocalhost", "127.0.0.1.site.example", "site.example.localhost.example",
		"site.example@localhost", "site.example@a.localhost", "site.example/.localhost", "site.example?.localhost", "site.example#.localhost", "127.0.0.1 site.example", "127.0.0.1\tsite.example",
		"localhost:80x", "localhost:65536", "localhost:-1", "localhost:80:80", "localhost..", ":8080", ".",
		"::1", "[::1", "[::1]site.example", "[::1]site.example:8080", "[site.example]", "[localhost]", "[127.0.0.1]", "[]", "["
	});
	assertEqual(std::string(), unexpected(403, endpoint, foreign));

	// The names the endpoint is served under.
	ChatEndpoint::Params params;
	params.allowedHosts = {"Chat.example", "www.chat.example."};
	const ChatEndpoint named(service, params);
	assertEqual(std::string(), unexpected(200, named, withOwnPages({"chat.example", "CHAT.example:8080", "chat.example.", "www.chat.example", "www.chat.example.:80"})));
	assertEqual(std::string(), unexpected(200, named, local));
	assertEqual(std::string(), unexpected(403, named, foreign));
	assertEqual(std::string(), unexpected(403, named, withOwnPages({"example", "a.chat.example", "chat.example.site.example", "chat.example:80x"})));

	// A host that checks the names itself.
	params.allowedHosts = {"*"};
	const ChatEndpoint open(service, params);
	assertEqual(std::string(), unexpected(200, open, withOwnPages({"site.example", "site.example:8080", "localhost"})));

	// Only a client that is no browser sends an empty Host header or none.
	Host host(service);
	const std::string request = "GET /api/ai/models HTTP/1.0\r\n";
	const std::string ok = "HTTP/1.0 200 ";
	assertEqual(ok, exchangeBytes(host.port(), request + "\r\n").substr(0, ok.size()));
	assertEqual(ok, exchangeBytes(host.port(), request + "Host:\r\n\r\n").substr(0, ok.size()));

	// A page of another site gets nothing from any route, and changes nothing.
	Poco::Net::NameValueCollection headers;
	headers.set("Host", "site.example:" + std::to_string(host.port()));
	const std::string body = "{\"model\":\"m2\"}";
	for (const std::string route: {"health", "models", "providers", "config", "chat/stream", "chat/cancel", "key", "sessions"})
	{
		for (const Answer& refused: {host.send("GET", route, "", "root", true, headers), host.send("POST", route, body, "root", true, headers)})
		{
			assertEqual(403, refused.status);
			assertEqual(std::string("forbidden"), refused.json()->getValue<std::string>("error"));
			assertEqual(std::string("the host of the request is not one of ChatEndpoint::Params::allowedHosts"), refused.json()->getValue<std::string>("detail"));
		}
	}
	assertEqual(std::string("m1"), service.model());
}


void ChatServiceTest::testEndpointParamsByPosition()
{
	// An application may give the settings by position, so a setting is only
	// added at the end: the fifth one is the origins, not the host names.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	const ChatEndpoint::Params params{4096, 1024, std::chrono::seconds(5), false, {"https://app.example"}};
	const ChatEndpoint endpoint(service, params);
	assertEqual(std::string(), unexpected(200, endpoint, {{"localhost", "https://app.example"}}));
}


void ChatServiceTest::testEndpointOwnPage()
{
	// A page of the host the request is sent to: of the same name and port,
	// where the scheme tells the port that is not named.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.allowedHosts = {"chat.example"};
	const ChatEndpoint endpoint(service, params);
	assertEqual(std::string(), unexpected(200, endpoint, {
		{"chat.example", "http://chat.example"},
		{"chat.example:80", "http://chat.example"},
		{"Chat.Example.", "HTTP://chat.example:80"},
		{"chat.example:8080", "http://chat.example:8080"},
		{"[::1]:8080", "http://[::1]:8080"},
		// Behind a proxy that ends TLS.
		{"chat.example", "https://chat.example"},
		{"chat.example:443", "https://chat.example"},
		{"chat.example:8443", "https://chat.example:8443"}
	}));
	assertEqual(std::string(), unexpected(403, endpoint, {
		{"chat.example", "http://site.example"},
		{"chat.example", "http://chat.example.site.example"},
		{"chat.example", "http://chat.example:8080"},
		{"chat.example:8080", "http://chat.example"},
		{"chat.example:80", "https://chat.example"},
		{"chat.example:443", "http://chat.example"},
		{"[::1]:8080", "http://[::2]:8080"},
		{"127.0.0.1", "http://localhost"},
		{"chat.example", "app://chat.example"},
		{"chat.example", "chat.example"},
		{"chat.example", "://chat.example"},
		{"chat.example", "http://user@chat.example"},
		{"chat.example", "http://chat.example/"},
		{"chat.example", "http://chat.example http://site.example"},
		{"chat.example", "null"},
		// Without a Host header there is no page of the host.
		{"", "http://chat.example"},
		{"", "http://"}
	}));

	// Over a secure connection, only a page that came over one.
	assertEqual(std::string(), unexpected(200, endpoint, {
		{"chat.example", "", true},
		{"chat.example", "https://chat.example", true},
		{"chat.example:443", "HTTPS://chat.example", true},
		{"chat.example:8443", "https://chat.example:8443", true}
	}));
	assertEqual(std::string(), unexpected(403, endpoint, {
		{"chat.example", "http://chat.example", true},
		{"chat.example:80", "http://chat.example", true},
		{"chat.example:443", "http://chat.example:443", true},
		{"chat.example:8443", "http://chat.example:8443", true},
		{"chat.example", "https://chat.example:8443", true},
		{"chat.example", "https://site.example", true}
	}));

	// An allowed origin is taken as it is, whatever host the request is sent
	// to, but not to a name of another site.
	params.allowedOrigins = {"http://ui.example:8080"};
	const ChatEndpoint allowing(service, params);
	assertEqual(std::string(), unexpected(200, allowing, {
		{"chat.example", "http://ui.example:8080"},
		{"chat.example", "http://UI.example:8080", true},
		{"127.0.0.1:9000", "http://ui.example:8080"},
		{"", "http://ui.example:8080"}
	}));
	assertEqual(std::string(), unexpected(403, allowing, {
		{"chat.example", "http://ui.example"},
		{"site.example", "http://ui.example:8080"}
	}));
}


void ChatServiceTest::testEndpointOverTLS()
{
	// The endpoint knows from the connection that a request came over https,
	// and takes no page of its host that did not.
#if defined(POCO_AI_TEST_NETSSL)
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	const ChatEndpoint endpoint(service);
	const std::string pem = Poco::Environment::get("POCO_BASE") + "/NetSSL_OpenSSL/testsuite/any.pem";
	Poco::Net::Context::Ptr pServerContext = new Poco::Net::Context(Poco::Net::Context::TLS_SERVER_USE, "", "", "", Poco::Net::Context::VERIFY_NONE);
	pServerContext->useCertificate(Poco::Crypto::X509Certificate(pem));
	pServerContext->usePrivateKey(Poco::Crypto::EVPPKey("", pem, "secret"));
	const Poco::Net::Context::Ptr pClientContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
	constexpr int BACKLOG = 64;
	Poco::Net::SecureServerSocket socket(Poco::Net::SocketAddress("127.0.0.1", 0), BACKLOG, pServerContext);
	Poco::ThreadPool threadPool;
	Poco::Net::HTTPServer server(new EndpointFactory(endpoint), threadPool, socket, new Poco::Net::HTTPServerParams);
	server.start();
	const Poco::UInt16 port = socket.address().port();
	std::vector<int> statuses;
	for (const std::string& scheme: {std::string("https"), std::string("http")})
	{
		Poco::Net::HTTPSClientSession session("127.0.0.1", port, pClientContext);
		session.setTimeout(SESSION_TIMEOUT);
		Poco::Net::HTTPRequest request(Poco::Net::HTTPRequest::HTTP_GET, "/api/ai/models", Poco::Net::HTTPMessage::HTTP_1_1);
		request.set("Origin", scheme + "://127.0.0.1:" + std::to_string(port));
		session.sendRequest(request);
		Poco::Net::HTTPResponse response;
		std::string body;
		Poco::StreamCopier::copyToString(session.receiveResponse(response), body);
		statuses.push_back(static_cast<int>(response.getStatus()));
	}
	server.stopAll(true);
	threadPool.joinAll();
	assertEqual(200, statuses[0]);
	assertEqual(403, statuses[1]);
#endif
}


void ChatServiceTest::testEndpointLogsSender()
{
	// Who sets the application up finds in the log which host or origin was
	// refused, in one line whatever the client sent.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.loggerName = "ChatServiceTest.EndpointLogsSender";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	const int level = logger.getLevel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_DEBUG);
	const ChatEndpoint endpoint(service, params);
	const int taken = statusFor(endpoint, {"localhost:8080", "http://localhost:8080"});
	const int noHost = statusFor(endpoint, {"site.example\nforged", ""});
	const int noOrigin = statusFor(endpoint, {"localhost:8080", "https://site.example\nforged"});
	const std::vector<std::string> texts = pCollector->texts();
	logger.setLevel(level);
	logger.setChannel(pChannel);

	assertEqual(200, taken);
	assertEqual(403, noHost);
	assertEqual(403, noOrigin);
	assertEqual(2u, static_cast<unsigned>(texts.size()));
	assertEqual(std::string("AI chat request refused: its host \"site.example\\nforged\" is not one of ChatEndpoint::Params::allowedHosts"), texts[0]);
	assertEqual(std::string("AI chat request refused: its origin \"https://site.example\\nforged\" is not one of ChatEndpoint::Params::allowedOrigins, nor that of a page of its host \"localhost:8080\""), texts[1]);
}


void ChatServiceTest::testEndpointRefusals()
{
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.maxBodySize = 64;
	params.maxChatBodySize = 256;
	Host host(service, params);

	assertEqual(404, host.send("GET", "sessions").status);
	assertTrue(!ChatEndpoint::isRoute("sessions"));
	assertTrue(ChatEndpoint::isRoute("chat/stream"));
	// The key of a provider goes by the name POST config gives it.
	assertTrue(ChatEndpoint::isRoute("key"));
	assertTrue(!ChatEndpoint::isRoute("token"));
	assertEqual(413, host.send("POST", "models", "{\"model\":\"" + std::string(100, 'm') + "\"}", "root", true).status);
	assertEqual(413, host.send("POST", "chat/stream", "{\"messages\":[{\"role\":\"user\",\"content\":\"" + std::string(300, 'x') + "\"}]}").status);
	assertEqual(400, host.send("POST", "models", "[1]", "root", true).status);
	assertEqual(400, host.send("POST", "models", "{\"model\":7}", "root", true).status);
	// The size of a body in chunks shows only as it comes.
	const std::string chunk = "{\"model\":\"" + std::string(100, 'm') + "\"}";
	const std::string answer = exchangeBytes(host.port(), "POST /api/ai/models HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nX-User: root\r\nX-Manage: 1\r\n"
		"Content-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n" + Poco::NumberFormatter::formatHex(static_cast<Poco::UInt64>(chunk.size())) + "\r\n" + chunk + "\r\n0\r\n\r\n");
	assertEqual(std::string("HTTP/1.1 413 "), answer.substr(0, 13));
	const Answer notAllowed = host.send("DELETE", "models", "", "root", true);
	assertEqual(405, notAllowed.status);
	// The error follows from the status, the detail tells why.
	assertEqual(std::string("method not allowed"), notAllowed.json()->getValue<std::string>("error"));
	assertEqual(std::string("the route takes GET, POST"), notAllowed.json()->getValue<std::string>("detail"));

	// It also names the methods of the route.
	const std::vector<std::pair<std::string, std::string>> methods = {
		{"health", "GET"},
		{"chat/stream", "POST"},
		{"chat/cancel", "POST"},
		{"models", "GET, POST"},
		{"providers", "GET, POST"},
		{"config", "GET, POST"},
		{"key", "POST"}
	};
	for (const auto& [route, allowed]: methods)
	{
		const Answer refused = host.send("DELETE", route, "", "root", true);
		assertEqual(405, refused.status);
		assertEqual(allowed, refused.headers.get("Allow", ""));
	}

	// The largest limit there is refuses no body.
	params.maxBodySize = std::numeric_limits<std::size_t>::max();
	params.maxChatBodySize = std::numeric_limits<std::size_t>::max();
	Host unlimited(service, params);
	assertEqual(200, unlimited.send("POST", "models", "{\"model\":\"m1\"}", "root", true).status);
	assertEqual(200, unlimited.send("POST", "chat/stream", HELLO).status);
}


void ChatServiceTest::testEndpointMaxMessages()
{
	// Many short messages take far more memory than their text: their number
	// has a limit of its own.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	const auto body = [](std::size_t messages)
	{
		std::string text("{\"messages\":[");
		for (std::size_t i = 0; i < messages; ++i) text += "{\"role\":\"user\",\"content\":\"\"},";
		text.back() = ']';
		return text + "}";
	};
	ChatEndpoint::Params params;
	const std::size_t limit = params.maxMessages;
	{
		Host host(service, params);
		assertEqual(200, host.send("POST", "chat/stream", body(limit)).status);
		const std::size_t calls = pState->called().size();
		const Answer refused = host.send("POST", "chat/stream", body(limit + 1));
		assertEqual(413, refused.status);
		assertEqual(std::string("the request has more messages than the limit"), refused.json()->getValue<std::string>("detail"));
		assertEqual(calls, pState->called().size());
	}
	params.maxMessages = 2;
	Host host(service, params);
	assertEqual(200, host.send("POST", "chat/stream", body(2)).status);
	assertEqual(413, host.send("POST", "chat/stream", body(3)).status);
}


void ChatServiceTest::testEndpointMalformed()
{
	// A query or chunks that break the rules are the client's mistake: 400,
	// and no error in the log.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.loggerName = "ChatServiceTest.EndpointMalformed";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	Host host(service, params);

	const std::string caller = " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nX-User: root\r\nX-Manage: 1\r\n";
	const std::string empty = caller + "Content-Length: 0\r\n\r\n";
	const std::string chunked = caller + "Content-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n";
	const std::string uriDetail("the URI of the request is malformed");
	const std::string chunkDetail("the chunks of the body are malformed");
	const std::vector<std::pair<std::string, std::string>> requests = {
		{"chat/cancel?chat=50%" + empty, uriDetail},
		{"chat/cancel?rate=100%&chat=c1" + empty, uriDetail},
		// A size that is no number, a chunk and a trailer without the right
		// end.
		{"chat/stream" + chunked + "zz\r\n", chunkDetail},
		{"chat/stream" + chunked + "2\r\n{}xx", chunkDetail},
		{"chat/stream" + chunked + "2\r\n{}\r\n0\r\nX-Trailer: 1\n", chunkDetail},
		{"models" + chunked + "zz\r\n", chunkDetail}
	};
	std::vector<std::string> answers;
	for (const auto& request: requests) answers.push_back(exchangeBytes(host.port(), "POST /api/ai/" + request.first));
	const std::vector<std::string> texts = pCollector->texts();
	logger.setChannel(pChannel);

	for (std::size_t i = 0; i < requests.size(); ++i)
	{
		assertEqual(std::string("HTTP/1.1 400 "), answers[i].substr(0, 13));
		assertTrue(answers[i].find(requests[i].second) != std::string::npos);
	}
	assertTrue(texts.empty());
}


void ChatServiceTest::testEndpointHeartbeat()
{
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.heartbeat = 50ms;
	Host host(service, params);

	Poco::Net::HTTPClientSession session("127.0.0.1", host.port());
	session.setTimeout(SESSION_TIMEOUT);
	Poco::Net::HTTPRequest request("POST", "/api/ai/chat/stream", Poco::Net::HTTPMessage::HTTP_1_1);
	request.set("X-User", "alice");
	request.setContentType("application/json");
	request.setContentLength(static_cast<std::streamsize>(HELLO.size()));
	session.sendRequest(request) << HELLO;
	Poco::Net::HTTPResponse response;
	std::istream& in = session.receiveResponse(response);
	// While the model works, comments keep the stream alive.
	std::string line;
	bool working = false;
	while (!working && std::getline(in, line)) working = line == ": working";
	assertTrue(working);
	assertEqual(1, service.cancel("alice", "c1"));
	std::string rest;
	Poco::StreamCopier::copyToString(in, rest);
	assertTrue(rest.find("data: [DONE]") != std::string::npos);
}


void ChatServiceTest::testEndpointBodyBrokeOff()
{
	// A body that ends before its Content-Length is refused, even when what
	// came is a whole object.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), fakeParams(pState));
	Host host(service);
	const std::string body = "{\"model\":\"m2\"}";
	std::ostringstream text;
	text << "POST /api/ai/models HTTP/1.1\r\nHost: 127.0.0.1\r\nX-User: root\r\nX-Manage: 1\r\nContent-Type: application/json\r\n";
	text << "Content-Length: " << body.size() + 50 << "\r\n\r\n" << body;
	const std::string bytes = text.str();
	Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", host.port()));
	socket.setReceiveTimeout(MAX_WAIT);
	socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	socket.shutdownSend();
	Poco::Net::SocketStream stream(socket);
	Poco::Net::HTTPResponse response;
	response.read(stream);
	assertEqual(400, static_cast<int>(response.getStatus()));
	assertEqual(std::string("m1"), service.model());
}


void ChatServiceTest::testEndpointBodyFailed()
{
	// A connection that fails while the body comes, mostly as the client has
	// gone away, is no failure of the server: 400, and no error in the log.
	const std::string loggerName("ChatServiceTest.EndpointBodyFailed");
	Poco::Logger& logger = Poco::Logger::get(loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_ERROR);
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.loggerName = loggerName;
	ChatEndpoint endpoint(service, params);
	ChatEndpoint::Caller user;
	user.identity.principal = "alice";
	user.identity.authenticated = true;

	std::vector<std::string> replies;
	const auto answer = [&endpoint, &user, &replies](const Poco::Exception& exc)
	{
		RecordingResponse response;
		FailingRequest request(Poco::Net::HTTPRequest::HTTP_POST, response, exc);
		endpoint.handle("chat/stream", request, response, user);
		replies.push_back(std::to_string(static_cast<int>(response.getStatus())) + " " + parse(response.body)->optValue<std::string>("detail", ""));
	};
	answer(Poco::Net::ConnectionResetException("192.0.2.1:5000"));
	answer(Poco::Net::NetException("Socket is not connected"));
	answer(Poco::TimeoutException());
	const std::size_t logged = pCollector->texts().size();
	// A host may read the body from elsewhere, such as a file.
	answer(Poco::IOException("Input/output error"));
	answer(Poco::ReadFileException("/srv/chat/body"));
	const std::size_t failed = pCollector->texts().size();
	logger.setLevel(Poco::Message::PRIO_DEBUG);
	answer(Poco::Net::ConnectionAbortedException("192.0.2.1:5001"));
	logger.setChannel(pChannel);
	assertEqual(std::string("400 the body broke off"), replies[0]);
	assertEqual(std::string("400 the body broke off"), replies[1]);
	assertEqual(std::string("400 the body did not come in time"), replies[2]);
	assertEqual(static_cast<std::size_t>(0), logged);
	// Any other failure is still one of the server.
	assertEqual(std::string("500 "), replies[3]);
	assertEqual(std::string("500 "), replies[4]);
	assertEqual(static_cast<std::size_t>(2), failed);
	// The reason is in the log at the level debug.
	assertEqual(std::string("400 the body broke off"), replies[5]);
	assertEqual(static_cast<std::size_t>(3), pCollector->texts().size());
	assertTrue(pCollector->texts().back().find("192.0.2.1:5001") != std::string::npos);
}


void ChatServiceTest::testStaleConnectionFailure()
{
	// A call that began before the settings changed, and then cannot connect,
	// tells nothing of the present settings.
	auto pState = std::make_shared<FakeState>();
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	pState->holdCall = true;
	pState->connectFails = true;
	Array conversation = conversationOf("hi");
	Events events;
	std::thread turn([&]()
		{
			service.chat(conversation, who("alice"), "c1", events.sink());
		});
	const bool started = pState->started.tryWait(MAX_WAIT_MILLISECONDS);
	if (started)
	{
		ollama.timeout = 7s;
		service.configure({ollama});
	}
	pState->releaseCall.set();
	turn.join();
	assertTrue(started);
	assertEqual(std::string("error,done"), events.types());
	assertEqual(std::string("provider_unreachable"), events.list[0]->getValue<std::string>("code"));
	assertTrue(!service.providerStatus()[0].probed);
}


void ChatServiceTest::testLateConnectionFailure()
{
	// A call that cannot connect tells nothing of a server that another
	// caller has found meanwhile.
	auto pState = std::make_shared<FakeState>();
	pState->unreachable.insert("http://a:11434/v1");
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ollama.baseUrl = "http://[server]:11434/v1";
	ollama.servers = {"a", "b"};
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	assertEqual(std::string("http://b:11434/v1"), service.retry("ollama").detail);
	pState->holdCall = true;
	pState->connectFails = true;
	Array conversation = conversationOf("hi");
	Events events;
	std::thread turn([&service, &conversation, &events]()
		{
			service.chat(conversation, who("alice"), "c1", events.sink());
		});
	const bool started = pState->started.tryWait(MAX_WAIT_MILLISECONDS);
	{
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		pState->unreachable = {"http://b:11434/v1"};
	}
	const std::string found = service.retry("ollama").detail;
	pState->releaseCall.set();
	turn.join();
	assertTrue(started);
	assertEqual(std::string("http://a:11434/v1"), found);
	assertEqual(std::string("error,done"), events.types());
	const ProviderStatus status = service.providerStatus()[0];
	assertTrue(status.reachable);
	assertEqual(found, status.detail);
}


void ChatServiceTest::testStaleAnswer()
{
	// A call that began before the settings changed, and is then answered,
	// tells nothing of the present settings.
	auto pState = std::make_shared<FakeState>();
	ProviderSettings ollama = entry("ollama", true, {"m1"});
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({ollama}), fakeParams(pState));
	pState->holdCall = true;
	Array conversation = conversationOf("hi");
	Events events;
	std::thread turn([&]()
		{
			service.chat(conversation, who("alice"), "c1", events.sink());
		});
	const bool started = pState->started.tryWait(MAX_WAIT_MILLISECONDS);
	ollama.baseUrl = "http://elsewhere.test/v1";
	{
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		pState->unreachable.insert(ollama.baseUrl);
	}
	service.configure({ollama});
	const ProviderStatus present = service.retry("ollama");
	pState->releaseCall.set();
	turn.join();
	assertTrue(started);
	assertTrue(!present.reachable);
	assertEqual(std::string("text,done"), events.types());
	const ProviderStatus status = service.providerStatus()[0];
	assertTrue(status.probed && !status.reachable);
}


void ChatServiceTest::testEndpointHeartbeatBounds()
{
	// A heartbeat of zero or less sends no comment, one below the minimum no
	// more than one in 10 milliseconds, and the longest none so soon.
	for (const std::chrono::milliseconds heartbeat: {0ms, -1ms, std::chrono::milliseconds::min(), 1ms, std::chrono::milliseconds::max()})
	{
		auto pState = std::make_shared<FakeState>();
		pState->block = true;
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
		ChatEndpoint::Params params;
		params.heartbeat = heartbeat;
		Host host(service, params);

		Poco::Net::HTTPClientSession session("127.0.0.1", host.port());
		session.setTimeout(SESSION_TIMEOUT);
		Poco::Net::HTTPRequest request("POST", "/api/ai/chat/stream", Poco::Net::HTTPMessage::HTTP_1_1);
		request.set("X-User", "alice");
		request.setContentType("application/json");
		request.setContentLength(static_cast<std::streamsize>(HELLO.size()));
		session.sendRequest(request) << HELLO;
		Poco::Net::HTTPResponse response;
		std::istream& in = session.receiveResponse(response);
		std::string line;
		std::getline(in, line);
		assertEqual(std::string(": connected"), line);
		assertTrue(pState->started.tryWait(MAX_WAIT_MILLISECONDS));
		if (heartbeat == 1ms)
		{
			// The comments of a fifth of a second.
			int comments = 0;
			const Poco::Timestamp reading;
			while (reading.elapsed() < 200000 && std::getline(in, line))
			{
				if (line == ": working") ++comments;
			}
			assertTrue(comments > 0);
			assertTrue(comments <= static_cast<int>(reading.elapsed() / 10000) + 2);
		}
		assertEqual(1, service.cancel("alice", "c1"));
		std::string rest;
		Poco::StreamCopier::copyToString(in, rest);
		if (heartbeat != 1ms) assertTrue(rest.find(": working") == std::string::npos);
		assertTrue(rest.find("data: [DONE]") != std::string::npos);
	}
}


void ChatServiceTest::testEndpointErrorClientGone()
{
	// An error reply that cannot be sent, as the client has gone away, is
	// dropped: handle() throws nothing, whatever the error.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint endpoint(service);
	ChatEndpoint::Caller manager;
	manager.identity.principal = "root";
	manager.identity.authenticated = true;
	manager.canManage = true;
	struct Case
	{
		std::string method;
		std::string route;
		std::string body;
		int status;
	};
	const Case cases[] = {
		{Poco::Net::HTTPRequest::HTTP_GET, "chat/stream", "", 405},
		{Poco::Net::HTTPRequest::HTTP_POST, "models", "{\"model\":\"\"}", 400},
		{Poco::Net::HTTPRequest::HTTP_POST, "providers", "{\"provider\":\"nope\"}", 404},
		{Poco::Net::HTTPRequest::HTTP_GET, "sessions", "", 404}
	};
	for (const Case& c: cases)
	{
		GoneResponse response;
		BareRequest request(c.method, c.body, response);
		try
		{
			endpoint.handle(c.route, request, response, manager);
		}
		catch (...)
		{
			fail("handle() threw for " + c.method + " " + c.route);
		}
		assertEqual(1, response.tries);
		assertEqual(c.status, static_cast<int>(response.getStatus()));
	}
}


void ChatServiceTest::testEndpointErrorDetail()
{
	// An unexpected failure gets 500 with its text for a caller who can manage
	// the chat, and without it for any other caller.
	auto pState = std::make_shared<FakeState>();
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint endpoint(service);
	ChatEndpoint::Caller user;
	user.identity.principal = "alice";
	user.identity.authenticated = true;
	ChatEndpoint::Caller manager = user;
	manager.canManage = true;

	RecordingResponse userResponse;
	FailingRequest userRequest(Poco::Net::HTTPRequest::HTTP_POST, userResponse);
	endpoint.handle("chat/stream", userRequest, userResponse, user);
	assertEqual(500, static_cast<int>(userResponse.getStatus()));
	const Object::Ptr pUserReply = parse(userResponse.body);
	assertEqual(std::string("internal error"), pUserReply->getValue<std::string>("error"));
	assertTrue(!pUserReply->has("detail"));

	RecordingResponse managerResponse;
	FailingRequest managerRequest(Poco::Net::HTTPRequest::HTTP_POST, managerResponse);
	endpoint.handle("chat/stream", managerRequest, managerResponse, manager);
	assertEqual(500, static_cast<int>(managerResponse.getStatus()));
	assertTrue(parse(managerResponse.body)->getValue<std::string>("detail").find("/srv/chat") != std::string::npos);
}


void ChatServiceTest::testEndpointTraceOnlyInLog()
{
	// Nor does a reply of the endpoint have the stack trace of an exception,
	// not even one to a caller who can manage the chat.
	ChatEndpoint::Params params;
	params.loggerName = "ChatServiceTest.EndpointTraceOnlyInLog";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	ChatEndpoint::Caller manager;
	manager.identity.principal = "root";
	manager.identity.authenticated = true;
	manager.canManage = true;
	const auto reply = [&params, &manager](const std::string& route, const std::function<void ()>& store)
		// The status and the detail of the reply when the host stores the
		// model that the request selects.
	{
		ChatService::Params serviceParams = fakeParams(std::make_shared<FakeState>());
		serviceParams.store = [&store](const ChatSettings&) { store(); };
		ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), serviceParams);
		const ChatEndpoint endpoint(service, params);
		RecordingResponse response;
		BareRequest request(Poco::Net::HTTPRequest::HTTP_POST, "{\"model\":\"m2\"}", response);
		endpoint.handle(route, request, response, manager);
		return std::to_string(static_cast<int>(response.getStatus())) + " " + parse(response.body)->optValue<std::string>("detail", "without detail");
	};
	const std::string noRoute = reply("sessions" + TRACE, []() {});
	const std::string invalid = reply("models", []() { throw Poco::InvalidArgumentException("no such model" + TRACE); });
	const std::string notFound = reply("models", []() { throw Poco::NotFoundException("no volume" + TRACE); });
	const std::string onlyTrace = reply("models", []() { throw Poco::NotFoundException(TRACE); });
	const std::size_t refusedTraces = countTraces(pCollector->texts());
	const std::string failed = reply("models", []() { throw Poco::WriteFileException("/srv/chat" + TRACE); });
	const std::string failedStandard = reply("models", []() { throw std::runtime_error("no space left" + TRACE); });
	const std::size_t failedTraces = countTraces(pCollector->texts());
	logger.setChannel(pChannel);

	assertEqual(std::string("404 no route sessions"), noRoute);
	assertEqual(std::string("400 no such model"), invalid);
	assertEqual(std::string("404 no volume"), notFound);
	assertEqual(std::string("404 without detail"), onlyTrace);
	assertEqual(static_cast<std::size_t>(0), refusedTraces);
	assertEqual(std::string("500 Cannot write file: /srv/chat"), failed);
	assertEqual(std::string("500 no space left"), failedStandard);
	assertEqual(static_cast<std::size_t>(2), failedTraces);
}


void ChatServiceTest::testEndpointUnknownException()
{
	// An exception that is no std::exception gets a reply as well, and leaves
	// the endpoint neither from a hook of the host nor from the response.
	auto pState = std::make_shared<FakeState>();
	ChatService::Params params = fakeParams(pState);
	params.store = [](const ChatSettings&) { throw 42; };
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), params);
	ChatEndpoint endpoint(service);
	ChatEndpoint::Caller manager;
	manager.identity.principal = "root";
	manager.identity.authenticated = true;
	manager.canManage = true;
	const std::string body("{\"model\":\"m2\"}");

	RecordingResponse response;
	BareRequest request(Poco::Net::HTTPRequest::HTTP_POST, body, response);
	endpoint.handle("models", request, response, manager);
	assertEqual(500, static_cast<int>(response.getStatus()));
	assertEqual(std::string("internal error"), parse(response.body)->getValue<std::string>("error"));
	assertEqual(std::string("unknown exception"), parse(response.body)->getValue<std::string>("detail"));
	assertEqual(std::string("m1"), service.model());

	ThrowingResponse throwing;
	BareRequest again(Poco::Net::HTTPRequest::HTTP_POST, body, throwing);
	endpoint.handle("models", again, throwing, manager);
	assertTrue(throwing.body.empty());
}


void ChatServiceTest::testLogOfServerText()
{
	// What a model server says cannot pass for another entry of the log.
	CannedServer server(CannedServer::makeResponse(500, "text/plain", "no\r\nAI chat uses the provider evil\n\x1b[31mred"));
	const std::string loggerName("ChatServiceTest.LogOfServerText");
	Poco::Logger& logger = Poco::Logger::get(loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_INFORMATION);
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = server.baseUrl();
	ChatService::Params params;
	params.loggerName = loggerName;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab}), params);
	assertTrue(!service.retry("lab").reachable);
	logger.setChannel(pChannel);
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("red") != std::string::npos);
	assertTrue(std::none_of(texts[0].begin(), texts[0].end(), [](unsigned char c) { return c < 0x20; }));
}


void ChatServiceTest::testLogOfHostText()
{
	// Nor can the text of an exception that a hook of the host throws, which
	// may quote a request.
	ChatEndpoint::Params params;
	params.loggerName = "ChatServiceTest.LogOfHostText";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_ERROR);
	ChatService::Params serviceParams = fakeParams(std::make_shared<FakeState>());
	serviceParams.store = [](const ChatSettings&) { throw Poco::WriteFileException("/srv/chat\nforged"); };
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), serviceParams);
	const ChatEndpoint endpoint(service, params);
	ChatEndpoint::Caller manager;
	manager.identity.principal = "root";
	manager.identity.authenticated = true;
	manager.canManage = true;
	RecordingResponse response;
	BareRequest request(Poco::Net::HTTPRequest::HTTP_POST, "{\"model\":\"m2\"}", response);
	endpoint.handle("models", request, response, manager);
	logger.setChannel(pChannel);
	assertEqual(500, static_cast<int>(response.getStatus()));
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].starts_with("AI chat request models failed: Cannot write file: /srv/chat\\nforged"));
	assertTrue(texts[0].find('\n') == std::string::npos);
}


void ChatServiceTest::testAskingLogChannel()
{
	// The service holds no lock while it logs a change of its settings: the
	// log channel of the host may be slow, or ask the service.
	const std::string loggerName("ChatServiceTest.AskingLogChannel");
	Poco::Logger& logger = Poco::Logger::get(loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<AskingChannel> pAsking = new AskingChannel;
	ChatService::Params params = fakeParams(std::make_shared<FakeState>());
	params.loggerName = loggerName;
	const auto pService = std::make_shared<ChatService>(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1", "m2"})}), params);
	pAsking->ask(pService);
	logger.setChannel(pAsking);
	logger.setLevel(Poco::Message::PRIO_INFORMATION);
	pService->selectModel("m2");
	logger.setChannel(pChannel);
	assertTrue(pAsking->answered());
}


void ChatServiceTest::testThrowingLogChannel()
{
	// A log that cannot be written costs the chat no turn, no change and no
	// reply.
	const std::string loggerName("ChatServiceTest.ThrowingLogChannel");
	Poco::Logger& logger = Poco::Logger::get(loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	logger.setChannel(new ThrowingChannel);
	logger.setLevel(Poco::Message::PRIO_INFORMATION);
	auto pState = std::make_shared<FakeState>();
	pState->unreachable.insert("http://lab.test/v1");
	std::atomic<bool> storeFails(false);
	ChatService::Params params = fakeParams(pState);
	params.loggerName = loggerName;
	params.store = [&storeFails](const ChatSettings&)
	{
		if (storeFails) throw std::runtime_error("no space left");
	};
	ProviderSettings lab = entry("lab", true);
	lab.baseUrl = "http://lab.test/v1";
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({lab, entry("ollama", true, {"m1", "m2"})}), params);

	// The service logs that the provider does not answer.
	Array conversation = conversationOf("hi");
	Events events;
	service.chat(conversation, who("alice"), "c1", events.sink());
	// The endpoint logs the detail of the failure.
	ChatEndpoint::Params endpointParams;
	endpointParams.loggerName = loggerName;
	Host host(service, endpointParams);
	const Answer turn = host.send("POST", "chat/stream", HELLO);
	// The service logs the change, and the endpoint what it did not expect.
	const Answer change = host.send("POST", "providers", "{\"provider\":\"ollama\"}", "root", true);
	storeFails = true;
	const Answer failure = host.send("POST", "models", "{\"model\":\"m2\"}", "root", true);
	logger.setChannel(pChannel);

	assertEqual(std::string("error,done"), events.types());
	assertEqual(200, turn.status);
	assertEqual(2u, static_cast<unsigned>(streamEvents(turn.body).size()));
	assertTrue(turn.body.find("data: [DONE]") != std::string::npos);
	assertEqual(200, change.status);
	assertEqual(std::string("ollama"), service.provider());
	assertEqual(500, failure.status);
	assertEqual(std::string("no space left"), failure.json()->getValue<std::string>("detail"));
}


void ChatServiceTest::testEndpointClientGone()
{
	auto pState = std::make_shared<FakeState>();
	pState->block = true;
	ChatService service(std::make_shared<ToolRegistry>(), settingsOf({entry("ollama", true, {"m1"})}), fakeParams(pState));
	ChatEndpoint::Params params;
	params.heartbeat = 20ms;
	Host host(service, params);

	{
		Poco::Net::HTTPClientSession session("127.0.0.1", host.port());
		session.setTimeout(SESSION_TIMEOUT);
		Poco::Net::HTTPRequest request("POST", "/api/ai/chat/stream", Poco::Net::HTTPMessage::HTTP_1_1);
		request.set("X-User", "alice");
		request.setContentType("application/json");
		request.setContentLength(static_cast<std::streamsize>(HELLO.size()));
		session.sendRequest(request) << HELLO;
		Poco::Net::HTTPResponse response;
		std::istream& in = session.receiveResponse(response);
		std::string line;
		std::getline(in, line);
		assertEqual(std::string(": connected"), line);
		assertTrue(pState->started.tryWait(MAX_WAIT_MILLISECONDS));
		session.reset();
	}
	// The stream fails on its next comment, and the turn nobody reads ends.
	assertTrue(waitFor([&pState]() { return pState->cancelled.load() == 1; }));
}


void ChatServiceTest::setUp()
{
}


void ChatServiceTest::tearDown()
{
}


CppUnit::Test* ChatServiceTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ChatServiceTest");

	CppUnit_addTest(pSuite, ChatServiceTest, testTurn);
	CppUnit_addTest(pSuite, ChatServiceTest, testToolCall);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancellableApprover);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelWhileApproving);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelFromAbort);
	CppUnit_addTest(pSuite, ChatServiceTest, testNoProvider);
	CppUnit_addTest(pSuite, ChatServiceTest, testModels);
	CppUnit_addTest(pSuite, ChatServiceTest, testLongestTimes);
	CppUnit_addTest(pSuite, ChatServiceTest, testModelsKept);
	CppUnit_addTest(pSuite, ChatServiceTest, testModelsKeptWithoutListing);
	CppUnit_addTest(pSuite, ChatServiceTest, testNoModel);
	CppUnit_addTest(pSuite, ChatServiceTest, testFailover);
	CppUnit_addTest(pSuite, ChatServiceTest, testModelsOfAnotherServer);
	CppUnit_addTest(pSuite, ChatServiceTest, testTurnsDuringRetries);
	CppUnit_addTest(pSuite, ChatServiceTest, testSettingsChangeDuringListing);
	CppUnit_addTest(pSuite, ChatServiceTest, testSettingsChangeDuringTurns);
	CppUnit_addTest(pSuite, ChatServiceTest, testOtherProviderChanges);
	CppUnit_addTest(pSuite, ChatServiceTest, testServerKept);
	CppUnit_addTest(pSuite, ChatServiceTest, testProviderWithoutListing);
	CppUnit_addTest(pSuite, ChatServiceTest, testListingRefused);
	CppUnit_addTest(pSuite, ChatServiceTest, testAnswerClearsFailure);
	CppUnit_addTest(pSuite, ChatServiceTest, testErrorAnswerClearsFailure);
	CppUnit_addTest(pSuite, ChatServiceTest, testThrowingHooks);
	CppUnit_addTest(pSuite, ChatServiceTest, testFailureDetail);
	CppUnit_addTest(pSuite, ChatServiceTest, testTraceOnlyInLog);
	CppUnit_addTest(pSuite, ChatServiceTest, testProviderDetail);
	CppUnit_addTest(pSuite, ChatServiceTest, testOneProbeAtATime);
	CppUnit_addTest(pSuite, ChatServiceTest, testTurnsWaitForAnswer);
	CppUnit_addTest(pSuite, ChatServiceTest, testTurnsWaitForFailure);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelWaitingTurn);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelAskingTurn);
	CppUnit_addTest(pSuite, ChatServiceTest, testSettingsChangeDuringWait);
	CppUnit_addTest(pSuite, ChatServiceTest, testProbeOfChangedSettings);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancel);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelOwnTurn);
	CppUnit_addTest(pSuite, ChatServiceTest, testSharedCancellation);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelSearch);
	CppUnit_addTest(pSuite, ChatServiceTest, testCancelListing);
	CppUnit_addTest(pSuite, ChatServiceTest, testSelect);
	CppUnit_addTest(pSuite, ChatServiceTest, testModelWithoutProvider);
	CppUnit_addTest(pSuite, ChatServiceTest, testConfigure);
	CppUnit_addTest(pSuite, ChatServiceTest, testKeyStaysAtItsAddress);
	CppUnit_addTest(pSuite, ChatServiceTest, testEnvironmentKey);
	CppUnit_addTest(pSuite, ChatServiceTest, testKeyUrls);
	CppUnit_addTest(pSuite, ChatServiceTest, testRequestMembers);
	CppUnit_addTest(pSuite, ChatServiceTest, testRequestMembersRefused);
	CppUnit_addTest(pSuite, ChatServiceTest, testRequestMembersChange);
	CppUnit_addTest(pSuite, ChatServiceTest, testStoreRefuses);
	CppUnit_addTest(pSuite, ChatServiceTest, testSettingsJSON);
	CppUnit_addTest(pSuite, ChatServiceTest, testDefaultProvider);
	CppUnit_addTest(pSuite, ChatServiceTest, testProbeTimeout);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointHealth);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointStream);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointStreamHTTP10);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointTurnRequest);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointCancel);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointManage);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointRequestMembers);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointKeyAddress);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointCrossSite);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointAllowedHosts);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointParamsByPosition);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointOwnPage);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointOverTLS);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointLogsSender);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointRefusals);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointMaxMessages);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointMalformed);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointHeartbeat);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointHeartbeatBounds);
	CppUnit_addTest(pSuite, ChatServiceTest, testStaleConnectionFailure);
	CppUnit_addTest(pSuite, ChatServiceTest, testLateConnectionFailure);
	CppUnit_addTest(pSuite, ChatServiceTest, testStaleAnswer);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointBodyBrokeOff);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointBodyFailed);
	CppUnit_addTest(pSuite, ChatServiceTest, testProviderKind);
	CppUnit_addTest(pSuite, ChatServiceTest, testTokenLimit);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointIdentity);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointWellFormed);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointFailureDetail);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointErrorClientGone);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointErrorDetail);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointTraceOnlyInLog);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointUnknownException);
	CppUnit_addTest(pSuite, ChatServiceTest, testThrowingLogChannel);
	CppUnit_addTest(pSuite, ChatServiceTest, testLogOfServerText);
	CppUnit_addTest(pSuite, ChatServiceTest, testLogOfHostText);
	CppUnit_addTest(pSuite, ChatServiceTest, testAskingLogChannel);
	CppUnit_addTest(pSuite, ChatServiceTest, testEndpointClientGone);

	return pSuite;
}
