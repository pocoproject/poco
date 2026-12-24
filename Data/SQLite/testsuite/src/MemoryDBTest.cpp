//
// MemoryDBTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MemoryDBTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Data/SQLite/MemoryDB.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Utility.h"
#include "Poco/Data/SQLite/SQLiteException.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/SessionFactory.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Exception.h"
#include "Poco/AutoPtr.h"
#include "Poco/Bugcheck.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <exception>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>


using namespace Poco::Data::Keywords;
using Poco::Data::SQLite::MemoryDB;
using Poco::Data::SQLite::Utility;
using Poco::Timespan;


namespace
{
	constexpr long NO_TIMER_FLUSH_MS = 3600 * 1000;
		/// A timer interval longer than any test runs.


	MemoryDB::Options flushedByTest(bool loadArchivedShards)
		/// Options under which only the test's own flush() calls write: the
		/// timer, which would otherwise start a flush between sealActive() and
		/// the next flush(), does not fire while the test runs.
	{
		MemoryDB::Options options;
		options.loadArchivedShards = loadArchivedShards;
		options.checkIntervalMs = NO_TIMER_FLUSH_MS;
		return options;
	}


	class LogCapture
		/// Collects everything a logger writes, at any level, for as long as it
		/// lives, then gives the logger its channel and level back.
	{
	public:
		LogCapture() = delete;
		explicit LogCapture(const std::string& name);
		~LogCapture();
		LogCapture(const LogCapture&) = delete;
		LogCapture& operator = (const LogCapture&) = delete;
		LogCapture(LogCapture&&) = delete;
		LogCapture& operator = (LogCapture&&) = delete;

		[[nodiscard]] std::size_t count(const std::string& text,
			Poco::Message::Priority lowest = Poco::Message::PRIO_TRACE) const;
			/// Returns the number of messages written so far that contain text,
			/// at priority lowest or a more severe one.

	private:
		class Collector: public Poco::Channel
		{
		public:
			Collector() = default;
			~Collector() override = default;
			Collector(const Collector&) = delete;
			Collector& operator = (const Collector&) = delete;
			Collector(Collector&&) = delete;
			Collector& operator = (Collector&&) = delete;

			void log(const Poco::Message& msg) override;
			[[nodiscard]] std::size_t count(const std::string& text, Poco::Message::Priority lowest) const;

		private:
			mutable std::mutex _mutex;
			std::vector<std::pair<Poco::Message::Priority, std::string>> _messages;
		};

		Poco::Logger& _logger;
		Poco::Channel::Ptr _previous;
		int _previousLevel;
		Poco::AutoPtr<Collector> _channel;
	};


	LogCapture::LogCapture(const std::string& name):
		_logger(Poco::Logger::get(name)),
		_previous(_logger.getChannel()),
		_previousLevel(_logger.getLevel()),
		_channel(new Collector)
	{
		_logger.setChannel(_channel);
		_logger.setLevel(Poco::Message::PRIO_TRACE);
	}


	LogCapture::~LogCapture()
	{
		try
		{
			_logger.setLevel(_previousLevel);
			_logger.setChannel(_previous);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	std::size_t LogCapture::count(const std::string& text, Poco::Message::Priority lowest) const
	{
		return _channel->count(text, lowest);
	}


	void LogCapture::Collector::log(const Poco::Message& msg)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_messages.emplace_back(msg.getPriority(), msg.getText());
	}


	std::size_t LogCapture::Collector::count(const std::string& text, Poco::Message::Priority lowest) const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return static_cast<std::size_t>(std::count_if(_messages.begin(), _messages.end(),
			[&text, lowest](const std::pair<Poco::Message::Priority, std::string>& m)
			{
				return m.first <= lowest && m.second.find(text) != std::string::npos;
			}));
	}
}


MemoryDBTest::MemoryDBTest(const std::string& name): CppUnit::TestCase(name)
{
}


MemoryDBTest::~MemoryDBTest() = default;


void MemoryDBTest::testSessionConversion()
{
	static_assert(!std::convertible_to<MemoryDB&, Poco::Data::Session&>);
}


void MemoryDBTest::setUp()
{
	_dir = Poco::TemporaryFile::tempName();
}


void MemoryDBTest::tearDown()
{
	try { Poco::File(_dir).remove(true); }
	catch (...) {}
}


void MemoryDBTest::testConnectorRegistrationBalanced()
{
	using Poco::Data::SessionFactory;
	using Poco::Data::SQLite::Connector;

	// Is the SQLite connector currently registered in the (process-global,
	// refcounted) SessionFactory? Probe by trying to make a throwaway session;
	// create() throws NotFoundException when the connector is absent.
	auto registered = []() -> bool
	{
		try { (void)SessionFactory::instance().create(Connector::KEY, ":memory:"); return true; }
		catch (const Poco::NotFoundException&) { return false; }
	};

	// Establish a clean baseline by draining every outstanding registration,
	// counting each one so we can restore the exact refcount afterwards and leave
	// the process-global SessionFactory exactly as we found it. remove() throws
	// (poco_assert) once the refcount reaches zero and the entry is erased.
	int saved = 0;
	while (true)
	{
		try { Connector::unregisterConnector(); ++saved; }
		catch (const Poco::Exception&) { break; }
	}

	// Restore the drained registrations however this test exits - a failing
	// assertTrue throws, so a manual restore at the end would be skipped and
	// leave the process-global refcount altered for later tests. RAII restores it
	// during unwinding.
	struct Restore
	{
		int n;
		~Restore()
		{
			for (int i = 0; i < n; ++i)
				Poco::Data::SQLite::Connector::registerConnector();
		}
	} restore{ saved };

	assertTrue (!registered());

	{
		MemoryDB db(_dir);              // ctor registers the connector
		assertTrue (registered());      // registered while the MemoryDB is alive
	}                                   // ~MemoryDB must unregister (balance the ctor)

	// The crux: creating and destroying a MemoryDB must leave the connector
	// registration exactly as it found it. Without ~MemoryDB unregistering, the
	// connector's SharedPtr lingers in the SessionFactory singleton (PocoData.dll)
	// until process-exit static teardown - by which point, on Windows,
	// PocoDataSQLite.dll has unloaded, so ~SessionFactory destroying the connector
	// dispatches its virtual dtor through an unmapped vtable: the access violation
	// in PocoData.dll seen when Hub.exe terminates.
	assertTrue (!registered());
}


void MemoryDBTest::testPersistAndReload()
{
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT)", now;
		std::string n1("alice"), n2("bob");
		db << "INSERT INTO t(name) VALUES(:n)", use(n1), now;
		db << "INSERT INTO t(name) VALUES(:n)", use(n2), now;
		db.flush();
		assertTrue (!db.dirty());
	}

	assertTrue (Poco::File(Poco::Path(_dir, "manifest.db").toString()).exists());

	{
		MemoryDB db(_dir);
		int cnt = 0;
		db << "SELECT count(*) FROM t", into(cnt), now;
		assertTrue (cnt == 2);
		std::string name;
		db << "SELECT name FROM t WHERE id=1", into(name), now;
		assertTrue (name == "alice");
	}
}


void MemoryDBTest::testManualFlushAndDirty()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(x INTEGER)", now;
	assertTrue (db.dirty());
	db.flush();
	assertTrue (!db.dirty());

	int x = 5;
	db << "INSERT INTO t VALUES(:x)", use(x), now;
	assertTrue (db.dirty());
	db.flush();
	assertTrue (!db.dirty());
}


void MemoryDBTest::testDestructorFlush()
{
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(x INTEGER)", now;
		int x = 7;
		db << "INSERT INTO t VALUES(:x)", use(x), now;
		// no manual flush; destructor must persist
	}

	MemoryDB db(_dir);
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 1);
}


void MemoryDBTest::testSessionClosed()
{
	{
		MemoryDB db(_dir, flushedByTest(false));
		db << "CREATE TABLE t(x INTEGER)", now;
		int x = 7;
		db << "INSERT INTO t VALUES(:x)", use(x), now;
		db.flush();

		// the change hooks are on the connection of session(): without it nothing is tracked
		db.session().close();
		try
		{
			db.flush();
			fail ("must fail");
		}
		catch (Poco::IllegalStateException&) { }

		try
		{
			db << "INSERT INTO t VALUES(:x)", use(x), now;
			fail ("must fail");
		}
		catch (Poco::IllegalStateException&) { }
	} // the destructor leaves the closed connection alone

	{
		MemoryDB db(_dir, flushedByTest(false));
		db.session().reconnect();
		try
		{
			(void) db.historyView("t");
			fail ("must fail");
		}
		catch (Poco::IllegalStateException&) { }
	}

	MemoryDB db(_dir);
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 1);
}


void MemoryDBTest::testSessionClosedShards()
{
	{
		MemoryDB db(_dir, flushedByTest(false));
		db << "CREATE TABLE t(x INTEGER)", now;
		int x = 7;
		db << "INSERT INTO t VALUES(:x)", use(x), now;
		db.sealActive();
		db.flush();
		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 1);

		// the shard functions need the connection of session() as well
		db.session().close();
		try { (void) db.attachArchived(ids[0]); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { db.detachArchived(ids[0]); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { db.attachAllArchived(); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { db.detachAllArchived(); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { (void) db.historyView("t", Poco::Timestamp(0), Poco::Timestamp()); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { db.deleteShard(ids[0]); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { (void) db.enforceRetention(); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { (void) db.dropOlderThan(Poco::Timestamp()); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }

		try { (void) db.dropToFit(0); fail ("must fail"); }
		catch (Poco::IllegalStateException&) { }
	}

	// none of them dropped or deleted the sealed shard
	MemoryDB db(_dir, flushedByTest(false));
	assertTrue (db.archivedShardIds().size() == 1);
}


void MemoryDBTest::testShardingBySize()
{
	MemoryDB::Options o;
	o.shardMaxBytes = 1; // force a seal as soon as the active shard has any content
	o.loadArchivedShards = true;

	std::size_t shards = 0;
	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		for (int i = 0; i < 6; ++i)
		{
			std::string v("row" + Poco::NumberFormatter::format(i));
			db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
			db.flush();
		}
		shards = db.shardCount();
		assertTrue (shards >= 2);
	}

	MemoryDB db(_dir, o);
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 6);
	assertTrue (db.shardCount() == shards);
}


void MemoryDBTest::testActiveOnlyRewrite()
{
	MemoryDB::Options o;
	o.loadArchivedShards = true; // the reopen asserts a count across sealed + active
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	for (int i = 0; i < 3; ++i)
	{
		std::string v("a" + Poco::NumberFormatter::format(i));
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	}
	db.sealActive();
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);

	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	assertTrue (Poco::File(sealedFile).exists());
	Poco::Timestamp before = Poco::File(sealedFile).getLastModified();

	Poco::Thread::sleep(1100); // exceed filesystem mtime resolution

	for (int i = 0; i < 3; ++i)
	{
		std::string v("b" + Poco::NumberFormatter::format(i));
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	}
	db.flush(); // only the active shard should be rewritten

	Poco::Timestamp after = Poco::File(sealedFile).getLastModified();
	assertTrue (before == after);

	MemoryDB db2(_dir, o);
	int cnt = 0;
	db2 << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 6);
}


void MemoryDBTest::testUpdateSealedRow()
{
	MemoryDB::Options o;
	o.loadArchivedShards = true; // updating a sealed row requires it to be in RAM
	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string a("a"), b("b"), c("c");
		db << "INSERT INTO t(v) VALUES(:v)", use(a), now;
		db << "INSERT INTO t(v) VALUES(:v)", use(b), now;
		db << "INSERT INTO t(v) VALUES(:v)", use(c), now;
		db.sealActive();
		db.flush();

		std::string nv("A");
		db << "UPDATE t SET v=:v WHERE id=1", use(nv), now;
		db.flush();
	}

	MemoryDB db(_dir, o);
	std::string v;
	db << "SELECT v FROM t WHERE id=1", into(v), now;
	assertTrue (v == "A");
}


void MemoryDBTest::testTruncate()
{
	MemoryDB::Options o;
	o.loadArchivedShards = true; // truncate of sealed rows is meaningful only when they're in main
	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string x("x");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.sealActive();
		db.flush();
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.flush();

		db << "DELETE FROM t", now; // truncate (no WHERE) -> update hook does not fire
		db.flush();
	}

	MemoryDB db(_dir, o);
	int cnt = -1;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 0);
}


void MemoryDBTest::testWithoutRowidRejected()
{
	MemoryDB db(_dir);

	// the CREATE itself is rejected, before reaching SQLite; the in-memory DB stays clean
	try
	{
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT) WITHOUT ROWID", now;
		failmsg("creating a WITHOUT ROWID table must be rejected");
	}
	catch (Poco::NotImplementedException&)
	{
	}

	// the instance is still usable - a normal rowid table works
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string h("hi");
	db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
	int n = 0;
	db << "SELECT count(*) FROM t", into(n), now;
	assertTrue (n == 1);
}


void MemoryDBTest::testWithoutRowidRejectedViaSession()
{
	MemoryDB db(_dir);

	// bypass operator<< by going through the underlying session directly;
	// the trace-based backstop catches it after-the-fact and poisons the instance
	db.session() << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT) WITHOUT ROWID", now;

	try
	{
		std::string h("hi");
		db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
		failmsg("trace-based backstop must reject WITHOUT ROWID created via bypass");
	}
	catch (Poco::NotImplementedException&)
	{
	}
}


void MemoryDBTest::testLoadArchivedFalse()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string x("x");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.sealActive();
		db.flush();
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.flush();
	}

	{
		MemoryDB db(_dir, off);
		int cnt = 0;
		db << "SELECT count(*) FROM t", into(cnt), now;
		assertTrue (cnt == 2); // only the active shard is RAM-resident

		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 1);
		std::string alias = db.attachArchived(ids[0]);
		int scnt = 0;
		db << ("SELECT count(*) FROM " + alias + ".t"), into(scnt), now;
		assertTrue (scnt == 3); // sealed shard still queryable on disk
		db.detachArchived(ids[0]);
	}

	{
		MemoryDB::Options on;
		on.loadArchivedShards = true;
		MemoryDB db(_dir, on);
		int cnt = 0;
		db << "SELECT count(*) FROM t", into(cnt), now;
		assertTrue (cnt == 5); // full dataset in RAM
	}
}


void MemoryDBTest::insertAfterReopen(const std::string& columns)
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << ("CREATE TABLE t(" + columns + ")"), now;
		std::string v("sealed");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
	} // closed with every row sealed: the active shard holds none of t

	{
		MemoryDB db(_dir, off);
		std::string v("added");
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.flush();

		// history shows the three sealed rows and the added one, each once
		db.attachAllArchived();
		std::string view = db.historyView("t");
		int total = 0;
		int sealed = 0;
		db << ("SELECT count(*) FROM " + view), into(total), now;
		db << ("SELECT count(*) FROM " + view + " WHERE v = 'sealed'"), into(sealed), now;
		db.detachAllArchived();
		assertTrue (sealed == 3);
		assertTrue (total == 4);
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	int sealed = 0;
	int added = 0;
	Poco::Int64 addedRowid = 0;
	db << "SELECT count(*), count(DISTINCT rowid) FROM t", into(total), into(distinct), now;
	db << "SELECT count(*) FROM t WHERE v = 'sealed'", into(sealed), now;
	db << "SELECT count(*) FROM t WHERE v = 'added'", into(added), now;
	db << "SELECT rowid FROM t WHERE v = 'added'", into(addedRowid), now;
	assertTrue (total == 4);
	assertTrue (distinct == 4);
	assertTrue (sealed == 3);
	assertTrue (added == 1);
	assertTrue (addedRowid == 4); // numbered above the archived rows
}


void MemoryDBTest::testInsertAfterReopenKeepsSealedRows()
{
	insertAfterReopen("id INTEGER PRIMARY KEY, v TEXT");
}


void MemoryDBTest::testInsertAfterReopenKeepsSealedRowsAutoincrement()
{
	insertAfterReopen("id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT");
}


void MemoryDBTest::testInsertAfterReopenKeepsSealedRowsImplicitRowid()
{
	insertAfterReopen("v TEXT");
}


void MemoryDBTest::testAutoincrementSequenceSurvivesReopen()
{
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
		std::string v("first");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db << "DELETE FROM t WHERE id = 3", now;
		db.flush();
	}

	MemoryDB db(_dir);
	std::string v("next");
	db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	Poco::Int64 id = 0;
	db << "SELECT id FROM t WHERE v = 'next'", into(id), now;
	assertTrue (id == 4); // 3 was handed out before, although its row is gone
}


void MemoryDBTest::testAutoincrementSequenceSavedWhileWriting()
{
	MemoryDB::Options options;
	options.idleInterval = Timespan(3600, 0);    // no flush but those asked for here
	options.maxFlushInterval = Timespan(0);
	MemoryDB db(_dir, options);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	db.flush();

	// One thread hands out a key and deletes its row again, while this one
	// flushes. Whenever a flush leaves nothing to be saved, the catalog knows
	// of every key handed out so far: were the program to end there, none of
	// them would be handed out again.
	std::atomic<Poco::Int64> issued(0);
	std::atomic<int> asked(0);
	std::atomic<int> answered(0);
	std::atomic<bool> stop(false);
	std::atomic<bool> failed(false);

	struct Writer
	{
		~Writer()
		{
			stop = true;
			if (thread.joinable()) thread.join();
		}

		std::atomic<bool>& stop;
		std::thread thread;
	} writer{stop, std::thread([&]
	{
		int seen = 0;
		while (!stop)
		{
			const int wanted = asked.load();
			if (wanted == seen)
			{
				std::this_thread::yield();
				continue;
			}
			seen = wanted;
			try
			{
				std::string v("gone at once");
				db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
				Poco::Int64 id = 0;
				db << "SELECT last_insert_rowid()", into(id), now;
				db << "DELETE FROM t WHERE id = :id", use(id), now;
				issued = id;
			}
			catch (...)
			{
				failed = true;
			}
			answered = seen;
		}
	})};

	const std::string manifest = Poco::Path(_dir, "manifest.db").toString();
	const int rounds = 200;
	for (int round = 1; round <= rounds; ++round)
	{
		asked = round;
		db.flush();

		const Poco::Timestamp waiting;
		while (answered.load() != round && waiting.elapsed() < 30*Timespan::SECONDS) std::this_thread::yield();
		assertTrue (answered.load() == round);
		assertTrue (!failed);

		// what the flush that ran beside the writer did not save, the next one does
		for (int i = 0; i < 10 && db.dirty(); ++i) db.flush();
		assertTrue (!db.dirty());

		Poco::Int64 stored = 0;
		{
			Poco::Data::Session catalog(Poco::Data::SQLite::Connector::KEY, manifest);
			catalog << "SELECT IFNULL(MAX(seq), 0) FROM sequences WHERE tbl = 't'", into(stored), now;
		}
		assertTrue (stored >= issued.load());
	}
	assertTrue (issued.load() == rounds);
}


void MemoryDBTest::testInsertIntoArchivedRangeRejected()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("sealed");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
		std::string a("active");
		db << "INSERT INTO t(v) VALUES(:v)", use(a), now;
		db.flush();
	}

	{
		MemoryDB db(_dir, off);
		std::string v("intruder");
		db << "INSERT INTO t(id, v) VALUES(2, :v)", use(v), now; // id 2 is archived and not in memory
		try
		{
			db.flush();
			failmsg("a row inserted into an archived range must poison the instance");
		}
		catch (Poco::NotImplementedException&)
		{
		}
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	std::string v;
	db << "SELECT count(*) FROM t", into(total), now;
	db << "SELECT v FROM t WHERE id = 2", into(v), now;
	assertTrue (total == 4);
	assertTrue (v == "sealed"); // the archived row is untouched
}


void MemoryDBTest::testEmptiedArchiveRangeIsReused()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("gone");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
		// the sealed rows are still in memory in this run, so they can be deleted
		db << "DELETE FROM t WHERE id > 0", now;
		db.flush();
	}

	{
		MemoryDB db(_dir, off);
		std::string v("fresh");
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // rowid 1 again: nothing archived holds it
		db.flush();
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	std::string v;
	db << "SELECT count(*) FROM t", into(total), now;
	db << "SELECT v FROM t", into(v), now;
	assertTrue (total == 1);
	assertTrue (v == "fresh");
}


void MemoryDBTest::testUpsertAfterReopenUpdatesNewestRow()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE a(k TEXT PRIMARY KEY, n INTEGER)", now;
		db << "INSERT INTO a(k, n) VALUES('x', 1)", now;
		db << "INSERT INTO a(k, n) VALUES('y', 1)", now;
		db.sealActive();
		db.flush();
	}

	{
		MemoryDB db(_dir, off);
		// 'y' is the newest archived row; it is back in the active shard,
		// so the upsert finds it and its change is saved
		db << "INSERT INTO a(k, n) VALUES('y', 1) ON CONFLICT(k) DO UPDATE SET n = n + 1", now;
		db.flush();
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	int n = 0;
	db << "SELECT count(*) FROM a", into(total), now;
	db << "SELECT n FROM a WHERE k = 'y'", into(n), now;
	assertTrue (total == 2);
	assertTrue (n == 2);
}


namespace
{
	MemoryDB::Options activeOnly(const bool& blocked)
		/// Options with which only the active shard is in memory, and with
		/// which a shard that has no file yet cannot be written while
		/// blocked is set: its file is named into a directory there is
		/// none of. A shard that has its file keeps it and is written.
	{
		MemoryDB::Options options;
		options.loadArchivedShards = false;
		options.shardNamer = [&blocked](Poco::UInt32 id, const Poco::Timestamp&)
		{
			std::string name = "shard-" + Poco::NumberFormatter::format0(static_cast<unsigned>(id), 6) + ".db";
			return blocked ? "no-such-directory/" + name : name;
		};
		return options;
	}
}


void MemoryDBTest::testMovedRowSurvivesFailedFlush()
{
	bool blocked = false;
	const MemoryDB::Options off = activeOnly(blocked);
	MemoryDB::Options on;
	on.loadArchivedShards = true;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("sealed");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.flush();

		// the shard is sealed and saved; the active one that follows it is not
		blocked = true;
		db.sealActive();
		try
		{
			db.flush();
			failmsg("the new active shard has nowhere to be written");
		}
		catch (Poco::IOException&)
		{
		}
	}

	{
		// Row 3, the newest archived one, comes back into the active shard,
		// which still cannot be written: the row is saved nowhere but in the
		// sealed shard, while the catalog can be written all along.
		MemoryDB db(_dir, off);
		int inMemory = 0;
		db << "SELECT count(*) FROM t", into(inMemory), now;
		assertTrue (inMemory == 1);
		assertTrue (db.dirty());
		try
		{
			db.flush();
			failmsg("the active shard has nowhere to be written");
		}
		catch (Poco::IOException&)
		{
		}
	}

	// the program ended there: no row is lost
	{
		MemoryDB db(_dir, on);
		int total = 0;
		db << "SELECT count(*) FROM t", into(total), now;
		assertTrue (total == 3);
	}

	// and when the active shard can be written, the row is saved with it,
	// once, and its rowid is not given out again
	blocked = false;
	{
		MemoryDB db(_dir, off);
		assertTrue (!db.dirty());
		std::string v("next");
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		Poco::Int64 id = 0;
		db << "SELECT id FROM t WHERE v = 'next'", into(id), now;
		assertTrue (id == 4);
		db.flush();
	}
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	int sealed = 0;
	db << "SELECT count(*) FROM t", into(total), now;
	db << "SELECT count(DISTINCT id) FROM t", into(distinct), now;
	db << "SELECT count(*) FROM t WHERE v = 'sealed'", into(sealed), now;
	assertTrue (total == 4);
	assertTrue (distinct == 4);
	assertTrue (sealed == 3);
}


void MemoryDBTest::testMovedRowSurvivesCatalogWriteBeforeFlush()
{
	bool blocked = false;
	const MemoryDB::Options off = activeOnly(blocked);
	MemoryDB::Options on;
	on.loadArchivedShards = true;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("older");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
		v = "newer";
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.flush();

		blocked = true;
		db.sealActive();
		try
		{
			db.flush();
			failmsg("the new active shard has nowhere to be written");
		}
		catch (Poco::IOException&)
		{
		}
	}

	{
		// row 4 is back in the active shard, which cannot be written
		MemoryDB db(_dir, off);
		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 2);
		assertTrue (db.dirty());

		// deleting the older shard writes the catalog, with no flush
		db.deleteShard(ids[0]);
		assertTrue (db.archivedShardIds().size() == 1);
	}

	// the program ended there: row 4 is not lost with the catalog as it is now
	{
		MemoryDB db(_dir, on);
		int total = 0;
		int newer = 0;
		db << "SELECT count(*) FROM t", into(total), now;
		db << "SELECT count(*) FROM t WHERE v = 'newer'", into(newer), now;
		assertTrue (total == 2);
		assertTrue (newer == 2);
	}

	blocked = false;
	{
		MemoryDB db(_dir, off);
		std::string v("next");
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		Poco::Int64 id = 0;
		db << "SELECT id FROM t WHERE v = 'next'", into(id), now;
		assertTrue (id == 5);
		db.flush();
	}
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	db << "SELECT count(*) FROM t", into(total), now;
	db << "SELECT count(DISTINCT id) FROM t", into(distinct), now;
	assertTrue (total == 3);
	assertTrue (distinct == 3);
}


void MemoryDBTest::testIdleFlush()
{
	MemoryDB::Options o;
	o.idleInterval = Timespan(0, 200 * 1000); // 200 ms
	o.checkIntervalMs = 50;

	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(x INTEGER)", now;
	int x = 1;
	db << "INSERT INTO t VALUES(:x)", use(x), now;
	assertTrue (db.dirty());

	for (int i = 0; i < 80 && db.dirty(); ++i)
		Poco::Thread::sleep(50);

	assertTrue (!db.dirty());
}


void MemoryDBTest::testCustomShardNamer()
{
	MemoryDB::Options o;
	o.shardNamer = [](Poco::UInt32 id, const Poco::Timestamp&)
	{
		return "myshard_" + Poco::NumberFormatter::format(id) + ".sqlite";
	};

	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE t(x INTEGER)", now;
		int x = 42;
		db << "INSERT INTO t VALUES(:x)", use(x), now;
		db.flush();
		assertTrue (Poco::File(Poco::Path(_dir, "myshard_1.sqlite").toString()).exists());
	}

	// reload uses the catalog's recorded filename, independent of the naming policy
	MemoryDB db(_dir);
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 1);
}


void MemoryDBTest::testIndexPreservedAcrossReload()
{
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		db << "CREATE INDEX t_v_idx ON t(v)", now;
		for (int i = 0; i < 5; ++i)
		{
			std::string v("v" + Poco::NumberFormatter::format(i));
			db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		}
		db.flush();
	}

	// reload drops + recreates the secondary index transparently
	MemoryDB db(_dir);

	// the index is present
	int idxCount = 0;
	db << "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='t_v_idx'",
		into(idxCount), now;
	assertTrue (idxCount == 1);

	// and is actually usable
	std::string target("v3");
	int id = 0;
	db << "SELECT id FROM t WHERE v=:v", use(target), into(id), now;
	assertTrue (id == 4); // 1-based rowids: v3 is the 4th insert
}


void MemoryDBTest::testHistoryView()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string h("hist");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
		db.sealActive();
		db.flush();
		std::string l("live");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
		db.flush();
	}

	MemoryDB db(_dir, off);
	int liveCnt = 0;
	db << "SELECT count(*) FROM t", into(liveCnt), now;
	assertTrue (liveCnt == 2);

	db.attachAllArchived();
	std::string view = db.historyView("t");
	assertTrue (view == "t_history");

	int histCnt = 0;
	db << "SELECT count(*) FROM t_history", into(histCnt), now;
	assertTrue (histCnt == 5); // 3 sealed + 2 live

	int histRows = 0;
	std::string h("hist");
	db << "SELECT count(*) FROM t_history WHERE v=:v", use(h), into(histRows), now;
	assertTrue (histRows == 3); // demand-paged from the sealed shard, never merged into main

	// the view is SQLite-enforced read-only - writes through it must fail
	try
	{
		db << "INSERT INTO t_history(v) VALUES('x')", now;
		failmsg("history view must reject writes");
	}
	catch (Poco::Exception&)
	{
	}

	// internal DDL must not have dirtied the DB or polluted schema_log
	assertTrue (!db.dirty());
}


void MemoryDBTest::testHistoryViewCountsResidentShardOnce()
{
	// A shard sealed in this run can still have its rows in main: here the
	// table has no AUTOINCREMENT and the active shard held no row of it when
	// the shard was sealed, so its rows carry the numbering until a later flush
	// finds a newer row. The history view must then read the shard from its
	// file only and leave its rowid range out of main, or it shows every row twice.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string h("hist");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
		db.sealActive();
		db.flush();
		std::string l("live");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;

		int inMain = 0;
		db << "SELECT count(*) FROM t", into(inMain), now;
		assertTrue (inMain == 5); // the sealed rows are still in main: no flush has evicted them yet

		db.attachAllArchived();
		std::string view = db.historyView("t");
		int total = 0;
		int hist = 0;
		db << ("SELECT count(*) FROM " + view), into(total), now;
		db << ("SELECT count(*) FROM " + view + " WHERE v=:v"), use(h), into(hist), now;
		assertTrue (total == 5);
		assertTrue (hist == 3);

		view = db.historyView("t", Poco::Timestamp(0), Poco::Timestamp());
		db << ("SELECT count(*) FROM " + view), into(total), now;
		assertTrue (total == 5);
		db.detachAllArchived();
	}

	// After a reopen the sealed rows are on disk only; the view now takes them
	// from the file, and still shows each once.
	MemoryDB db(_dir, off);
	int inMain = 0;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 2);
	db.attachAllArchived();
	std::string view = db.historyView("t");
	int total = 0;
	db << ("SELECT count(*) FROM " + view), into(total), now;
	assertTrue (total == 5);
}


void MemoryDBTest::testHistoryViewSurvivesEviction()
{
	// A history view built while a shard's rows were still in memory must
	// still show them once a later flush has moved them out of it.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now; // 1..3
	db.sealActive();
	db.flush(); // shard 1 written; still resident, it carries the numbering

	db.attachAllArchived();
	const std::string view = db.historyView("t");
	int n = 0;
	db << ("SELECT count(*) FROM " + view), into(n), now;
	assertTrue (n == 3);

	db << "INSERT INTO t(v) VALUES(:v)", use(x), now; // 4
	db.flush(); // evicts shard 1

	int inMain = 0;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 1);
	int distinct = 0;
	db << ("SELECT count(*), count(DISTINCT id) FROM " + view), into(n), into(distinct), now; // the same view, not rebuilt
	assertTrue (n == 4);
	assertTrue (distinct == 4);
	db.detachAllArchived();
}


void MemoryDBTest::testSealEvictsRowsFromMemory()
{
	// With loadArchivedShards off, a sealed shard's rows leave memory at the
	// flush that writes its file. The history view then reads them from the
	// file, and the table's AUTOINCREMENT sequence carries on above them.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
		std::string h("hist");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
		db.sealActive();
		db.flush();

		int inMain = -1;
		db << "SELECT count(*) FROM t", into(inMain), now;
		assertTrue (inMain == 0);

		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 1);
		std::string alias = db.attachArchived(ids[0]);
		int onDisk = 0;
		db << ("SELECT count(*) FROM " + alias + ".t"), into(onDisk), now;
		assertTrue (onDisk == 3);
		std::string view = db.historyView("t");
		int total = 0;
		db << ("SELECT count(*) FROM " + view), into(total), now;
		assertTrue (total == 3);

		std::string l("live");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
		Poco::Int64 maxId = 0;
		db << "SELECT max(id) FROM t", into(maxId), now;
		assertTrue (maxId == 5);
		db << "SELECT count(*) FROM t", into(inMain), now;
		assertTrue (inMain == 2);
		view = db.historyView("t");
		db << ("SELECT count(*) FROM " + view), into(total), now;
		assertTrue (total == 5);
		db.detachArchived(ids[0]);
		db.flush();
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	db << "SELECT count(*), count(DISTINCT id) FROM t", into(total), into(distinct), now;
	assertTrue (total == 5);
	assertTrue (distinct == 5);
}


void MemoryDBTest::testSealKeepsNewestShardUntilActiveHasRows()
{
	// A table without AUTOINCREMENT numbers its next row after the newest row
	// in memory. Right after a seal the active shard holds no row of it, so the
	// sealed rows stay in memory until the active shard has one above them. An
	// older sealed shard goes as soon as a newer one holds the numbering.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 1..3
	db.sealActive();
	db.flush(); // shard 1 written; its rows stay: nothing is above them yet

	int inMain = 0;
	Poco::Int64 minId = 0;
	Poco::Int64 maxId = 0;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 3);

	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 4, 5
	db.sealActive();
	db.flush(); // shard 2 written; shard 1 goes, shard 2 holds the numbering

	db << "SELECT count(*), IFNULL(min(id), 0), IFNULL(max(id), 0) FROM t",
		into(inMain), into(minId), into(maxId), now;
	assertTrue (inMain == 2);
	assertTrue (minId == 4);
	assertTrue (maxId == 5);

	db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 6, in the active shard
	db.flush(); // shard 2 goes
	db << "SELECT count(*), IFNULL(min(id), 0), IFNULL(max(id), 0) FROM t",
		into(inMain), into(minId), into(maxId), now;
	assertTrue (inMain == 1);
	assertTrue (minId == 6);
	assertTrue (maxId == 6);

	db.attachAllArchived();
	std::string view = db.historyView("t");
	int total = 0;
	int distinct = 0;
	db << ("SELECT count(*), count(DISTINCT id) FROM " + view), into(total), into(distinct), now;
	assertTrue (total == 6);
	assertTrue (distinct == 6);
	db.detachAllArchived();
}


void MemoryDBTest::testSealEvictionDeferredWhileSessionBusy()
{
	// A statement stepping over main holds a read transaction on session(),
	// which blocks the DELETE that removes the sealed rows from memory. The
	// shard stays resident, its file written, and goes at a later flush.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;

	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main

		db.sealActive();
		db.flush(); // writes shard 1; its rows cannot leave memory now

		assertTrue (Poco::File(sealedFile).exists());
		int inMain = 0;
		db << "SELECT count(*) FROM t", into(inMain), now;
		assertTrue (inMain == 3);
	} // statement finalized; the read transaction is released

	db.flush();
	int inMain = -1;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 0);
}


void MemoryDBTest::testEvictionRefreshesAttachedShard()
{
	// A sealed shard that is still resident can be attached, its rows updated
	// in memory and its file rewritten by the next flush. An attachment opened
	// before that keeps reading the old file; once the rows leave memory the
	// history view reads the shard through that attachment, so it must be
	// opened again on the current file first.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string old("old");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(old), now;
	db.sealActive();
	db.flush(); // shard 1 written; still resident, it carries the numbering

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	std::string alias = db.attachArchived(ids[0]);
	db << "UPDATE t SET v = 'new' WHERE id = 1", now;
	std::string l("live");
	db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
	db.flush(); // rewrites shard 1, then evicts it: the active shard holds a newer row

	int inMain = 0;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 1);

	std::string v;
	db << ("SELECT v FROM " + db.historyView("t") + " WHERE id = 1"), into(v), now;
	assertEqual (std::string("new"), v);
	db << ("SELECT v FROM " + alias + ".t WHERE id = 1"), into(v), now;
	assertEqual (std::string("new"), v);
	db.detachArchived(ids[0]);
}


void MemoryDBTest::testRewriteWaitsForBusyAttachedShard()
{
	// While a statement reads an attached shard, its attachment cannot be
	// renewed, so a rewrite of that shard waits for a later flush instead of
	// failing this one; until then the shard keeps its rows in memory.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string old("old");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(old), now;
	db.sealActive();
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	std::string alias = db.attachArchived(ids[0]);
	db << "UPDATE t SET v = 'new' WHERE id = 1", now;
	std::string l("live");
	db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << ("SELECT id FROM " + alias + ".t"), into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on the attached shard
		try
		{
			db.flush();
		}
		catch (Poco::Exception& e)
		{
			failmsg("flush must not fail while an attached shard is busy: " + e.displayText());
		}
		assertTrue (db.dirty()); // the shard is still to be written
	}

	db.flush();
	int inMain = 0;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 1);
	std::string v;
	db << ("SELECT v FROM " + db.historyView("t") + " WHERE id = 1"), into(v), now;
	assertEqual (std::string("new"), v);
	db.detachArchived(ids[0]);
}


void MemoryDBTest::testBusyAttachedShardNotWritten()
{
	// While a statement reads an attached shard, a new file for it could not
	// be put in place, so a flush must not write the shard at all. Otherwise
	// every timer tick writes a whole shard file and drops it, for as long as
	// the statement runs.
	constexpr int FLUSHES = 3;
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now; // keeps shard 1 in memory
	std::string old("old");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(old), now;
	db.sealActive();
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	const std::string alias = db.attachArchived(ids[0]);
	db << "UPDATE t SET v = 'new' WHERE id = 1", now; // shard 1 has unsaved changes
	LogCapture capture("Poco.Data.SQLite.MemoryDB");
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << ("SELECT id FROM " + alias + ".t"), into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on the attached shard
		for (int i = 0; i < FLUSHES; ++i) db.flush();
		assertTrue (db.dirty()); // the shard is still to be written
	}
	assertTrue (capture.count("the new file is dropped") == 0);

	db.flush();
	assertTrue (!db.dirty());
	std::string v;
	db << ("SELECT v FROM " + alias + ".t WHERE id = 1"), into(v), now;
	assertEqual (std::string("new"), v);
	db.detachArchived(ids[0]);
}


void MemoryDBTest::testPutOffRewriteIsNoCompletedFlush()
{
	// lastFlushTime() promises that every write before it has been saved. A
	// flush that puts off the rewrite of a shard, because a statement reads the
	// shard, has not saved that shard's changes, so it must not count as one.
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now; // keeps shard 1 in memory
	std::string v("old");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	db.sealActive();
	db.flush();

	const Poco::UInt32 id = db.archivedShardIds().front();
	const std::string alias = db.attachArchived(id);
	db << "UPDATE t SET v = 'new' WHERE id = 1", now; // shard 1 is to be rewritten
	// The clock can be coarser than a flush: take a time strictly after the
	// last flush, or the comparisons below could not tell the flushes apart.
	const Poco::Timestamp last = db.lastFlushTime();
	Poco::Timestamp before;
	while (before <= last) before.update();
	{
		int n = 0;
		Poco::Data::Statement stmt = (db.session() << ("SELECT id FROM " + alias + ".t"), into(n), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on the attached shard
		db.flush(); // puts off the rewrite of shard 1
		assertTrue (db.dirty());
		assertTrue (db.lastFlushTime() < before);
	}

	db.flush();
	assertTrue (!db.dirty());
	assertTrue (db.lastFlushTime() >= before);
	db.detachArchived(id);
}


void MemoryDBTest::testKeptShardStaysAttached()
{
	// deleteShard() that cannot remove a shard's rows from memory keeps the
	// shard as it was. That includes its attachment: holders of the alias must
	// go on reading it, not find no such table.
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now; // keeps shard 1 in memory
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	db.sealActive();
	db.flush();
	const Poco::UInt32 id = db.archivedShardIds().front();
	const std::string alias = db.attachArchived(id);

	db.session().begin();
	db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // a write transaction on main only
	try
	{
		db.deleteShard(id);
		failmsg("deleteShard must keep a shard whose rows cannot leave memory");
	}
	catch (Poco::Data::SQLite::TableLockedException&)
	{
	}
	db.session().rollback();

	int n = 0;
	db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
	assertTrue (n == 3);
	assertTrue (db.archivedShardIds().size() == 1);
	db.detachArchived(id);
}


void MemoryDBTest::testShardRemovalFiresNoTriggers()
{
	// Taking a shard's rows out of memory - on eviction, or when the shard is
	// dropped - does not delete the data, so application DELETE triggers must
	// not fire for it: an AFTER trigger would write rows nothing tracks, and a
	// BEFORE trigger that ignores the DELETE would leave the rows in memory
	// while the shard is read from its file as well. A DELETE the application
	// issues itself still fires them. Each trigger is tried on its own: a
	// BEFORE trigger that ignores a DELETE keeps SQLite from running the AFTER
	// trigger for that row too.
	const std::string audit =
		"CREATE TRIGGER t_audit AFTER DELETE ON t BEGIN INSERT INTO audit(id) VALUES(OLD.id); END";
	const std::string keep =
		"CREATE TRIGGER t_keep BEFORE DELETE ON t WHEN OLD.v = 'hist' BEGIN SELECT RAISE(IGNORE); END";
	std::string h("hist");
	std::string l("live");
	for (const std::string& trigger: {audit, keep})
	{
		for (bool load: {false, true})
		{
			try { Poco::File(_dir).remove(true); } catch (...) {}
			MemoryDB db(_dir, flushedByTest(load));
			db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
			db << "CREATE TABLE audit(id INTEGER)", now;
			db << trigger, now;
			for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
			db.sealActive();
			db.flush(); // without loadArchivedShards, evicts shard 1
			if (load)
			{
				std::vector<Poco::UInt32> ids = db.archivedShardIds();
				assertTrue (ids.size() == 1);
				db.deleteShard(ids[0]);
			}

			int n = -1;
			db << "SELECT count(*) FROM t", into(n), now;
			assertTrue (n == 0);
			db << "SELECT count(*) FROM audit", into(n), now;
			assertTrue (n == 0);
			if (!load)
			{
				db.attachAllArchived();
				db << ("SELECT count(*) FROM " + db.historyView("t")), into(n), now;
				assertTrue (n == 3);
				db.detachAllArchived();
			}

			db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
			db << "DELETE FROM t WHERE v = 'live'", now;
			db << "SELECT count(*) FROM audit", into(n), now;
			assertTrue (n == (trigger == audit ? 1 : 0)); // the application's own DELETE fires it
		}
	}
}


void MemoryDBTest::testDeleteSealedShardLoaded()
{
	MemoryDB::Options o;
	o.loadArchivedShards = true;
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string h("hist");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
	db.sealActive();
	db.flush();
	std::string l("live");
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	assertTrue (Poco::File(sealedFile).exists());

	int beforeAll = 0;
	db << "SELECT count(*) FROM t", into(beforeAll), now;
	assertTrue (beforeAll == 5);

	db.deleteShard(ids[0]);

	// file is gone, catalog updated, rows actually removed from RAM
	assertTrue (!Poco::File(sealedFile).exists());
	assertTrue (db.archivedShardIds().empty());
	assertTrue (db.shardCount() == 1);

	int afterAll = 0;
	db << "SELECT count(*) FROM t", into(afterAll), now;
	assertTrue (afterAll == 2);

	// reopen: only the live rows survive; no stale shard reference
	db.flush();
	MemoryDB db2(_dir, o);
	int reopened = 0;
	db2 << "SELECT count(*) FROM t", into(reopened), now;
	assertTrue (reopened == 2);
}


void MemoryDBTest::testDeleteSealedShardUnloaded()
{
	MemoryDB::Options off;
	off.loadArchivedShards = false;

	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string h("hist");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
		db.sealActive();
		db.flush();
		std::string l("live");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
		db.flush();
	}

	MemoryDB db(_dir, off);
	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	assertTrue (Poco::File(sealedFile).exists());

	// active-only count before delete (sealed rows not in main)
	int before = 0;
	db << "SELECT count(*) FROM t", into(before), now;
	assertTrue (before == 2);

	db.deleteShard(ids[0]);

	assertTrue (!Poco::File(sealedFile).exists());
	assertTrue (db.archivedShardIds().empty());

	int after = 0;
	db << "SELECT count(*) FROM t", into(after), now;
	assertTrue (after == 2);

	// reopen still works (catalog no longer references the removed shard)
	MemoryDB db2(_dir, off);
	int reopened = 0;
	db2 << "SELECT count(*) FROM t", into(reopened), now;
	assertTrue (reopened == 2);
}


void MemoryDBTest::testDeleteShardKeptWhileSessionWrites()
{
	// The shard's rows are removed from memory on a second connection to the
	// shared-cache database. While session() has a write transaction open, that
	// DELETE cannot run; the shard must then be kept whole - rows, catalog entry
	// and file - instead of losing its file and leaving its rows in memory.
	MemoryDB::Options o;
	o.loadArchivedShards = true;
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string h("hist");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
	db.sealActive();
	db.flush();
	std::string l("live");
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(l), now;
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();

	db.session().begin();
	db.session() << "INSERT INTO t(v) VALUES(:v)", use(l), now;
	try
	{
		db.deleteShard(ids[0]);
		failmsg("deleteShard must refuse while session() has a transaction open");
	}
	catch (Poco::Data::SQLite::TableLockedException&)
	{
	}
	int hist = 0;
	db.session() << "SELECT count(*) FROM t WHERE v=:v", use(h), into(hist), now;
	db.session().commit();

	assertTrue (hist == 3);
	assertTrue (Poco::File(sealedFile).exists());
	assertTrue (db.archivedShardIds().size() == 1);

	db.deleteShard(ids[0]);
	assertTrue (!Poco::File(sealedFile).exists());
	assertTrue (db.archivedShardIds().empty());
	db << "SELECT count(*) FROM t WHERE v=:v", use(h), into(hist), now;
	assertTrue (hist == 0);
	int all = 0;
	db << "SELECT count(*) FROM t", into(all), now;
	assertTrue (all == 3);
}


void MemoryDBTest::testDeleteNewestShardKeepsNumberingRow()
{
	// A table without AUTOINCREMENT numbers its next row after the newest row in
	// memory. Deleting the newest sealed shard while the active shard holds no
	// row of the table would leave none above the older, on-disk shard: the next
	// row would be numbered inside that shard. The deleted shard's newest row
	// stays behind, in the active shard, so the numbering continues above it.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("old");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
	}
	{
		MemoryDB db(_dir, off); // shard 1 on disk; its newest row (3) is moved into the active shard
		std::string v("new");
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 4, 5
		db.sealActive();
		db.flush(); // shard 2 (3..5), sealed in this run: its rows are still in memory

		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 2);
		assertTrue (!db.dirty());
		db.deleteShard(ids.back());
		assertTrue (db.dirty()); // the kept row is the active shard's now, to be saved there

		int n = 0;
		Poco::Int64 maxId = 0;
		db << "SELECT count(*), IFNULL(max(id), 0) FROM t", into(n), into(maxId), now;
		assertTrue (n == 1);      // only the newest row of shard 2 stays
		assertTrue (maxId == 5);

		db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // numbered above the kept row, not inside shard 1
		db << "SELECT max(id) FROM t", into(maxId), now;
		assertTrue (maxId == 6);
		db.flush();
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	int oldRows = 0;
	std::string o("old");
	db << "SELECT count(*), count(DISTINCT id) FROM t", into(total), into(distinct), now;
	db << "SELECT count(*) FROM t WHERE v=:v", use(o), into(oldRows), now;
	assertTrue (total == 4);    // shard 1 (1, 2) + active (5, 6)
	assertTrue (distinct == 4);
	assertTrue (oldRows == 2);
}


void MemoryDBTest::testEmptiedShardStaysForNumbering()
{
	// A table without AUTOINCREMENT whose sealed rows were all deleted has no
	// row in memory to carry the numbering. Its shard must not leave memory
	// then: the next row would be numbered inside the shard's range, in a
	// shard that is no longer loaded, and every call after it would fail.
	{
		MemoryDB db(_dir, flushedByTest(false));
		db << "CREATE TABLE q(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("x");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO q(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush(); // shard 1 stays in memory for the numbering
		db << "DELETE FROM q WHERE id > 0", now;
		db.flush(); // rewrites shard 1 empty
		db << "INSERT INTO q(v) VALUES(:v)", use(v), now;
		db.flush();
		db << "INSERT INTO q(v) VALUES(:v)", use(v), now;
		db.flush();
	}

	MemoryDB::Options on;
	on.loadArchivedShards = true;
	MemoryDB db(_dir, on);
	int total = 0;
	int distinct = 0;
	db << "SELECT count(*), count(DISTINCT id) FROM q", into(total), into(distinct), now;
	assertTrue (total == 2);
	assertTrue (distinct == 2);
}


void MemoryDBTest::testDeleteShardKeepsNumberingAtEmptyNewerRange()
{
	// A newer sealed shard that holds no row of a table records an empty range
	// (h, h] for it. Deleting the older shard whose newest row is h must still
	// leave a row at or above h in memory: without one the next row is numbered
	// from 1, below every range the shards save, and is lost at the next flush.
	for (bool load: {false, true})
	{
		try { Poco::File(_dir).remove(true); } catch (...) {}
		{
			MemoryDB db(_dir, flushedByTest(load));
			db << "CREATE TABLE q(id INTEGER PRIMARY KEY, v TEXT)", now;
			std::string v("old");
			for (int i = 0; i < 3; ++i) db << "INSERT INTO q(v) VALUES(:v)", use(v), now; // 1..3
			db.sealActive();
			db.flush();
			db.sealActive(); // shard 2 records q as (3, 3]
			db.flush();
			db.deleteShard(db.archivedShardIds().front());

			std::string n("new");
			db << "INSERT INTO q(v) VALUES(:v)", use(n), now;
			Poco::Int64 maxId = 0;
			db << "SELECT max(id) FROM q", into(maxId), now;
			assertTrue (maxId == 4);
			db.flush();
		}

		MemoryDB::Options on;
		on.loadArchivedShards = true;
		MemoryDB db(_dir, on);
		int total = 0;
		Poco::Int64 id = 0;
		std::string n("new");
		db << "SELECT count(*), IFNULL(max(id), 0) FROM q WHERE v=:v", use(n), into(total), into(id), now;
		assertTrue (total == 1);
		assertTrue (id == 4);
	}
}


void MemoryDBTest::testInsertBelowActiveRangeRejected()
{
	// A rowid at or below the active shard's range that no sealed shard holds,
	// here the range of a deleted shard, belongs to no shard that is ever
	// written. An INSERT there must poison the instance, not be lost silently.
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 1..3
	db.sealActive();
	db.flush();
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 4, 5
	db.sealActive();
	db.flush();
	db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 6, carries the numbering
	db.flush();
	db.deleteShard(db.archivedShardIds().front()); // (0, 3] belongs to no shard now

	std::string intruder("intruder");
	db << "INSERT INTO t(id, v) VALUES(2, :v)", use(intruder), now;
	try
	{
		db.flush();
		failmsg("a row inserted below the active range into no shard must poison the instance");
	}
	catch (Poco::NotImplementedException&)
	{
	}
}


void MemoryDBTest::testBlockedEvictionLeavesOtherTablesAlone()
{
	// A table without AUTOINCREMENT that has no row in the active shard keeps
	// its whole shard in memory. The shard's other tables must then not be
	// touched: deleting their rows and rolling the deletes back costs a shard's
	// worth of work at every flush. A reader on a second connection holds the
	// big table, so a DELETE of it fails, and the failure is logged.
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE a_events(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	db << "CREATE TABLE z_cfg(id INTEGER PRIMARY KEY, v TEXT)", now; // checked after a_events
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO a_events(v) VALUES(:v)", use(v), now;
	db << "INSERT INTO z_cfg(v) VALUES(:v)", use(v), now;
	db.sealActive();
	db.flush(); // z_cfg keeps shard 1 in memory
	db << "INSERT INTO a_events(v) VALUES(:v)", use(v), now; // the next flush tries shard 1 again

	LogCapture capture("Poco.Data.SQLite.MemoryDB");
	{
		// The same shared-cache in-memory database, on a connection of its own.
		const std::string uri = db.session().uri();
		const std::string separator(":///"); // between the connector and the connection string
		const std::string::size_type at = uri.find(separator);
		assertTrue (at != std::string::npos);
		Poco::Data::Session reader(Poco::Data::SQLite::Connector::KEY, uri.substr(at + separator.size()));
		int id = 0;
		Poco::Data::Statement stmt = (reader << "SELECT id FROM a_events", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read lock on a_events
		db.flush();
	}

	assertTrue (capture.count("removing its rows failed") == 0);
	int inMain = 0;
	db << "SELECT count(*) FROM a_events", into(inMain), now;
	assertTrue (inMain == 4); // shard 1 is still in memory
}


void MemoryDBTest::testRewriteKeepsAttachedShardReadable()
{
	// A flush that rewrites an attached sealed shard must leave its alias in
	// place for every statement on session(): one that runs while the shard
	// is detached for the rename finds no such table. The swap happens under
	// the connection mutex, so a reader can never run in between, however the
	// threads are scheduled; a reader stepping the shard at that moment makes
	// the flush leave it for a later one.
	// Enough rows that writing the shard takes long; how long does not matter.
	constexpr int ROWS = 100000;
	constexpr std::size_t ROW_BYTES = 200;
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now; // keeps shard 1 in memory
	std::string v(ROW_BYTES, 'x');
	db.session().begin();
	for (int i = 0; i < ROWS; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	db.session().commit();
	db.sealActive();
	db.flush();

	const Poco::UInt32 id = db.archivedShardIds().front();
	const std::string alias = db.attachArchived(id);
	db << "UPDATE t SET v = 'y' WHERE id = 1", now; // the next flush rewrites shard 1

	std::atomic<bool> done(false);
	std::atomic<int> missing(0);
	std::string failure;
	std::thread reader([&]()
	{
		while (!done.load())
		{
			try
			{
				int n = 0;
				db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
			}
			catch (const Poco::Exception& e)
			{
				if (e.displayText().find("no such table") != std::string::npos) ++missing;
				else if (failure.empty()) failure = e.displayText();
			}
			catch (const std::exception& e)
			{
				// an exception that left the thread would end the whole runner
				if (failure.empty()) failure = e.what();
			}
			catch (...)
			{
				if (failure.empty()) failure = "unknown exception";
			}
		}
	});
	db.flush();
	done.store(true);
	reader.join();
	assertTrue (missing.load() == 0);
	assertTrue (failure.empty());

	// A rewrite left for later because the reader was stepping goes now: with
	// the reader gone, one more flush is enough.
	if (db.dirty()) db.flush();
	assertTrue (!db.dirty());
	std::string y;
	db << ("SELECT v FROM " + alias + ".t WHERE id = 1"), into(y), now;
	assertTrue (y == "y"); // the alias reads the new file
	db.detachArchived(id);
}


void MemoryDBTest::testKeptShardReportedOncePerReason()
{
	// A shard whose rows stay in memory means memory is not bounded, so the
	// operator is told, naming the reason, and the table where there is one.
	// The flushes that keep it for the same reason do not repeat that.
	MemoryDB db(_dir, flushedByTest(false));
	db << "CREATE TABLE a_events(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	db << "CREATE TABLE z_cfg(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string v("x");
	db << "INSERT INTO a_events(v) VALUES(:v)", use(v), now;
	db << "INSERT INTO z_cfg(v) VALUES(:v)", use(v), now;

	const std::string kept("stays in memory");
	LogCapture capture("Poco.Data.SQLite.MemoryDB");
	db.sealActive();
	db.flush(); // z_cfg keeps shard 1 in memory
	assertTrue (capture.count(kept, Poco::Message::PRIO_INFORMATION) == 1);
	assertTrue (capture.count("'z_cfg'", Poco::Message::PRIO_INFORMATION) == 1);
	for (int i = 0; i < 2; ++i)
	{
		db << "INSERT INTO a_events(v) VALUES(:v)", use(v), now;
		db.flush(); // the same reason again
	}
	assertTrue (capture.count(kept, Poco::Message::PRIO_INFORMATION) == 1);

	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM a_events", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main
		db << "INSERT INTO a_events(v) VALUES(:v)", use(v), now;
		db.flush(); // another reason: session() is busy
	}
	assertTrue (capture.count(kept, Poco::Message::PRIO_INFORMATION) == 2);

	db << "INSERT INTO z_cfg(v) VALUES(:v)", use(v), now;
	db.flush(); // shard 1 leaves memory
	assertTrue (capture.count(kept, Poco::Message::PRIO_INFORMATION) == 2);
	int inMain = 0;
	db << "SELECT count(*) FROM z_cfg", into(inMain), now;
	assertTrue (inMain == 1);
}


void MemoryDBTest::testDeferredDropReportedOnce()
{
	// Retention that cannot drop a shard while session() is busy tries again at
	// every timer tick. The operator is told once; the retries are not repeated
	// at information level.
	MemoryDB::Options o = flushedByTest(true);
	o.retentionMaxBytes = 1; // every sealed shard is over budget
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string v("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;

	const std::string retried("retried later");
	LogCapture capture("Poco.Data.SQLite.MemoryDB");
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main
		db.sealActive();
		db.flush(); // retention cannot drop shard 1
		assertTrue (db.enforceRetention() == 0);
		assertTrue (db.enforceRetention() == 0);
	}
	assertTrue (capture.count(retried, Poco::Message::PRIO_INFORMATION) == 1);
	assertTrue (capture.count(retried) == 3); // the two retries at debug level

	assertTrue (db.enforceRetention() == 1); // the session is free again
}


void MemoryDBTest::testDeleteNewestShardKeepsNoRowWhenNotNeeded()
{
	// No row stays behind when the numbering is safe without it: when the
	// newest remaining sealed shard is in memory, or when the table declares
	// AUTOINCREMENT and so remembers its last rowid itself.
	{
		MemoryDB::Options on;
		on.loadArchivedShards = true;
		MemoryDB db(_dir, on);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string v("x");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
		for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();

		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 2);
		db.deleteShard(ids.back());

		int n = 0;
		Poco::Int64 maxId = 0;
		db << "SELECT count(*), max(id) FROM t", into(n), into(maxId), now;
		assertTrue (n == 3);
		assertTrue (maxId == 3);
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db << "SELECT max(id) FROM t", into(maxId), now;
		assertTrue (maxId == 4);
	}

	try { Poco::File(_dir).remove(true); } catch (...) {}
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	{
		MemoryDB db(_dir, off);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
		std::string v("x");
		for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.sealActive();
		db.flush();
	}
	MemoryDB db(_dir, flushedByTest(false));
	std::string v("x");
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now; // 4, 5
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main
		db.sealActive();
		db.flush(); // writes shard 2; its rows cannot leave memory now
	}

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 2);
	db.deleteShard(ids.back()); // removes shard 2's rows from memory itself
	assertTrue (!db.dirty());

	int n = -1;
	db << "SELECT count(*) FROM t", into(n), now;
	assertTrue (n == 0);
	db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	Poco::Int64 maxId = 0;
	db << "SELECT max(id) FROM t", into(maxId), now;
	assertTrue (maxId == 6); // the AUTOINCREMENT sequence carries on
}


void MemoryDBTest::testDeleteActiveShardRefused()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(x INTEGER)", now;
	int x = 1;
	db << "INSERT INTO t VALUES(:x)", use(x), now;
	db.flush();

	// the only shard is the active one
	assertTrue (db.shardCount() == 1);
	assertTrue (db.archivedShardIds().empty());

	try
	{
		db.deleteShard(1);
		failmsg("deleting the active shard must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}

	// db is still usable
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 1);
}


void MemoryDBTest::testDeleteNonexistentShardRefused()
{
	// deleteShard is idempotent on a vanished id - it returns silently so a
	// retention loop iterating a stale shards() snapshot stays safe even if
	// another thread already dropped the same shard. The contract is no
	// longer "throws NotFoundException"; verify the no-throw behaviour and
	// that the db remains usable.
	MemoryDB db(_dir);
	db << "CREATE TABLE t(x INTEGER)", now;
	db.flush();

	db.deleteShard(999); // must not throw

	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 0);
}


void MemoryDBTest::testShardDescriptors()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(x INTEGER)", now;

	int x = 1;
	db << "INSERT INTO t VALUES(:x)", use(x), now;
	db.sealActive();
	db.flush();

	Poco::Thread::sleep(20); // separate sealedAt timestamps clearly

	db << "INSERT INTO t VALUES(:x)", use(x), now;
	db.sealActive();
	db.flush();

	db << "INSERT INTO t VALUES(:x)", use(x), now;
	db.flush();

	std::vector<MemoryDB::ShardDescriptor> ds = db.shards();
	assertTrue (ds.size() == 3);

	// shards are returned in id order; first two sealed, third active
	assertTrue (ds[0].id == 1 && ds[0].sealed);
	assertTrue (ds[1].id == 2 && ds[1].sealed);
	assertTrue (ds[2].id == 3 && !ds[2].sealed);

	// sealedAt is set for sealed shards and ordered; zero for the active one
	assertTrue (ds[0].sealedAt.epochMicroseconds() > 0);
	assertTrue (ds[1].sealedAt > ds[0].sealedAt);
	assertTrue (ds[2].sealedAt.epochMicroseconds() == 0);

	// every shard has been written, so files and sizes are populated
	for (const auto& d: ds)
	{
		assertTrue (!d.filename.empty());
		assertTrue (d.bytes > 0);
		assertTrue (d.createdAt.epochMicroseconds() > 0);
	}

	// the retention-policy idiom: drop shards sealed before a cutoff
	Poco::Timestamp cutoff = ds[1].sealedAt; // strict-less keeps ds[1]; drops ds[0]
	for (const auto& d: ds)
	{
		if (d.sealed && d.sealedAt < cutoff) db.deleteShard(d.id);
	}
	assertTrue (db.shardCount() == 2);
	std::vector<Poco::UInt32> remaining = db.archivedShardIds();
	assertTrue (remaining.size() == 1 && remaining[0] == 2);
}


namespace
{
	void sealAndInsert(MemoryDB& db, int rows)
	{
		std::string v("x");
		db.sealActive();
		db.flush();
		for (int i = 0; i < rows; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.flush();
	}

	// Poll `pred` until it returns true or `timeout` elapses. Returns whether
	// `pred` was observed true. Use when a test needs to wait for a wall-clock
	// or state condition without hard-coding a "should be enough" sleep.
	template <typename Pred>
	bool waitUntil(Pred pred, Poco::Timespan timeout,
		Poco::Timespan pollInterval = Poco::Timespan(0, 5 * 1000))
	{
		Poco::Timestamp deadline;
		deadline += timeout.totalMicroseconds();
		while (!pred())
		{
			if (Poco::Timestamp() >= deadline) return pred();
			Poco::Thread::sleep(static_cast<long>(pollInterval.totalMilliseconds()));
		}
		return true;
	}
}


void MemoryDBTest::testFlushNotSkippedByRetry()
{
	// While session() is busy the timer retries a deferred drop at every tick.
	// A flush() that comes in during a retry must wait for it and flush, not
	// return at once as if another flush were saving its writes.
	MemoryDB::Options o;
	o.loadArchivedShards = false;
	o.retentionMaxBytes = 1; // every sealed shard is over budget
	o.checkIntervalMs = 1;   // the timer retries all the time
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	std::string v("x");
	// more than one row, so that the statement below stops before the end
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	LogCapture capture("Poco.Data.SQLite.MemoryDB");

	int id = 0;
	Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
	stmt.execute(); // partially stepped: holds a read transaction on main
	db.sealActive();
	// The timer may run the seal itself; either way shard 1 gets sealed, and
	// retention cannot drop it, so the timer goes on retrying.
	assertTrue (waitUntil([&]()
	{
		db.flush();
		return db.archivedShardIds().size() == 1 && capture.count("retried later") >= 2;
	}, Poco::Timespan(10, 0)));

	// A retry starts by trying to evict shard 1, which logs that it stays, and
	// then spends a while on the drop. Once a new such line appears after this
	// thread's own flush, a retry is under way, and the flush below runs into
	// it. One that returned without flushing would leave its row unsaved.
	constexpr int ROUNDS = 3;
	const std::string stays("stays in memory");
	for (int i = 0; i < ROUNDS; ++i)
	{
		const std::size_t seen = capture.count(stays);
		assertTrue (waitUntil([&]() { return capture.count(stays) > seen; }, Poco::Timespan(10, 0)));
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
		db.flush();
		assertTrue (!db.dirty());
	}
}


void MemoryDBTest::testRetentionByAge()
{
	MemoryDB::Options o;
	// Generous headroom so the two seal+flush calls below cannot age shard 1
	// out on slow CI before the shardCount check. The post-setup wait below
	// only blocks until the cutoff is actually crossed, so a large value here
	// does not slow the test in the common case.
	o.retentionMaxAge = Poco::Timespan(2, 0);

	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;

	sealAndInsert(db, 2); // shard 1 sealed (~now); active=2
	sealAndInsert(db, 2); // shard 2 sealed (~now); active=3
	assertTrue (db.shardCount() == 3);

	// Wait until both sealed shards have aged out, with a generous timeout.
	const Poco::Timestamp::TimeDiff maxAgeUs = o.retentionMaxAge.totalMicroseconds();
	bool aged = waitUntil([&]() {
		std::vector<MemoryDB::ShardDescriptor> ds = db.shards();
		Poco::Timestamp cutoff;
		cutoff -= maxAgeUs;
		int agedSealed = 0;
		for (const auto& d: ds)
			if (d.sealed && d.sealedAt < cutoff) ++agedSealed;
		return agedSealed >= 2;
	}, Poco::Timespan(10, 0));
	assertTrue (aged);

	sealAndInsert(db, 1); // flush -> enforceRetention drops shards 1 and 2
	std::vector<Poco::UInt32> arc = db.archivedShardIds();
	assertTrue (arc.size() == 1); // only shard 3 (just sealed) remains
	assertTrue (arc[0] == 3);
	assertTrue (!Poco::File(Poco::Path(_dir, "shard-000001.db").toString()).exists());
	assertTrue (!Poco::File(Poco::Path(_dir, "shard-000002.db").toString()).exists());
}


void MemoryDBTest::testRetentionByTotalBytes()
{
	MemoryDB::Options o;
	o.retentionMaxBytes = 32 * 1024; // small enough that each shard exceeds it on its own

	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;

	// each shard payload is well over 32KiB (many rows of a 200-byte string)
	std::string blob(200, 'A');
	auto fillAndSeal = [&]()
	{
		for (int i = 0; i < 500; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(blob), now;
		db.sealActive();
		db.flush();
	};

	fillAndSeal(); fillAndSeal(); fillAndSeal();

	// trigger one more flush so enforceRetention runs after the seals
	std::string x("x");
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	db.flush();

	Poco::UInt64 total = 0;
	for (const auto& d: db.shards()) total += d.bytes;
	// Either we're under the cap, or only the active shard remains (cap unachievable)
	assertTrue (total <= o.retentionMaxBytes || db.archivedShardIds().empty());
}


void MemoryDBTest::testDropOlderThan()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;

	sealAndInsert(db, 1);
	Poco::Thread::sleep(20);
	sealAndInsert(db, 1);
	Poco::Thread::sleep(20);
	sealAndInsert(db, 1);

	std::vector<MemoryDB::ShardDescriptor> ds = db.shards();
	assertTrue (ds.size() == 4); // 3 sealed + active

	std::size_t dropped = db.dropOlderThan(ds[1].sealedAt); // strictly before -> drops ds[0]
	assertTrue (dropped == 1);
	assertTrue (db.shardCount() == 3);
	assertTrue (!Poco::File(Poco::Path(_dir, ds[0].filename).toString()).exists());
}


void MemoryDBTest::testDropToFit()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string blob(200, 'B');
	for (int i = 0; i < 200; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(blob), now;
	sealAndInsert(db, 1); // shard 1 with a chunky payload + small active 2

	std::vector<MemoryDB::ShardDescriptor> before = db.shards();
	Poco::UInt64 active2Bytes = before.back().bytes;
	Poco::UInt64 cap = active2Bytes; // keep only what the active shard already needs

	std::size_t dropped = db.dropToFit(cap);
	assertTrue (dropped >= 1);
	Poco::UInt64 total = 0;
	for (const auto& d: db.shards()) total += d.bytes;
	assertTrue (total <= cap || db.archivedShardIds().empty());
}


void MemoryDBTest::testRetentionDisabledIsNoop()
{
	MemoryDB db(_dir); // default options: no retention
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	for (int i = 0; i < 3; ++i) sealAndInsert(db, 1);

	std::size_t before = db.shardCount();
	std::size_t dropped = db.enforceRetention();
	assertTrue (dropped == 0);
	assertTrue (db.shardCount() == before);
}


void MemoryDBTest::testRetentionKeepsShardWhileSessionReads()
{
	// A statement stepping over main holds a read transaction on session(),
	// which blocks the DELETE that removes a dropped shard's rows from memory.
	// The retention run at the end of a flush must keep that shard and drop it
	// on a later run, instead of removing its file and leaving its rows behind.
	MemoryDB::Options o;
	o.loadArchivedShards = true;
	o.retentionMaxBytes = 1; // every sealed shard is over budget
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string h("hist");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(h), now;

	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main

		db.sealActive();
		db.flush(); // writes shard 1, then retention cannot remove its rows

		assertTrue (Poco::File(sealedFile).exists());
		assertTrue (db.archivedShardIds().size() == 1);
	} // statement finalized; the read transaction is released

	int hist = 0;
	db << "SELECT count(*) FROM t WHERE v=:v", use(h), into(hist), now;
	assertTrue (hist == 3);

	assertTrue (db.enforceRetention() == 1);
	assertTrue (!Poco::File(sealedFile).exists());
	assertTrue (db.archivedShardIds().empty());
	db << "SELECT count(*) FROM t WHERE v=:v", use(h), into(hist), now;
	assertTrue (hist == 0);
}


void MemoryDBTest::testBusyEvictionRetriedWithoutWrite()
{
	// An eviction deferred because session() was busy is tried again by the
	// timer once it is free, though nothing has been written since and so no
	// flush would come.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	off.idleInterval = Poco::Timespan(3600, 0); // no flush of its own during the test
	off.maxFlushInterval = Poco::Timespan(0);
	off.checkIntervalMs = 10;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on main
		db.sealActive();
		// Writes the shard; its rows cannot leave memory now. The timer may be
		// flushing already, and flush() then returns at once.
		assertTrue (waitUntil([&]() { db.flush(); return !db.dirty(); }, Poco::Timespan(10, 0)));
	} // the reader is done; nothing else is written

	assertTrue (waitUntil([&]() {
		int inMain = -1;
		db << "SELECT count(*) FROM t", into(inMain), now;
		return inMain == 0;
	}, Poco::Timespan(10, 0)));
}


void MemoryDBTest::testRetentionSkipsBusyAttachedShard()
{
	// Dropping an attached shard detaches it first. While a statement reads
	// it, SQLite refuses the DETACH; retention must skip that shard, keep it
	// whole and go on with the others, not stop at it.
	MemoryDB::Options off;
	off.loadArchivedShards = false;
	MemoryDB db(_dir, off);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	db.sealActive();
	db.flush(); // shard 1
	for (int i = 0; i < 2; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	db.sealActive();
	db.flush(); // shard 2

	std::string file1 = Poco::Path(_dir, "shard-000001.db").toString();
	std::string file2 = Poco::Path(_dir, "shard-000002.db").toString();
	std::string alias = db.attachArchived(1);
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << ("SELECT id FROM " + alias + ".t"), into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read transaction on the attached shard

		std::size_t dropped = 0;
		try
		{
			dropped = db.dropToFit(1);
		}
		catch (Poco::Exception& e)
		{
			failmsg("retention must skip a busy attached shard: " + e.displayText());
		}
		assertTrue (dropped == 1);
		assertTrue (Poco::File(file1).exists());
		assertTrue (!Poco::File(file2).exists());
		std::vector<Poco::UInt32> ids = db.archivedShardIds();
		assertTrue (ids.size() == 1 && ids[0] == 1);
	} // the reader is done

	assertTrue (db.dropToFit(1) == 1);
	assertTrue (!Poco::File(file1).exists());
	assertTrue (db.archivedShardIds().empty());
}


void MemoryDBTest::testBusyRetentionRetriedWithoutWrite()
{
	// A shard retention could not drop because session() was busy is dropped
	// by the timer once it is free, though nothing has been written since.
	MemoryDB::Options o;
	o.loadArchivedShards = true;
	o.retentionMaxBytes = 1; // every sealed shard is over budget
	o.idleInterval = Poco::Timespan(3600, 0);
	o.maxFlushInterval = Poco::Timespan(0);
	o.checkIntervalMs = 10;
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY AUTOINCREMENT, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 3; ++i) db << "INSERT INTO t(v) VALUES(:v)", use(x), now;

	std::string sealedFile = Poco::Path(_dir, "shard-000001.db").toString();
	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() << "SELECT id FROM t", into(id), limit(1));
		stmt.execute();
		db.sealActive();
		// Writes shard 1; retention cannot drop it now. The timer may be
		// flushing already, and flush() then returns at once.
		assertTrue (waitUntil([&]() { db.flush(); return !db.dirty(); }, Poco::Timespan(10, 0)));
		assertTrue (Poco::File(sealedFile).exists());
	}

	assertTrue (waitUntil([&]() { return !Poco::File(sealedFile).exists(); }, Poco::Timespan(10, 0)));
	int inMain = -1;
	db << "SELECT count(*) FROM t", into(inMain), now;
	assertTrue (inMain == 0);
	assertTrue (db.archivedShardIds().empty());
}


void MemoryDBTest::testHistoryViewTimeRange()
{
	// Populate in one session, then close so that on reopen with
	// loadArchivedShards=false main holds only the active shard's rows.
	{
		MemoryDB dbw(_dir);

		// Widen each shard's [createdAt, sealedAt] window beyond the host
		// clock's tick granularity (Windows ~15 ms) BEFORE sealing. maybeSeal
		// sets the freezing shard's sealedAt and the new shard's createdAt
		// in adjacent statements (microseconds apart), so on a coarse clock
		// shard(N+1).createdAt collapses onto shard(N).sealedAt and a bound
		// between them is not expressible. With a wide window we place the
		// test bound INSIDE shard 1 instead of between shards. The wait is
		// bounded so the test cannot hang.
		auto widenActiveWindow = [&](Poco::Timespan minSpan) {
			Poco::Timestamp activeCreated = dbw.shards().back().createdAt;
			waitUntil([&]() {
				return (Poco::Timestamp() - activeCreated) >=
					minSpan.totalMicroseconds();
			}, Poco::Timespan(5, 0));
		};

		dbw << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string a("old");
		for (int i = 0; i < 3; ++i) dbw << "INSERT INTO t(v) VALUES(:v)", use(a), now;
		widenActiveWindow(Poco::Timespan(0, 100 * 1000));
		dbw.sealActive();
		dbw.flush();
		std::string b("mid");
		for (int i = 0; i < 2; ++i) dbw << "INSERT INTO t(v) VALUES(:v)", use(b), now;
		widenActiveWindow(Poco::Timespan(0, 100 * 1000));
		dbw.sealActive();
		dbw.flush();
		std::string c("live");
		dbw << "INSERT INTO t(v) VALUES(:v)", use(c), now;
		dbw.flush();
	}

	MemoryDB db(_dir); // loadArchivedShards=false
	std::vector<MemoryDB::ShardDescriptor> ds = db.shards();
	assertTrue (ds.size() == 3);
	Poco::Timestamp shard1Sealed = ds[0].sealedAt;
	Poco::Timestamp shard2Sealed = ds[1].sealedAt;

	// sanity: live view only shows the active shard's rows
	int live = 0;
	db << "SELECT count(*) FROM t", into(live), now;
	assertTrue (live == 1);

	// Range that covers only shard 1 -> view = main + arc_1 = 1 live + 3 old = 4.
	// `to` is one microsecond before shard1Sealed: still inside shard 1's
	// (widened) window so shard 1 matches, but strictly before shard 2's
	// createdAt (always >= shard1Sealed) so shard 2 is excluded. Bounding
	// against shard2.createdAt directly is unsafe on coarse-clock platforms
	// where it can collapse onto shard1.sealedAt.
	std::string view = db.historyView("t", Poco::Timestamp(0),
		shard1Sealed - Poco::Timespan(0, 1));
	int n = 0;
	db << ("SELECT count(*) FROM " + view), into(n), now;
	assertTrue (n == 4);

	std::string oldV("old");
	int oldCount = 0;
	db << ("SELECT count(*) FROM " + view + " WHERE v=:v"), use(oldV), into(oldCount), now;
	assertTrue (oldCount == 3);

	// range that covers both sealed shards -> view = main + arc_1 + arc_2 = 1 + 3 + 2 = 6
	view = db.historyView("t", shard1Sealed - 1, shard2Sealed + 1);
	db << ("SELECT count(*) FROM " + view), into(n), now;
	assertTrue (n == 6);

	// range that covers nothing in the past -> view = main only = 1
	view = db.historyView("t", shard2Sealed + Poco::Timespan(1000, 0),
		shard2Sealed + Poco::Timespan(2000, 0));
	db << ("SELECT count(*) FROM " + view), into(n), now;
	assertTrue (n == 1);
}


void MemoryDBTest::testHistoryViewTimeRangeOverflow()
{
	MemoryDB db(_dir);

	// Raise SQLITE_LIMIT_ATTACHED above the shard count we're about to create
	// so the always-on auto-drop in enforceRetention doesn't fire while we
	// build up history. The compile-time SQLITE_MAX_ATTACHED (default 10)
	// caps the runtime limit, so this requests 20 but actually gets 10 -
	// still enough for the 12 seals below to coexist briefly before the
	// post-stop lowering of the limit makes the overflow check trip.
	Poco::Data::SQLite::Utility::setAttachedLimit(db.session(), 20);

	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	for (int i = 0; i < 12; ++i)
	{
		db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.sealActive();
		db.flush();
	}

	// Lower the limit below the shard count; historyView's range-coverage
	// check at MemoryDB.cpp now trips because matching > sqlite3_limit - 1.
	// (We don't flush after this, so the auto-drop in enforceRetention does
	// not run between the limit drop and the assertion.)
	Poco::Data::SQLite::Utility::setAttachedLimit(db.session(), 4);

	try
	{
		db.historyView("t", Poco::Timestamp(0), Poco::Timestamp(Poco::Timestamp::TimeVal(1) << 60));
		failmsg("requesting a range that exceeds SQLITE_LIMIT_ATTACHED must throw");
	}
	catch (Poco::RangeException&)
	{
	}
}


void MemoryDBTest::testDetachAllArchived()
{
	MemoryDB db(_dir);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	db.sealActive();
	db.flush();
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	db.sealActive();
	db.flush();

	db.attachAllArchived();
	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 2);

	// querying through the attached schemas works
	int n = 0;
	db << ("SELECT count(*) FROM arc_" + Poco::NumberFormatter::format(ids[0]) + ".t"),
		into(n), now;
	assertTrue (n == 1);

	db.detachAllArchived();

	// now the alias no longer exists
	try
	{
		db << ("SELECT count(*) FROM arc_" + Poco::NumberFormatter::format(ids[0]) + ".t"),
			into(n), now;
		failmsg("after detachAllArchived the alias should be gone");
	}
	catch (Poco::Exception&)
	{
	}
}


void MemoryDBTest::testShardCeilingAutoDrop()
{
	// Always-on backstop in enforceRetention: when total shard count exceeds
	// sqlite3_limit(SQLITE_LIMIT_ATTACHED) on session(), the oldest sealed
	// shards are auto-dropped at flush time so attachAllArchived /
	// historyView keep working. We lower the limit to 3 so we don't have to
	// create 11 shards just to trip the default.
	MemoryDB::Options o;
	o.shardMaxBytes = 1; // seal whenever the active shard has any content
	MemoryDB db(_dir, o);
	Poco::Data::SQLite::Utility::setAttachedLimit(db.session(), 3);

	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	std::string x("x");
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;

	// Six seals; without the backstop we'd accumulate 7 shards. With it,
	// total stays at the cap.
	for (int i = 0; i < 6; ++i) sealAndInsert(db, 1);

	assertTrue (db.shardCount() <= 3);
	std::vector<Poco::UInt32> arc = db.archivedShardIds();
	for (auto id: arc) assertTrue (id != 1); // shard 1 (oldest) was dropped

	// The active shard still accepts writes after the backstop has fired.
	db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt >= 1);
}


void MemoryDBTest::testDetachDeferredUnderReadTxn()
{
	// A busy statement holds a read transaction on the attached shard, so
	// SQLite refuses the DETACH; detachArchived() must defer (alias stays
	// attached) instead of throwing, and a later detach completes it.
	MemoryDB db(_dir);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	for (int i = 0; i < 5; ++i)
	{
		std::string v("v" + Poco::NumberFormatter::format(i));
		db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
	}
	db.sealActive();
	db.flush();

	std::vector<Poco::UInt32> ids = db.archivedShardIds();
	assertTrue (ids.size() == 1);
	const std::string alias = db.attachArchived(ids[0]);

	{
		int id = 0;
		Poco::Data::Statement stmt = (db.session() <<
			("SELECT id FROM " + alias + ".t"), into(id), limit(1));
		stmt.execute(); // partially stepped: holds a read txn on the shard

		db.detachArchived(ids[0]); // deferred, must not throw

		int n = 0;
		db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
		assertTrue (n == 5); // physically still attached
	} // statement finalized; the read txn is released

	db.detachArchived(ids[0]); // completes the deferred DETACH
	try
	{
		int n = 0;
		db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
		fail ("alias must be detached");
	}
	catch (Poco::Exception&) { }

	// the shard can be attached and detached cleanly again
	assertTrue (db.attachArchived(ids[0]) == alias);
	int n = 0;
	db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
	assertTrue (n == 5);
	db.detachArchived(ids[0]);

	// an out-of-band DETACH through session() must not strand the
	// bookkeeping: detachArchived resyncs and a fresh attach works
	assertTrue (db.attachArchived(ids[0]) == alias);
	db.session() << ("DETACH DATABASE " + alias), now;
	db.detachArchived(ids[0]);
	assertTrue (db.attachArchived(ids[0]) == alias);
	n = 0;
	db << ("SELECT count(*) FROM " + alias + ".t"), into(n), now;
	assertTrue (n == 5);
	db.detachArchived(ids[0]);
}


void MemoryDBTest::testConcurrentAccess()
{
	// 5-second stress test of MemoryDB's thread-safe surfaces.
	//
	//   1. No deadlock - the test must complete in bounded time.
	//   2. No data loss - the row count after a clean shutdown and reopen
	//      must equal the number of successful INSERTs.
	//   3. No TSan-flagged data races - validates the locking around
	//      _stateMutex / _flushMutex / _attachMutex and the SQLite
	//      connection-level coordination that attachArchived/detachArchived/
	//      historyView do internally via sqlite3_db_mutex.
	//
	// Configuration: tight shardMaxBytes and short idle/maxFlush intervals so
	// sealing fires repeatedly during the run and HIST workers always find
	// sealed shards to attach.

	MemoryDB::Options o;
	// shardMaxBytes is the only natural seal trigger here (ADMIN does not
	// call sealActive() - see the comment in the ADMIN role below). Pick a
	// size that produces a handful of seals during the 5-second run (so
	// HIST has sealed shards to attach and shardsCreated > 1 holds) while
	// staying comfortably under SQLITE_LIMIT_ATTACHED (default 10), so the
	// auto-drop in enforceRetention does not fire and create cross-thread
	// detach races with HIST workers. 4 MiB sustains fast Windows/MSVC and
	// linux-gcc-deprecated CI runs (which can produce >10 seals/5s at the
	// old 256 KiB) without losing the 3 pre-seeded shards either - those
	// hold ~80 bytes total each, so they alone never trip the cap.
	o.shardMaxBytes    = 4 * 1024 * 1024;
	o.idleInterval     = Poco::Timespan(0, 50 * 1000);   // 50 ms
	o.maxFlushInterval = Poco::Timespan(0, 200 * 1000);  // 200 ms
	o.checkIntervalMs  = 25;

	// `writes` outlives the inner db scope so the post-reopen verification
	// can still read it after the live MemoryDB has been destroyed.
	std::atomic<long> writes{0};

	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE events("
			"id INTEGER PRIMARY KEY, ts INTEGER, src TEXT, val REAL)", now;

		// Seed three sealed shards so HIST has targets to attach independently
		// of how quickly WRITER fills shardMaxBytes during the run. Under TSan
		// instrumentation, the run is 5-15x slower and may not naturally seal
		// from shardMaxBytes alone within the 5-second window.
		for (int i = 0; i < 3; ++i)
		{
			Poco::Int64 ts = Poco::Timestamp().epochMicroseconds();
			std::string src = "seed";
			double val = 0.0;
			db << "INSERT INTO events(ts, src, val) VALUES(:t, :s, :v)",
				use(ts), use(src), use(val), now;
			writes.fetch_add(1, std::memory_order_relaxed);
			db.sealActive();
			db.flush();
		}

		const unsigned hw = std::thread::hardware_concurrency();
		const int workers = static_cast<int>(std::max(2u, hw / 2));

		std::atomic<bool> stop{false};
		std::atomic<int>  errors{0};
		std::mutex logMutex; // workers log concurrently; cerr itself is not synchronized
		std::vector<std::atomic<long>> iters(workers);
		for (auto& a: iters) a.store(0);

		// Role assignment: worker 0 is the sole WRITER (POCO Session isn't
		// designed for concurrent writers on one handle; one writer + N
		// readers/historians is the realistic shape). Remaining workers split
		// READ / HIST / ADMIN.
		auto roleName = [](int idx) -> const char* {
			if (idx == 0) return "WRITE";
			switch ((idx - 1) % 3) { case 0: return "READ "; case 1: return "HIST ";
									default: return "ADMIN"; }
		};
		auto roleOf = [](int idx) -> int {
			if (idx == 0) return 0; // WRITER
			return 1 + ((idx - 1) % 3); // 1=READ, 2=HIST, 3=ADMIN
		};

		auto worker = [&](int idx)
		{
			std::mt19937 rng(static_cast<unsigned>(idx + 1));
			while (!stop.load(std::memory_order_relaxed))
			{
				try
				{
					const int role = roleOf(idx);
					if (role == 0)
					{
						Poco::Int64 ts = Poco::Timestamp().epochMicroseconds();
						std::string src = "w" + Poco::NumberFormatter::format(idx);
						double val = static_cast<double>(rng());
						db << "INSERT INTO events(ts, src, val) VALUES(:t, :s, :v)",
							use(ts), use(src), use(val), now;
						writes.fetch_add(1, std::memory_order_relaxed);
					}
					else if (role == 1)
					{
						int n = 0;
						db << "SELECT count(*) FROM events", into(n), now;
						std::vector<Poco::Int64> ids;
						Poco::Int64 since = 0;
						db << "SELECT id FROM events WHERE id > :since ORDER BY id LIMIT 50",
							use(since), into(ids), now;
					}
					else if (role == 2)
					{
						// HIST: attach a random sealed shard, query it, detach. The
						// attach/detach calls inside MemoryDB hold sqlite3_db_mutex
						// for the duration of their ATTACH/DETACH statement, so user
						// steps from this thread or others can't race with the
						// schema change.
						std::vector<Poco::UInt32> sealedIds = db.archivedShardIds();
						if (!sealedIds.empty())
						{
							Poco::UInt32 sid = sealedIds[rng() % sealedIds.size()];
							std::string alias;
							bool attached = false;
							try
							{
								alias = db.attachArchived(sid);
								attached = true;
								int n = 0;
								db << ("SELECT count(*) FROM " + alias + ".events"),
									into(n), now;
							}
							catch (Poco::NotFoundException&) {} // raced with retention
							catch (...)
							{
								if (attached)
									try { db.detachArchived(sid); } catch (...) {}
								throw;
							}
							if (attached) db.detachArchived(sid);
						}
					}
					else
					{
						// ADMIN: management-side reads and occasional explicit flush.
						//
						// sealActive() is NOT in the mix here. With a 1-in-5 chance and
						// many ADMIN iterations per second, it forced hundreds of seals
						// in the 5-second window, blowing past SQLITE_LIMIT_ATTACHED
						// (default 10). The auto-drop response (one deleteShard per
						// excess, each with its own catalog write) then bogged down
						// every subsequent flush; the drain loop after stop took
						// minutes. Seal logic is covered by single-threaded tests
						// (testShardingBySize, testActiveOnlyRewrite,
						// testShardCeilingAutoDrop). This stress focuses on the
						// _stateMutex / _flushMutex / _attachMutex surfaces under
						// concurrent access; it doesn't also need to exercise the
						// seal/auto-drop interaction.
						const int sub = static_cast<int>(rng() % 4);
						switch (sub)
						{
						case 0: db.flush(); break;
						case 1: (void) db.shards(); break;
						case 2: (void) db.dirty(); break;
						case 3: (void) db.shardCount(); break;
						}
					}
					iters[idx].fetch_add(1, std::memory_order_relaxed);
				}
				catch (Poco::Exception& exc)
				{
					// HIST workers query sealed shards via attachArchived/SELECT.
					// The always-on SQLITE_LIMIT_ATTACHED backstop in
					// enforceRetention auto-drops the oldest sealed shards
					// every flush; this can yank an arc_<id> out from under
					// a HIST worker mid-SELECT. The principle here is "the
					// data is going away anyway, so a failing SELECT on a
					// shard being detached/deleted is fine to ignore" - we
					// recognise that pattern as expected and don't count it.
					// All other exceptions are real and increment errors.
					const std::string msg = exc.displayText();
					const bool transient =
						msg.find("no such table: arc_") != std::string::npos ||
						msg.find("unable to open database") != std::string::npos ||
						// SQLite returns "not an error" / "another row available"
						// as a stale-errmsg artifact when a step encounters a
						// transient state (eg schema changed under us by the
						// concurrent detach). Same root cause as the no-such-
						// table case.
						msg.find("not an error") != std::string::npos ||
						msg.find("another row available") != std::string::npos;
					if (!transient)
					{
						std::lock_guard<std::mutex> lg(logMutex);
						std::cerr << "[concur] worker " << idx << " " << roleName(idx)
							<< " Poco::Exception: " << msg << '\n';
						errors.fetch_add(1, std::memory_order_relaxed);
					}
				}
				catch (std::exception& exc)
				{
					std::lock_guard<std::mutex> lg(logMutex);
					std::cerr << "[concur] worker " << idx << " " << roleName(idx)
						<< " std::exception: " << exc.what() << '\n';
					errors.fetch_add(1, std::memory_order_relaxed);
				}
				std::this_thread::yield();
			}
		};

		std::vector<std::thread> threads;
		threads.reserve(workers);
		for (int i = 0; i < workers; ++i)
			threads.emplace_back(worker, i);

		// Run for ~5 wall-seconds. Long enough that races have many windows to
		// surface across the workers' inner loops, short enough to not bloat
		// the suite.
		std::this_thread::sleep_for(std::chrono::seconds(5));

		stop.store(true, std::memory_order_relaxed);
		for (int i = 0; i < workers; ++i)
			threads[i].join();

		assertTrue (errors.load() == 0);

		for (int i = 0; db.dirty() && i < 200; ++i)
		{
			db.flush();
			std::this_thread::sleep_for(std::chrono::milliseconds(25));
		}
		assertTrue (!db.dirty());

		const long wrote = writes.load();
		{
			const std::size_t shardsCreated = db.shards().size();
			assertTrue (shardsCreated > 1); // sharding actually happened during the run

			// Sanity on the live db: with loadArchivedShards=false a sealed
			// shard's rows leave the in-memory connection once its file is
			// written, so main alone holds the active shard and whatever has
			// not been evicted yet. main plus every sealed shard, each counted
			// once by the history view, must equal `wrote`. If it doesn't, the
			// trace or update hook lost track of a write under contention.
			db.attachAllArchived();
			int liveCount = 0;
			db << ("SELECT count(*) FROM " + db.historyView("events")), into(liveCount), now;
			db.detachAllArchived();
			assertTrue (liveCount == wrote);
		}

	}  // db destroyed here; destructor performs final flush

	// Reopen on the same directory. With loadArchivedShards=false the
	// reopened in-memory db holds only the active shard's rows; sealed
	// shards stay on disk and must be attached to be counted. Summing main
	// + every attached sealed shard gives the persisted total and must
	// equal `wrote`; if not, the flush plan dropped rows under
	// concurrency. This is the real persistence-under-load check.
	{
		MemoryDB db2(_dir);
		long persisted = 0;
		int liveAfter = 0;
		db2 << "SELECT count(*) FROM events", into(liveAfter), now;
		persisted = liveAfter;
		for (auto id: db2.archivedShardIds())
		{
			std::string alias = db2.attachArchived(id);
			int n = 0;
			db2 << ("SELECT count(*) FROM " + alias + ".events"), into(n), now;
			persisted += n;
			db2.detachArchived(id);
		}
		assertTrue (persisted == writes.load());
	}
}


void MemoryDBTest::testCommentPrefixedWithoutRowidRejected()
{
	// Two paths. (a) The operator<< prophylactic check mentionsWithoutRowid()
	// requires CREATE as the first non-whitespace token and therefore does NOT
	// see through leading line comments - the CREATE statement is allowed to
	// reach the in-memory SQLite. (b) The session() bypass skips even that
	// check. In both cases the reactive trace-hook backstop must catch the
	// WITHOUT ROWID and poison the instance so subsequent operations throw.
	// This is what the leading-comment-skip rewrite in onStatement was added
	// to guarantee; previously the single-char "if (sql[0] == '-')" treated
	// any --prefixed user SQL as a SQLite trigger marker and skipped it.

	// (a) operator<< path with leading comment
	{
		MemoryDB db(_dir);
		db << "-- a leading comment\nCREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT) WITHOUT ROWID", now;
		try
		{
			std::string h("hi");
			db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
			failmsg("trace-hook backstop must reject comment-prefixed WITHOUT ROWID on operator<< path");
		}
		catch (Poco::NotImplementedException&)
		{
		}
	}

	// (b) session() bypass with leading comment
	{
		MemoryDB db(_dir);
		db.session() << "-- a leading comment\nCREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT) WITHOUT ROWID", now;
		try
		{
			std::string h("hi");
			db << "INSERT INTO t(v) VALUES(:v)", use(h), now;
			failmsg("trace-hook backstop must reject comment-prefixed WITHOUT ROWID via session() bypass");
		}
		catch (Poco::NotImplementedException&)
		{
		}
	}
}


void MemoryDBTest::testDropTableClassified()
{
	// DROP TABLE must be classified by the trace hook as kStmtDrop + kDropTable
	// and replayed via the schema log on reopen so the table is genuinely absent,
	// not just absent from main while still in a sealed shard. Pins the dispatch
	// at the kStmtDrop branch in MemoryDB::onStatement.
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		std::string x("x");
		db << "INSERT INTO t(v) VALUES(:v)", use(x), now;
		db.flush();

		db << "DROP TABLE t", now;
		db.flush();
	}

	MemoryDB db(_dir);
	int tcnt = -1;
	db << "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='t'",
		into(tcnt), now;
	assertTrue (tcnt == 0);
}


void MemoryDBTest::testAlterTableClassified()
{
	// ALTER TABLE ADD COLUMN: hsql parses this but does not currently model
	// ADD COLUMN as an AlterAction (only DROP COLUMN is in the enum), so the
	// trace hook's parser branch reports !isValid() and the keyword-fallback
	// path classifies it as DDL via the first-keyword check. The schema log
	// records the ALTER either way; on reopen the column must be present.
	{
		MemoryDB db(_dir);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, a TEXT)", now;
		std::string a1("a1");
		db << "INSERT INTO t(a) VALUES(:a)", use(a1), now;

		db << "ALTER TABLE t ADD COLUMN b TEXT", now;

		std::string a2("a2"), b2("b2");
		db << "INSERT INTO t(a, b) VALUES(:a, :b)", use(a2), use(b2), now;
		db.flush();
	}

	MemoryDB db(_dir);
	std::string b;
	db << "SELECT b FROM t WHERE id=2", into(b), now;
	assertTrue (b == "b2");
}


void MemoryDBTest::testRequiresSerializedThreadMode()
{
	// In THREAD_MODE_MULTI connections have no mutex, which would turn every
	// DbMutexGuard into a silent no-op; the constructor must refuse to run
	// that way. setThreadMode() fails while other connections are open - skip
	// the test then.
	if (!Utility::setThreadMode(Utility::THREAD_MODE_MULTI))
	{
		std::cout << "cannot switch SQLite thread mode, test not executed." << std::endl;
		return;
	}
	bool threw = false;
	try
	{
		MemoryDB db(_dir);
	}
	catch (Poco::NotImplementedException&)
	{
		threw = true;
	}
	catch (...)
	{
		Utility::setThreadMode(Utility::THREAD_MODE_SERIAL);
		throw;
	}
	Utility::setThreadMode(Utility::THREAD_MODE_SERIAL);
	assertTrue (threw);
}


void MemoryDBTest::testVecPersistAndReload()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// A vec0 virtual table is persisted whole into the active shard and
	// recreated (with its shadow tables) via schema-log replay on reopen.
	{
		MemoryDB db(_dir);
		db << "CREATE VIRTUAL TABLE vecs USING vec0(embedding float[4])", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(1, '[1.0, 0.0, 0.0, 0.0]')", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(2, '[0.0, 1.0, 0.0, 0.0]')", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(3, '[0.9, 0.1, 0.0, 0.0]')", now;
		db.flush();
		assertTrue (!db.dirty());
	}

	MemoryDB db(_dir);
	int cnt = 0;
	db << "SELECT count(*) FROM vecs", into(cnt), now;
	assertTrue (cnt == 3);

	std::vector<int> ids;
	db << "SELECT rowid FROM vecs WHERE embedding MATCH '[1.0, 0.0, 0.0, 0.0]' "
		"ORDER BY distance LIMIT 2", into(ids), now;
	assertTrue (ids.size() == 2);
	assertTrue (ids[0] == 1);
	assertTrue (ids[1] == 3);

	// exactly one set of shadow tables (the schema replay must not create
	// them twice, and the shard DDL replay must have skipped them)
	int shadowCnt = 0;
	db << "SELECT count(*) FROM pragma_table_list WHERE schema='main' AND type='shadow' "
		"AND name LIKE 'vecs_%'", into(shadowCnt), now;
	assertTrue (shadowCnt >= 3); // _info, _chunks, _rowids, vector chunks
	int rowidsCnt = 0;
	db << "SELECT count(*) FROM sqlite_master WHERE name='vecs_rowids'", into(rowidsCnt), now;
	assertTrue (rowidsCnt == 1);
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void MemoryDBTest::testVecStaysInActiveShard()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// Ordinary tables seal into archived shards; the vec0 table is rewritten
	// whole into each new active shard and never contributes to shard_ranges,
	// so its rows survive sealing exactly once.
	MemoryDB::Options o;
	o.shardMaxBytes = 1; // force a seal on every flush
	o.loadArchivedShards = true;

	{
		MemoryDB db(_dir, o);
		db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
		db << "CREATE VIRTUAL TABLE vecs USING vec0(embedding float[2])", now;
		for (int i = 0; i < 4; ++i)
		{
			std::string v("row" + Poco::NumberFormatter::format(i));
			db << "INSERT INTO t(v) VALUES(:v)", use(v), now;
			std::string e("[" + Poco::NumberFormatter::format(i) + ".0, 1.0]");
			db << "INSERT INTO vecs(rowid, embedding) VALUES(:i, :e)", use(i), use(e), now;
			db.flush();
		}
		assertTrue (db.shardCount() >= 2);
	}

	MemoryDB db(_dir, o);
	int cnt = 0;
	db << "SELECT count(*) FROM t", into(cnt), now;
	assertTrue (cnt == 4);
	cnt = 0;
	db << "SELECT count(*) FROM vecs", into(cnt), now;
	assertTrue (cnt == 4); // present exactly once, no duplication from sealed shards
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void MemoryDBTest::testVecDirtyTracking()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// Virtual-table writes reach the update hook only via their shadow
	// tables; INSERT/UPDATE/DELETE must each mark the database dirty and
	// be reflected after reload.
	MemoryDB::Options o;
	o.loadArchivedShards = true;
	{
		MemoryDB db(_dir, o);
		db << "CREATE VIRTUAL TABLE vecs USING vec0(embedding float[2])", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(1, '[1.0, 0.0]')", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(2, '[0.0, 1.0]')", now;
		db.flush();
		assertTrue (!db.dirty());

		db << "UPDATE vecs SET embedding = '[0.5, 0.5]' WHERE rowid = 1", now;
		assertTrue (db.dirty());
		db.flush();
		assertTrue (!db.dirty());

		db << "DELETE FROM vecs WHERE rowid = 2", now;
		assertTrue (db.dirty());
		db.flush();
		assertTrue (!db.dirty());
	}

	MemoryDB db(_dir, o);
	int cnt = 0;
	db << "SELECT count(*) FROM vecs", into(cnt), now;
	assertTrue (cnt == 1);
	std::string e;
	db << "SELECT vec_to_json(embedding) FROM vecs WHERE rowid = 1", into(e), now;
	assertTrue (e.find("0.5") != std::string::npos);
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void MemoryDBTest::testVecDropTable()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// DROP TABLE on a vec0 table removes the virtual table and its shadow
	// tables; the schema log replays both create and drop on reopen.
	{
		MemoryDB db(_dir);
		db << "CREATE VIRTUAL TABLE vecs USING vec0(embedding float[2])", now;
		db << "INSERT INTO vecs(rowid, embedding) VALUES(1, '[1.0, 0.0]')", now;
		db.flush();
		db << "DROP TABLE vecs", now;
		db.flush();
	}

	MemoryDB db(_dir);
	int cnt = 0;
	db << "SELECT count(*) FROM sqlite_master WHERE name LIKE 'vecs%'", into(cnt), now;
	assertTrue (cnt == 0);
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void MemoryDBTest::testVecShadowNameCollisionRejected()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// Tables in a virtual table's shadow namespace ("<vtabname>_...") are
	// never persisted, so creating them must fail loudly in both directions.
	MemoryDB db(_dir);
	db << "CREATE VIRTUAL TABLE emb USING vec0(embedding float[2])", now;

	try
	{
		db << "CREATE TABLE emb_meta(id INTEGER PRIMARY KEY, v TEXT)", now;
		fail ("must reject table in shadow namespace");
	}
	catch (Poco::NotImplementedException&) { }

	// quoted name must be rejected too
	try
	{
		db << "CREATE TABLE \"emb_meta\"(id INTEGER PRIMARY KEY)", now;
		fail ("must reject quoted table in shadow namespace");
	}
	catch (Poco::NotImplementedException&) { }

	// reverse direction: a new virtual table must not claim existing tables
	db << "CREATE TABLE t_x(id INTEGER PRIMARY KEY, v TEXT)", now;
	try
	{
		db << "CREATE VIRTUAL TABLE t USING vec0(embedding float[2])", now;
		fail ("must reject virtual table claiming existing tables");
	}
	catch (Poco::NotImplementedException&) { }

	// the instance stays usable and the rejected tables never existed
	int cnt = -1;
	db << "SELECT count(*) FROM sqlite_master WHERE name IN ('emb_meta', 't')", into(cnt), now;
	assertTrue (cnt == 0);

	// backstop: a CREATE that bypasses operator<< via session() poisons the db
	db.session() << "CREATE TABLE emb_extra(id INTEGER PRIMARY KEY)", now;
	try
	{
		db << "SELECT 1", now;
		fail ("must be poisoned after bypassing CREATE");
	}
	catch (Poco::NotImplementedException&) { }

	// backstop, reverse direction: a virtual-table CREATE that bypasses
	// operator<< and claims existing tables poisons the db (fresh instance;
	// the one above is already poisoned)
	{
		MemoryDB db2(Poco::Path(_dir, "rev").toString());
		db2 << "CREATE TABLE t_x(id INTEGER PRIMARY KEY, v TEXT)", now;
		db2.session() << "CREATE VIRTUAL TABLE t USING vec0(embedding float[2])", now;
		try
		{
			db2 << "SELECT 1", now;
			fail ("must be poisoned after bypassing virtual-table CREATE");
		}
		catch (Poco::NotImplementedException&) { }
	}
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void MemoryDBTest::testVecHistoryView()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	// Virtual tables live whole in the active shard; archived shard files may
	// hold stale copies from when they were active, and historyView must not
	// union those in.
	MemoryDB::Options o;
	o.loadArchivedShards = false;
	MemoryDB db(_dir, o);
	db << "CREATE TABLE t(id INTEGER PRIMARY KEY, v TEXT)", now;
	db << "CREATE VIRTUAL TABLE vecs USING vec0(embedding float[2])", now;
	std::string v1("a");
	db << "INSERT INTO t(v) VALUES(:v)", use(v1), now;
	db << "INSERT INTO vecs(rowid, embedding) VALUES(1, '[1.0, 0.0]')", now;
	db.sealActive();
	db.flush();
	db << "INSERT INTO vecs(rowid, embedding) VALUES(2, '[0.0, 1.0]')", now;
	db.flush();
	assertTrue (db.archivedShardIds().size() == 1);

	db.attachAllArchived();
	std::string view = db.historyView("vecs");
	int cnt = 0;
	db << ("SELECT count(*) FROM " + view), into(cnt), now;
	assertTrue (cnt == 2); // live rows only, no stale copy from the sealed shard

	// ordinary tables still span archived shards
	std::string tview = db.historyView("t");
	cnt = 0;
	db << ("SELECT count(*) FROM " + tview), into(cnt), now;
	assertTrue (cnt >= 1);
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


CppUnit::Test* MemoryDBTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MemoryDBTest");

	CppUnit_addTest(pSuite, MemoryDBTest, testConnectorRegistrationBalanced);
	CppUnit_addTest(pSuite, MemoryDBTest, testPersistAndReload);
	CppUnit_addTest(pSuite, MemoryDBTest, testManualFlushAndDirty);
	CppUnit_addTest(pSuite, MemoryDBTest, testDestructorFlush);
	CppUnit_addTest(pSuite, MemoryDBTest, testSessionClosed);
	CppUnit_addTest(pSuite, MemoryDBTest, testSessionClosedShards);
	CppUnit_addTest(pSuite, MemoryDBTest, testShardingBySize);
	CppUnit_addTest(pSuite, MemoryDBTest, testActiveOnlyRewrite);
	CppUnit_addTest(pSuite, MemoryDBTest, testUpdateSealedRow);
	CppUnit_addTest(pSuite, MemoryDBTest, testTruncate);
	CppUnit_addTest(pSuite, MemoryDBTest, testWithoutRowidRejected);
	CppUnit_addTest(pSuite, MemoryDBTest, testWithoutRowidRejectedViaSession);
	CppUnit_addTest(pSuite, MemoryDBTest, testCommentPrefixedWithoutRowidRejected);
	CppUnit_addTest(pSuite, MemoryDBTest, testLoadArchivedFalse);
	CppUnit_addTest(pSuite, MemoryDBTest, testInsertAfterReopenKeepsSealedRows);
	CppUnit_addTest(pSuite, MemoryDBTest, testInsertAfterReopenKeepsSealedRowsAutoincrement);
	CppUnit_addTest(pSuite, MemoryDBTest, testInsertAfterReopenKeepsSealedRowsImplicitRowid);
	CppUnit_addTest(pSuite, MemoryDBTest, testAutoincrementSequenceSurvivesReopen);
	CppUnit_addTest(pSuite, MemoryDBTest, testAutoincrementSequenceSavedWhileWriting);
	CppUnit_addTest(pSuite, MemoryDBTest, testInsertIntoArchivedRangeRejected);
	CppUnit_addTest(pSuite, MemoryDBTest, testEmptiedArchiveRangeIsReused);
	CppUnit_addTest(pSuite, MemoryDBTest, testUpsertAfterReopenUpdatesNewestRow);
	CppUnit_addTest(pSuite, MemoryDBTest, testMovedRowSurvivesFailedFlush);
	CppUnit_addTest(pSuite, MemoryDBTest, testMovedRowSurvivesCatalogWriteBeforeFlush);
	CppUnit_addTest(pSuite, MemoryDBTest, testIdleFlush);
	CppUnit_addTest(pSuite, MemoryDBTest, testCustomShardNamer);
	CppUnit_addTest(pSuite, MemoryDBTest, testIndexPreservedAcrossReload);
	CppUnit_addTest(pSuite, MemoryDBTest, testDropTableClassified);
	CppUnit_addTest(pSuite, MemoryDBTest, testAlterTableClassified);
	CppUnit_addTest(pSuite, MemoryDBTest, testRequiresSerializedThreadMode);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecPersistAndReload);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecStaysInActiveShard);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecDirtyTracking);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecDropTable);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecShadowNameCollisionRejected);
	CppUnit_addTest(pSuite, MemoryDBTest, testVecHistoryView);
	CppUnit_addTest(pSuite, MemoryDBTest, testHistoryView);
	CppUnit_addTest(pSuite, MemoryDBTest, testHistoryViewCountsResidentShardOnce);
	CppUnit_addTest(pSuite, MemoryDBTest, testHistoryViewSurvivesEviction);
	CppUnit_addTest(pSuite, MemoryDBTest, testSealEvictsRowsFromMemory);
	CppUnit_addTest(pSuite, MemoryDBTest, testSealKeepsNewestShardUntilActiveHasRows);
	CppUnit_addTest(pSuite, MemoryDBTest, testSealEvictionDeferredWhileSessionBusy);
	CppUnit_addTest(pSuite, MemoryDBTest, testShardRemovalFiresNoTriggers);
	CppUnit_addTest(pSuite, MemoryDBTest, testEvictionRefreshesAttachedShard);
	CppUnit_addTest(pSuite, MemoryDBTest, testRewriteWaitsForBusyAttachedShard);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteSealedShardLoaded);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteSealedShardUnloaded);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteShardKeptWhileSessionWrites);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteNewestShardKeepsNumberingRow);
	CppUnit_addTest(pSuite, MemoryDBTest, testEmptiedShardStaysForNumbering);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteShardKeepsNumberingAtEmptyNewerRange);
	CppUnit_addTest(pSuite, MemoryDBTest, testInsertBelowActiveRangeRejected);
	CppUnit_addTest(pSuite, MemoryDBTest, testBlockedEvictionLeavesOtherTablesAlone);
	CppUnit_addTest(pSuite, MemoryDBTest, testRewriteKeepsAttachedShardReadable);
	CppUnit_addTest(pSuite, MemoryDBTest, testKeptShardReportedOncePerReason);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeferredDropReportedOnce);
	CppUnit_addTest(pSuite, MemoryDBTest, testPutOffRewriteIsNoCompletedFlush);
	CppUnit_addTest(pSuite, MemoryDBTest, testBusyAttachedShardNotWritten);
	CppUnit_addTest(pSuite, MemoryDBTest, testFlushNotSkippedByRetry);
	CppUnit_addTest(pSuite, MemoryDBTest, testKeptShardStaysAttached);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteNewestShardKeepsNoRowWhenNotNeeded);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteActiveShardRefused);
	CppUnit_addTest(pSuite, MemoryDBTest, testDeleteNonexistentShardRefused);
	CppUnit_addTest(pSuite, MemoryDBTest, testShardDescriptors);
	CppUnit_addTest(pSuite, MemoryDBTest, testRetentionByAge);
	CppUnit_addTest(pSuite, MemoryDBTest, testRetentionByTotalBytes);
	CppUnit_addTest(pSuite, MemoryDBTest, testDropOlderThan);
	CppUnit_addTest(pSuite, MemoryDBTest, testDropToFit);
	CppUnit_addTest(pSuite, MemoryDBTest, testRetentionDisabledIsNoop);
	CppUnit_addTest(pSuite, MemoryDBTest, testRetentionKeepsShardWhileSessionReads);
	CppUnit_addTest(pSuite, MemoryDBTest, testBusyEvictionRetriedWithoutWrite);
	CppUnit_addTest(pSuite, MemoryDBTest, testBusyRetentionRetriedWithoutWrite);
	CppUnit_addTest(pSuite, MemoryDBTest, testRetentionSkipsBusyAttachedShard);
	CppUnit_addTest(pSuite, MemoryDBTest, testHistoryViewTimeRange);
	CppUnit_addTest(pSuite, MemoryDBTest, testHistoryViewTimeRangeOverflow);
	CppUnit_addTest(pSuite, MemoryDBTest, testDetachAllArchived);
	CppUnit_addTest(pSuite, MemoryDBTest, testDetachDeferredUnderReadTxn);
	CppUnit_addTest(pSuite, MemoryDBTest, testShardCeilingAutoDrop);
	CppUnit_addTest(pSuite, MemoryDBTest, testConcurrentAccess);
	CppUnit_addTest(pSuite, MemoryDBTest, testSessionConversion);

	return pSuite;
}
