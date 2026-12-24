#include "Poco/Net/TCPReactorAcceptor.h"
#include "Poco/ErrorHandler.h"
#include <atomic>
#include <utility>


namespace Poco::Net {


class TCPReactorAcceptor::WorkerReactor final: public SocketReactor
	/// Checks the time limits of its connections also when no socket is ready.
{
public:
	explicit WorkerReactor(ConnectionWatchPtr pWatch);
	WorkerReactor() = delete;

	[[nodiscard]] const ConnectionWatchPtr& watch() const;

protected:
	void onTimeout() override;

private:
	const ConnectionWatchPtr _pWatch;
};


TCPReactorAcceptor::WorkerReactor::WorkerReactor(ConnectionWatchPtr pWatch):
	_pWatch(std::move(pWatch))
{
}


const TCPReactorAcceptor::ConnectionWatchPtr& TCPReactorAcceptor::WorkerReactor::watch() const
{
	return _pWatch;
}


void TCPReactorAcceptor::WorkerReactor::onTimeout()
{
	_pWatch->check();
	SocketReactor::onTimeout();
}


TCPReactorAcceptor::TCPReactorAcceptor(Poco::Net::ServerSocket& socket, Poco::Net::SocketReactor& reactor,
									   TCPServerParams::Ptr pParams)
	: Poco::Net::SocketAcceptor<TCPReactorServerConnection>(socket, reactor),
	  _selfReactor(reactor),
	  _useSelfReactor(pParams->getUseSelfReactor()),
	  _pParams(pParams),
	  _serverSocket(socket)
{
	int workerThreads = _useSelfReactor ? 0 : _pParams->getMaxThreads();
	if (workerThreads > 0)
	{
		_threadPool = std::make_shared<Poco::ThreadPool>("TCPRW", workerThreads, workerThreads);
		for (int i = 0; i < workerThreads; i++)
		{
			const auto pWorkerReactor = std::make_shared<WorkerReactor>(std::make_shared<TCPReactorServerConnection::ConnectionWatch>());
			_workerReactors.push_back(pWorkerReactor);
			_threadPool->start(*pWorkerReactor);
		}
	}
	else
	{
		_useSelfReactor = true;
		_pSelfWatch = std::make_shared<TCPReactorServerConnection::ConnectionWatch>();
		_selfReactor.addEventHandler(_serverSocket,
			NObserver<TCPReactorAcceptor, TimeoutNotification>(*this, &TCPReactorAcceptor::onTimeout));
	}
}

TCPReactorAcceptor::~TCPReactorAcceptor()
{
	stop();
}

void TCPReactorAcceptor::stop()
{
	if (_stopped.exchange(true))
	{
		return;
	}
	_selfReactor.removeEventHandler(_serverSocket,
		NObserver<TCPReactorAcceptor, TimeoutNotification>(*this, &TCPReactorAcceptor::onTimeout));
	for (auto& worker : _workerReactors)
	{
		worker->stop();
	}
	if (_threadPool != nullptr)
	{
		_threadPool->joinAll();
	}
}

void TCPReactorAcceptor::onAccept(const AutoPtr<ReadableNotification>& pNf)
{
	const ConnectionWatchPtr pWatch = _pSelfWatch;

	// An exception escaping the accept path is re-dispatched by the reactor
	// as an ErrorNotification broadcast, closing every connection registered
	// for it on this reactor (all of them in self-reactor mode). Accept
	// failures (ECONNABORTED, EMFILE, a failing setsockopt on the accepted
	// socket) concern only the pending connection, so contain them here,
	// like TCPServer::run() does.
	try
	{
		SocketAcceptor<TCPReactorServerConnection>::onAccept(pNf);
	}
	catch (Poco::Exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (std::exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (...)
	{
		ErrorHandler::handle();
	}
	// Rounds that only accept still close the connections that have passed their time limit.
	// Comes last: a close callback can destroy this acceptor.
	if (pWatch != nullptr) pWatch->check();
}

void TCPReactorAcceptor::setTimeoutCallback(const TimeoutCallback& cb)
{
	_timeoutCallback = cb;
	NObserver<TCPReactorAcceptor, TimeoutNotification> observer(*this, &TCPReactorAcceptor::onTimeout);
	if (!_selfReactor.hasEventHandler(_serverSocket, observer))
	{
		_selfReactor.addEventHandler(_serverSocket, observer);
	}
}

void TCPReactorAcceptor::onTimeout(const AutoPtr<TimeoutNotification>&)
{
	const ConnectionWatchPtr pWatch = _pSelfWatch;
	try
	{
		if (_timeoutCallback != nullptr) _timeoutCallback();
	}
	catch (Poco::Exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (std::exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (...)
	{
		ErrorHandler::handle();
	}
	// Comes last: a close callback can destroy this acceptor.
	if (pWatch != nullptr) pWatch->check();
}

SocketReactor& TCPReactorAcceptor::reactor()
{
	return nextReactor().first;
}


std::pair<SocketReactor&, TCPReactorAcceptor::ConnectionWatchPtr> TCPReactorAcceptor::nextReactor()
{
	if (_useSelfReactor)
	{
		return {_selfReactor, _pSelfWatch};
	}
	static std::atomic_uint index(0);
	const std::size_t i = index++ % _workerReactors.size();
	return {*_workerReactors[i], _workerReactors[i]->watch()};
}


TCPReactorServerConnection* TCPReactorAcceptor::createServiceHandler(Poco::Net::StreamSocket& socket)
{
	// enable nodelay per default: OSX really needs that
#if defined(POCO_HAS_UNIX_SOCKET)
	if (socket.address().family() != AddressFamily::UNIX_LOCAL)
#endif
	{
		socket.setNoDelay(_pParams->getNoDelay());
	}
	// Bound response writes: without this a client that stops
	// reading wedges the worker reactor (and every connection multiplexed
	// onto it) or a handler thread forever. Zero = disabled (default).
	const Poco::Timespan sendTimeout = _pParams->getSendTimeout();
	if (sendTimeout.totalMicroseconds() > 0)
	{
		socket.setSendTimeout(sendTimeout);
	}
	if (_pParams->getNonBlocking())
	{
		socket.setBlocking(false);
	}
	auto [connectionReactor, pWatch] = nextReactor();
	auto tmpConnPtr = std::make_shared<TCPReactorServerConnection>(socket, connectionReactor);
	tmpConnPtr->setRecvMessageCallback(_recvMessageCallback);
	tmpConnPtr->setCloseCallback(_closeCallback);
	tmpConnPtr->setMaxPendingRequestSize(_pParams->getMaxPendingRequestSize());
	tmpConnPtr->setMaxPendingOutputSize(_pParams->getMaxPendingOutputSize());
	tmpConnPtr->setConnectionWatch(std::move(pWatch));
	// A connection that the accept callback declines dies here with its
	// socket: it is never served.
	if (_acceptCallback != nullptr && !_acceptCallback(tmpConnPtr)) return nullptr;
	try
	{
		tmpConnPtr->initialize();
	}
	catch (...)
	{
		// taken and never served: the close callback tells so
		tmpConnPtr->handleClose();
		throw;
	}
	return tmpConnPtr.get();
}

} // namespace Poco::Net

