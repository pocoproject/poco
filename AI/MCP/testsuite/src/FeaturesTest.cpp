//
// FeaturesTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "FeaturesTest.h"
#include "MCPTestHelpers.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/Exception.h"
#include "Poco/AutoPtr.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include <atomic>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Resource;
using Poco::AI::MCP::ResourceContents;
using Poco::AI::MCP::ResourceTemplate;
using Poco::AI::MCP::Prompt;
using Poco::AI::MCP::PromptArgument;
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


	class LogTo
		/// Sends the errors of a logger to a channel, and restores the
		/// channel and the level of the logger on scope exit.
	{
	public:
		POCO_NODISCARD_CTOR LogTo(Poco::Logger& logger, const Poco::Channel::Ptr& pChannel);
		~LogTo();

		LogTo() = delete;
		LogTo(const LogTo&) = delete;
		LogTo(LogTo&&) = delete;
		LogTo& operator = (const LogTo&) = delete;
		LogTo& operator = (LogTo&&) = delete;

	private:
		Poco::Logger& _logger;
		const Poco::Channel::Ptr _pChannel;
		const int _level;
	};


	LogTo::LogTo(Poco::Logger& logger, const Poco::Channel::Ptr& pChannel):
		_logger(logger),
		_pChannel(logger.getChannel()),
		_level(logger.getLevel())
	{
		_logger.setChannel(pChannel);
		_logger.setLevel(Poco::Message::PRIO_ERROR);
	}


	LogTo::~LogTo()
	{
		_logger.setChannel(_pChannel);
		_logger.setLevel(_level);
	}


	class ServerClient: public Poco::AI::MCP::Client
		/// Asks a server of the same process.
	{
	public:
		ServerClient() = delete;
		explicit ServerClient(Server& server);

	protected:
		[[nodiscard]] Object::Ptr exchange(const Object::Ptr& request) override;

	private:
		Server& _server;
	};


	ServerClient::ServerClient(Server& server):
		_server(server)
	{
	}


	Object::Ptr ServerClient::exchange(const Object::Ptr& request)
	{
		return _server.handle(request);
	}


	void buildServer(Server& server)
	{
		Resource readme;
		readme.uri = "test://readme";
		readme.name = "readme";
		readme.title = "Read me";
		readme.description = "The read-me text.";
		readme.mimeType = "text/plain";
		server.registerResource(readme, [](const std::string&, const RequestContext& context)
		{
			ResourceContents contents;
			contents.text = "Hello, " + (context.clientInfo.empty() ? std::string("stranger") : context.clientInfo.name);
			return contents;
		});

		Resource logo;
		logo.uri = "test://logo";
		logo.name = "logo";
		logo.mimeType = "image/png";
		server.registerResource(logo, [](const std::string& uri, const RequestContext&)
		{
			ResourceContents contents;
			contents.uri = uri;
			contents.blob = "iVBORw0KGgo=";
			return contents;
		});

		Resource broken;
		broken.uri = "test://broken";
		broken.name = "broken";
		server.registerResource(broken, [](const std::string&, const RequestContext&) -> ResourceContents
		{
			throw Poco::IOException("disk on fire");
		});

		Prompt greet;
		greet.name = "greet";
		greet.title = "Greeting";
		greet.description = "Greets someone.";
		PromptArgument who;
		who.name = "who";
		who.description = "Whom to greet.";
		who.required = true;
		PromptArgument mood;
		mood.name = "mood";
		greet.arguments = {who, mood};
		server.registerPrompt(greet, [](const Object::Ptr& pArgs, const RequestContext&)
		{
			Object::Ptr pText = new Object;
			pText->set("type", "text");
			pText->set("text", "Hello " + pArgs->getValue<std::string>("who") + " " + pArgs->optValue<std::string>("mood", "plainly"));
			Object::Ptr pMessage = new Object;
			pMessage->set("role", "user");
			pMessage->set("content", pText);
			Array::Ptr pMessages = new Array;
			pMessages->add(pMessage);
			return pMessages;
		});
	}


	[[nodiscard]] Object::Ptr read(Server& server, int id, const Poco::Dynamic::Var& uri)
	{
		Object::Ptr pParams = new Object;
		pParams->set("uri", uri);
		return server.handle(request(Id(id), "resources/read", pParams));
	}


	[[nodiscard]] Object::Ptr getPrompt(Server& server, int id, const std::string& name, const Object::Ptr& pArgs)
	{
		Object::Ptr pParams = new Object;
		pParams->set("name", name);
		if (pArgs != nullptr) pParams->set("arguments", pArgs);
		return server.handle(request(Id(id), "prompts/get", pParams));
	}


	using Values = std::map<std::string, std::string>;


	[[nodiscard]] ResourceTemplate templateOf(const std::string& uriTemplate, const std::string& name = "template")
	{
		ResourceTemplate resourceTemplate;
		resourceTemplate.uriTemplate = uriTemplate;
		resourceTemplate.name = name;
		return resourceTemplate;
	}


	[[nodiscard]] bool matches(const std::string& uriTemplate, const std::string& uri, const Values& expected)
		/// Returns true if the URI matches the template with the values.
	{
		const std::optional<Values> values = templateOf(uriTemplate).match(uri);
		return values.has_value() && *values == expected;
	}


	[[nodiscard]] bool mismatches(const std::string& uriTemplate, const std::string& uri)
		/// Returns true if the URI does not match the template.
	{
		return !templateOf(uriTemplate).match(uri).has_value();
	}


	[[nodiscard]] Object::Ptr completeRequest(int id, const std::string& params)
	{
		Poco::JSON::Parser parser;
		return request(Id(id), "completion/complete", parser.parse(params).extract<Object::Ptr>());
	}


	[[nodiscard]] std::vector<std::string> noSuggestions(const std::string&, const std::string&, const Values&, const RequestContext&)
	{
		return std::vector<std::string>();
	}
}


FeaturesTest::FeaturesTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


FeaturesTest::~FeaturesTest() = default;


void FeaturesTest::testResourcesList()
{
	Server server;
	buildServer(server);
	Array::Ptr pResources = result(server.handle(request(Id(1), "resources/list")))->getArray("resources");
	assertEqual(3u, static_cast<unsigned>(pResources->size()));
	// In URI order.
	assertEqual(std::string("test://broken"), pResources->getObject(0)->getValue<std::string>("uri"));
	assertEqual(std::string("test://logo"), pResources->getObject(1)->getValue<std::string>("uri"));
	Object::Ptr pReadme = pResources->getObject(2);
	assertEqual(std::string("readme"), pReadme->getValue<std::string>("name"));
	assertEqual(std::string("Read me"), pReadme->getValue<std::string>("title"));
	assertEqual(std::string("text/plain"), pReadme->getValue<std::string>("mimeType"));
}


void FeaturesTest::testResourceReadText()
{
	Server server;
	buildServer(server);
	Object::Ptr pResult = result(read(server, 1, std::string("test://readme")));
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
	assertTrue(pResult->has("ttlMs"));
	Object::Ptr pContents = pResult->getArray("contents")->getObject(0);
	// The URI and the media type default to those of the registration.
	assertEqual(std::string("test://readme"), pContents->getValue<std::string>("uri"));
	assertEqual(std::string("text/plain"), pContents->getValue<std::string>("mimeType"));
	assertEqual(std::string("Hello, stranger"), pContents->getValue<std::string>("text"));
	assertTrue(!pContents->has("blob"));
}


void FeaturesTest::testResourceReadBlob()
{
	Server server;
	buildServer(server);
	Object::Ptr pContents = result(read(server, 1, std::string("test://logo")))->getArray("contents")->getObject(0);
	assertEqual(std::string("iVBORw0KGgo="), pContents->getValue<std::string>("blob"));
	assertEqual(std::string("image/png"), pContents->getValue<std::string>("mimeType"));
	assertTrue(!pContents->has("text"));
}


void FeaturesTest::testResourceNotFound()
{
	Server server;
	buildServer(server);
	Object::Ptr pReply = read(server, 7, std::string("test://missing"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(7, pReply->getValue<int>("id"));
	assertEqual(std::string("test://missing"), pReply->getObject("error")->getObject("data")->getValue<std::string>("uri"));

	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(read(server, 8, 5)));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(request(Id(9), "resources/read"))));
}


void FeaturesTest::testHandlerExceptions()
{
	Server server;
	buildServer(server);
	Prompt failing;
	failing.name = "failing";
	server.registerPrompt(failing, [](const Object::Ptr&, const RequestContext&) -> Array::Ptr
	{
		throw std::runtime_error("no template in /srv/prompts");
	});
	server.registerPromptCompleter("failing", [](const std::string&, const std::string&, const Values&, const RequestContext&) -> std::vector<std::string>
	{
		throw 42;
	});
	Resource refused;
	refused.uri = "test://refused";
	refused.name = "refused";
	server.registerResource(refused, [](const std::string&, const RequestContext&) -> ResourceContents
	{
		throw Poco::AI::MCP::RequestRefusedException("The table is not shared", static_cast<int>(ErrorCode::INVALID_PARAMS));
	});
	Resource closed;
	closed.uri = "test://closed";
	closed.name = "closed";
	server.registerResource(closed, [](const std::string&, const RequestContext&) -> ResourceContents
	{
		throw Poco::AI::MCP::RequestRefusedException("The archive is closed");
	});
	server.setLoggerName("FeaturesTest.Server");
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get("FeaturesTest.Server"), pCollector);

	// What a reader or a renderer failed of goes to the log of the server; the
	// client gets Internal error.
	Object::Ptr pReply = read(server, 3, std::string("test://broken"));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
	assertEqual(3, pReply->getValue<int>("id"));
	assertEqual(std::string("Internal error"), pReply->getObject("error")->getValue<std::string>("message"));
	pReply = getPrompt(server, 4, "failing", nullptr);
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
	assertEqual(std::string("Internal error"), pReply->getObject("error")->getValue<std::string>("message"));

	// A RequestRefusedException is an error meant for the client: its code and
	// message stay, and the log has nothing to add. Without a code of its own
	// it gets that of an internal error.
	pReply = read(server, 5, std::string("test://refused"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(std::string("The table is not shared"), pReply->getObject("error")->getValue<std::string>("message"));
	pReply = read(server, 7, std::string("test://closed"));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
	assertEqual(std::string("The archive is closed"), pReply->getObject("error")->getValue<std::string>("message"));

	// An exception that is no std::exception has no text, and fails the
	// request all the same.
	pReply = server.handle(completeRequest(6, "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"failing\"},\"argument\":{\"name\":\"a\",\"value\":\"\"}}"));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
	assertEqual(6, pReply->getValue<int>("id"));

	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(3), texts.size());
	assertTrue(texts[0].find("resources/read") != std::string::npos && texts[0].find("disk on fire") != std::string::npos);
	assertTrue(texts[1].find("prompts/get") != std::string::npos && texts[1].find("no template in /srv/prompts") != std::string::npos);
	assertTrue(texts[2].find("completion/complete") != std::string::npos && texts[2].find("unknown exception") != std::string::npos);
}


void FeaturesTest::testErrorOfAnotherServer()
{
	// A reader, a renderer and a completer that ask another server, which
	// answers each of them with an error of its own.
	Server other;
	buildServer(other);
	ServerClient client(other);
	Server server;
	Resource resource;
	resource.uri = "test://proxy";
	resource.name = "proxy";
	server.registerResource(resource, [&client](const std::string&, const RequestContext&)
	{
		return client.readResource("other://resource").at(0);
	});
	server.registerResourceTemplate(templateOf("test://proxy/{id}"), [&client](const std::string&, const Values& values, const RequestContext&)
	{
		return client.readResource("other://" + values.at("id")).at(0);
	});
	Prompt prompt;
	prompt.name = "proxy";
	server.registerPrompt(prompt, [&client](const Object::Ptr&, const RequestContext&)
	{
		return client.getPrompt("other prompt")->getArray("messages");
	});
	server.registerPromptCompleter("proxy", [&client](const std::string&, const std::string&, const Values&, const RequestContext&)
	{
		static_cast<void>(client.call("completion/complete"));
		return std::vector<std::string>();
	});
	server.setLoggerName("FeaturesTest.Server");
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get("FeaturesTest.Server"), pCollector);

	// The code and the text of that error are not for the client of this
	// server, which gets Internal error; the log has the text.
	const std::vector<Object::Ptr> replies{
		read(server, 1, std::string("test://proxy")),
		read(server, 2, std::string("test://proxy/7")),
		getPrompt(server, 3, "proxy", nullptr),
		server.handle(completeRequest(4, "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"proxy\"},\"argument\":{\"name\":\"a\",\"value\":\"\"}}"))
	};
	for (const Object::Ptr& pReply: replies)
	{
		assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
		assertEqual(std::string("Internal error"), pReply->getObject("error")->getValue<std::string>("message"));
	}
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(replies.size(), texts.size());
	assertTrue(texts[0].find("Resource not found: other://resource") != std::string::npos);
	assertTrue(texts[1].find("Resource not found: other://7") != std::string::npos);
	assertTrue(texts[2].find("Unknown prompt: other prompt") != std::string::npos);
	assertTrue(texts[3].find("Method not found: completion/complete") != std::string::npos);
}


void FeaturesTest::testExceptionTextInLog()
{
	// The exception of a handler quotes the client: whatever the client sent,
	// the log gets one entry of one line.
	Server server;
	ResourceTemplate notes;
	notes.uriTemplate = "notes://{name}";
	notes.name = "notes";
	server.registerResourceTemplate(notes, [](const std::string&, const Values& values, const RequestContext&) -> ResourceContents
	{
		throw Poco::FileNotFoundException("/srv/notes/" + values.at("name"));
	});
	server.setLoggerName("FeaturesTest.Server");
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get("FeaturesTest.Server"), pCollector);
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(read(server, 1, std::string("notes://a%0Ab%1Bc"))));
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].starts_with("MCP request resources/read failed: File not found: /srv/notes/a\\nb\\u001Bc"));
	assertTrue(texts[0].find('\n') == std::string::npos);
}


void FeaturesTest::testResourceTemplatesEmpty()
{
	Server server;
	buildServer(server);
	Object::Ptr pResult = result(server.handle(request(Id(1), "resources/templates/list")));
	assertEqual(0u, static_cast<unsigned>(pResult->getArray("resourceTemplates")->size()));
	assertTrue(pResult->has("cacheScope"));
}


void FeaturesTest::testResourceTemplateMatch()
{
	// An expression takes what stands in its place.
	assertTrue(matches("test://template/{id}/data", "test://template/123/data", {{"id", "123"}}));
	assertTrue(matches("test://{name}", "test://readme", {{"name", "readme"}}));
	assertTrue(matches("{scheme}://host", "http://host", {{"scheme", "http"}}));
	assertTrue(matches("test://fixed", "test://fixed", {}));
	assertTrue(mismatches("test://fixed", "test://fixed/more"));
	assertTrue(mismatches("test://template/{id}/data", "test://template/123/data/more"));
	assertTrue(mismatches("test://template/{id}/data", "test://other/123/data"));
	assertTrue(mismatches("test://template/{id}/data", "test://template/123"));
	assertTrue(mismatches("test://template/{id}/data", ""));

	// A value is never empty, and that of {name} holds no slash.
	assertTrue(mismatches("test://template/{id}/data", "test://template//data"));
	assertTrue(mismatches("test://{name}", "test://"));
	assertTrue(mismatches("test://template/{id}/data", "test://template/1/2/data"));
	assertTrue(mismatches("test://{name}", "test://a/b"));

	// The value of {+name} is taken as it is, slashes included.
	assertTrue(matches("file:///{+path}", "file:///srv/logs/app.log", {{"path", "srv/logs/app.log"}}));
	assertTrue(matches("file:///logs/{date}/{+path}", "file:///logs/2026-11-30/app/x.log", {{"date", "2026-11-30"}, {"path", "app/x.log"}}));
	assertTrue(matches("x:{+path}", "x:a%20b", {{"path", "a%20b"}}));

	// The value of {name} is percent-decoded, an escaped slash included; a
	// percent sign that starts no escape matches nothing.
	assertTrue(matches("test://{name}", "test://a%20b", {{"name", "a b"}}));
	assertTrue(matches("test://{name}/x", "test://a%2Fb/x", {{"name", "a/b"}}));
	assertTrue(mismatches("test://{name}", "test://a%zz"));
	assertTrue(mismatches("test://{name}", "test://a%2"));
	assertTrue(matches("test://{+name}/x", "test://a%2Fb/x", {{"name", "a%2Fb"}}));

	// A value ends where the text behind its expression comes first; before
	// the last text of the template, where that text ends the URI.
	assertTrue(matches("{a}-{b}", "x-y-z", {{"a", "x"}, {"b", "y-z"}}));
	assertTrue(matches("{a}.txt", "x.txt.txt", {{"a", "x.txt"}}));
	assertTrue(matches("{a}-{b}-end", "x-y-z-end", {{"a", "x"}, {"b", "y-z"}}));
	assertTrue(mismatches("{a}-{b}-end", "x-y-z"));
	assertTrue(mismatches("{a}.txt", ".txt"));

	// A long URI of nothing but the text between two expressions is told
	// apart at once.
	assertTrue(mismatches("{a}/{b}/{c}/{d}/end", std::string(200000, '/')));

	const std::vector<std::string> names = templateOf("x/{a}/{+b.c}/{d_1}").variables();
	assertEqual(static_cast<std::size_t>(3), names.size());
	assertEqual(std::string("a"), names[0]);
	assertEqual(std::string("b.c"), names[1]);
	assertEqual(std::string("d_1"), names[2]);
	assertTrue(templateOf("test://fixed").variables().empty());

	ResourceTemplate full = templateOf("test://{name}", "files");
	full.title = "Files";
	full.description = "The files.";
	full.mimeType = "text/plain";
	const ResourceTemplate read = ResourceTemplate::fromObject(full.toObject());
	assertEqual(std::string("test://{name}"), read.uriTemplate);
	assertEqual(std::string("files"), read.name);
	assertEqual(std::string("Files"), read.title);
	assertEqual(std::string("The files."), read.description);
	assertEqual(std::string("text/plain"), read.mimeType);
	assertTrue(!templateOf("test://{name}").toObject()->has("mimeType"));
	try
	{
		static_cast<void>(ResourceTemplate::fromObject(new Object));
		fail("a template without a uriTemplate must be refused");
	}
	catch (const Poco::DataFormatException&)
	{
	}
}


void FeaturesTest::testTemplateMatchValues()
{
	const std::optional<Values> values = templateOf("file:///logs/{date}/{+path}").match("file:///logs/2026-11-30/app/x.log");
	assertTrue(values.has_value());
	assertTrue(*values == Values({{"date", "2026-11-30"}, {"path", "app/x.log"}}));
	const std::optional<Values> none = templateOf("test://fixed").match("test://fixed");
	assertTrue(none.has_value());
	assertTrue(none->empty());
	assertTrue(!templateOf("test://{name}").match("test://a/b").has_value());
	assertTrue(!templateOf("test://fixed").match("test://fixed/more").has_value());
}


void FeaturesTest::testResourceTemplateInvalid()
{
	const std::string invalid[] = {
		"test://{", "test://}", "test://a}b{c", "test://{}", "test://{+}", "test://{a}{b}", "test://{a,b}",
		"test://{#a}", "test://{?a}", "test://{a:3}", "test://{a*}", "test://{ a }", "test://{a}/{a}", "test://{a{b}}"
	};
	Server server;
	for (const std::string& uriTemplate: invalid)
	{
		try
		{
			static_cast<void>(templateOf(uriTemplate).variables());
			fail("variables() must refuse " + uriTemplate);
		}
		catch (const Poco::DataFormatException&)
		{
		}
		try
		{
			static_cast<void>(templateOf(uriTemplate).match("test://x"));
			fail("match() must refuse " + uriTemplate);
		}
		catch (const Poco::DataFormatException&)
		{
		}
		try
		{
			server.registerResourceTemplate(templateOf(uriTemplate), [](const std::string&, const Values&, const RequestContext&) { return ResourceContents(); });
			fail("the server must refuse " + uriTemplate);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
	try
	{
		server.registerResourceTemplate(templateOf(""), [](const std::string&, const Values&, const RequestContext&) { return ResourceContents(); });
		fail("a template without a URI template must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		server.registerResourceTemplate(templateOf("test://{name}"), Poco::AI::MCP::ResourceTemplate::Reader());
		fail("a template without a reader must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	// Nothing was registered: the server has no resources.
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(server.handle(request(Id(1), "resources/templates/list"))));
}


void FeaturesTest::testResourceTemplates()
{
	Server server;
	buildServer(server);
	ResourceTemplate notes = templateOf("test://notes/{id}", "notes");
	notes.title = "Notes";
	notes.mimeType = "text/markdown";
	server.registerResourceTemplate(notes, [](const std::string&, const Values& values, const RequestContext&)
	{
		ResourceContents contents;
		contents.text = "note " + values.at("id");
		return contents;
	});
	server.registerResourceTemplate(templateOf("test://{+rest}", "anything"), [](const std::string& uri, const Values& values, const RequestContext&) -> ResourceContents
	{
		if (values.at("rest") == "missing/note") throw Poco::AI::MCP::RequestRefusedException("No such note", static_cast<int>(ErrorCode::INVALID_PARAMS));
		ResourceContents contents;
		contents.uri = uri + "#seen";
		contents.mimeType = "text/plain";
		contents.text = "rest " + values.at("rest");
		return contents;
	});

	// The templates are listed in the order of their URI templates.
	Object::Ptr pResult = result(server.handle(request(Id(1), "resources/templates/list")));
	const Array::Ptr pTemplates = pResult->getArray("resourceTemplates");
	assertEqual(static_cast<std::size_t>(2), pTemplates->size());
	assertEqual(std::string("test://notes/{id}"), pTemplates->getObject(0)->getValue<std::string>("uriTemplate"));
	assertEqual(std::string("notes"), pTemplates->getObject(0)->getValue<std::string>("name"));
	assertEqual(std::string("Notes"), pTemplates->getObject(0)->getValue<std::string>("title"));
	assertEqual(std::string("text/markdown"), pTemplates->getObject(0)->getValue<std::string>("mimeType"));
	assertEqual(std::string("test://{+rest}"), pTemplates->getObject(1)->getValue<std::string>("uriTemplate"));
	assertTrue(pResult->has("ttlMs"));
	// A template is no resource of the list.
	assertEqual(static_cast<std::size_t>(3),
		result(server.handle(request(Id(2), "resources/list")))->getArray("resources")->size());

	// The first template a URI matches reads it; the contents get the URI
	// and the MIME type of the template unless the reader sets its own.
	Object::Ptr pContents = result(read(server, 3, std::string("test://notes/7")))->getArray("contents")->getObject(0);
	assertEqual(std::string("note 7"), pContents->getValue<std::string>("text"));
	assertEqual(std::string("test://notes/7"), pContents->getValue<std::string>("uri"));
	assertEqual(std::string("text/markdown"), pContents->getValue<std::string>("mimeType"));
	pContents = result(read(server, 4, std::string("test://notes/7/more")))->getArray("contents")->getObject(0);
	assertEqual(std::string("rest notes/7/more"), pContents->getValue<std::string>("text"));
	assertEqual(std::string("test://notes/7/more#seen"), pContents->getValue<std::string>("uri"));
	assertEqual(std::string("text/plain"), pContents->getValue<std::string>("mimeType"));

	// A resource of that very URI comes before the templates.
	pContents = result(read(server, 5, std::string("test://logo")))->getArray("contents")->getObject(0);
	assertTrue(pContents->has("blob"));

	// A URI no template matches is not found, and a reader says so itself
	// for values it has no resource for.
	Object::Ptr pReply = read(server, 6, std::string("other://notes/7"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(std::string("other://notes/7"), pReply->getObject("error")->getObject("data")->getValue<std::string>("uri"));
	pReply = read(server, 7, std::string("test://missing/note"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(std::string("No such note"), pReply->getObject("error")->getValue<std::string>("message"));

	// Registering a URI template again replaces its template.
	server.registerResourceTemplate(templateOf("test://notes/{id}", "notes again"), [](const std::string&, const Values&, const RequestContext&)
	{
		ResourceContents contents;
		contents.text = "replaced";
		return contents;
	});
	pResult = result(server.handle(request(Id(9), "resources/templates/list")));
	assertEqual(static_cast<std::size_t>(2), pResult->getArray("resourceTemplates")->size());
	assertEqual(std::string("notes again"), pResult->getArray("resourceTemplates")->getObject(0)->getValue<std::string>("name"));
	assertEqual(std::string("replaced"), result(read(server, 10, std::string("test://notes/7")))->getArray("contents")->getObject(0)->getValue<std::string>("text"));
}


void FeaturesTest::testTemplatesChangedWhileReading()
{
	// A request reads a snapshot of the templates: one that stays registered is always read,
	// one registered meanwhile is read or not found.
	Server server;
	const auto readerOf = [](const std::string& text) -> Poco::AI::MCP::ResourceTemplate::Reader
	{
		return [text](const std::string&, const Values& values, const RequestContext&)
		{
			ResourceContents contents;
			contents.text = text + " " + values.at("name");
			return contents;
		};
	};
	constexpr int REGISTRATIONS = 200;
	server.registerResourceTemplate(templateOf("test://docs/{name}"), readerOf("first"));
	std::atomic<bool> done(false);
	std::thread writer([&server, &done, &readerOf]()
	{
		for (int i = 0; i < REGISTRATIONS; ++i)
		{
			server.registerResourceTemplate(templateOf("test://more" + std::to_string(i) + "/{name}"), readerOf("more"));
			server.registerResourceTemplate(templateOf("test://docs/{name}"), readerOf(i % 2 == 0 ? "second" : "first"));
		}
		done = true;
	});
	const auto text = [](const Object::Ptr& pReply)
	{
		return pReply->isObject("result") ? result(pReply)->getArray("contents")->getObject(0)->getValue<std::string>("text") : std::string();
	};
	std::atomic<int> failures(0);
	std::vector<std::thread> readers;
	for (int r = 0; r < 4; ++r)
	{
		readers.emplace_back([&server, &done, &failures, &text, r]()
		{
			for (int i = 0; !done || i < 100; ++i)
			{
				const std::string docs = text(read(server, 2 * i, std::string("test://docs/x")));
				if (docs != "first x" && docs != "second x") ++failures;
				const Object::Ptr pMore = read(server, 2 * i + 1, "test://more" + std::to_string((r + i) % REGISTRATIONS) + "/x");
				if (text(pMore) != "more x" && errorCode(pMore) != code(ErrorCode::INVALID_PARAMS)) ++failures;
			}
		});
	}
	writer.join();
	for (std::thread& reader: readers) reader.join();
	assertEqual(0, failures.load());
}


void FeaturesTest::testTemplateReaderIsCopied()
{
	// Requests do not share the state a reader keeps.
	Server server;
	server.registerResourceTemplate(templateOf("test://docs/{name}"), [reads = 0](const std::string&, const Values&, const RequestContext&) mutable
	{
		ResourceContents contents;
		contents.text = std::to_string(++reads);
		return contents;
	});
	for (int i = 1; i <= 2; ++i)
	{
		assertEqual(std::string("1"), result(read(server, i, std::string("test://docs/x")))->getArray("contents")->getObject(0)->getValue<std::string>("text"));
	}
}


void FeaturesTest::testCompletion()
{
	Server server;
	buildServer(server);
	server.registerResourceTemplate(templateOf("test://notes/{id}", "notes"), [](const std::string&, const Values&, const RequestContext&) { return ResourceContents(); });

	// Without a completer, the server has no completions.
	const std::string greetRequest = "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"A\"}}";
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(server.handle(completeRequest(1, greetRequest))));

	std::string seen;
	server.registerPromptCompleter("greet", [&seen](const std::string& argument, const std::string& value, const Values& resolved, const RequestContext& context)
	{
		seen = argument + "=" + value + ";" + std::to_string(resolved.size()) + (resolved.contains("tone") ? ";tone=" + resolved.at("tone") : "") + ";" + context.protocolVersion;
		return std::vector<std::string>{"Ada", "Alan"};
	});
	server.registerResourceCompleter("test://notes/{id}", [](const std::string& argument, const std::string&, const Values&, const RequestContext&)
	{
		// More than a result may carry.
		return std::vector<std::string>(150, argument);
	});

	Object::Ptr pResult = result(server.handle(completeRequest(2, greetRequest)));
	assertEqual(std::string("who=A;0;") + Poco::AI::MCP::PROTOCOL_VERSION, seen);
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
	assertTrue(!pResult->has("ttlMs"));
	Object::Ptr pCompletion = pResult->getObject("completion");
	assertEqual(static_cast<std::size_t>(2), pCompletion->getArray("values")->size());
	assertEqual(std::string("Ada"), pCompletion->getArray("values")->getElement<std::string>(0));
	assertEqual(std::string("Alan"), pCompletion->getArray("values")->getElement<std::string>(1));
	assertEqual(2, pCompletion->getValue<int>("total"));
	assertTrue(!pCompletion->getValue<bool>("hasMore"));

	// The arguments that are filled in already come with the request.
	pResult = result(server.handle(completeRequest(3, "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":{\"arguments\":{\"tone\":\"warm\"}}}")));
	assertEqual(std::string("who=;1;tone=warm;") + Poco::AI::MCP::PROTOCOL_VERSION, seen);

	// A result carries the first hundred suggestions, and says how many
	// there are.
	pCompletion = result(server.handle(completeRequest(4, "{\"ref\":{\"type\":\"ref/resource\",\"uri\":\"test://notes/{id}\"},\"argument\":{\"name\":\"id\",\"value\":\"\"}}")))->getObject("completion");
	assertEqual(Server::MAX_COMPLETION_VALUES, pCompletion->getArray("values")->size());
	assertEqual(std::string("id"), pCompletion->getArray("values")->getElement<std::string>(99));
	assertEqual(150, pCompletion->getValue<int>("total"));
	assertTrue(pCompletion->getValue<bool>("hasMore"));

	// A prompt or a resource without a completer has no suggestions.
	Prompt plain;
	plain.name = "plain";
	server.registerPrompt(plain, [](const Object::Ptr&, const RequestContext&) { return Array::Ptr(new Array); });
	pCompletion = result(server.handle(completeRequest(5, "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"plain\"},\"argument\":{\"name\":\"a\",\"value\":\"\"}}")))->getObject("completion");
	assertEqual(static_cast<std::size_t>(0), pCompletion->getArray("values")->size());
	assertEqual(0, pCompletion->getValue<int>("total"));
	assertTrue(!pCompletion->getValue<bool>("hasMore"));
	pCompletion = result(server.handle(completeRequest(6, "{\"ref\":{\"type\":\"ref/resource\",\"uri\":\"test://readme\"},\"argument\":{\"name\":\"a\",\"value\":\"\"}}")))->getObject("completion");
	assertEqual(static_cast<std::size_t>(0), pCompletion->getArray("values")->size());
}


void FeaturesTest::testCompletionErrors()
{
	Server server;
	buildServer(server);
	server.registerPromptCompleter("greet", noSuggestions);

	const std::string invalid[] = {
		"{}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"}}",
		"{\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":\"greet\",\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\"}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":7,\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":7}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":{\"arguments\":{\"tone\":7}}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":{\"arguments\":[\"warm\"]}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":\"warm\"}",
		"{\"ref\":{\"type\":\"ref/prompt\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"unknown\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/resource\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/resource\",\"uri\":\"test://unknown\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"type\":\"ref/tool\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}",
		"{\"ref\":{\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"}}"
	};
	for (const std::string& params: invalid)
	{
		const Object::Ptr pReply = server.handle(completeRequest(1, params));
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	}
	// A context without arguments is none.
	assertEqual(0, errorCode(server.handle(completeRequest(2, "{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":{}}"))));

	// An object held by value is refused as any other value is.
	const std::string valid("{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"greet\"},\"argument\":{\"name\":\"who\",\"value\":\"\"},\"context\":{\"arguments\":{\"tone\":\"warm\"}}}");
	assertEqual(0, errorCode(server.handle(completeRequest(3, valid))));
	for (const char* name: {"ref", "argument", "context"})
	{
		const Object::Ptr pRequest = completeRequest(4, valid);
		holdByValue(pRequest->getObject("params"), name);
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(pRequest)));
	}
	const Object::Ptr pRequest = completeRequest(5, valid);
	holdByValue(pRequest->getObject("params")->getObject("context"), "arguments");
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(pRequest)));

	try
	{
		server.registerPromptCompleter("", noSuggestions);
		fail("a completer without a prompt name must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		server.registerPromptCompleter("greet", Poco::AI::MCP::Server::Completer());
		fail("an empty prompt completer must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		server.registerResourceCompleter("", noSuggestions);
		fail("a completer without a URI template must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		server.registerResourceCompleter("test://{name}", Poco::AI::MCP::Server::Completer());
		fail("an empty resource completer must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void FeaturesTest::testPromptsList()
{
	Server server;
	buildServer(server);
	Array::Ptr pPrompts = result(server.handle(request(Id(1), "prompts/list")))->getArray("prompts");
	assertEqual(1u, static_cast<unsigned>(pPrompts->size()));
	Object::Ptr pGreet = pPrompts->getObject(0);
	assertEqual(std::string("greet"), pGreet->getValue<std::string>("name"));
	assertEqual(std::string("Greeting"), pGreet->getValue<std::string>("title"));
	Array::Ptr pArguments = pGreet->getArray("arguments");
	assertEqual(2u, static_cast<unsigned>(pArguments->size()));
	assertTrue(pArguments->getObject(0)->getValue<bool>("required"));
	assertTrue(!pArguments->getObject(1)->getValue<bool>("required"));

	// An application can hold the arguments, and each of them, by value.
	Object argument;
	argument.set("name", "city");
	Array arguments;
	arguments.add(argument);
	Object::Ptr pByValue = new Object;
	pByValue->set("name", "forecast");
	pByValue->set("arguments", arguments);
	const Prompt byValue = Prompt::fromObject(pByValue);
	assertEqual(static_cast<std::size_t>(1), byValue.arguments.size());
	assertEqual(std::string("city"), byValue.arguments[0].name);
}


void FeaturesTest::testPromptGet()
{
	Server server;
	buildServer(server);
	Object::Ptr pArgs = new Object;
	pArgs->set("who", "world");
	Object::Ptr pResult = result(getPrompt(server, 1, "greet", pArgs));
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("Greets someone."), pResult->getValue<std::string>("description"));
	assertTrue(!pResult->has("ttlMs"));
	Object::Ptr pMessage = pResult->getArray("messages")->getObject(0);
	assertEqual(std::string("user"), pMessage->getValue<std::string>("role"));
	assertEqual(std::string("Hello world plainly"), pMessage->getObject("content")->getValue<std::string>("text"));
}


void FeaturesTest::testPromptArgumentErrors()
{
	Server server;
	buildServer(server);

	// The required argument is missing.
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(getPrompt(server, 1, "greet", nullptr)));
	Object::Ptr pArgs = new Object;
	pArgs->set("mood", "warmly");
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(getPrompt(server, 2, "greet", pArgs)));

	// Argument values are strings.
	pArgs = new Object;
	pArgs->set("who", 42);
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(getPrompt(server, 3, "greet", pArgs)));

	// Unknown prompt, and a name that is not a string.
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(getPrompt(server, 4, "nope", nullptr)));
	Object::Ptr pParams = new Object;
	pParams->set("name", true);
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(request(Id(5), "prompts/get", pParams))));
}


void FeaturesTest::testCursorRefused()
{
	// Every list comes in one page, so no cursor is valid, the empty one included.
	Server server;
	buildServer(server);
	constexpr const char* METHODS[] = {"tools/list", "resources/list", "resources/templates/list", "prompts/list"};
	int id = 1;
	for (const char* method: METHODS)
	{
		Object::Ptr pParams = new Object;
		pParams->set("cursor", "");
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(request(Id(id++), method, pParams))));
	}
}


void FeaturesTest::testRegistrationRefused()
{
	Server server;
	Resource resource;
	resource.name = "no uri";
	try
	{
		server.registerResource(resource, [](const std::string&, const RequestContext&) { return ResourceContents(); });
		fail("a resource without a URI must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	resource.uri = "test://x";
	try
	{
		server.registerResource(resource, Poco::AI::MCP::Resource::Reader());
		fail("a resource without a reader must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	Prompt prompt;
	prompt.name = "p";
	try
	{
		server.registerPrompt(prompt, Poco::AI::MCP::Prompt::Renderer());
		fail("a prompt without a renderer must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void FeaturesTest::setUp()
{
}


void FeaturesTest::tearDown()
{
}


CppUnit::Test* FeaturesTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("FeaturesTest");

	CppUnit_addTest(pSuite, FeaturesTest, testResourcesList);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceReadText);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceReadBlob);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceNotFound);
	CppUnit_addTest(pSuite, FeaturesTest, testHandlerExceptions);
	CppUnit_addTest(pSuite, FeaturesTest, testErrorOfAnotherServer);
	CppUnit_addTest(pSuite, FeaturesTest, testExceptionTextInLog);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceTemplatesEmpty);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceTemplateMatch);
	CppUnit_addTest(pSuite, FeaturesTest, testTemplateMatchValues);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceTemplateInvalid);
	CppUnit_addTest(pSuite, FeaturesTest, testResourceTemplates);
	CppUnit_addTest(pSuite, FeaturesTest, testTemplatesChangedWhileReading);
	CppUnit_addTest(pSuite, FeaturesTest, testTemplateReaderIsCopied);
	CppUnit_addTest(pSuite, FeaturesTest, testCompletion);
	CppUnit_addTest(pSuite, FeaturesTest, testCompletionErrors);
	CppUnit_addTest(pSuite, FeaturesTest, testPromptsList);
	CppUnit_addTest(pSuite, FeaturesTest, testPromptGet);
	CppUnit_addTest(pSuite, FeaturesTest, testPromptArgumentErrors);
	CppUnit_addTest(pSuite, FeaturesTest, testCursorRefused);
	CppUnit_addTest(pSuite, FeaturesTest, testRegistrationRefused);

	return pSuite;
}
