//
// SubscriptionTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SubscriptionTest.h"
#include "MCPTestHelpers.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include <algorithm>
#include <atomic>
#include <list>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::Resource;
using Poco::AI::MCP::ResourceContents;
using Poco::AI::MCP::ResourceTemplate;
using Poco::AI::MCP::Prompt;
using Poco::AI::MCP::RequestContext;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Id = Poco::AI::MCP::Request::Id;
using Poco::JSON::Object;
using Poco::JSON::Array;
using MCPTest::request;
using MCPTest::holdByValue;
using MCPTest::errorCode;
using MCPTest::result;
using MCPTest::code;


namespace
{
	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	class Inbox
		/// Keeps the messages a subscription sends.
	{
	public:
		[[nodiscard]] Server::NotificationSink sink();
		[[nodiscard]] std::vector<Object::Ptr> messages() const;
		[[nodiscard]] std::size_t size() const;
		[[nodiscard]] std::string method(std::size_t index) const;

	private:
		mutable Poco::FastMutex _mutex;
		std::vector<Object::Ptr> _messages;
	};


	Server::NotificationSink Inbox::sink()
	{
		return [this](const Object::Ptr& pMessage)
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			_messages.push_back(pMessage);
		};
	}


	std::vector<Object::Ptr> Inbox::messages() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _messages;
	}


	std::size_t Inbox::size() const
	{
		return messages().size();
	}


	std::string Inbox::method(std::size_t index) const
	{
		return messages().at(index)->optValue<std::string>("method", "");
	}


	void addTool(Server& server, const std::string& name)
	{
		server.registerTool(name, "", nullptr, [](const Object::Ptr&) { return ToolResult(); });
	}


	void addPrompt(Server& server, const std::string& name)
	{
		Prompt prompt;
		prompt.name = name;
		server.registerPrompt(prompt, [](const Object::Ptr&, const RequestContext&) { return Array::Ptr(new Array); });
	}


	void addGrow(Server& server)
		/// Adds a tool that registers the tool its argument names.
	{
		Tool grow;
		grow.name = "grow";
		grow.handler = [&server](const Object::Ptr& pArgs, const RequestContext&)
		{
			addTool(server, pArgs->getValue<std::string>("name"));
			return ToolResult();
		};
		server.registerTool(grow);
	}


	void addResource(Server& server, const std::string& uri)
	{
		Resource resource;
		resource.uri = uri;
		resource.name = uri;
		server.registerResource(resource, [](const std::string&, const RequestContext&) { return ResourceContents(); });
	}


	void buildServer(Server& server)
		/// A server with a tool, a prompt and a resource.
	{
		Poco::AI::MCP::Implementation info;
		info.name = "subscription-server";
		info.version = "1.0.0";
		server.setServerInfo(info);
		addTool(server, "echo");
		addPrompt(server, "greet");
		addResource(server, "test://readme");
	}


	[[nodiscard]] Object::Ptr listenRequest(const Id& id, const std::string& filter)
	{
		return request(id, "subscriptions/listen", parse("{\"notifications\":" + filter + "}"));
	}


	[[nodiscard]] Server::SubscriptionHandle listen(Server& server, Inbox& inbox, const Id& id, const std::string& filter)
		/// Opens a subscription, which the server must take.
	{
		const Server::ListenResult result = server.listen(listenRequest(id, filter), RequestContext(), inbox.sink());
		if (result.reply != nullptr || result.subscription == 0) throw Poco::IllegalStateException("The server did not take the subscription");
		return result.subscription;
	}


	[[nodiscard]] Poco::Dynamic::Var subscriptionId(const Object::Ptr& pMessage)
		/// The id of the subscription a notification belongs to.
	{
		return pMessage->getObject("params")->getObject("_meta")->get(Poco::AI::MCP::META_SUBSCRIPTION_ID);
	}


	[[nodiscard]] bool endsWithItsResult(const Inbox& inbox)
		/// Returns true if the subscription got its result once, as its last
		/// message.
	{
		const std::vector<Object::Ptr> messages = inbox.messages();
		const auto results = std::count_if(messages.begin(), messages.end(), [](const Object::Ptr& pMessage) { return pMessage->has("result"); });
		return results == 1 && messages.back()->has("result");
	}


	[[nodiscard]] std::vector<Object::Ptr> served(Server& server, const std::string& input)
		/// The messages serve() writes for the input.
	{
		std::istringstream in(input);
		std::ostringstream out;
		server.serve(in, out);
		std::vector<Object::Ptr> messages;
		std::istringstream lines(out.str());
		std::string line;
		while (std::getline(lines, line)) messages.push_back(parse(line));
		return messages;
	}
}


SubscriptionTest::SubscriptionTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


SubscriptionTest::~SubscriptionTest() = default;


void SubscriptionTest::testListen()
{
	Server server;
	buildServer(server);
	Inbox inbox;
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());

	// The request stays open: no reply, and the acknowledgement as the first
	// message of the subscription, which carries the id of the request and
	// the notifications the server will send.
	const Server::ListenResult result = server.listen(
		listenRequest(Id(7), "{\"toolsListChanged\":true,\"promptsListChanged\":false,\"resourceSubscriptions\":[\"test://readme\"]}"),
		RequestContext(), inbox.sink());
	assertTrue(result.reply == nullptr);
	assertTrue(!result.full);
	const Server::SubscriptionHandle subscription = result.subscription;
	assertTrue(subscription != 0);
	assertTrue(server.subscribed(subscription));
	assertEqual(static_cast<std::size_t>(1), server.subscriptionCount());

	assertEqual(static_cast<std::size_t>(1), inbox.size());
	const Object::Ptr pAcknowledged = inbox.messages()[0];
	assertEqual(std::string("notifications/subscriptions/acknowledged"), pAcknowledged->getValue<std::string>("method"));
	assertTrue(!pAcknowledged->has("id"));
	assertTrue(subscriptionId(pAcknowledged).isInteger());
	assertEqual(7, subscriptionId(pAcknowledged).convert<int>());
	const Object::Ptr pHonored = pAcknowledged->getObject("params")->getObject("notifications");
	assertTrue(pHonored->getValue<bool>("toolsListChanged"));
	assertTrue(!pHonored->has("promptsListChanged"));
	assertTrue(!pHonored->has("resourcesListChanged"));
	assertEqual(static_cast<std::size_t>(1), pHonored->getArray("resourceSubscriptions")->size());
	assertEqual(std::string("test://readme"), pHonored->getArray("resourceSubscriptions")->getElement<std::string>(0));

	// A string id stays a string, and every subscription has its own handle.
	Inbox other;
	const Server::SubscriptionHandle second = listen(server, other, Id(std::string("7")), "{}");
	assertTrue(second != subscription);
	assertTrue(subscriptionId(other.messages()[0]).isString());
	assertEqual(static_cast<std::size_t>(0),
		other.messages()[0]->getObject("params")->getObject("notifications")->size());
	assertEqual(static_cast<std::size_t>(2), server.subscriptionCount());

	server.unsubscribe(subscription);
	server.unsubscribe(second);
}


void SubscriptionTest::testListChanges()
{
	Server server;
	buildServer(server);
	Inbox tools;
	Inbox all;
	Inbox none;
	const Server::SubscriptionHandle toolsOnly = listen(server, tools, Id(1), "{\"toolsListChanged\":true}");
	const Server::SubscriptionHandle everything = listen(server, all, Id(std::string("all")), "{\"toolsListChanged\":true,\"promptsListChanged\":true,\"resourcesListChanged\":true}");
	const Server::SubscriptionHandle nothing = listen(server, none, Id(3), "{}");

	// A subscription is told of what it asked for, and of nothing else.
	addTool(server, "second");
	assertEqual(static_cast<std::size_t>(2), tools.size());
	assertEqual(std::string("notifications/tools/list_changed"), tools.method(1));
	assertEqual(1, subscriptionId(tools.messages()[1]).convert<int>());
	assertTrue(!tools.messages()[1]->has("id"));
	assertEqual(std::string("notifications/tools/list_changed"), all.method(1));
	assertEqual(std::string("all"), subscriptionId(all.messages()[1]).convert<std::string>());

	addPrompt(server, "second");
	assertEqual(static_cast<std::size_t>(2), tools.size());
	assertEqual(std::string("notifications/prompts/list_changed"), all.method(2));

	addResource(server, "test://second");
	assertEqual(std::string("notifications/resources/list_changed"), all.method(3));
	ResourceTemplate resourceTemplate;
	resourceTemplate.uriTemplate = "test://files/{name}";
	resourceTemplate.name = "files";
	server.registerResourceTemplate(resourceTemplate, [](const std::string&, const std::map<std::string, std::string>&, const RequestContext&) { return ResourceContents(); });
	assertEqual(std::string("notifications/resources/list_changed"), all.method(4));
	assertEqual(static_cast<std::size_t>(5), all.size());

	// Registering a tool again, in place of the one of its name, changes
	// the list as well.
	addTool(server, "second");
	assertEqual(static_cast<std::size_t>(3), tools.size());
	assertEqual(static_cast<std::size_t>(6), all.size());

	assertEqual(static_cast<std::size_t>(1), none.size());
	server.unsubscribe(toolsOnly);
	server.unsubscribe(everything);
	server.unsubscribe(nothing);
}


void SubscriptionTest::testResourceUpdates()
{
	Server server;
	buildServer(server);
	Inbox readme;
	Inbox both;
	Inbox lists;
	const Server::SubscriptionHandle first = listen(server, readme, Id(1), "{\"resourceSubscriptions\":[\"test://readme\"]}");
	const Server::SubscriptionHandle second = listen(server, both, Id(2), "{\"resourceSubscriptions\":[\"test://readme\",\"test://other\",\"test://readme\"]}");
	const Server::SubscriptionHandle third = listen(server, lists, Id(3), "{\"resourcesListChanged\":true}");

	// The update of a resource goes to the subscriptions that named it.
	server.notifyResourceUpdated("test://readme");
	assertEqual(static_cast<std::size_t>(2), readme.size());
	assertEqual(std::string("notifications/resources/updated"), readme.method(1));
	assertEqual(std::string("test://readme"), readme.messages()[1]->getObject("params")->getValue<std::string>("uri"));
	assertEqual(1, subscriptionId(readme.messages()[1]).convert<int>());
	assertEqual(static_cast<std::size_t>(2), both.size());

	server.notifyResourceUpdated("test://other");
	assertEqual(static_cast<std::size_t>(2), readme.size());
	assertEqual(static_cast<std::size_t>(3), both.size());
	assertEqual(std::string("test://other"), both.messages()[2]->getObject("params")->getValue<std::string>("uri"));

	// A resource nobody named, and a subscription to the list alone.
	server.notifyResourceUpdated("test://unknown");
	assertEqual(static_cast<std::size_t>(2), readme.size());
	assertEqual(static_cast<std::size_t>(3), both.size());
	assertEqual(static_cast<std::size_t>(1), lists.size());

	server.unsubscribe(first);
	server.unsubscribe(second);
	server.unsubscribe(third);
}


void SubscriptionTest::testAcknowledgedSubset()
{
	// A server without prompts and resources tells a client that asks for
	// their changes that it will hear of none, by leaving them out.
	Server server;
	addTool(server, "echo");
	Inbox inbox;
	const Server::SubscriptionHandle subscription = listen(server, inbox, Id(1),
		"{\"toolsListChanged\":true,\"promptsListChanged\":true,\"resourcesListChanged\":true,\"resourceSubscriptions\":[\"test://readme\"]}");
	const Object::Ptr pHonored = inbox.messages()[0]->getObject("params")->getObject("notifications");
	assertEqual(static_cast<std::size_t>(1), pHonored->size());
	assertTrue(pHonored->getValue<bool>("toolsListChanged"));

	// What was left out is not sent, also once the server has it.
	addPrompt(server, "greet");
	addResource(server, "test://readme");
	server.notifyResourceUpdated("test://readme");
	assertEqual(static_cast<std::size_t>(1), inbox.size());
	addTool(server, "second");
	assertEqual(static_cast<std::size_t>(2), inbox.size());
	server.unsubscribe(subscription);
}


void SubscriptionTest::testUnsubscribe()
{
	Server server;
	buildServer(server);
	Inbox inbox;
	const Server::SubscriptionHandle subscription = listen(server, inbox, Id(1), "{\"toolsListChanged\":true}");

	// The client has cancelled its request, or has gone: nothing more is
	// sent, the result of the request included.
	server.unsubscribe(subscription);
	assertTrue(!server.subscribed(subscription));
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
	addTool(server, "second");
	assertEqual(static_cast<std::size_t>(1), inbox.size());

	// Ending it again, or ending none, does nothing.
	server.unsubscribe(subscription);
	server.unsubscribe(0);
	server.unsubscribe(12345);
	assertTrue(!server.subscribed(0));
}


void SubscriptionTest::testCloseSubscriptions()
{
	Server server;
	buildServer(server);
	Inbox first;
	Inbox second;
	const Server::SubscriptionHandle subscription = listen(server, first, Id(1), "{\"toolsListChanged\":true}");
	static_cast<void>(listen(server, second, Id(std::string("two")), "{}"));

	// The server ends its subscriptions in good order: each gets the result
	// of its request, which names the subscription.
	server.closeSubscriptions();
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
	assertTrue(!server.subscribed(subscription));
	assertEqual(static_cast<std::size_t>(2), first.size());
	Object::Ptr pClosing = first.messages()[1];
	assertEqual(1, pClosing->getValue<int>("id"));
	assertEqual(std::string("complete"), result(pClosing)->getValue<std::string>("resultType"));
	assertEqual(1, result(pClosing)->getObject("_meta")->get(Poco::AI::MCP::META_SUBSCRIPTION_ID).convert<int>());
	assertEqual(std::string("subscription-server"), result(pClosing)->getObject("_meta")->getObject(Poco::AI::MCP::META_SERVER_INFO)->getValue<std::string>("name"));
	pClosing = second.messages()[1];
	assertEqual(std::string("two"), pClosing->getValue<std::string>("id"));
	assertEqual(std::string("two"), result(pClosing)->getObject("_meta")->get(Poco::AI::MCP::META_SUBSCRIPTION_ID).convert<std::string>());

	// Nothing after it, and closing again closes nothing.
	addTool(server, "second");
	server.closeSubscriptions();
	assertEqual(static_cast<std::size_t>(2), first.size());
	assertEqual(static_cast<std::size_t>(2), second.size());
}


void SubscriptionTest::testSubscriptionLastsUntilClosed()
{
	Server server;
	buildServer(server);

	// A transport takes the sink away once it finds its subscription gone:
	// while the server sends the result that closes a subscription, the
	// subscription still lasts, for every subscription it closes.
	std::atomic<int> closing(0);
	std::atomic<int> gone(0);
	Server::SubscriptionHandle handles[3] = {0, 0, 0};
	for (int i = 0; i < 3; ++i)
	{
		const Server::ListenResult result = server.listen(listenRequest(Id(i + 1), "{}"), RequestContext(),
			[&server, &closing, &gone, &handles](const Object::Ptr& pMessage)
			{
				if (!pMessage->has("result")) return;
				++closing;
				for (const Server::SubscriptionHandle handle: handles)
				{
					// Those closed before are gone, this one and those to
					// come are not.
					if (!server.subscribed(handle)) ++gone;
				}
			});
		assertTrue(result.reply == nullptr);
		handles[i] = result.subscription;
	}
	server.closeSubscriptions();
	assertEqual(3, closing.load());
	// The first sees none gone, the second one, the third two.
	assertEqual(3, gone.load());
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void SubscriptionTest::testNoChangeMissedAfterAcknowledgement()
{
	constexpr long WAIT_MILLISECONDS = 10000;
	Server server;
	buildServer(server);

	// The older subscription is told first: once it is, the change has found both.
	Poco::Event found;
	const Server::ListenResult older = server.listen(listenRequest(Id(1), "{\"toolsListChanged\":true}"), RequestContext(),
		[&found](const Object::Ptr& pMessage)
		{
			if (pMessage->optValue<std::string>("method", "") == "notifications/tools/list_changed") found.set();
		});
	assertTrue(older.reply == nullptr);

	// A change that happens while the acknowledgement is on its way is not
	// lost, and comes behind the acknowledgement.
	Inbox inbox;
	const Server::NotificationSink keep = inbox.sink();
	Poco::Event acknowledging;
	std::atomic<bool> foundInTime(false);
	std::thread changer([&server, &acknowledging]()
	{
		if (acknowledging.tryWait(WAIT_MILLISECONDS)) addTool(server, "second");
	});
	const Server::ListenResult result = server.listen(listenRequest(Id(2), "{\"toolsListChanged\":true}"), RequestContext(),
		[&keep, &acknowledging, &found, &foundInTime](const Object::Ptr& pMessage)
		{
			if (pMessage->optValue<std::string>("method", "") == "notifications/subscriptions/acknowledged")
			{
				acknowledging.set();
				foundInTime = found.tryWait(WAIT_MILLISECONDS);
			}
			keep(pMessage);
		});
	changer.join();
	assertTrue(result.reply == nullptr);
	assertTrue(foundInTime);
	assertEqual(static_cast<std::size_t>(2), inbox.size());
	assertEqual(std::string("notifications/subscriptions/acknowledged"), inbox.method(0));
	assertEqual(std::string("notifications/tools/list_changed"), inbox.method(1));
	server.unsubscribe(older.subscription);
	server.unsubscribe(result.subscription);
}


void SubscriptionTest::testSubscriptionLimit()
{
	Server server;
	buildServer(server);
	Inbox inbox;
	const Server::ListenResult first = server.listen(listenRequest(Id(1), "{}"), RequestContext(), inbox.sink(), 2);
	assertTrue(first.reply == nullptr);
	assertTrue(server.listen(listenRequest(Id(2), "{}"), RequestContext(), inbox.sink(), 2).reply == nullptr);

	// A transport whose subscriptions each cost it a thread says how many
	// the server may have: one more is refused, without a word to its sink.
	const Server::ListenResult beyond = server.listen(listenRequest(Id(3), "{}"), RequestContext(), inbox.sink(), 2);
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(beyond.reply));
	assertEqual(3, beyond.reply->getValue<int>("id"));
	assertTrue(beyond.subscription == 0);
	assertTrue(beyond.full);
	assertEqual(static_cast<std::size_t>(2), inbox.size());
	assertEqual(static_cast<std::size_t>(2), server.subscriptionCount());

	// One that ends makes room, and a transport without a limit has none.
	server.unsubscribe(first.subscription);
	const Server::ListenResult third = server.listen(listenRequest(Id(4), "{}"), RequestContext(), inbox.sink(), 2);
	assertTrue(third.reply == nullptr);
	assertTrue(third.subscription != 0);
	assertTrue(server.listen(listenRequest(Id(5), "{}"), RequestContext(), inbox.sink()).reply == nullptr);
	assertEqual(static_cast<std::size_t>(3), server.subscriptionCount());

	// The limit holds for requests that come at once.
	server.closeSubscriptions();
	std::atomic<int> taken(0);
	std::vector<std::thread> clients;
	for (int i = 0; i < 8; ++i)
	{
		clients.emplace_back([&server, &taken, i]()
		{
			const Server::ListenResult result = server.listen(listenRequest(Id(100 + i), "{}"), RequestContext(), [](const Object::Ptr&) {}, 3);
			if (result.reply == nullptr && result.subscription != 0) ++taken;
		});
	}
	for (std::thread& client: clients) client.join();
	assertEqual(3, taken.load());
	assertEqual(static_cast<std::size_t>(3), server.subscriptionCount());
	server.closeSubscriptions();

	// A stream takes no more subscriptions than a client has any use for.
	std::string input;
	for (int i = 1; i <= 65; ++i) input += Poco::AI::MCP::serialize(listenRequest(Id(i), "{}")) + "\n";
	std::istringstream in(input);
	std::ostringstream out;
	server.serve(in, out);
	std::istringstream lines(out.str());
	std::string line;
	int acknowledged = 0;
	int refused = 0;
	while (std::getline(lines, line))
	{
		const Object::Ptr pMessage = parse(line);
		if (pMessage->has("error")) ++refused;
		else ++acknowledged;
	}
	assertEqual(64, acknowledged);
	assertEqual(1, refused);
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void SubscriptionTest::testListenRefused()
{
	Server server;
	buildServer(server);
	Inbox inbox;

	const std::string invalid[] = {
		"{}",
		"{\"notifications\":true}",
		"{\"notifications\":[]}",
		"{\"notifications\":{\"toolsListChanged\":1}}",
		"{\"notifications\":{\"promptsListChanged\":\"yes\"}}",
		"{\"notifications\":{\"resourcesListChanged\":null}}",
		"{\"notifications\":{\"resourceSubscriptions\":\"test://readme\"}}",
		"{\"notifications\":{\"resourceSubscriptions\":[\"test://readme\",7]}}",
		"{\"notifications\":{\"resourceSubscriptions\":{}}}"
	};
	for (const std::string& params: invalid)
	{
		const Server::ListenResult refused = server.listen(request(Id(4), "subscriptions/listen", parse(params)), RequestContext(), inbox.sink());
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(refused.reply));
		assertEqual(4, refused.reply->getValue<int>("id"));
		assertTrue(refused.subscription == 0);
		assertTrue(!refused.full);
	}

	// So is an object or an array held by value.
	const Object::Ptr pObject = holdByValue(parse("{\"notifications\":{\"toolsListChanged\":true}}"), "notifications");
	const Object::Ptr pArray = parse("{\"notifications\":{}}");
	Array uris;
	uris.add("test://readme");
	pArray->getObject("notifications")->set("resourceSubscriptions", uris);
	for (const Object::Ptr& pParams: {pObject, pArray})
	{
		const Server::ListenResult refused = server.listen(request(Id(4), "subscriptions/listen", pParams), RequestContext(), inbox.sink());
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(refused.reply));
		assertTrue(refused.subscription == 0);
	}

	// A request that is none of this revision is refused as any other.
	Server::ListenResult outcome = server.listen(parse("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"subscriptions/listen\",\"params\":{\"notifications\":{}}}"), RequestContext(), inbox.sink());
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(outcome.reply));
	assertTrue(outcome.subscription == 0);

	// Any other message gets the answer handle() gives it.
	outcome = server.listen(request(Id(6), "tools/list"), RequestContext(), inbox.sink());
	assertTrue(result(outcome.reply)->isArray("tools"));
	assertTrue(outcome.subscription == 0);
	outcome = server.listen(Poco::AI::MCP::Request::makeNotification("notifications/cancelled"), RequestContext(), inbox.sink());
	assertTrue(outcome.reply == nullptr);
	assertTrue(outcome.subscription == 0);

	// A transport that cannot keep the request open has no such method:
	// handle(), and listen() without a sink.
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(server.handle(listenRequest(Id(7), "{}"))));
	outcome = server.listen(listenRequest(Id(8), "{}"), RequestContext(), Server::NotificationSink());
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(outcome.reply));
	assertTrue(outcome.subscription == 0);

	assertEqual(static_cast<std::size_t>(0), inbox.size());
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void SubscriptionTest::testDiscoverAdvertises()
{
	Server server;
	buildServer(server);

	// Over a transport that keeps a request open, the server tells of
	// changes.
	RequestContext listening;
	listening.subscriptions = true;
	Object::Ptr pCapabilities = result(server.handle(request(Id(1), "server/discover"), listening))->getObject("capabilities");
	assertTrue(pCapabilities->getObject("tools")->getValue<bool>("listChanged"));
	assertTrue(pCapabilities->getObject("prompts")->getValue<bool>("listChanged"));
	assertTrue(pCapabilities->getObject("resources")->getValue<bool>("listChanged"));
	assertTrue(pCapabilities->getObject("resources")->getValue<bool>("subscribe"));

	// Over any other it does not.
	pCapabilities = result(server.handle(request(Id(2), "server/discover")))->getObject("capabilities");
	assertEqual(static_cast<std::size_t>(0), pCapabilities->getObject("tools")->size());
	assertEqual(static_cast<std::size_t>(0), pCapabilities->getObject("prompts")->size());
	assertEqual(static_cast<std::size_t>(0), pCapabilities->getObject("resources")->size());

	// What the server does not have is not advertised either way.
	Server toolsOnly;
	addTool(toolsOnly, "echo");
	pCapabilities = result(toolsOnly.handle(request(Id(3), "server/discover"), listening))->getObject("capabilities");
	assertTrue(pCapabilities->getObject("tools")->getValue<bool>("listChanged"));
	assertTrue(!pCapabilities->has("prompts"));
	assertTrue(!pCapabilities->has("resources"));
}


void SubscriptionTest::testSinkThatThrows()
{
	Server server;
	buildServer(server);
	std::atomic<int> calls(0);
	const Server::ListenResult result = server.listen(listenRequest(Id(1), "{\"toolsListChanged\":true}"), RequestContext(),
		[&calls](const Object::Ptr&)
		{
			++calls;
			throw std::runtime_error("the stream broke");
		});

	// A sink that fails does not fail the change it was told of.
	assertTrue(result.reply == nullptr);
	assertTrue(result.subscription != 0);
	addTool(server, "second");
	server.closeSubscriptions();
	assertEqual(3, calls.load());
}


void SubscriptionTest::testServe()
{
	Server server;
	buildServer(server);
	addGrow(server);

	const auto call = [](int id, const std::string& name)
	{
		return Poco::AI::MCP::serialize(request(Id(id), "tools/call", parse("{\"name\":\"grow\",\"arguments\":{\"name\":\"" + name + "\"}}"))) + "\n";
	};
	std::istringstream in(
		Poco::AI::MCP::serialize(request(Id(1), "server/discover")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(std::string("sub")), "{\"toolsListChanged\":true}")) + "\n"
		+ call(2, "second")
		+ "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":\"other\"}}\n"
		+ call(3, "third")
		+ "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":\"sub\"}}\n"
		+ call(4, "fourth"));
	std::ostringstream out;
	server.serve(in, out);

	std::vector<Object::Ptr> messages;
	std::istringstream lines(out.str());
	std::string line;
	while (std::getline(lines, line)) messages.push_back(parse(line));

	// The stream keeps a subscription open: the server says so, acknowledges
	// the request without a reply to it, and sends the notifications of the
	// subscription ahead of the reply to the call that caused them, until the
	// client cancels the request.
	assertEqual(static_cast<std::size_t>(7), messages.size());
	assertTrue(result(messages[0])->getObject("capabilities")->getObject("tools")->getValue<bool>("listChanged"));
	assertEqual(std::string("notifications/subscriptions/acknowledged"), messages[1]->getValue<std::string>("method"));
	assertEqual(std::string("sub"), subscriptionId(messages[1]).convert<std::string>());
	assertEqual(std::string("notifications/tools/list_changed"), messages[2]->getValue<std::string>("method"));
	assertEqual(std::string("sub"), subscriptionId(messages[2]).convert<std::string>());
	assertEqual(2, messages[3]->getValue<int>("id"));
	assertEqual(std::string("notifications/tools/list_changed"), messages[4]->getValue<std::string>("method"));
	assertEqual(3, messages[5]->getValue<int>("id"));
	assertEqual(4, messages[6]->getValue<int>("id"));
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void SubscriptionTest::testServeEndsSubscriptions()
{
	Server server;
	buildServer(server);

	// The subscriptions of a stream end with it, and a request with the id
	// of one that lasts takes its place.
	std::istringstream in(
		Poco::AI::MCP::serialize(listenRequest(Id(1), "{\"toolsListChanged\":true}")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(2), "{\"toolsListChanged\":true}")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(1), "{}")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(3), "{\"toolsListChanged\":1}")) + "\n");
	std::ostringstream out;
	server.serve(in, out);
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());

	std::vector<Object::Ptr> messages;
	std::istringstream lines(out.str());
	std::string line;
	while (std::getline(lines, line)) messages.push_back(parse(line));
	assertEqual(static_cast<std::size_t>(4), messages.size());
	assertEqual(std::string("notifications/subscriptions/acknowledged"), messages[2]->getValue<std::string>("method"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(messages[3]));

	// Nothing reaches the stream once it has ended.
	addTool(server, "second");
	const std::string written = out.str();
	assertEqual(static_cast<std::size_t>(4),
		static_cast<std::size_t>(std::count(written.begin(), written.end(), '\n')));
}


void SubscriptionTest::testConcurrentSubscriptions()
{
	Server server;
	buildServer(server);
	std::atomic<bool> stop(false);
	std::atomic<int> received(0);

	// Subscriptions come and go while the lists change.
	std::thread changer([&server, &stop]()
	{
		int count = 0;
		while (!stop)
		{
			addTool(server, "tool" + std::to_string(count++ % 8));
			server.notifyResourceUpdated("test://readme");
		}
	});
	std::vector<std::thread> listeners;
	for (int i = 0; i < 4; ++i)
	{
		listeners.emplace_back([&server, &received, i]()
		{
			for (int round = 0; round < 200; ++round)
			{
				// The counter is gone once the round is over: the sink must
				// not be called after unsubscribe() has returned.
				int own = 0;
				const Server::ListenResult result = server.listen(listenRequest(Id(i * 1000 + round), "{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"test://readme\"]}"),
					RequestContext(), [&own](const Object::Ptr&) { ++own; });
				if (result.reply != nullptr || result.subscription == 0) return;
				server.unsubscribe(result.subscription);
				received += own;
			}
		});
	}
	for (std::thread& listener: listeners) listener.join();
	stop = true;
	changer.join();

	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
	// Every subscription got its acknowledgement, at the least.
	assertTrue(received.load() >= 800);
}


void SubscriptionTest::testCloseWhilePublishing()
{
	Server server;
	buildServer(server);

	// Each subscription gets its result once, and nothing after it.
	constexpr int PUBLISHERS = 2;
	constexpr int NOTIFICATIONS = 10000;
	std::atomic<int> publishing(PUBLISHERS);
	std::vector<std::thread> publishers;
	for (int i = 0; i < PUBLISHERS; ++i)
	{
		publishers.emplace_back([&server, &publishing]()
		{
			for (int n = 0; n < NOTIFICATIONS; ++n) server.notifyResourceUpdated("test://readme");
			--publishing;
		});
	}
	std::list<Inbox> inboxes;
	int id = 0;
	while (publishing > 0)
	{
		for (int i = 0; i < 20; ++i) static_cast<void>(listen(server, inboxes.emplace_back(), Id(++id), "{\"resourceSubscriptions\":[\"test://readme\"]}"));
		server.closeSubscriptions();
	}
	for (std::thread& publisher: publishers) publisher.join();
	for (const Inbox& inbox: inboxes) assertTrue(endsWithItsResult(inbox));
}


void SubscriptionTest::testCloseSubscriptionsTwice()
{
	Server server;
	buildServer(server);

	// Two threads close at once; each subscription gets its result once.
	constexpr int CLOSERS = 2;
	for (int round = 0; round < 20; ++round)
	{
		std::list<Inbox> inboxes;
		for (int i = 0; i < 200; ++i) static_cast<void>(listen(server, inboxes.emplace_back(), Id(i + 1), "{}"));
		// Both threads begin at once.
		std::atomic<int> ready(0);
		std::vector<std::thread> closers;
		for (int i = 0; i < CLOSERS; ++i)
		{
			closers.emplace_back([&server, &ready]()
			{
				++ready;
				while (ready < CLOSERS) std::this_thread::yield();
				server.closeSubscriptions();
			});
		}
		for (std::thread& closer: closers) closer.join();
		assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
		for (const Inbox& inbox: inboxes) assertTrue(endsWithItsResult(inbox));
	}
}


void SubscriptionTest::testClosedSubscriptionsLeaveRoom()
{
	Server server;
	buildServer(server);
	Tool closer;
	closer.name = "close";
	closer.handler = [&server](const Object::Ptr&, const RequestContext&)
	{
		server.closeSubscriptions();
		return ToolResult();
	};
	server.registerTool(closer);

	// More subscriptions, one after the other, than the stream may have at once.
	constexpr int SUBSCRIPTIONS = 65;
	std::string input;
	for (int i = 1; i <= SUBSCRIPTIONS; ++i)
	{
		input += Poco::AI::MCP::serialize(listenRequest(Id(i), "{}")) + "\n";
		input += Poco::AI::MCP::serialize(request(Id(1000 + i), "tools/call", parse("{\"name\":\"close\"}"))) + "\n";
	}
	const std::vector<Object::Ptr> messages = served(server, input);
	// The acknowledgement, the result and the reply to the call.
	assertEqual(static_cast<std::size_t>(3 * SUBSCRIPTIONS), messages.size());
	for (const Object::Ptr& pMessage: messages) assertTrue(!pMessage->has("error"));
}


void SubscriptionTest::testInvalidListenKeepsSubscription()
{
	Server server;
	buildServer(server);
	addGrow(server);

	// The refused request has the id of the lasting subscription.
	const std::vector<Object::Ptr> messages = served(server,
		Poco::AI::MCP::serialize(listenRequest(Id(1), "{\"toolsListChanged\":true}")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(1), "{\"toolsListChanged\":1}")) + "\n"
		+ Poco::AI::MCP::serialize(request(Id(2), "tools/call", parse("{\"name\":\"grow\",\"arguments\":{\"name\":\"second\"}}"))) + "\n");
	assertEqual(static_cast<std::size_t>(4), messages.size());
	assertEqual(std::string("notifications/subscriptions/acknowledged"), messages[0]->getValue<std::string>("method"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(messages[1]));
	assertEqual(1, messages[1]->getValue<int>("id"));
	assertEqual(std::string("notifications/tools/list_changed"), messages[2]->getValue<std::string>("method"));
	assertEqual(1, subscriptionId(messages[2]).convert<int>());
	assertEqual(2, messages[3]->getValue<int>("id"));
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void SubscriptionTest::testProgressAfterStreamFailure()
{
	Server server;
	std::ostringstream out;
	bool threw = false;
	Tool work;
	work.name = "work";
	work.handler = [&out, &threw](const Object::Ptr&, const RequestContext& context)
	{
		// The client has gone away.
		out.setstate(std::ios::badbit);
		try
		{
			context.progress(1, 2);
		}
		catch (...)
		{
			threw = true;
		}
		return ToolResult();
	};
	server.registerTool(work);
	const Object::Ptr pCall = request(Id(1), "tools/call", parse("{\"name\":\"work\"}"));
	MCPTest::metaOf(pCall)->set("progressToken", "token");
	std::istringstream in(Poco::AI::MCP::serialize(pCall) + "\n");

	// Progress is dropped once the stream has failed; the reply then stops the server.
	try
	{
		server.serve(in, out);
		fail("a stream that fails must stop the server");
	}
	catch (const Poco::WriteFileException&)
	{
	}
	assertTrue(!threw);
}


void SubscriptionTest::testServeWithConcurrentWriters()
{
	Server server;
	buildServer(server);

	// Subscription messages and progress from several threads: each comes whole, on its own line.
	constexpr int CHANGERS = 2;
	constexpr int CHANGES = 200;
	constexpr int STEPS = 200;
	Tool busy;
	busy.name = "busy";
	busy.handler = [&server](const Object::Ptr&, const RequestContext& context)
	{
		std::vector<std::thread> changers;
		for (int i = 0; i < CHANGERS; ++i)
		{
			changers.emplace_back([&server]()
			{
				for (int n = 0; n < CHANGES; ++n) server.notifyResourceUpdated("test://readme");
			});
		}
		for (int step = 1; step <= STEPS; ++step) context.progress(step);
		for (std::thread& changer: changers) changer.join();
		return ToolResult();
	};
	server.registerTool(busy);
	const Object::Ptr pCall = request(Id(3), "tools/call", parse("{\"name\":\"busy\"}"));
	MCPTest::metaOf(pCall)->set("progressToken", 3);
	const std::vector<Object::Ptr> messages = served(server,
		Poco::AI::MCP::serialize(listenRequest(Id(1), "{\"resourceSubscriptions\":[\"test://readme\"]}")) + "\n"
		+ Poco::AI::MCP::serialize(listenRequest(Id(2), "{\"resourceSubscriptions\":[\"test://readme\"]}")) + "\n"
		+ Poco::AI::MCP::serialize(pCall) + "\n");

	std::map<std::string, int> methods;
	for (const Object::Ptr& pMessage: messages) ++methods[pMessage->optValue<std::string>("method", "")];
	assertEqual(2, methods["notifications/subscriptions/acknowledged"]);
	assertEqual(2 * CHANGERS * CHANGES, methods["notifications/resources/updated"]);
	assertEqual(STEPS, methods["notifications/progress"]);
	assertEqual(static_cast<std::size_t>(2 + 2 * CHANGERS * CHANGES + STEPS + 1), messages.size());
	assertEqual(3, messages.back()->getValue<int>("id"));
}


void SubscriptionTest::setUp()
{
}


void SubscriptionTest::tearDown()
{
}


CppUnit::Test* SubscriptionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SubscriptionTest");

	CppUnit_addTest(pSuite, SubscriptionTest, testListen);
	CppUnit_addTest(pSuite, SubscriptionTest, testListChanges);
	CppUnit_addTest(pSuite, SubscriptionTest, testResourceUpdates);
	CppUnit_addTest(pSuite, SubscriptionTest, testAcknowledgedSubset);
	CppUnit_addTest(pSuite, SubscriptionTest, testUnsubscribe);
	CppUnit_addTest(pSuite, SubscriptionTest, testCloseSubscriptions);
	CppUnit_addTest(pSuite, SubscriptionTest, testSubscriptionLastsUntilClosed);
	CppUnit_addTest(pSuite, SubscriptionTest, testNoChangeMissedAfterAcknowledgement);
	CppUnit_addTest(pSuite, SubscriptionTest, testSubscriptionLimit);
	CppUnit_addTest(pSuite, SubscriptionTest, testListenRefused);
	CppUnit_addTest(pSuite, SubscriptionTest, testDiscoverAdvertises);
	CppUnit_addTest(pSuite, SubscriptionTest, testSinkThatThrows);
	CppUnit_addTest(pSuite, SubscriptionTest, testServe);
	CppUnit_addTest(pSuite, SubscriptionTest, testServeEndsSubscriptions);
	CppUnit_addTest(pSuite, SubscriptionTest, testConcurrentSubscriptions);
	CppUnit_addTest(pSuite, SubscriptionTest, testCloseWhilePublishing);
	CppUnit_addTest(pSuite, SubscriptionTest, testCloseSubscriptionsTwice);
	CppUnit_addTest(pSuite, SubscriptionTest, testClosedSubscriptionsLeaveRoom);
	CppUnit_addTest(pSuite, SubscriptionTest, testInvalidListenKeepsSubscription);
	CppUnit_addTest(pSuite, SubscriptionTest, testProgressAfterStreamFailure);
	CppUnit_addTest(pSuite, SubscriptionTest, testServeWithConcurrentWriters);

	return pSuite;
}
