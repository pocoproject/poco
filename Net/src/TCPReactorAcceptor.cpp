#include "Poco/Net/TCPReactorAcceptor.h"
#include "Poco/ErrorHandler.h"
#include <atomic>


namespace Poco::Net {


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
			std::shared_ptr<SocketReactor> workerReactor(std::make_shared<SocketReactor>());
			_workerReactors.push_back(workerReactor);
			_workerWatches.push_back(std::make_shared<TCPReactorServerConnection::OutputWatch>());
			_threadPool->start(*workerReactor);
		}
	}
	else
	{
		_useSelfReactor = true;
		_pSelfWatch = std::make_shared<TCPReactorServerConnection::OutputWatch>();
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
	if (_timeoutCallback)
	{
		_selfReactor.removeEventHandler(_serverSocket,
			NObserver<TCPReactorAcceptor, TimeoutNotification>(*this, &TCPReactorAcceptor::onTimeout));
	}
	for (auto& worker : _workerReactors)
	{
		worker->stop();
	}
	if (_threadPool)
	{
		_threadPool->joinAll();
	}
}

void TCPReactorAcceptor::onAccept(const AutoPtr<ReadableNotification>& pNf)
{
	// An exception escaping the accept path is re-dispatched by the reactor
	// as an ErrorNotification broadcast, closing every connection registered
	// for it on this reactor (all of them in self-reactor mode). Accept
	// failures (ECONNABORTED, EMFILE, a failing setsockopt on the accepted
	// socket) concern only the pending connection, so contain them here,
	// like TCPServer::run() does.
	try
	{
		// Rounds that only accept still close the connections whose output stalls.
		if (_pSelfWatch != nullptr) _pSelfWatch->check();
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
	try
	{
		if (_timeoutCallback) _timeoutCallback();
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
}

SocketReactor& TCPReactorAcceptor::reactor()
{
	return nextReactor().first;
}


std::pair<SocketReactor&, TCPReactorAcceptor::OutputWatchPtr> TCPReactorAcceptor::nextReactor()
{
	if (_useSelfReactor)
	{
		return {_selfReactor, _pSelfWatch};
	}
	static std::atomic_uint index(0);
	const std::size_t i = index++ % _workerReactors.size();
	return {*_workerReactors[i], _workerWatches[i]};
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
	// Bound blocking response writes: without this a client that stops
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
	tmpConnPtr->setOutputWatch(std::move(pWatch));
	// A connection that the accept callback declines dies here with its
	// socket: it is never served.
	if (_acceptCallback && !_acceptCallback(tmpConnPtr)) return nullptr;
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

