//
// Transport.cpp
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Transport
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/ChannelStream.h"
#include "Poco/RemotingNG/TCP/Frame.h"
#include "Poco/RemotingNG/TCP/FrameHandler.h"
#include "Poco/RemotingNG/Authenticator.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/InflatingStream.h"
#include "Poco/DeflatingStream.h"
#include "Poco/MemoryStream.h"
#include "Poco/CountingStream.h"
#include "Poco/BinaryWriter.h"
#include "Poco/BinaryReader.h"
#include "Poco/StreamCopier.h"
#include "Poco/NumberFormatter.h"
#include <utility>


using namespace std::string_literals;


namespace Poco::RemotingNG::TCP {


class AuthResponseFrameHandler: public FrameHandler
{
public:
	using Ptr = Poco::AutoPtr<AuthResponseFrameHandler>;

	struct Response
	{
		AuthenticateResult result;
		Poco::UInt64 token = 0;
	};

	explicit AuthResponseFrameHandler(Poco::UInt32 channel):
		_channel(channel)
	{
	}

	bool handleFrame(Connection::Ptr /*pConnection*/, Frame::Ptr pFrame) override
	{
		if (pFrame->channel() == _channel && pFrame->type() == Frame::FRAME_TYPE_AUTR)
		{
			Poco::MemoryInputStream istr(pFrame->payloadBegin(), pFrame->getPayloadSize());
			Poco::BinaryReader reader(istr, Poco::BinaryReader::NETWORK_BYTE_ORDER);
			Poco::UInt8 state = AuthenticateResult::AUTH_FAILED;
			reader >> state;
			Poco::UInt32 conversationID = 0;
			reader >> conversationID;
			Poco::UInt8 size = 0;
			reader >> size;
			Credentials creds;
			for (Poco::UInt8 i = 0; i < size; i++)
			{
				std::string key;
				std::string value;
				reader >> key >> value;
				creds.setAttribute(key, value);
			}
			Poco::UInt64 token = 0;
			if (state == AuthenticateResult::AUTH_DONE)
			{
				reader >> token;
			}

			// A truncated frame counts as AUTH_FAILED, the state of an empty Response.
			Response response;
			if (reader.good())
			{
				response = {AuthenticateResult(static_cast<AuthenticateResult::State>(state), creds, conversationID), token};
			}
			{
				Poco::FastMutex::ScopedLock lock(_mutex);
				_response = response;
			}
			_received.set();
			return true;
		}
		else return false;
	}

	[[nodiscard]] Response wait(long timeout)
		/// Returns a copy, as the next frame replaces the response at any time.
	{
		_received.wait(timeout);
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _response;
	}

private:
	Poco::UInt32 _channel;
	Poco::Event _received;
	Response _response;
	Poco::FastMutex _mutex;
};


const std::string Transport::PROTOCOL("tcp");


Transport::Transport(ConnectionManager& connectionManager):
	Transport(&connectionManager, nullptr)
{
}


Transport::Transport(Connection::Ptr pConnection):
	Transport(nullptr, std::move(pConnection))
{
	poco_check_ptr (_pBoundConnection);
}


Transport::Transport(ConnectionManager* pConnectionManager, Connection::Ptr pConnection):
	_pConnectionManager(pConnectionManager),
	_pBoundConnection(std::move(pConnection)),
	_timeout(DEFAULT_TIMEOUT, 0),
	_compression(false),
	_channel(0),
	_authToken(0),
	_authConnectionId(0),
	_logger(Poco::Logger::get("RemotingNG.TCP.Transport"s))
{
}


Transport::~Transport()
{
	try
	{
		if (_pConnection && _channel != 0)
		{
			_pConnection->releaseChannel(_channel);
		}
	}
	catch (...)
	{
		poco_unexpected();
	}
}


Poco::Timespan Transport::getTimeout() const
{
	return _timeout;
}


void Transport::setTimeout(const Poco::Timespan& timeout)
{
	Poco::FastMutex::ScopedLock lock(_authMutex);

	_timeout = timeout;
}


bool Transport::isCompressionEnabled() const
{
	return _compression;
}


void Transport::enableCompression(bool enable)
{
	_compression = enable;
}


const std::string& Transport::endPoint() const
{
	return _endPoint;
}


void Transport::setAuthenticator(ClientAuthenticator::Ptr pAuthenticator)
{
	Poco::FastMutex::ScopedLock lock(_authMutex);

	_pClientAuthenticator = pAuthenticator;
}


ClientAuthenticator::Ptr Transport::getAuthenticator() const
{
	Poco::FastMutex::ScopedLock lock(_authMutex);

	return _pClientAuthenticator;
}


void Transport::setCredentials(const Credentials& credentials)
{
	Poco::FastMutex::ScopedLock lock(_authMutex);

	_credentials = credentials;
	// force re-authentication with next request
	_authToken = 0;
	_authConnectionId = 0;
	_lastAuthenticatedConnectionId = 0;
}


const Credentials& Transport::getCredentials() const
{
	return _credentials;
}


void Transport::authenticateConnection(Connection::Ptr pConnection)
{
	const Poco::UInt32 connectionId = pConnection->id();
	// The renewal of an event subscription asks every time: no lock while nothing has changed.
	if (_lastAuthenticatedConnectionId == connectionId) return;

	Poco::FastMutex::ScopedLock lock(_authMutex);

	if (_credentials.countAttributes() == 0 || _pClientAuthenticator == nullptr) return;

	if (_authConnectionId != connectionId)
	{
		const Poco::UInt32 channel = pConnection->allocChannel();
		try
		{
			// The token is dropped: a request reads _authToken after authenticate() without
			// the lock, so only the thread that makes requests changes it.
			static_cast<void>(exchangeCredentials(pConnection, channel));
		}
		catch (...)
		{
			pConnection->releaseChannel(channel);
			throw;
		}
		pConnection->releaseChannel(channel);
	}
	_lastAuthenticatedConnectionId = connectionId;
}


void Transport::connect(const std::string& endPoint)
{
	_endPoint = endPoint;
	_endPointURI = endPoint;
}


void Transport::disconnect()
{
	_endPoint.clear();
	_endPointURI.clear();
}


bool Transport::connected() const
{
	return !_endPoint.empty();
}


Poco::RemotingNG::Serializer& Transport::beginMessage(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType)
{
	if (_logger.debug())
	{
		_logger.debug("Beginning one-way request '%s' to %s."s, messageName, _endPoint);
	}
	_pConnection = connection();
	_channel = _pConnection->allocChannel();
	authenticate();
	setupSerializer(oid, tid, messageType, Frame::FRAME_FLAG_ONEWAY);
	return _serializer;
}


void Transport::sendMessage(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& /*messageName*/, Poco::RemotingNG::SerializerBase::MessageType /*messageType*/)
{
	if (_logger.debug()) _logger.debug("Completing one-way request."s);

	if (_pDeflatingStream)
	{
		_pDeflatingStream->close();
		_pDeflatingStream = nullptr;
	}
	_pRequestStream->close();
	_pRequestStream = nullptr;
	_pConnection->releaseChannel(_channel);
	_channel = 0;
}


Poco::RemotingNG::Serializer& Transport::beginRequest(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType)
{
	if (_logger.debug())
	{
		_logger.debug("Beginning request '%s' to %s."s, messageName, _endPoint);
	}
	_pConnection = connection();
	_channel = _pConnection->allocChannel();
	authenticate();
	setupSerializer(oid, tid, messageType, 0);
	return _serializer;
}


Poco::RemotingNG::Deserializer& Transport::sendRequest(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType)
{
	if (_logger.debug()) _logger.debug("Sending request..."s);

	// Set up reply stream before closing request to avoid
	// race condition (no reply handler registered) with fast
	// connections.

	Poco::UInt32 frameType = 0;
	switch (messageType)
	{
	case Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST:
		frameType = Frame::FRAME_TYPE_REPL;
		break;

	case Poco::RemotingNG::SerializerBase::MESSAGE_EVENT:
		frameType = Frame::FRAME_TYPE_EVNR;
		break;

	default:
		poco_bugcheck();
	}

	_pReplyStream = new ChannelInputStream(_pConnection, frameType, _channel, _timeout);

	if (_pDeflatingStream)
	{
		_pDeflatingStream->close();
		_pDeflatingStream = nullptr;
	}
	_pRequestStream->close();
	_pRequestStream = nullptr;

	Poco::Timestamp requestTime;
	if (_pReplyStream->peek() < 0)
	{
		if (_timeout != 0 && requestTime.isElapsed(_timeout.totalMicroseconds()))
		{
			throw Poco::TimeoutException(Poco::format("request %s to object %s"s, messageName, _endPoint));
		}
		else
		{
			throw TransportException(Poco::format("no response received for request %s to object %s (server may be gone)"s, messageName, _endPoint));
		}
	}

	if (_compression)
	{
		_pInflatingStream = new Poco::InflatingInputStream(*_pReplyStream);
		_deserializer.setup(*_pInflatingStream);
	}
	else
	{
		_deserializer.setup(*_pReplyStream);
	}
	return _deserializer;
}


void Transport::endRequest()
{
	if (_logger.debug()) _logger.debug("Request done."s);

	_serializer.reset();
	_deserializer.reset();
	_pReplyStream = nullptr;
	_pInflatingStream = nullptr;
	_pConnection->releaseChannel(_channel);
	_channel = 0;
	_pConnection = nullptr;
}


Connection::Ptr Transport::connection()
{
	if (_pBoundConnection == nullptr) return _pConnectionManager->getConnection(_endPointURI);

	if (_pBoundConnection->state() != Connection::STATE_ESTABLISHED)
	{
		throw TransportException(Poco::format("Connection to %s is no longer established"s, _endPoint));
	}
	return _pBoundConnection;
}


void Transport::setupSerializer(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, Poco::RemotingNG::SerializerBase::MessageType messageType, Poco::UInt16 frameFlags)
{
	Poco::UInt32 frameType = 0;
	switch (messageType)
	{
	case Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST:
		frameType = Frame::FRAME_TYPE_REQU;
		break;

	case Poco::RemotingNG::SerializerBase::MESSAGE_EVENT:
		frameType = Frame::FRAME_TYPE_EVNT;
		break;

	default:
		poco_bugcheck();
	}

	if (_compression) frameFlags |= Frame::FRAME_FLAG_DEFLATE;
	if (_authToken) frameFlags |= Frame::FRAME_FLAG_AUTH;

	_pRequestStream = new ChannelOutputStream(_pConnection, frameType, _channel, frameFlags);
	if (_compression)
	{
		_pDeflatingStream = new Poco::DeflatingOutputStream(*_pRequestStream);
		_serializer.setup(*_pDeflatingStream);
	}
	else
	{
		_serializer.setup(*_pRequestStream);
	}
	if (_authToken)
	{
		_serializer.serializeToken(_authToken);
	}
	if (messageType == Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST)
	{
		_serializer.serializeEndPoint(oid, tid);
	}
	else
	{
		std::string eoid(oid);
		eoid += '#';
		eoid += _endPointURI.getFragment();
		_serializer.serializeEndPoint(eoid, tid);
	}
}


namespace
{
	void serializeCredentials(const Credentials& creds, Poco::BinaryWriter& writer)
	{
		poco_assert (creds.countAttributes() < 256);

		writer << static_cast<Poco::UInt8>(creds.countAttributes());
		std::vector<std::string> keys = creds.enumerateAttributes();
		for (std::vector<std::string>::const_iterator it = keys.begin(); it != keys.end(); ++it)
		{
			writer << *it << creds.getAttribute(*it);
		}
	}
}


void Transport::authenticate()
{
	Poco::FastMutex::ScopedLock lock(_authMutex);

	if (_credentials.countAttributes() > 0 && _authConnectionId != _pConnection->id() && _pClientAuthenticator != nullptr)
	{
		try
		{
			_authToken = exchangeCredentials(_pConnection, _channel);
			_authConnectionId = _pConnection->id();
		}
		catch (Poco::Exception&)
		{
			_authToken = 0;
			_authConnectionId = 0;
			throw;
		}
	}
}


Poco::UInt64 Transport::exchangeCredentials(Connection::Ptr pConnection, Poco::UInt32 channel)
{
	if (verifyCredentials(_credentials))
	{
		if (_logger.debug())
		{
			_logger.debug("Authenticating transport..."s);
		}
		AuthResponseFrameHandler::Ptr pAuthResponseFrameHandler = new AuthResponseFrameHandler(channel);
		pConnection->pushFrameHandler(pAuthResponseFrameHandler);
		Poco::UInt64 authToken = 0;
		try
		{
			Credentials clientCreds(_credentials);
			std::string mechanism = _pClientAuthenticator->startAuthentication(clientCreds);

			Frame::Ptr pFrame = new Frame(Frame::FRAME_TYPE_AUTH, channel, Frame::FRAME_FLAG_EOM, Frame::FRAME_MAX_SIZE);

			Poco::MemoryOutputStream ostr(pFrame->payloadBegin(), pFrame->maxPayloadSize());
			Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::NETWORK_BYTE_ORDER);

			writer << mechanism;
			serializeCredentials(clientCreds, writer);
			pFrame->setPayloadSize(static_cast<Poco::UInt16>(ostr.charsWritten()));
			pConnection->sendFrame(pFrame);

			if (_logger.debug())
			{
				_logger.debug("Waiting for authentication response..."s);
			}

			AuthResponseFrameHandler::Response response;
			bool cont = true;
			while (cont)
			{
				cont = false;
				response = pAuthResponseFrameHandler->wait(static_cast<long>(_timeout.totalMilliseconds()));
				if (_logger.debug())
				{
					_logger.debug("Authentication response received."s);
				}

				if (response.result.cont())
				{
					clientCreds.clearAttributes();
					if (_pClientAuthenticator->continueAuthentication(response.result.credentials(), clientCreds))
					{
						if (_logger.debug())
						{
							_logger.debug("Continuing authentication..."s);
						}

						Frame::Ptr pContinueFrame = new Frame(Frame::FRAME_TYPE_AUTC, channel, Frame::FRAME_FLAG_EOM, Frame::FRAME_MAX_SIZE);

						Poco::MemoryOutputStream continueStream(pContinueFrame->payloadBegin(), pContinueFrame->maxPayloadSize());
						Poco::BinaryWriter continueWriter(continueStream, Poco::BinaryWriter::NETWORK_BYTE_ORDER);

						continueWriter << response.result.conversationID();
						serializeCredentials(clientCreds, continueWriter);
						pContinueFrame->setPayloadSize(static_cast<Poco::UInt16>(continueStream.charsWritten()));
						pConnection->sendFrame(pContinueFrame);

						cont = true;
					}
				}
			}

			if (response.result.done())
			{
				if (!_pClientAuthenticator->isComplete()) throw AuthenticationFailedException("The server ended the authentication before it was verified");
				authToken = response.token;
				if (_logger.debug())
				{
					_logger.debug("Authentication done."s);
				}
			}
			else throw AuthenticationFailedException("The server refused the provided credentials");
		}
		catch (...)
		{
			pConnection->popFrameHandler(pAuthResponseFrameHandler);
			throw;
		}
		pConnection->popFrameHandler(pAuthResponseFrameHandler);
		return authToken;
	}
	else throw InvalidCredentialsException("Credentials too large");
}


bool Transport::verifyCredentials(const Credentials& creds)
{
	if (creds.countAttributes() < 256)
	{
		Poco::CountingOutputStream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::NETWORK_BYTE_ORDER);
		serializeCredentials(creds, writer);
		return ostr.chars() <= Frame::FRAME_MAX_PAYLOAD_SIZE;
	}
	else return false;
}


} // namespace Poco::RemotingNG::TCP
