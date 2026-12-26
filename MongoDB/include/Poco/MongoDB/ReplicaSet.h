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
	/// See the page "MongoDB Replica Sets" of the user guide for examples.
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
			/// Once the name is known, a server that reports another name or none is
			/// removed from the topology, unless its type is ServerDescription::RsGhost.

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

		std::string username;
			/// Name of the user for the authentication of every returned connection, empty for none.
			/// Each selected server receives it: set tls, with a socket factory that verifies certificates.

		std::string password;
			/// Password of the user; configuration() returns it, too.

		std::string authSource;
			/// Database of the user, admin if empty.

		std::string authMechanism;
			/// SCRAM-SHA-1 or SCRAM-SHA-256, empty for the mechanism that the server reports.
	};

	explicit ReplicaSet(const Config& config);
		/// Creates a ReplicaSet with the given configuration.
		/// Discovers the topology and starts monitoring, unless Config::lazyDiscovery
		/// is set. Seeds that cannot be reached are left Unknown.
		/// Throws Poco::InvalidArgumentException if there are no seeds, or if
		/// Config::tls is set without a socket factory and Config::lazyDiscovery
		/// is not set. An exception thrown by a TopologyChangeNotification
		/// observer propagates.
		/// Throws Poco::InvalidArgumentException for Config::username without
		/// Config::password, for Config::password or Config::authMechanism without
		/// Config::username, and for a Config::authMechanism that is not supported.
		/// Throws Poco::NotImplementedException for a password that is not ASCII, unless
		/// Config::authMechanism is SCRAM-SHA-1.

	explicit ReplicaSet(const std::vector<Net::SocketAddress>& seeds);
		/// Creates a ReplicaSet with default configuration and the given seed addresses.
		/// Discovers the topology and starts monitoring. Seeds that cannot be reached
		/// are left Unknown.
		/// Throws Poco::InvalidArgumentException if there are no seeds. An exception
		/// thrown by a TopologyChangeNotification observer propagates.

	explicit ReplicaSet(const std::string& uri);
		/// Creates a ReplicaSet from a MongoDB URI string.
		/// Format: mongodb://[username:password@]host1:port1,host2:port2,...[/database]?options
		///
		/// Supported URI options:
		///   - replicaSet=name          - Replica set name
		///   - readPreference=mode      - primary|primaryPreferred|secondary|secondaryPreferred|nearest
		///   - readPreferenceTags=tags  - Tag set of the read preference, as name:value,name:value
		///   - maxStalenessSeconds=n    - Maximum staleness of the read preference in seconds, -1 for none (default: -1)
		///   - connectTimeoutMS=ms      - Connection timeout in milliseconds
		///   - socketTimeoutMS=ms       - Socket timeout in milliseconds
		///   - heartbeatFrequencyMS=ms  - Heartbeat frequency in milliseconds (default: 10000)
		///   - reconnectRetries=n       - Number of reconnection retries (default: 10)
		///   - reconnectDelay=seconds   - Delay between reconnection attempts in seconds (default: 1)
		///   - lazyDiscovery=true|false - Defer discovery to the first use, see Config::lazyDiscovery (default: false)
		///   - tls=true|false           - Connections must use TLS, see Config::tls (default: false); alias ssl
		///   - authSource=database      - Database of the user (default: the one in the path, or admin)
		///   - authMechanism=mechanism  - SCRAM-SHA-1|SCRAM-SHA-256 (default: the one that the server reports)
		///
		/// Example: mongodb://mongo1:27017,mongo2:27017,mongo3:27017/?replicaSet=rs0&readPreference=primaryPreferred
		///
		/// Discovery and monitoring start as with ReplicaSet(const Config&). The seed
		/// host names are resolved here, also with lazyDiscovery=true.
		///
		/// Throws Poco::SyntaxException if URI is invalid.
		/// Throws Poco::UnknownURISchemeException if the URI does not start with "mongodb://".
		/// Throws Poco::InvalidArgumentException if no host can be resolved, or if
		/// tls=true is given without lazyDiscovery=true: TLS requires a socket factory.
		/// Throws Poco::InvalidArgumentException for a user name without a password.
		/// Throws Poco::NotImplementedException for a password that is not ASCII without
		/// authMechanism=SCRAM-SHA-1.
		/// Throws the other exceptions of ReplicaSetURI::parse().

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
		/// Servers that cannot be resolved are left out; they do not appear in topology().
		///
		/// Discovery and monitoring start as with ReplicaSet(const Config&). The seed
		/// host names are resolved here, also with lazyDiscovery=true.
		///
		/// Throws Poco::InvalidArgumentException if the URI contains no servers
		///        or if no servers can be resolved, or if tls() is set without
		///        lazyDiscovery(): TLS requires a socket factory.
		/// Throws Poco::InvalidArgumentException for username() without password(), for
		///        password() or authMechanism() without username(), and for an
		///        authMechanism() that is not supported.
		/// Throws Poco::NotImplementedException for a password that is not ASCII, unless
		///        authMechanism() is SCRAM-SHA-1.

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

	[[nodiscard]] Connection::Ptr getConnection(const ReadPreference& readPref);
		/// Returns a connection to a server matching the read preference.
		/// Uses timeouts from Config.
		/// Returns null if no suitable server is available.
		///
		/// With Config::username, the connection is authenticated; the socket timeout limits
		/// the wait for each reply of the authentication, and a socket timeout of 0 sets no
		/// limit. The connection sends readPref with every request, as the last element
		/// $readPreference of the body, unless the mode is Primary or the server is a
		/// standalone server; the program does not add the element. Do not connect the
		/// returned Connection to another server.
		///
		/// Throws Poco::InvalidArgumentException for the mode Primary with tags or a
		/// positive maximum staleness, and in a replica set for another mode with a maximum
		/// staleness, other than ReadPreference::NO_MAX_STALENESS, below 90 seconds or below
		/// Config::heartbeatFrequencySeconds plus 10 seconds.
		/// Throws Poco::NoPermissionException if the server rejects the credentials,
		/// Poco::ProtocolException for another error reply or a reply that fails the checks
		/// of the mechanism, another exception derived from Poco::Exception for a reply of
		/// the authentication that lacks an element or has a malformed one, and the exceptions
		/// of Connection::connect(), Connection::sendRequest() and the socket factory. The
		/// server is Unknown after a failure to connect or to authenticate.

	[[nodiscard]] Connection::Ptr getConnection(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Returns a connection to a server matching the read preference,
		/// using the specified connect and socket timeouts instead of
		/// the values from Config. A socket timeout of 0 leaves the socket timeouts unchanged.
		/// Returns null if no suitable server is available.
		///
		/// Authentication, $readPreference and exceptions are those of
		/// getConnection(const ReadPreference&).

	[[nodiscard]] Connection::Ptr waitForServerAvailability(const ReadPreference& readPref);
		/// Waits for a server to become available for the given read preference.
		/// Uses timeouts from Config.
		/// Threads that call this function at the same time wait in parallel and share
		/// the topology refreshes. An observer of TopologyChangeNotification may call it.
		/// Returns a connection if a server becomes available, or null if still unavailable.
		/// Throws the exceptions of getConnection().

	[[nodiscard]] Connection::Ptr waitForServerAvailability(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Waits for a server to become available for the given read preference,
		/// using the specified connect and socket timeouts instead of
		/// the values from Config.
		/// Threads that call this function at the same time wait in parallel and share
		/// the topology refreshes. An observer of TopologyChangeNotification may call it.
		/// Returns a connection if a server becomes available, or null if still unavailable.
		/// Throws the exceptions of getConnection().

	[[nodiscard]] Connection::Ptr getPrimaryConnection();
		/// Returns a connection to the primary server.
		/// Returns null if no primary is available.
		/// Throws the exceptions of getConnection().

	[[nodiscard]] Connection::Ptr getSecondaryConnection();
		/// Returns a connection to a secondary server.
		/// Returns null if no secondary is available.
		/// Throws the exceptions of getConnection().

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
		/// at its timeouts. An observer that runs on the monitoring thread is waited
		/// for, with all rounds of a waitForServerAvailability() that it calls.
		/// Called on the monitoring thread, by an observer, stopMonitoring() requests
		/// the stop and returns without waiting; a later stopMonitoring() or
		/// ~ReplicaSet() waits.

	void setSocketFactory(Connection::SocketFactory* factory);
		/// Sets the socket factory for creating SSL/TLS connections (secure=true).
		/// The factory receives the connect timeout as an argument, and
		/// ReplicaSet applies positive socket timeouts to the returned socket.
		/// With Config::tls set, connection attempts without a factory fail.

	void setReadPreference(const ReadPreference& pref);
		/// Sets the default read preference.

	[[nodiscard]] ReadPreference readPreference() const;
		/// Returns the default read preference.

	[[nodiscard]] std::string setName() const;
		/// Returns the replica set name: the configured name, or the name that a
		/// member has reported; empty if neither is known.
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

	[[nodiscard]] Connection::Ptr selectServer(const ReadPreference& readPref);
		/// Selects a server based on read preference and creates a connection.

	[[nodiscard]] Connection::Ptr selectServer(const ReadPreference& readPref,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Selects a server based on read preference and creates a connection
		/// using the specified timeouts, which sends the read preference unless its mode
		/// is Primary or the server is a standalone server.

	[[nodiscard]] Connection::Ptr createConnection(const Net::SocketAddress& address,
		const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout);
		/// Creates a new connection to the specified address using the given timeouts and
		/// authenticates it if Config::username is set. A failure marks the server Unknown.

	[[nodiscard]] bool updateTopologyFromHello(const Net::SocketAddress& address, const std::atomic<bool>* cancel);
		/// Queries a server with 'hello' command and updates topology.
		/// With cancel and without a socket factory, the check ends as soon as
		/// *cancel is set. Returns false if it was cancelled; the server
		/// description is then unchanged.

	[[nodiscard]] TopologyChangeNotification::Ptr updateTopologyFromAllServers(const std::atomic<bool>* cancel);
		/// Queries all known servers in parallel and updates topology. Servers
		/// added by the replies are queried in up to two further rounds.
		/// Returns the notification to post, or null if the topology did not change
		/// since the last notification.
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
	TopologyDescription _reportedTopology;
		/// The topology of the last notification; protected by _mutex.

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
		/// Serialises the refreshes of waitForServerAvailability(). Lock order:
		/// _serverAvailabilityRetryMutex, _mutex, the mutex of the topology.
	std::atomic<std::chrono::steady_clock::time_point> _topologyRefreshTime{std::chrono::steady_clock::time_point::min()};
		/// The end of the last completed refresh.
	std::atomic<std::chrono::steady_clock::time_point> _topologyRefreshStartTime{std::chrono::steady_clock::time_point::min()};
		/// The start of the last completed refresh.
};


} // namespace Poco::MongoDB


#endif // MongoDB_ReplicaSet_INCLUDED
