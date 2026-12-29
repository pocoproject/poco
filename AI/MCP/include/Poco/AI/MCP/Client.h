//
// Client.h
//
// Library: AI/MCP
// Package: Core
// Module:  Client
//
// Definition of the Client class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Client_INCLUDED
#define AIMCP_Client_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>


namespace Poco::AI::MCP {


struct AIMCP_API ServerDescription
	/// What server/discover tells about a server.
{
	std::vector<std::string> supportedVersions;
		/// The protocol revisions the server implements.
	Poco::JSON::Object::Ptr capabilities;
		/// The server's capabilities, e.g. {"tools": {}}; never null.
	std::string instructions;
		/// How to use the server, if it says.
	Implementation serverInfo;
		/// The server's name and version, if it reports them.
};


class AIMCP_API Client
	/// The client side of MCP protocol revision 2026-07-28, written once over
	/// the virtual exchange() of a transport: StreamClient for a pair of
	/// streams, ProcessClient for a server process (the stdio transport), and
	/// Poco::AI::MCP::HTTP::HTTPClient for the Streamable HTTP transport.
	///
	/// Every request carries the protocol revision, the client's capabilities
	/// (those of its input handlers) and the client info in its _meta object.
	/// A reply must match the request's id and carry a result object or an
	/// error object; an error reply becomes an MCPException with the error's
	/// code. Lists are fetched page by page up to a limit of pages and one
	/// of values.
	///
	/// The specification asks a client to send server/discover first: call
	/// discover() before any other request. A server of an earlier revision
	/// answers it with an error (METHOD_NOT_FOUND, for instance), or with a
	/// result that does not list 2026-07-28, which discover() reports as an
	/// MCPException with code UNSUPPORTED_PROTOCOL_VERSION. Requests sent
	/// without it reach such a server and fail in its own terms.
	///
	/// A tools/call, resources/read or prompts/get the server answers with an
	/// input_required result is sent again, with a new id, the server's
	/// requestState and the answers to the requests of the result, up to a
	/// limit of rounds. The client answers the requests it has an input
	/// handler for (see setInputHandler()), and declares the capabilities of
	/// its handlers with every request. Without handlers it declares no
	/// capabilities, so a server must not ask it for input; a request the
	/// client has no handler for, or that needs more than it declared, ends
	/// the call with a Poco::ProtocolException.
	///
	/// A request the server refuses with UNSUPPORTED_PROTOCOL_VERSION,
	/// while it lists this client's revision among those it implements, is
	/// sent once more.
	///
	/// Calls are serialized: a client runs one call at a time, whichever
	/// thread calls it. A call waits for the one before it to end.
	///
	/// What a server returns is untrusted input, tool descriptions and
	/// annotations included.
{
public:
	static constexpr int DEFAULT_MAX_PAGES = 100;
		/// The default limit of pages a list call fetches.

	static constexpr std::size_t DEFAULT_MAX_LIST_VALUES = DEFAULT_MAX_MESSAGE_VALUES;
		/// The default limit of the values of the pages of a list.

	static constexpr int DEFAULT_MAX_INPUT_ROUNDS = 8;
		/// The default limit of times a request is sent while the server
		/// answers it with input_required.

	using InputHandler = std::function<Poco::JSON::Object::Ptr (const std::string& method, const Poco::JSON::Object::Ptr& params)>;
		/// Fulfills a request a server sends with an input_required result:
		/// elicitation/create, which asks the user to fill in a form,
		/// sampling/createMessage, which asks for a completion of a model,
		/// or roots/list. Gets the method and the params of the request,
		/// null without any, and returns its result, e.g. {"action":
		/// "accept", "content": {...}} for an elicitation. What the server
		/// asks for is untrusted input: a handler shows a user what it is
		/// asked, and does not answer in its place. An exception of the
		/// handler ends the call it was asked for. A handler does not call
		/// the client that calls it.

	using CancelCheck = std::function<bool ()>;
		/// Returns true once a call is to be abandoned. The client asks it
		/// about ten times a second while it waits, maybe from another thread,
		/// but never from two at a time, and for the last time when it returns
		/// true or throws: either cancels the call. It must not call the client.

	Client(const Client&) = delete;
	Client(Client&&) = delete;
	Client& operator = (const Client&) = delete;
	Client& operator = (Client&&) = delete;

	virtual ~Client();
		/// Destroys the client.

	void setClientInfo(const Implementation& info);
		/// Sets the name and version the client sends with every request,
		/// Implementation::library() by default. Without a name, requests carry
		/// no client info; the specification asks a client to send it unless it
		/// is told not to.

	[[nodiscard]] Implementation getClientInfo() const;
		/// Returns the client info.

	void setTimeout(std::chrono::milliseconds timeout);
		/// Sets how long a request may take, 60 seconds by default;
		/// std::chrono::milliseconds::max() is in effect no limit. The timeout
		/// holds for each request: a call that sends several, such as one for
		/// each page of a list, can take longer.
		///
		/// Over HTTP some steps that set up a connection, such as the lookup
		/// of the host name, can take longer: see
		/// Poco::AI::MCP::HTTP::HTTPClient. Transports that cannot time a read
		/// out say so.

	[[nodiscard]] std::chrono::milliseconds getTimeout() const;
		/// Returns the timeout of a request.

	void setMaxPages(int maxPages);
		/// Sets how many pages a list call fetches at most.

	[[nodiscard]] int getMaxPages() const;
		/// Returns how many pages a list call fetches at most.

	void setMaxListValues(std::size_t maxValues);
		/// Sets how many JSON values the pages of a list may have together;
		/// zero is no limit. A list call keeps the entries of all pages until
		/// it returns, while the limits of a transport bound one page only
		/// (see DEFAULT_MAX_MESSAGE_VALUES): once the pages have more values
		/// and the list still goes on, the call ends with a
		/// Poco::ProtocolException.

	[[nodiscard]] std::size_t getMaxListValues() const;
		/// Returns how many JSON values the pages of a list may have together.

	void setMaxInputRounds(int maxRounds);
		/// Sets how many times a request is sent at most while the server
		/// answers it with input_required.

	[[nodiscard]] int getMaxInputRounds() const;
		/// Returns how many times a request is sent at most while the server
		/// answers it with input_required.

	void setInputHandler(const std::string& capability, const Poco::JSON::Object::Ptr& declaration, InputHandler handler);
		/// Declares a capability of the client, elicitation, sampling or
		/// roots, with the object that describes it, e.g. {"form": {}} for
		/// an elicitation of forms alone, or null for an empty one, and sets
		/// the handler of the requests that need it. An empty handler
		/// withdraws the capability.
		///
		/// The handler gets only requests the declaration covers. An empty
		/// declaration takes forms, and sampling without tools. The url mode
		/// of elicitation needs {"url": {}}, or {"form": {}, "url": {}} to
		/// take forms too, and sampling with tools needs {"tools": {}}.
		///
		/// Throws Poco::InvalidArgumentException for another capability.

	[[nodiscard]] ServerDescription discover();
		/// Sends server/discover.
		///
		/// Throws MCPException with code UNSUPPORTED_PROTOCOL_VERSION if the
		/// server does not implement this client's protocol revision, and
		/// Poco::ProtocolException if the result has no supportedVersions array
		/// of strings.

	[[nodiscard]] std::vector<Tool> listTools();
		/// Returns the server's tools, all pages. Entries without a name or an
		/// input schema object are left out.

	[[nodiscard]] ToolResult callTool(const std::string& name, const Poco::JSON::Object::Ptr& arguments = nullptr);
		/// Calls a tool. A tool that fails returns a result with isError set;
		/// an MCPException means the call itself failed (an unknown tool, for
		/// instance).
		///
		/// A HEADER_MISMATCH error, which the Streamable HTTP transport gets
		/// when the definition of the tool it knows is missing or out of date,
		/// makes the client list the tools again and call once more.

	[[nodiscard]] ToolResult callTool(const std::string& name, const Poco::JSON::Object::Ptr& arguments, const CancelCheck& cancelled);
		/// Calls a tool, until cancelled returns true: the client then waits no
		/// longer for the reply, lets the server know, and throws a
		/// CallCancelledException. The server may have run the tool, or run it
		/// to its end. A cancel also ends the wait for another call of the
		/// client. An empty function cancels nothing.
		///
		/// Some waits go on until they end or time out: the lookup of a host
		/// name, an authorization, an input handler, and with a StreamClient
		/// the wait for the next message of the server.

	[[nodiscard]] std::vector<Resource> listResources();
		/// Returns the server's resources, all pages.

	[[nodiscard]] std::vector<ResourceContents> readResource(const std::string& uri);
		/// Reads a resource.

	[[nodiscard]] std::vector<Prompt> listPrompts();
		/// Returns the server's prompts, all pages.

	[[nodiscard]] Poco::JSON::Object::Ptr getPrompt(const std::string& name, const Poco::JSON::Object::Ptr& arguments = nullptr);
		/// Renders a prompt; returns the result object with its messages array.

	[[nodiscard]] Poco::JSON::Object::Ptr call(const std::string& method, const Poco::JSON::Object::Ptr& params = nullptr);
		/// Sends a request and returns its result object; for methods the
		/// class does not wrap. The request carries a copy of params whose
		/// _meta object keeps what the caller put in it (a progressToken, for
		/// instance) and gets the protocol revision, the client capabilities
		/// and the client info from the client.
		///
		/// Throws MCPException for an error reply, Poco::ProtocolException for
		/// a reply that breaks the protocol, Poco::InvalidArgumentException if
		/// params has a _meta member that is not an object, and the transport's
		/// exceptions, e.g. Poco::TimeoutException.

protected:
	Client();
		/// Creates the client.

	[[nodiscard]] virtual Poco::JSON::Object::Ptr exchange(const Poco::JSON::Object::Ptr& request) = 0;
		/// Sends the request and returns its reply, the first message for
		/// which isReply() is true. Messages the server sends before it are
		/// passed over. The reply holds its objects and arrays by pointers, as
		/// parseMessage() returns them. Implemented by the transport.

	virtual void toolsListed(std::vector<Tool>& tools);
		/// Called by listTools() with the tools of all pages before they are
		/// returned. A transport may drop tools it cannot call, or remember
		/// what it needs to call them. Does nothing by default.

	[[nodiscard]] Request::Id nextId();
		/// Returns an id no request of the client had yet, for a transport
		/// that sends a request again as a new one. For exchange() only,
		/// which call() calls with the lock this needs held.

	[[nodiscard]] bool isCallCancelled() const noexcept;
		/// Returns true once the caller has cancelled the call that
		/// exchange() serves, and from then on. A transport asks it while it
		/// waits, from any thread, and then ends exchange() with any
		/// exception: the caller gets a CallCancelledException.

	[[nodiscard]] static Poco::JSON::Object::Ptr cancelNotification(const Request::Id& id, const std::string& reason);
		/// The notifications/cancelled for the request with the id.

	[[nodiscard]] static bool isReply(const Poco::JSON::Object::Ptr& message, const Request::Id& id);
		/// Returns true if message is the reply to the request with the given
		/// id: a message with that id that is not a request, or an error
		/// response without an id (or with a null one). call() refuses a reply
		/// that has neither a result nor an error.

private:
	struct Input
	{
		Poco::JSON::Object::Ptr declaration;
		InputHandler handler;
	};

	[[nodiscard]] std::vector<Poco::JSON::Object::Ptr> listAll(const std::string& method, const std::string& key, const CancelCheck& cancelled = CancelCheck());

	[[nodiscard]] Poco::JSON::Object::Ptr requestParams(const std::string& method, const Poco::JSON::Object::Ptr& params, const std::map<std::string, Input>& inputs) const;
		/// A copy of params whose _meta object gets the protocol revision,
		/// the capabilities of the inputs and the client info.

	[[nodiscard]] Poco::JSON::Object::Ptr call(const std::string& method, const Poco::JSON::Object::Ptr& params, const CancelCheck& cancelled);
	[[nodiscard]] std::vector<Tool> listTools(const CancelCheck& cancelled);

	[[nodiscard]] Poco::JSON::Object::Ptr sendRequest(const std::string& method, const Poco::JSON::Object::Ptr& params);
		/// Sends the request with a new id and returns its reply.
		///
		/// Throws a CallCancelledException if the call is cancelled.

	[[nodiscard]] Poco::JSON::Object::Ptr answer(const std::string& method, const Poco::JSON::Object::Ptr& pRequests, const std::map<std::string, Input>& inputs) const;
		/// The answers of the input handlers to the input requests of a
		/// reply to method.
		///
		/// Throws a CallCancelledException if the call is cancelled.

	mutable Poco::FastMutex _mutex;
	Poco::FastMutex _callMutex;
	CancelCheck _cancelled;
		/// Of the call that runs; set with _callMutex held.

	Implementation _clientInfo;
	std::map<std::string, Input> _inputs;
	std::chrono::milliseconds _timeout;
	int _maxPages = DEFAULT_MAX_PAGES;
	std::size_t _maxListValues = DEFAULT_MAX_LIST_VALUES;
	int _maxInputRounds = DEFAULT_MAX_INPUT_ROUNDS;
	Poco::Int64 _nextId = 1;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_Client_INCLUDED
