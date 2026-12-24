//
// ReplicaSet.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReplicaSet
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/ReplicaSet.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/ReplicaSetURI.h"
#include "Poco/MongoDB/TopologyChangeNotification.h"
#include "ConnectionString.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Bugcheck.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Error.h"
#include "Poco/Exception.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/NotificationCenter.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <exception>
#include <set>
#include <span>
#include <utility>

using namespace std::string_literals;


namespace Poco::MongoDB {


namespace
{
	constexpr std::chrono::milliseconds CANCEL_CHECK_INTERVAL{100};
		/// How often a cancellable monitor check tests the stop flag.

	constexpr int MAX_FURTHER_ROUNDS = 2;
		/// Rounds of a refresh that query the servers added by the replies.

	class ThreadJoiner
		/// Joins the threads of a refresh round on every path out of its scope.
	{
	public:
		ThreadJoiner() = delete;
		POCO_NODISCARD_CTOR explicit ThreadJoiner(std::vector<std::thread>& threads);
		~ThreadJoiner();

		ThreadJoiner(const ThreadJoiner&) = delete;
		ThreadJoiner& operator = (const ThreadJoiner&) = delete;
		ThreadJoiner(ThreadJoiner&&) = delete;
		ThreadJoiner& operator = (ThreadJoiner&&) = delete;

	private:
		std::vector<std::thread>& _threads;
	};


	ThreadJoiner::ThreadJoiner(std::vector<std::thread>& threads):
		_threads(threads)
	{
	}


	ThreadJoiner::~ThreadJoiner()
	{
		for (auto& thread: _threads)
		{
			if (thread.joinable())
			{
				thread.join();
			}
		}
	}


	void postChange(const TopologyChangeNotification::Ptr& change)
	{
		if (change != nullptr)
		{
			Poco::NotificationCenter::defaultCenter().postNotification(change);
		}
	}


	[[noreturn]] void throwSocketError(int error, const Net::SocketAddress& address)
		/// Throws the exception that Net::SocketImpl::error() throws for the
		/// connect errors, and Net::NetException for any other error.
	{
		switch (error)
		{
		case POCO_ECONNREFUSED:
			throw Net::ConnectionRefusedException(address.toString(), error);
		case POCO_ECONNRESET:
			throw Net::ConnectionResetException(address.toString(), error);
		case POCO_ETIMEDOUT:
			throw Poco::TimeoutException(address.toString(), error);
		case POCO_ENETUNREACH:
			throw Net::NetException("Network is unreachable"s, address.toString(), error);
		case POCO_EHOSTUNREACH:
			throw Net::NetException("No route to host"s, address.toString(), error);
		default:
			throw Net::NetException(Poco::Error::getMessage(error), address.toString(), error);
		}
	}


	[[nodiscard]] bool waitForSocket(const Net::StreamSocket& socket, int mode, const Poco::Timespan& timeout,
		const std::atomic<bool>& cancel, const std::string& operation, const Net::SocketAddress& address)
		/// Waits until the socket is ready for mode, testing cancel between slices
		/// of CANCEL_CHECK_INTERVAL. Returns false if cancel is set first.
		/// Throws Poco::TimeoutException after timeout (0: no limit) and the
		/// exception of throwSocketError() for a pending socket error.
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(timeout.totalMicroseconds());
		while (!cancel.load())
		{
			std::chrono::milliseconds slice = CANCEL_CHECK_INTERVAL;
			if (timeout > 0)
			{
				// Rounded up, as poll() waits whole milliseconds.
				const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
				if (remaining.count() <= 0)
				{
					throw Poco::TimeoutException(operation + " timed out"s, address.toString());
				}
				slice = std::min(slice, remaining);
			}
			const bool ready = socket.poll(Poco::Timespan(slice), mode);
			// SO_ERROR is cleared when read, so a pending error fails the check at once.
			const int error = socket.getError();
			if (error != 0)
			{
				throwSocketError(error, address);
			}
			if (ready)
			{
				return true;
			}
		}
		return false;
	}


	[[nodiscard]] bool sendRequestCancellable(const Net::SocketAddress& address, const Poco::Timespan& connectTimeout,
		const Poco::Timespan& socketTimeout, OpMsgMessage& request, OpMsgMessage& response, const std::atomic<bool>& cancel)
		/// Connects, sends request and reads response like Connection::connect()
		/// and Connection::sendRequest(), but waits in slices so that setting
		/// cancel ends the exchange. Returns false if it was cancelled.
	{
		Net::StreamSocket socket(address.family());
		socket.connectNB(address);
		if (!waitForSocket(socket, Net::Socket::SELECT_READ | Net::Socket::SELECT_WRITE | Net::Socket::SELECT_ERROR,
			connectTimeout, cancel, "connect"s, address))
		{
			return false;
		}
		socket.setBlocking(true);
		if (socketTimeout > 0)
		{
			socket.setSendTimeout(socketTimeout);
			socket.setReceiveTimeout(socketTimeout);
		}

		Net::SocketOutputStream out(socket);
		request.send(out);
		// SocketOutputStream reports a failed write only through the stream state.
		if (!out.good())
		{
			throw Poco::IOException("Failed to send the MongoDB request"s, address.toString());
		}
		if (!waitForSocket(socket, Net::Socket::SELECT_READ, socketTimeout, cancel, "MongoDB reply"s, address))
		{
			return false;
		}
		Net::SocketInputStream in(socket);
		response.read(in);
		return true;
	}


	[[nodiscard]] Net::StreamSocket createFactorySocket(Connection::SocketFactory& factory,
		const Net::SocketAddress& address, const Poco::Timespan& connectTimeout,
		const Poco::Timespan& socketTimeout)
		/// Socket timeouts keep an unresponsive member from blocking the
		/// monitoring thread and ~ReplicaSet(), as in Connection::connect(uri, factory).
	{
		Net::StreamSocket socket = factory.createSocket(address.host().toString(), address.port(), connectTimeout, true);
		if (socketTimeout > 0)
		{
			socket.setSendTimeout(socketTimeout);
			socket.setReceiveTimeout(socketTimeout);
		}
		return socket;
	}


	[[nodiscard]] Connection::SocketFactory* socketFactoryFor(Connection::SocketFactory* factory, bool tls)
		/// Returns factory if set. Without one, returns the default SocketFactory
		/// if tls is set, as it rejects secure sockets instead of opening a plain
		/// one, and nullptr otherwise.
	{
		if (factory != nullptr || !tls)
		{
			return factory;
		}
		static Connection::SocketFactory defaultFactory;
		return &defaultFactory;
	}


	void checkTLSFactory(const ReplicaSet::Config& config)
		/// Throws Poco::InvalidArgumentException if config requires TLS without a
		/// socket factory and discovery would start at once.
	{
		if (config.tls && config.socketFactory == nullptr && !config.lazyDiscovery)
		{
			throw Poco::InvalidArgumentException("Replica set with tls=true requires a SocketFactory");
		}
	}


	void checkReadPreference(const ReadPreference& readPref, unsigned int heartbeatFrequencySeconds, TopologyDescription::TopologyType type)
		/// Throws Poco::InvalidArgumentException for a read preference that the server selection
		/// specification does not allow. The minimum of the maximum staleness holds for a replica set only.
	{
		// TODO: std::chrono for the heartbeat frequency, from Config to ReadPreference::selectServers().
		constexpr Poco::Int64 MIN_MAX_STALENESS_SECONDS = 90;
		constexpr Poco::Int64 IDLE_WRITE_PERIOD_SECONDS = 10;

		const Poco::Int64 maxStaleness = readPref.maxStalenessSeconds();
		if (readPref.mode() == ReadPreference::Primary)
		{
			if (!readPref.tags().empty() || maxStaleness > 0)
			{
				throw Poco::InvalidArgumentException("The read preference primary takes no tags and no maximum staleness");
			}
			return;
		}

		const bool isReplicaSet = type == TopologyDescription::ReplicaSetWithPrimary || type == TopologyDescription::ReplicaSetNoPrimary;
		const Poco::Int64 minimum = std::max(MIN_MAX_STALENESS_SECONDS, heartbeatFrequencySeconds + IDLE_WRITE_PERIOD_SECONDS);
		if (isReplicaSet && maxStaleness != ReadPreference::NO_MAX_STALENESS && maxStaleness < minimum)
		{
			throw Poco::InvalidArgumentException("The maximum staleness is below the minimum");
		}
	}


	[[nodiscard]] std::vector<char> readPreferenceElement(const ReadPreference& readPref)
		/// Returns the encoded element $readPreference for the read preference.
	{
		BSON::Writer writer;
		const std::size_t document = writer.beginDocument("$readPreference");
		writer.appendString("mode", Impl::readPreferenceModeName(readPref.mode()));
		if (!readPref.tags().empty())
		{
			BSON::Writer tags;
			readPref.tags().write(tags);
			const std::size_t tagSets = writer.beginArray("tags");
			writer.appendDocument("0", BSON::DocumentView(tags.bytes()));
			writer.endDocument(tagSets);
		}
		if (readPref.maxStalenessSeconds() > 0)
		{
			writer.appendInt64("maxStalenessSeconds", readPref.maxStalenessSeconds());
		}
		writer.endDocument(document);

		const std::span<const char> bytes = writer.bytes();
		return {bytes.begin(), bytes.end()};
	}
}


//
// ReplicaSet
//


ReplicaSet::ReplicaSet(const Config& config):
	_config(config),
	_topology(config.setName)
{
	if (_config.seeds.empty())
	{
		throw Poco::InvalidArgumentException("Replica set configuration must have at least one seed server");
	}

	checkTLSFactory(_config);
	Impl::checkCredentials(_config.username, _config.password, _config.authMechanism);

	// Add seed servers to topology
	for (const auto& seed : _config.seeds)
	{
		_topology.addServer(seed);
	}
	_reportedTopology = _topology;

	if (!_config.lazyDiscovery)
	{
		start();
	}
}


ReplicaSet::ReplicaSet(const std::vector<Net::SocketAddress>& seeds):
	_config(),
	_topology()
{
	_config.seeds = seeds;

	if (_config.seeds.empty())
	{
		throw Poco::InvalidArgumentException("Replica set must have at least one seed server");
	}

	// Add seed servers to topology
	for (const auto& seed : _config.seeds)
	{
		_topology.addServer(seed);
	}
	_reportedTopology = _topology;

	start();
}


ReplicaSet::ReplicaSet(const std::string& uri):
	ReplicaSet(ReplicaSetURI(uri))
{
}


ReplicaSet::ReplicaSet(const std::string& uri, Connection::SocketFactory& socketFactory):
	ReplicaSet(ReplicaSetURI(uri), socketFactory)
{
}


ReplicaSet::ReplicaSet(const ReplicaSetURI& uri)
{
	initFromURI(uri, nullptr);
}


ReplicaSet::ReplicaSet(const ReplicaSetURI& uri, Connection::SocketFactory& socketFactory)
{
	initFromURI(uri, &socketFactory);
}


void ReplicaSet::initFromURI(const ReplicaSetURI& uri, Connection::SocketFactory* socketFactory)
{
	// Extract configuration from ReplicaSetURI object
	// Resolve server strings to SocketAddress objects here
	_config.seeds.clear();
	for (const auto& serverStr : uri.servers())
	{
		try
		{
			_config.seeds.emplace_back(serverStr);
		}
		catch (const std::exception& e)
		{
			// Skip servers that cannot be resolved via DNS
			// Note: URI parsing already succeeded - ReplicaSetURI stores servers as strings.
			// Servers that fail DNS resolution are not added to the seed list.
			// Only resolvable servers will be used for topology discovery.
		}
	}

	_config.setName = uri.replicaSet();
	_config.readPreference = uri.readPreference();
	_config.connectTimeoutSeconds = static_cast<unsigned int>((static_cast<Poco::UInt64>(uri.connectTimeoutMS()) + 999) / 1000);
	_config.socketTimeoutSeconds = static_cast<unsigned int>((static_cast<Poco::UInt64>(uri.socketTimeoutMS()) + 999) / 1000);
	_config.heartbeatFrequencySeconds = static_cast<unsigned int>((static_cast<Poco::UInt64>(uri.heartbeatFrequencyMS()) + 999) / 1000);
	_config.serverReconnectRetries = uri.reconnectRetries();
	_config.serverReconnectDelaySeconds = uri.reconnectDelay();
	_config.lazyDiscovery = uri.lazyDiscovery();
	_config.tls = uri.tls();
	_config.socketFactory = socketFactory;
	_config.username = uri.username();
	_config.password = uri.password();
	_config.authSource = uri.authSource().empty() ? uri.database() : uri.authSource();
	_config.authMechanism = uri.authMechanism();

	if (_config.seeds.empty())
	{
		throw Poco::InvalidArgumentException("Replica set URI must contain at least one host");
	}

	checkTLSFactory(_config);
	Impl::checkCredentials(_config.username, _config.password, _config.authMechanism);

	// Update topology with set name from config
	_topology.setName(_config.setName);

	// Add seed servers to topology
	for (const auto& seed : _config.seeds)
	{
		_topology.addServer(seed);
	}
	_reportedTopology = _topology;

	if (!_config.lazyDiscovery)
	{
		start();
	}
}


ReplicaSet::~ReplicaSet()
{
	stopMonitoring();
}


Connection::Ptr ReplicaSet::getConnection(const ReadPreference& readPref)
{
	return selectServer(readPref);
}


Connection::Ptr ReplicaSet::getConnection(const ReadPreference& readPref,
	const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout)
{
	return selectServer(readPref, connectTimeout, socketTimeout);
}


Connection::Ptr ReplicaSet::getPrimaryConnection()
{
	return selectServer(ReadPreference(ReadPreference::Primary));
}


Connection::Ptr ReplicaSet::getSecondaryConnection()
{
	return selectServer(ReadPreference(ReadPreference::Secondary));
}


Connection::Ptr ReplicaSet::waitForServerAvailability(const ReadPreference& readPref)
{
	// Snapshot Config timeouts under lock, then delegate to the timeout-aware overload.
	Poco::Timespan connectTimeout;
	Poco::Timespan socketTimeout;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		connectTimeout = Poco::Timespan(static_cast<long>(_config.connectTimeoutSeconds), 0);
		socketTimeout = Poco::Timespan(static_cast<long>(_config.socketTimeoutSeconds), 0);
	}
	return waitForServerAvailability(readPref, connectTimeout, socketTimeout);
}


Connection::Ptr ReplicaSet::waitForServerAvailability(const ReadPreference& readPref,
	const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout)
{
	// The first call on a lazy set tries the servers of its own discovery before it waits.
	const bool discovered = _discovered.load();
	start();
	{
		// A discovered set waits, or returns, before a call of getConnection().
		std::lock_guard<std::mutex> lock(_mutex);
		checkReadPreference(readPref, _config.heartbeatFrequencySeconds, _topology.type());
	}
	if (!discovered)
	{
		Connection::Ptr conn = getConnection(readPref, connectTimeout, socketTimeout);
		if (!conn.isNull())
		{
			return conn;
		}
	}

	// Snapshot config values under lock to avoid data race
	std::size_t reconnectRetries = 0;
	unsigned int reconnectDelaySec = 0;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		reconnectRetries = _config.serverReconnectRetries;
		reconnectDelaySec = _config.serverReconnectDelaySeconds;
	}

	for (std::size_t i = 0; i < reconnectRetries; ++i)
	{
		const auto roundStart = std::chrono::steady_clock::now();
		std::this_thread::sleep_for(std::chrono::seconds(reconnectDelaySec));
		try
		{
			TopologyChangeNotification::Ptr change;
			{
				// A refresh that another thread started and completed during this round is used.
				std::lock_guard<std::mutex> lock(_serverAvailabilityRetryMutex);
				if (_topologyRefreshStartTime.load() < roundStart)
				{
					change = updateTopologyFromAllServers(nullptr);
				}
			}
			postChange(change);
		}
		catch (...)
		{
			// A refresh failure (for example from a topology change observer) must not end the wait.
		}

		Connection::Ptr conn = getConnection(readPref, connectTimeout, socketTimeout);
		if (!conn.isNull())
		{
			return conn;
		}
	}

	return nullptr;
}


TopologyDescription ReplicaSet::topology() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _topology;
}


ReplicaSet::Config ReplicaSet::configuration() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _config;
}

void ReplicaSet::refreshTopology()
{
	postChange(updateTopologyFromAllServers(nullptr));
}


void ReplicaSet::startMonitoring()
{
	if (isMonitorThread())
	{
		return;  // Monitoring runs
	}

	std::lock_guard<std::mutex> lock(_lifecycleMutex);
	_started.store(true);
	startMonitorThread();
}


void ReplicaSet::stopMonitoring()
{
	if (isMonitorThread())
	{
		// The monitor ends after the current refresh; a later stopMonitoring() or ~ReplicaSet() joins it.
		_started.store(true);
		requestMonitorStop();
		return;
	}

	std::lock_guard<std::mutex> lifecycleLock(_lifecycleMutex);
	_started.store(true);
	requestMonitorStop();

	if (_monitorThread.joinable())
	{
		_monitorThread.join();
	}

	_monitoringActive.store(false);
}


void ReplicaSet::start()
{
	// An observer on the monitor thread returns here: monitoring runs, and the
	// monitor discovers the topology itself.
	if ((_started.load() && _discovered.load()) || isMonitorThread())
	{
		return;
	}

	TopologyChangeNotification::Ptr change;
	{
		std::lock_guard<std::mutex> lock(_lifecycleMutex);
		if (!_discovered.load())
		{
			change = updateTopologyFromAllServers(nullptr);
		}
	}

	// Posted without a lock, so that an observer can use this ReplicaSet. If it
	// throws, the start is not complete and no monitoring thread runs.
	postChange(change);

	bool enableMonitoring = false;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		enableMonitoring = _config.enableMonitoring;
	}

	std::lock_guard<std::mutex> lock(_lifecycleMutex);
	if (_started.load())
	{
		return;  // Started by an observer or another thread meanwhile
	}
	// If the thread cannot be created, _started stays false and the next call retries.
	if (enableMonitoring)
	{
		startMonitorThread();
	}
	_started.store(true);
}


void ReplicaSet::startMonitorThread()
{
	if (_monitoringActive.load() && !_stopMonitoring.load())
	{
		return;  // Already running
	}

	if (_monitorThread.joinable())
	{
		_monitorThread.join();  // Stopped by itself through stopMonitoring()
	}
	_stopMonitoring.store(false);
	_monitorThread = std::thread([this]() {
		monitor();
	});
	_monitoringActive.store(true);
}


void ReplicaSet::requestMonitorStop()
{
	{
		// Set under the mutex of the wait, so that the monitor cannot miss the notification.
		std::lock_guard<std::mutex> lock(_monitorMutex);
		_stopMonitoring.store(true);
	}
	_monitorCV.notify_all();
}


bool ReplicaSet::isMonitorThread() const
{
	return std::this_thread::get_id() == _monitorThreadId.load();
}


void ReplicaSet::setSocketFactory(Connection::SocketFactory* factory)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_config.socketFactory = factory;
}


void ReplicaSet::setReadPreference(const ReadPreference& pref)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_config.readPreference = pref;
}


ReadPreference ReplicaSet::readPreference() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _config.readPreference;
}


std::string ReplicaSet::setName() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _topology.setName();
}


bool ReplicaSet::hasPrimary() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _topology.hasPrimary();
}


void ReplicaSet::monitor() noexcept
{
	_monitorThreadId.store(std::this_thread::get_id());

	// Snapshot config value under lock to avoid data race
	unsigned int heartbeatSec = 0;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		heartbeatSec = _config.heartbeatFrequencySeconds;
	}
	const std::chrono::milliseconds heartbeat = std::max<std::chrono::milliseconds>(
		std::chrono::seconds(heartbeatSec), std::chrono::milliseconds(ReplicaSetURI::MIN_HEARTBEAT_FREQUENCY_MS));

	while (!_stopMonitoring.load())
	{
		// Due one heartbeat after the last completed refresh, which may have been
		// made by the constructor, refreshTopology() or the first server selection.
		const auto due = _topologyRefreshTime.load() + heartbeat;
		if (std::chrono::steady_clock::now() < due)
		{
			std::unique_lock<std::mutex> lock(_monitorMutex);
			_monitorCV.wait_until(lock, due, [this]() { return _stopMonitoring.load(); });
			continue;
		}

		try
		{
			postChange(updateTopologyFromAllServers(&_stopMonitoring));
		}
		catch (...)
		{
			// Retried one heartbeat later, also if the refresh failed before it completed.
			std::unique_lock<std::mutex> lock(_monitorMutex);
			_monitorCV.wait_for(lock, heartbeat, [this]() { return _stopMonitoring.load(); });
		}
	}

	_monitorThreadId.store(std::thread::id());
}


Connection::Ptr ReplicaSet::selectServer(const ReadPreference& readPref)
{
	// Snapshot Config timeouts under lock, then delegate to the timeout-aware overload.
	Poco::Timespan connectTimeout;
	Poco::Timespan socketTimeout;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		connectTimeout = Poco::Timespan(static_cast<long>(_config.connectTimeoutSeconds), 0);
		socketTimeout = Poco::Timespan(static_cast<long>(_config.socketTimeoutSeconds), 0);
	}
	return selectServer(readPref, connectTimeout, socketTimeout);
}


Connection::Ptr ReplicaSet::selectServer(const ReadPreference& readPref,
	const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout)
{
	start();

	Net::SocketAddress selectedAddress;
	std::vector<char> element;

	{
		std::lock_guard<std::mutex> lock(_mutex);

		checkReadPreference(readPref, _config.heartbeatFrequencySeconds, _topology.type());

		const Poco::Int64 heartbeatUs = static_cast<Poco::Int64>(_config.heartbeatFrequencySeconds) * 1000000;
		std::vector<ServerDescription> eligible = readPref.selectServers(_topology, heartbeatUs);

		if (eligible.empty())
		{
			return nullptr;
		}

		int index = _random.next(static_cast<int>(eligible.size()));
		selectedAddress = eligible[index].address();

		// Encoded under the lock: a Document must not be read by several threads at the same time.
		if (readPref.mode() != ReadPreference::Primary && eligible[index].type() != ServerDescription::Standalone)
		{
			element = readPreferenceElement(readPref);
		}
	}

	Connection::Ptr conn = createConnection(selectedAddress, connectTimeout, socketTimeout);
	conn->setReadPreferenceElement(std::move(element));
	return conn;
}


Connection::Ptr ReplicaSet::createConnection(const Net::SocketAddress& address,
	const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout)
{
	// A copy made under the lock, to avoid a data race with setSocketFactory()
	const Config config = configuration();
	Connection::SocketFactory* factory = socketFactoryFor(config.socketFactory, config.tls);

	Connection::Ptr conn = new Connection();

	try
	{
		if (factory != nullptr)
		{
			conn->connect(createFactorySocket(*factory, address, connectTimeout, socketTimeout));
		}
		else
		{
			conn->connect(address, connectTimeout, socketTimeout);
		}
		if (!config.username.empty())
		{
			conn->authenticate(config.authSource, config.username, config.password, config.authMechanism);
		}
		return conn;
	}
	catch (const std::exception& e)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_topology.markServerUnknown(address, "Connection failed: "s + e.what());
		throw;
	}
	catch (...)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_topology.markServerUnknown(address, "Connection failed: unknown error"s);
		throw;
	}
}


bool ReplicaSet::updateTopologyFromHello(const Net::SocketAddress& address, const std::atomic<bool>* cancel)
{
	// Snapshot config values under lock to avoid data race with setSocketFactory()
	Connection::SocketFactory* factory = nullptr;
	unsigned int connectTimeoutSec = 0;
	unsigned int socketTimeoutSec = 0;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		factory = socketFactoryFor(_config.socketFactory, _config.tls);
		connectTimeoutSec = _config.connectTimeoutSeconds;
		socketTimeoutSec = _config.socketTimeoutSeconds;
	}

	try
	{
		// Measure RTT
		auto startTime = std::chrono::high_resolution_clock::now();

		const Poco::Timespan connectTimeout(static_cast<long>(connectTimeoutSec), 0);
		const Poco::Timespan socketTimeout(static_cast<long>(socketTimeoutSec), 0);
		OpMsgMessage request("admin"s, ""s);
		request.setCommandName(OpMsgMessage::CMD_HELLO);
		OpMsgMessage response;

		if (cancel != nullptr && factory == nullptr)
		{
			if (!sendRequestCancellable(address, connectTimeout, socketTimeout, request, response, *cancel))
			{
				return false;
			}
		}
		else
		{
			Connection::Ptr conn = new Connection();
			if (factory != nullptr)
			{
				conn->connect(createFactorySocket(*factory, address, connectTimeout, socketTimeout));
			}
			else
			{
				conn->connect(address, connectTimeout, socketTimeout);
			}
			conn->sendRequest(request, response);
		}

		auto endTime = std::chrono::high_resolution_clock::now();
		auto rttMicros = std::chrono::duration_cast<std::chrono::microseconds>(
			endTime - startTime).count();

		if (response.responseOk())
		{
			const Document& doc = response.body();

			// Update topology
			std::lock_guard<std::mutex> lock(_mutex);
			const ServerDescription server = _topology.updateServer(address, doc, rttMicros);

			// Update replica set name if not set
			// Get set name from the updated server instead of re-querying the document
			if (_config.setName.empty() && !server.setName().empty())
			{
				_config.setName = server.setName();
				_topology.setName(_config.setName);
			}
		}
		else
		{
			// Mark server as unknown
			std::lock_guard<std::mutex> lock(_mutex);
			_topology.markServerUnknown(address, "Hello command failed"s);
		}
	}
	catch (const std::exception& e)
	{
		// Mark server as unknown
		std::lock_guard<std::mutex> lock(_mutex);
		_topology.markServerUnknown(address, e.what());
	}
	catch (...)
	{
		// Mark server as unknown
		std::lock_guard<std::mutex> lock(_mutex);
		_topology.markServerUnknown(address, "Unknown error"s);
	}
	return true;
}


TopologyChangeNotification::Ptr ReplicaSet::updateTopologyFromAllServers(const std::atomic<bool>* cancel)
{
	const auto refreshStart = std::chrono::steady_clock::now();
	std::vector<ServerDescription> servers;

	{
		std::lock_guard<std::mutex> lock(_mutex);
		servers = _topology.servers();
	}

	// Query the known servers in parallel, then the servers that the replies added.
	std::set<Net::SocketAddress> queried;
	bool cancelled = false;
	for (int round = 0; !servers.empty(); ++round)
	{
		if (cancel != nullptr && cancel->load())
		{
			cancelled = true;
			break;
		}

		for (const auto& server : servers)
		{
			queried.insert(server.address());
		}
		if (!updateTopologyFromServers(servers, cancel))
		{
			cancelled = true;
			break;
		}

		if (round == MAX_FURTHER_ROUNDS)
		{
			break;
		}
		{
			std::lock_guard<std::mutex> lock(_mutex);
			servers = _topology.servers();
		}
		std::erase_if(servers, [&queried](const ServerDescription& server) { return queried.contains(server.address()); });
	}

	// Only a completed refresh counts; the changes of a cancelled one are reported.
	if (!cancelled)
	{
		_topologyRefreshStartTime.store(refreshStart);
		_topologyRefreshTime.store(std::chrono::steady_clock::now());
		_discovered.store(true);
	}

	// Get new topology and compare using comparison operator
	TopologyDescription oldTopology;
	TopologyDescription newTopology;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		newTopology = _topology;
		oldTopology = std::exchange(_reportedTopology, newTopology);
	}

	// Check if topology changed using comparison operator
	if (oldTopology == newTopology)
	{
		// No change detected, nothing to notify
		return nullptr;
	}

	// Topology changed - build brief change description
	// Note: Build notification data outside mutex to allow handlers to access ReplicaSet methods
	std::string changeDescription;

	// Check topology type change
	if (oldTopology.type() != newTopology.type())
	{
		changeDescription = "Type: " + TopologyDescription::typeToString(oldTopology.type()) +
			" -> " + TopologyDescription::typeToString(newTopology.type());
	}

	// Check primary change
	auto oldPrimary = oldTopology.findPrimary();
	auto newPrimary = newTopology.findPrimary();
	bool oldHadPrimary = oldPrimary.type() != ServerDescription::Unknown;
	bool newHasPrimary = newPrimary.type() != ServerDescription::Unknown;

	if (oldHadPrimary != newHasPrimary)
	{
		if (!changeDescription.empty()) changeDescription += "; ";
		if (newHasPrimary)
			changeDescription += "Primary elected: " + newPrimary.address().toString();
		else
			changeDescription += "Primary lost: " + oldPrimary.address().toString();
	}
	else if (oldHadPrimary && newHasPrimary && oldPrimary != newPrimary)
	{
		if (!changeDescription.empty()) changeDescription += "; ";
		changeDescription += "Primary: " + oldPrimary.address().toString() +
			" -> " + newPrimary.address().toString();
	}

	// Check server count change
	if (oldTopology.serverCount() != newTopology.serverCount())
	{
		if (!changeDescription.empty()) changeDescription += "; ";
		changeDescription += "Servers: " + std::to_string(oldTopology.serverCount()) +
			" -> " + std::to_string(newTopology.serverCount());
	}

	// If no specific changes identified, use generic message
	if (changeDescription.empty())
	{
		changeDescription = "Topology updated";
	}

	// Posted by the caller outside every mutex, to allow handlers to access ReplicaSet methods
	Poco::DynamicStruct notificationData;
	notificationData["replicaSet"s] = newTopology.setName();
	notificationData["timestamp"s] =
		std::chrono::duration_cast<std::chrono::seconds>( std::chrono::system_clock::now().time_since_epoch() ).count();
	notificationData["topologyType"s] = TopologyDescription::typeToString(newTopology.type());
	notificationData["changeDescription"s] = changeDescription;

	return new TopologyChangeNotification(notificationData);
}


bool ReplicaSet::updateTopologyFromServers(const std::vector<ServerDescription>& servers, const std::atomic<bool>* cancel)
{
	poco_assert (!servers.empty());

	// With Config::setName empty, the set name comes from the first member that replies.
	std::atomic<bool> cancelled{false};
	const auto check = [this, cancel, &cancelled](const Net::SocketAddress& address) noexcept
	{
		try
		{
			if ((cancel != nullptr && cancel->load()) || !updateTopologyFromHello(address, cancel))
			{
				cancelled.store(true);
			}
		}
		catch (...)
		{
			// The other checks of the round go on.
		}
	};

	std::vector<std::thread> threads;
	threads.reserve(servers.size() - 1);
	{
		const ThreadJoiner joiner(threads);
		for (std::size_t i = 1; i < servers.size(); ++i)
		{
			try
			{
				threads.emplace_back(check, servers[i].address());
			}
			catch (...)
			{
				// No thread could be created (std::system_error, std::bad_alloc).
				check(servers[i].address());
			}
		}
		check(servers.front().address());
	}
	return !cancelled.load();
}


} // namespace Poco::MongoDB
