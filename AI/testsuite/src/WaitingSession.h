//
// WaitingSession.h
//
// An HTTP session that tells when it is about to wait for the rest of a body.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef WaitingSession_INCLUDED
#define WaitingSession_INCLUDED


#include "Poco/AI/LLMProvider.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/URI.h"
#include <functional>
#include <ios>
#include <memory>


class WaitingSession: public Poco::Net::HTTPClientSession
	/// A session that calls a hook when a part of the body of a response has
	/// arrived and a read is about to wait for more. The body needs a
	/// Content-Length.
{
public:
	using Hook = std::function<void (WaitingSession& session)>;
		/// Called on the thread that reads, before the read.

	WaitingSession() = delete;

	WaitingSession(const Poco::URI& uri, const Hook& hook);
		/// Creates a session to the host of uri.

	[[nodiscard]] static Poco::AI::LLMProvider::SessionFactory factory(const Hook& hook);
		/// Returns a factory of sessions with the hook.

	static void timeOut(WaitingSession& session);
		/// A hook that lets the read time out.

	static void breakOff(WaitingSession& session);
		/// A hook that throws what a read of a connection that breaks throws.

protected:
	[[nodiscard]] int read(char* buffer, std::streamsize length) override;

private:
	Hook _hook;
	bool _hasRead = false;
};


//
// inlines
//
inline WaitingSession::WaitingSession(const Poco::URI& uri, const Hook& hook):
	Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
	_hook(hook)
{
}


inline Poco::AI::LLMProvider::SessionFactory WaitingSession::factory(const Hook& hook)
{
	return [hook](const Poco::URI& uri)
	{
		return std::make_unique<WaitingSession>(uri, hook);
	};
}


inline void WaitingSession::timeOut(WaitingSession& session)
{
	session.setReceiveTimeout(Poco::Timespan(50*Poco::Timespan::MILLISECONDS));
}


inline void WaitingSession::breakOff(WaitingSession&)
{
	throw Poco::Net::ConnectionResetException();
}


inline int WaitingSession::read(char* buffer, std::streamsize length)
{
	if (_hasRead && !dataPending()) _hook(*this);
	const int n = Poco::Net::HTTPClientSession::read(buffer, length);
	if (n > 0) _hasRead = true;
	return n;
}


#endif // WaitingSession_INCLUDED
