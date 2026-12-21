//
// ReplicaSet.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReplicaSet
//
// Definition of the ReplicaSet class.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ReplicaSet_INCLUDED
#define MongoDB_ReplicaSet_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/MongoDB/TopologyChangeNotification.h"
#include "Poco/MongoDB/TopologyDescription.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Random.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


namespace Poco::MongoDB {


class ReplicaSetURI;


class MongoDB_API ReplicaSet
	/// Class for working with a MongoDB replica set.
	///
	/// This class provides comprehensive replica set support including:
	/// - Automatic topology discovery from seed servers
	/// - Primary election detection
	/// - Connection failover on errors
	/// - Read preference routing (primary, secondary, nearest, etc.)
	/// - Background topology monitoring
	/// - Server health checking
	///
	/// Usage example:
	///   ReplicaSet::Config config;
	///   config.seeds = {
	///       Net::SocketAddress("mongo1:27017"),
	///       Net::SocketAddress("mongo2:27017"),
	///       Net::SocketAddress("mongo3:27017")
	///   };
	///   config.setName = "rs0";
	///   config.readPreference = ReadPreference::primaryPreferred();
	///
	///   ReplicaSet rs(config);
	///   Connection::Ptr conn = rs.getPrimaryConnection();
	///   // Use connection...
	///
	/// REQUIREMENTS:
	/// Requires MongoDB 5.1 or later. Earlier versions using the legacy
	/// isMaster command are not supported.
	///
	/// THREAD SAFETY:
	/// The ReplicaSet class is thread-safe. Multiple threads can call
	/// getConnection() and other methods concurrently. However, the
	/// returned Connection objects are NOT thread-safe and must be used
	/// by only one thread at a time, or protected by external synchronization.
	///
	/// For multi-threaded applications, use ReplicaSetConnection with
	/// connection pooling (PoolableObjectFactory pattern).
{
public:
	struct Config
		/// Replica set configuration
	{
		std::vector<Net::SocketAddress> seeds;
			/// Seed servers for initial topology discovery.
			/// At least one seed must be reachable.

		std::string setName;
			/// Expected replica set name.
			/// If empty, will be discovered from servers.

		ReadPreference readPreference{ReadPreference::Primary};
			/// Default read preference for this replica set.

		unsigned int connectTimeoutSeconds{10};
			/// Connection timeout in seconds (default: 10).
			///
			/// Applied when connecting to MongoDB servers during topology monitoring
			/// and when creating connections via getConnection()/getPrimaryConnection()/
			/// getSecondaryConnection(). When using a custom SocketFactory, the factory
			/// receives the applicable connect timeout as an argument and must honor it.
			/// A timeout of 0 means no connect timeout.

		unsigned int socketTimeoutSeconds{30};
			/// Socket send/receive timeout in seconds (default: 30).
			///
			/// Applied as the send and receive timeout on sockets after successful
			/// connection. This affects how long sendRequest()/readResponse() will
			/// wait before timing out. This also applies to sockets returned by a
			/// custom SocketFactory. A timeout of 0 leaves socket timeouts unchanged.

		unsigned int heartbeatFrequencySeconds{10};
			/// Topology monitoring interval in seconds (default: 10)
			///
			/// The monitor refreshes the topology one interval after the last
			/// completed refresh, whoever made it. An interval below
			/// ReplicaSetURI::MIN_HEARTBEAT_FREQUENCY_MS is raised to that minimum.

		std::size_t serverReconnectRetries{10};
			/// Number of connection retries to a server/replica set if no server is available temporarily

		unsigned int serverReconnectDelaySeconds{1};
			/// Delay in seconds between re-connects to a server/replica set if no server is available temporarily

		bool enableMonitoring{true};
			/// Enable background topology monitoring (default: true)

		Connection::SocketFactory* socketFactory{nullptr};
			/// Optional socket factory for SSL/TLS connections.
			/// Called with secure=true and the applicable connect timeout;
			/// the default SocketFactory does not support secure sockets.
			/// Can be set via config or later using setSocketFactory().
			/// ReplicaSet applies positive socket timeouts to the returned socket.
			/// The factory must be thread-safe and must outlive the ReplicaSet.
			/// Required if tls is set.

		bool tls{false};
			/// If true, connections must use TLS, which requires socketFactory.
			/// Without a socket factory, the constructor throws
			/// Poco::InvalidArgumentException unless lazyDiscovery is set. Later,
			/// servers are marked Unknown and getConnection() returns null, or throws
			/// Poco::NotImplementedException for a server that is already known.
			/// No plain socket is opened.

		bool lazyDiscovery{false};
			/// If true, the constructor contacts no server: it neither discovers the
			/// topology nor starts the monitoring thread. The URI constructors still
			/// resolve the seed host names. The first getConnection(),
			/// getPrimaryConnection(), getSecondaryConnection() or
			/// waitForServerAvailability() discovers the topology, unless refreshTopology()
			/// has completed before, and then starts monitoring if enableMonitoring is set,
			/// unless startMonitoring() or stopMonitoring() was called before.
	};

	explicit ReplicaSet(const Config& config);
		/// Creates a ReplicaSet with the given configuration.
		/// Discovers the topology and starts monitoring, unless Config::lazyDiscovery
		/// is set. Seeds that cannot be reached are left Unknown.
		/// Throws Poco::InvalidArgumentException if there are no seeds, or if
		/// Config::tls is set without a socket factory and Config::lazyDiscovery
		/// is not set. An exception thrown by a TopologyChangeNotification
		/// observer propagates.

	explicit ReplicaSet(const std::vector<Net::SocketAddress>& seeds);
		/// Creates a ReplicaSet with default configuration and the given seed addresses.
		/// Discovers the topology and starts monitoring. Seeds that cannot be reached
		/// are left Unknown.
		/// Throws Poco::InvalidArgumentException if there are no seeds. An exception
		/// thrown by a TopologyChangeNotification observer propagates.

	explicit ReplicaSet(const std::string& uri);
		/// Creates a ReplicaSet from a MongoDB URI string.
		/// Format: mongodb://host1:port1,host2:port2,...?options
		///
		/// Supported URI options:
		///   - replicaSet=name          - Replica set name
		///   - readPreference=mode      - primary|primaryPreferred|secondary|secondaryPreferred|nearest
		///   - connectTimeoutMS=ms      - Connection timeout in milliseconds
		///   - socketTimeoutMS=ms       - Socket timeout in milliseconds
		///   - heartbeatFrequencyMS=ms  - Heartbeat frequency in milliseconds (default: 10000)
		///   - reconnectRetries=n       - Number of reconnection retries (default: 10)
		///   - reconnectDelay=seconds   - Delay between reconnection attempts in seconds (default: 1)
		///   - lazyDiscovery=true|false - Defer discovery to the first use, see Config::lazyDiscovery (default: false)
		///   - tls=true|false           - Connections must use TLS, see Config::tls (default: false); alias ssl
		///
		/// Example: mongodb://mongo1:27017,mongo2:27017,mongo3:27017/?replicaSet=rs0&readPreference=primaryPreferred
		///
		/// Discovery and monitoring start as with ReplicaSet(const Config&). The seed
		/// host names are resolved here, also with lazyDiscovery=true.
		///
		/// Throws Poco::SyntaxException if URI is invalid.
		/// Throws Poco::UnknownURISchemeException if scheme is not "mongodb".
		/// Throws Poco::InvalidArgumentException if no host can be resolved, or if
		/// tls=true is given without lazyDiscovery=true: TLS requires a socket factory.

	ReplicaSet(const std::string& uri, Connection::SocketFactory& socketFactory);
		/// Creates a ReplicaSet from a MongoDB URI string, as ReplicaSet(const std::string&),
		/// with the socket factory set before discovery starts.
		/// The factory must be thread-safe and must outlive the ReplicaSet,
		/// see Config::socketFactory.
		///
		/// Throws the exceptions of ReplicaSet(const std::string&), except the one
		/// for tls=true without a socket factory.

	explicit ReplicaSet(const ReplicaSetURI& uri);
		/// Creates a ReplicaSet from a ReplicaSetURI object.
		/// This allows for programmatic URI construction and modification before
		/// creating the replica set connection.
		///
		/// The ReplicaSetURI stores servers as strings without DNS resolution.
		/// This constructor resolves the server strings to SocketAddress objects.
		/// Servers that cannot be resolved are skipped and will be marked as
		/// unavailable during topology discovery.
		///
		/// Example:
		///   ReplicaSetURI uri;
		///   uri.addServer("host1:27017");
		///   uri.addServer("host2:27017");
		///   uri.setReplicaSet("rs0");
		///   uri.setReadPreference("primaryPreferred");
		///   ReplicaSet rs(uri);
		///
		/// Discovery and monitoring start as with ReplicaSet(const Config&). The seed
		/// host names are resolved here, also with lazyDiscovery=true.
		///
		/// Throws Poco::InvalidArgumentException if the URI contains no servers
		///        or if no servers can be resolved, or if tls() is set without
		///        lazyDiscovery(): TLS requires a socket factory.

	ReplicaSet(const ReplicaSetURI& uri, Connection::SocketFactory& socketFactory);
		/// Creates a ReplicaSet from a ReplicaSetURI object, as ReplicaSet(const ReplicaSetURI&),
		/// with the socket factory set before discovery starts.
		/// The factory must be thread-safe and must outlive the ReplicaSet,
		/// see Config::socketFactory.
		///
		/// Throws the exceptions of ReplicaSet(const ReplicaSetURI&), except the one
		/// for tls() without a socket factory.

	virtual ~ReplicaSet();
		/// Destroys the ReplicaSet and stops background monitoring.

	Connection::Ptr getConnection(const ReadPreference& readPref);
		/// Returns a connection to a server matching the read preference.
		/// Uses timeouts from Config.
		/// Returns null if no suitable server is available.

	Connection::Ptr getConnection(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Returns a connection to a server matching the read preference,
		/// using the specified connect and socket timeouts instead of
		/// the values from Config.
		/// Returns null if no suitable server is available.

	Connection::Ptr waitForServerAvailability(const ReadPreference& readPref);
		/// Waits for a server to become available for the given read preference.
		/// Uses timeouts from Config.
		/// This method coordinates waiting between multiple threads - only one thread
		/// performs the actual sleep and topology refresh, while others benefit from
		/// the refresh done by the first thread.
		/// Returns a connection if a server becomes available, or null if still unavailable.
		/// Thread-safe: uses internal synchronization to prevent redundant refresh attempts.

	Connection::Ptr waitForServerAvailability(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Waits for a server to become available for the given read preference,
		/// using the specified connect and socket timeouts instead of
		/// the values from Config.
		/// Returns a connection if a server becomes available, or null if still unavailable.
		/// Thread-safe: uses internal synchronization to prevent redundant refresh attempts.

	Connection::Ptr getPrimaryConnection();
		/// Returns a connection to the primary server.
		/// Returns null if no primary is available.

	Connection::Ptr getSecondaryConnection();
		/// Returns a connection to a secondary server.
		/// Returns null if no secondary is available.

	[[nodiscard]] Config configuration() const;
		/// Returns a copy of replica set configuration.

	[[nodiscard]] TopologyDescription topology() const;
		/// Returns a copy of the current topology description.
		/// Does not trigger discovery.

	void refreshTopology();
		/// Forces an immediate topology refresh by querying all known servers in
		/// parallel, also after stopMonitoring(). Servers added by the replies are
		/// queried in the same refresh.

	void startMonitoring();
		/// Starts the background monitoring thread if not already running.
		/// Called on the monitoring thread, by an observer, it returns at once.

	void stopMonitoring();
		/// Stops the background monitoring thread and waits for it to end.
		/// A monitor check that waits for the connection or for the reply is
		/// cancelled within about 100 ms; a check through a socket factory ends
		/// at its timeouts.
		/// Called on the monitoring thread, by an observer, it requests the stop and
		/// returns without waiting; a later stopMonitoring() or ~ReplicaSet() waits.

	void setSocketFactory(Connection::SocketFactory* factory);
		/// Sets the socket factory for creating SSL/TLS connections (secure=true).
		/// The factory receives the connect timeout as an argument, and
		/// ReplicaSet applies positive socket timeouts to the returned socket.
		/// With Config::tls set, connection attempts without a factory fail.
		///
		/// Example:
		///   rs.setSocketFactory(&myCustomFactory);

	void setReadPreference(const ReadPreference& pref);
		/// Sets the default read preference.

	[[nodiscard]] ReadPreference readPreference() const;
		/// Returns the default read preference.

	[[nodiscard]] std::string setName() const;
		/// Returns the replica set name, or empty if not discovered.
		/// Does not trigger discovery.

	[[nodiscard]] bool hasPrimary() const;
		/// Returns true if a primary server is known.
		/// Does not trigger discovery.

private:
	void initFromURI(const ReplicaSetURI& uri, Connection::SocketFactory* socketFactory);
		/// Takes the configuration over from uri, sets the socket factory and
		/// starts unless lazyDiscovery is set.

	void start();
		/// Discovers the topology unless a refresh has completed, then starts
		/// monitoring if enabled, unless an earlier call, startMonitoring() or
		/// stopMonitoring() has decided about monitoring.

	void startMonitorThread();
		/// Starts the monitoring thread unless it runs. Requires _lifecycleMutex.

	void requestMonitorStop();
		/// Sets the stop flag of the monitoring thread and wakes it.

	[[nodiscard]] bool isMonitorThread() const;
		/// Returns true if called on the monitoring thread.

	void monitor() noexcept;
		/// Background monitoring thread function.

	Connection::Ptr selectServer(const ReadPreference& readPref);
		/// Selects a server based on read preference and creates a connection.

	Connection::Ptr selectServer(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Selects a server based on read preference and creates a connection
		/// using the specified timeouts.

	Connection::Ptr createConnection(const Net::SocketAddress& address);
		/// Creates a new connection to the specified address.

	Connection::Ptr createConnection(const Net::SocketAddress& address,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Creates a new connection to the specified address using the given timeouts.

	[[nodiscard]] bool updateTopologyFromHello(const Net::SocketAddress& address, const std::atomic<bool>* cancel);
		/// Queries a server with 'hello' command and updates topology.
		/// With cancel and without a socket factory, the check ends as soon as
		/// *cancel is set. Returns false if it was cancelled; the server
		/// description is then unchanged.

	[[nodiscard]] TopologyChangeNotification::Ptr updateTopologyFromAllServers(const std::atomic<bool>* cancel);
		/// Queries all known servers in parallel and updates topology. Servers
		/// added by the replies are queried in up to two further rounds.
		/// Returns the notification to post, or null if the topology did not change.
		/// A refresh cancelled through cancel returns the changes made so far and
		/// does not count as a completed refresh.

	[[nodiscard]] bool updateTopologyFromServers(const std::vector<ServerDescription>& servers, const std::atomic<bool>* cancel);
		/// Queries the given servers, which must not be empty, in parallel: the
		/// calling thread queries the first, one thread each the others. Returns
		/// when all checks have ended; false if one of them was cancelled.

	void parseURI(const std::string& uri);
		/// Parses a MongoDB URI into configuration.
		/// Extracts hosts and query parameters into _config.

	mutable std::mutex _mutex;

	Config _config;
	TopologyDescription _topology;

	std::mutex _lifecycleMutex;
		/// Serialises start(), startMonitoring() and stopMonitoring(); protects
		/// _monitorThread and _monitoringActive. Taken only off the monitoring thread.
	std::atomic<bool> _discovered{false};
	std::atomic<bool> _started{false};

	std::thread _monitorThread;
	std::atomic<std::thread::id> _monitorThreadId{std::thread::id()};
	std::atomic<bool> _stopMonitoring{false};
	std::atomic<bool> _monitoringActive{false};
	std::mutex _monitorMutex;
	std::condition_variable _monitorCV;

	Poco::Random _random;

	std::mutex _serverAvailabilityRetryMutex;
	std::atomic<std::chrono::steady_clock::time_point> _topologyRefreshTime{std::chrono::steady_clock::time_point::min()};
};


} // namespace Poco::MongoDB


#endif // MongoDB_ReplicaSet_INCLUDED
