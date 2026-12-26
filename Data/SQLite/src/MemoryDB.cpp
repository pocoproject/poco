//
// MemoryDB.cpp
//
// Library: Data/SQLite
// Package: SQLite
// Module:  MemoryDB
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/SQLite/MemoryDB.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Utility.h"
#include "Poco/Data/SQLite/SQLiteException.h"
#include "Poco/Data/Session.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/TemporaryFile.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Thread.h"
#include "Poco/Logger.h"
#include "Poco/Format.h"
#include "Poco/Exception.h"
#include <sqlite3.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <exception>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <type_traits>

// Table classification is built on PRAGMA table_list (SQLite 3.37),
// independently of POCO_ENABLE_SQLITE_VEC.
#if SQLITE_VERSION_NUMBER < 3037000
#error "MemoryDB requires SQLite >= 3.37.0 (PRAGMA table_list); upgrade SQLite or build with POCO_DATA_NO_SQL_PARSER to exclude MemoryDB"
#endif

#include "SQLParser.h"
#include "sql/SQLStatement.h"
#include "sql/CreateStatement.h"
#include "sql/DropStatement.h"
#include "sql/DeleteStatement.h"
#include "sql/AlterStatement.h"


using namespace Poco::Data::Keywords;


namespace Poco::Data::SQLite {


// Bumped whenever the on-disk manifest schema changes incompatibly. Older builds
// may read newer catalogs only if every field they need is present and meaningful.
constexpr int MemoryDB_CATALOG_VERSION = 1;


namespace
{
	// Thread-local guard set by MemoryDB's own helpers when they issue SQL on _session
	// purely for internal bookkeeping (e.g. building the read-only history view). The
	// trace callback returns early when this is set, so internal DDL doesn't pollute
	// schema_log, doesn't mark the database dirty, and doesn't trigger a flush.
	thread_local bool t_inInternal = false;

	struct InternalGuard
	{
		bool prev;
		InternalGuard(): prev(t_inInternal) { t_inInternal = true; }
		~InternalGuard() { t_inInternal = prev; }
	};


	std::string currentExceptionText()
		// The text of the exception being handled; call only inside a catch block.
	{
		try
		{
			throw;
		}
		catch (const Poco::Exception& e)
		{
			return e.displayText();
		}
		catch (const std::exception& e)
		{
			return e.what();
		}
		catch (...)
		{
			return "unknown exception";
		}
	}


	template <typename Attempt>
	void retryBriefly(int attempts, Attempt attempt)
		// Calls attempt(last) until it returns true, at most attempts times, 1 ms
		// apart. On the last call (last is true) the attempt gives up itself, under
		// the locks it took, so that nothing changes between the try and giving up.
		// The attempt takes its locks itself: none is held across the sleep.
	{
		static_assert(std::is_invocable_r_v<bool, Attempt&, bool>, "retryBriefly() requires a callable bool(bool)");
		for (int n = 1; ; ++n)
		{
			const bool last = (n >= attempts);
			if (attempt(last) || last) return;
			Poco::Thread::sleep(1);
		}
	}


	std::string quoteIdent(const std::string& s)
	{
		std::string r("\"");
		for (char c: s)
		{
			if (c == '"') r += "\"\"";
			else r += c;
		}
		r += '"';
		return r;
	}


	std::string quoteLit(const std::string& s)
	{
		std::string r("'");
		for (char c: s)
		{
			if (c == '\'') r += "''";
			else r += c;
		}
		r += '\'';
		return r;
	}


	// Returns true if the lowercased tokens [first, first+n) in `s` (starting at
	// offset `pos`, treating the next n whitespace-separated identifiers) match
	// `words`. Used to detect "create table" / "drop index" prefixes.
	bool tokenMatch(const std::string& lower, std::size_t pos, std::initializer_list<const char*> words)
	{
		for (const char* w: words)
		{
			while (pos < lower.size() && std::isspace(static_cast<unsigned char>(lower[pos]))) ++pos;
			std::size_t end = pos;
			while (end < lower.size() && std::isalpha(static_cast<unsigned char>(lower[end]))) ++end;
			std::string tok = lower.substr(pos, end - pos);
			if (tok != w) return false;
			pos = end;
		}
		return true;
	}

	// Rewrites a CREATE/DROP DDL statement to its idempotent form by inserting
	// IF NOT EXISTS (after CREATE TABLE|INDEX|VIEW|TRIGGER) or IF EXISTS (after
	// DROP TABLE|INDEX|VIEW|TRIGGER), when not already present. Other DDL
	// (ALTER, CREATE VIRTUAL TABLE, etc.) is returned unchanged. Stored in the
	// schema log so that both load() replay (against a fresh _persist) and
	// migrateShardFile() replay (against a partially-migrated shard file) are
	// safe to run more than once.
	std::string addIfExistsClause(const std::string& sql)
	{
		std::string lower;
		lower.reserve(sql.size());
		for (char c: sql) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

		std::size_t i = 0;
		while (i < lower.size() && std::isspace(static_cast<unsigned char>(lower[i]))) ++i;
		std::size_t firstStart = i;
		while (i < lower.size() && std::isalpha(static_cast<unsigned char>(lower[i]))) ++i;
		std::string verb = lower.substr(firstStart, i - firstStart);

		const char* clause = nullptr;
		if (verb == "create") clause = "IF NOT EXISTS ";
		else if (verb == "drop") clause = "IF EXISTS ";
		else return sql;

		// Skip whitespace, then the object-type keyword (TABLE/INDEX/VIEW/TRIGGER).
		std::size_t typeStart = i;
		while (typeStart < lower.size() && std::isspace(static_cast<unsigned char>(lower[typeStart]))) ++typeStart;
		std::size_t typeEnd = typeStart;
		while (typeEnd < lower.size() && std::isalpha(static_cast<unsigned char>(lower[typeEnd]))) ++typeEnd;
		std::string type = lower.substr(typeStart, typeEnd - typeStart);
		// CREATE VIRTUAL TABLE: the insertion point is after the TABLE keyword.
		if (verb == "create" && type == "virtual")
		{
			std::size_t tblStart = typeEnd;
			while (tblStart < lower.size() && std::isspace(static_cast<unsigned char>(lower[tblStart]))) ++tblStart;
			std::size_t tblEnd = tblStart;
			while (tblEnd < lower.size() && std::isalpha(static_cast<unsigned char>(lower[tblEnd]))) ++tblEnd;
			if (lower.substr(tblStart, tblEnd - tblStart) != "table")
				return sql;
			typeEnd = tblEnd;
			type = "table";
		}
		// Only the simple object types; leave CREATE UNIQUE INDEX (which would
		// need more tokens to find the insertion point) alone for now -
		// migrateShardFile's catch-and-continue handles it.
		if (type != "table" && type != "index" && type != "view" && type != "trigger")
			return sql;

		// Already idempotent?
		if (tokenMatch(lower, typeEnd, verb == "create" ? std::initializer_list<const char*>{"if","not","exists"}
		                                                : std::initializer_list<const char*>{"if","exists"}))
			return sql;

		// Insert clause right after the object-type keyword (preserve original whitespace).
		std::string out;
		out.reserve(sql.size() + 16);
		out.append(sql, 0, typeEnd);
		out.push_back(' ');
		out.append(clause);
		std::size_t rest = typeEnd;
		while (rest < sql.size() && std::isspace(static_cast<unsigned char>(sql[rest]))) ++rest;
		out.append(sql, rest, std::string::npos);
		return out;
	}


	std::string firstKeyword(const char* sql)
	{
		std::string kw;
		const char* p = sql;
		while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
		while (*p && (std::isalpha(static_cast<unsigned char>(*p))))
		{
			kw += static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
			++p;
		}
		return kw;
	}


	// Excludes shadow tables of any virtual table in the given schema. The
	// pragma's own 'shadow' type is not enough: schema parsing derives the
	// owner from the prefix up to the LAST underscore, so names like vec0's
	// "x_vector_chunks00" come back as plain 'table'. Keep in sync with
	// isShadowName in MemoryDBInspector.cpp.
	std::string shadowExclusion(const std::string& schema, const std::string& nameExpr)
	{
		return "NOT EXISTS (SELECT 1 FROM pragma_table_list v "
			"WHERE v.schema=" + quoteLit(schema) + " AND v.type='virtual' "
			"AND substr(" + nameExpr + ", 1, length(v.name)+1) = v.name || '_')";
	}


	// Minimal scan of "CREATE [TEMP|TEMPORARY] [UNIQUE] [VIRTUAL]
	// TABLE|INDEX|VIEW|TRIGGER [IF NOT EXISTS] [schema.]name ...". Unwraps
	// quoted names; valid is false when no name can be extracted.
	struct CreateTarget
	{
		bool valid = false;
		bool isVirtual = false;
		std::string object; // "table", "index", "view", "trigger"
		std::string name;
	};

	CreateTarget parseCreateTarget(std::string_view sql)
	{
		CreateTarget t;
		std::string lower;
		lower.reserve(sql.size());
		for (char c: sql) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

		std::size_t i = 0;
		auto nextWord = [&lower, &i]() -> std::string {
			while (i < lower.size() && std::isspace(static_cast<unsigned char>(lower[i]))) ++i;
			std::size_t b = i;
			while (i < lower.size() && (std::isalnum(static_cast<unsigned char>(lower[i])) || lower[i] == '_')) ++i;
			return lower.substr(b, i - b);
		};

		if (nextWord() != "create") return t;
		std::string w = nextWord();
		while (w == "temp" || w == "temporary" || w == "unique" || w == "virtual")
		{
			if (w == "virtual") t.isVirtual = true;
			w = nextWord();
		}
		if (w != "table" && w != "index" && w != "view" && w != "trigger") return t;
		t.object = w;

		std::size_t save = i;
		if (nextWord() == "if")
		{
			if (nextWord() == "not" && nextWord() == "exists") save = i;
		}
		i = save;

		auto readName = [&sql, &i]() -> std::string {
			std::string n;
			while (i < sql.size() && std::isspace(static_cast<unsigned char>(sql[i]))) ++i;
			if (i >= sql.size()) return n;
			const char q = sql[i];
			if (q == '"' || q == '`' || q == '[')
			{
				const char close = (q == '[') ? ']' : q;
				++i;
				while (i < sql.size())
				{
					if (sql[i] == close)
					{
						if (close != ']' && i + 1 < sql.size() && sql[i + 1] == close)
						{
							n += close;
							i += 2;
							continue;
						}
						++i;
						break;
					}
					n += sql[i++];
				}
			}
			else
			{
				while (i < sql.size() && (std::isalnum(static_cast<unsigned char>(sql[i])) || sql[i] == '_' || sql[i] == '$'))
					n += sql[i++];
			}
			return n;
		};
		std::string name = readName();
		while (i < sql.size() && std::isspace(static_cast<unsigned char>(sql[i]))) ++i;
		if (i < sql.size() && sql[i] == '.')
		{
			++i;
			name = readName(); // schema-qualified: keep the object name
		}
		t.name = name;
		t.valid = !name.empty();
		return t;
	}


	// True when a CREATE TABLE statement declares its key AUTOINCREMENT. The
	// keyword counts only as a word of its own, outside strings, quoted names
	// and comments.
	bool declaresAutoincrement(const std::string& ddl)
	{
		static const std::string keyword("autoincrement");
		const std::size_t n = ddl.size();
		std::size_t i = 0;
		while (i < n)
		{
			const char c = ddl[i];
			if (c == '\'' || c == '"' || c == '`')
			{
				++i;
				while (i < n)
				{
					if (ddl[i] == c)
					{
						if (i + 1 < n && ddl[i + 1] == c) { i += 2; continue; } // a doubled quote stays inside
						break;
					}
					++i;
				}
				++i;
			}
			else if (c == '[')
			{
				while (i < n && ddl[i] != ']') ++i;
				++i;
			}
			else if (c == '-' && i + 1 < n && ddl[i + 1] == '-')
			{
				while (i < n && ddl[i] != '\n') ++i;
			}
			else if (c == '/' && i + 1 < n && ddl[i + 1] == '*')
			{
				i += 2;
				while (i + 1 < n && !(ddl[i] == '*' && ddl[i + 1] == '/')) ++i;
				i += 2;
			}
			else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
			{
				const std::size_t b = i;
				while (i < n && (std::isalnum(static_cast<unsigned char>(ddl[i])) || ddl[i] == '_')) ++i;
				if (i - b == keyword.size())
				{
					bool same = true;
					for (std::size_t k = 0; same && k < keyword.size(); ++k)
						same = std::tolower(static_cast<unsigned char>(ddl[b + k])) == keyword[k];
					if (same) return true;
				}
			}
			else ++i;
		}
		return false;
	}


	// (ColumnCopy / columnCopy moved to be a MemoryDB member so they can share
	// _columnCopyCache - see MemoryDB::columnCopy below.)
} // anonymous namespace


MemoryDB::ColumnCopy MemoryDB::columnCopy(Session& s, const std::string& table, bool isVirtual)
{
	// Schemas are stable per MemoryDB instance (all sessions see the same DDL),
	// so cache by table name. onDDL clears the cache and bumps _schemaVersion
	// on schema change. We snapshot _schemaVersion before releasing the lock
	// and only insert into the cache if no DDL happened in the meantime;
	// otherwise our pragma_table_info result reflects the pre-DDL schema and
	// installing it would resurrect a stale ColumnCopy, silently dropping
	// values of newly-added columns on the next flush.
	int snapshotSchemaVersion;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		auto it = _columnCopyCache.find(table);
		if (it != _columnCopyCache.end()) return it->second;
		snapshotSchemaVersion = _schemaVersion;
	}

	std::vector<std::string> names;
	std::vector<std::string> types;
	std::vector<int> pks;
	s << ("SELECT name, type, pk FROM pragma_table_info(" + quoteLit(table) + ")"),
		into(names), into(types), into(pks), now;

	int pkCount = 0;
	std::string pkType;
	for (std::size_t i = 0; i < pks.size(); ++i)
	{
		if (pks[i] != 0)
		{
			++pkCount;
			pkType = types[i];
		}
	}
	std::string upperPkType;
	for (char c: pkType) upperPkType += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

	ColumnCopy cc;
	// A virtual table's declared PRIMARY KEY is not a rowid alias; always copy
	// with an explicit rowid column so the module's xUpdate preserves rowids.
	if (!isVirtual && pkCount == 1 && upperPkType == "INTEGER")
	{
		// INTEGER PRIMARY KEY is an alias for rowid; SELECT * preserves it.
		cc.selectList = "*";
		cc.insertCols.clear();
	}
	else
	{
		std::string ins("(\"rowid\"");
		std::string sel("\"rowid\"");
		for (const auto& n: names)
		{
			ins += ',' + quoteIdent(n);
			sel += ',' + quoteIdent(n);
		}
		ins += ')';
		cc.insertCols = ins;
		cc.selectList = sel;
	}

	Poco::FastMutex::ScopedLock l(_stateMutex);
	if (_schemaVersion == snapshotSchemaVersion)
		_columnCopyCache[table] = cc;
	return cc;
}


// registerConnector()/unregisterConnector() are refcounted through
// SessionFactory, so several live MemoryDB instances keep the connector
// registered until the last one is gone. A failed registration propagates:
// construction cannot proceed without it (the Session members need the
// connector), so the caller must see the failure instead of getting a MemoryDB
// wired to a missing connector.
MemoryDB::ConnectorRegistration::ConnectorRegistration()
{
	Connector::registerConnector();
}


MemoryDB::ConnectorRegistration::~ConnectorRegistration()
{
	try { Connector::unregisterConnector(); }
	catch (...) {}
}


//
// construction / lifecycle
//
MemoryDB::MemoryDB(const std::string& dir):
	MemoryDB(dir, Options())
{
}


MemoryDB::MemoryDB(const std::string& dir, const Options& options):
	_dir(prepare(dir)),
	_memName(makeMemName()),
	_opts(options),
	_session(Connector::KEY, _memName),
	_persist(Connector::KEY, _memName),
	_catalog(Connector::KEY, Poco::Path(_dir, "manifest.db").toString())
{
	if (!Utility::isThreadSafe())
		throw Poco::NotImplementedException("MemoryDB requires SQLite built in thread-safe mode");

	_memHandle = Utility::dbHandle(_session);
	// In THREAD_MODE_MULTI connections have no mutex (sqlite3_db_mutex() is
	// null), so every DbMutexGuard below would silently be a no-op and the
	// statement-boundary snapshots (historyView, virtual-table copies) would
	// no longer be guaranteed. Require serialized mode up front.
	if (sqlite3_db_mutex(_memHandle) == nullptr)
		throw Poco::NotImplementedException(
			"MemoryDB requires SQLite serialized threading mode (see Utility::setThreadMode)");
	_persist << "PRAGMA read_uncommitted = true", now;
	// _persist moves rows between memory and the shard files; removing a
	// shard's rows from memory is not a deletion of the data, so application
	// triggers must not fire for it. Their writes on this connection would not
	// be tracked either: the update and trace hooks are on _session.
	int triggers = -1;
	if (sqlite3_db_config(Utility::dbHandle(_persist), SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, &triggers) != SQLITE_OK)
		throw Poco::IllegalStateException("MemoryDB: cannot disable triggers on the internal connection");

	open();

	// load() leaves the active shard dirty when it moved a row back into it or
	// dropped a stale range. Save that before anything else can change; if it
	// fails here, the timer tries again.
	bool pending = false;
	for (const auto& s: _shards) if (s.dirty) { pending = true; break; }
	if (pending)
	{
		try { doFlush(false); }
		catch (...) {}
	}

	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		_dirty = false;
		for (const auto& s: _shards) if (s.dirty) { _dirty = true; break; }
		_lastFlush.update();
		_lastChange.update();
	}

	registerHooks();

	_timer.setStartInterval(_opts.checkIntervalMs);
	_timer.setPeriodicInterval(_opts.checkIntervalMs);
	_timer.start(Poco::TimerCallback<MemoryDB>(*this, &MemoryDB::onTimer));
}


MemoryDB::~MemoryDB()
{
	try { _timer.stop(); }
	catch (...) {}

	// If session() lost its connection, _memHandle may be freed: leave it alone,
	// and let the final flush below fail (see session()).
	if (_memHandle != nullptr && !_memClosed.load(std::memory_order_acquire))
	{
		sqlite3_trace_v2(_memHandle, SQLITE_TRACE_STMT, nullptr, nullptr);
		sqlite3_update_hook(_memHandle, nullptr, nullptr);
	}

	// Unconditional final flush, with allowSeal=false so we don't introduce
	// fresh shards on shutdown (a shardMaxBytes-driven seal at this point
	// would create an empty shard that the next open() would see). Two
	// reasons not to gate on dirty():
	//   1. The H2 scenario (CREATE TABLE in the sample-to-lock window) can
	//      exit a prior doFlush with _dirty==false while a new-table row is
	//      still unpersisted. A second, unconditional pass re-samples
	//      userTables and catches it.
	//   2. _rejected being set must not strand legitimately-dirty data; the
	//      onTimer gate already filters _rejected, so the dtor was the
	//      asymmetric path. doFlush still throws on _rejected, but we let
	//      the try/catch swallow it - the same outcome as before for the
	//      poisoned case, with the correct outcome for the common case.
	try { doFlush(false); }
	catch (...) {}
}


std::string MemoryDB::prepare(const std::string& dir)
{
	std::string abs = Poco::Path(dir).absolute().toString();
	Poco::File(abs).createDirectories();
	return abs;
}


std::string MemoryDB::makeMemName()
{
	static std::atomic<Poco::UInt64> counter(0);
	return "file:poco_memdb_" + Poco::NumberFormatter::format(++counter) + "?mode=memory&cache=shared";
}


bool MemoryDB::mentionsWithoutRowid(std::string_view sql)
{
	// fast path: only CREATE TABLE can carry a WITHOUT ROWID clause
	std::size_t i = 0;
	while (i < sql.size() && std::isspace(static_cast<unsigned char>(sql[i]))) ++i;
	if (sql.size() - i < 6) return false;
	const char create[] = {'c', 'r', 'e', 'a', 't', 'e'};
	for (std::size_t k = 0; k < 6; ++k)
		if (std::tolower(static_cast<unsigned char>(sql[i + k])) != create[k]) return false;

	// full normalized (lowercased, whitespace-collapsed) scan for "without rowid"
	std::string norm;
	norm.reserve(sql.size());
	bool prevSpace = false;
	for (char c: sql)
	{
		if (std::isspace(static_cast<unsigned char>(c)))
		{
			if (!prevSpace) norm += ' ';
			prevSpace = true;
		}
		else
		{
			norm += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			prevSpace = false;
		}
	}
	return norm.find("without rowid") != std::string::npos;
}


void MemoryDB::registerHooks()
{
	sqlite3_trace_v2(_memHandle, SQLITE_TRACE_STMT | SQLITE_TRACE_CLOSE, &MemoryDB::traceCallback, this);
	sqlite3_update_hook(_memHandle, &MemoryDB::updateCallback, this);
}


//
// catalog / load
//
void MemoryDB::open()
{
	_catalog << "CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, ival INTEGER)", now;
	_catalog << "CREATE TABLE IF NOT EXISTS schema_log(version INTEGER PRIMARY KEY, ddl TEXT)", now;
	_catalog << "CREATE TABLE IF NOT EXISTS shards(id INTEGER PRIMARY KEY, filename TEXT, sealed INTEGER, "
		"created INTEGER, sealed_at INTEGER, schema_version INTEGER, bytes INTEGER)", now;
	_catalog << "CREATE TABLE IF NOT EXISTS shard_ranges(shard_id INTEGER, tbl TEXT, lo INTEGER, hi INTEGER, "
		"PRIMARY KEY(shard_id, tbl))", now;
	_catalog << "CREATE TABLE IF NOT EXISTS sequences(tbl TEXT PRIMARY KEY, seq INTEGER)", now;

	int shardCnt = 0;
	_catalog << "SELECT COUNT(*) FROM shards", into(shardCnt), now;
	if (shardCnt > 0) load();
	else startFresh();
}


void MemoryDB::startFresh()
{
	ShardInfo a;
	a.id = _nextShardId++;
	a.created.update();
	a.sealed = false;
	a.dirty = false;
	a.schemaVersion = 0;
	_shards.push_back(a);
	_schemaVersion = 0;
	_virtualNames.clear();
	_tableNames.clear();
}


void MemoryDB::load()
{
	// meta
	auto readMeta = [this](const std::string& key, Poco::Int64 def) -> Poco::Int64
	{
		Poco::Int64 v = def;
		_catalog << ("SELECT ival FROM meta WHERE k=" + quoteLit(key)), into(v), now;
		return v;
	};
	Poco::Int64 catVer = readMeta("catalogVersion", 1); // default 1 for pre-versioning catalogs
	if (catVer > MemoryDB_CATALOG_VERSION)
	{
		throw Poco::NotImplementedException(
			"manifest.db is at catalogVersion " + Poco::NumberFormatter::format(catVer) +
			", this build of MemoryDB only understands up to " +
			Poco::NumberFormatter::format(MemoryDB_CATALOG_VERSION));
	}
	_schemaVersion = static_cast<int>(readMeta("schemaVersion", 0));
	_nextShardId = static_cast<Poco::UInt32>(readMeta("nextShardId", 1));

	// schema log
	_schemaLog.clear();
	_catalog << "SELECT ddl FROM schema_log ORDER BY version", into(_schemaLog), now;

	// recreate the in-memory schema by replaying the DDL log in order
	for (const auto& ddl: _schemaLog)
		_persist << ddl, now;

	// shards
	std::vector<Poco::Int64> ids, sealedv, createdv, sealedatv, svv, bytesv;
	std::vector<std::string> files;
	_catalog << "SELECT id, filename, sealed, created, sealed_at, schema_version, bytes FROM shards ORDER BY id",
		into(ids), into(files), into(sealedv), into(createdv), into(sealedatv), into(svv), into(bytesv), now;

	_shards.clear();
	for (std::size_t i = 0; i < ids.size(); ++i)
	{
		ShardInfo s;
		s.id = static_cast<Poco::UInt32>(ids[i]);
		s.file = files[i];
		s.sealed = sealedv[i] != 0;
		s.created = Poco::Timestamp(createdv[i]);
		s.sealedAt = Poco::Timestamp(sealedatv[i]);
		s.schemaVersion = static_cast<int>(svv[i]);
		s.bytes = static_cast<Poco::UInt64>(bytesv[i]);
		s.dirty = false;
		s.resident = !s.sealed || _opts.loadArchivedShards;
		_shards.push_back(s);
	}

	// ranges
	std::vector<Poco::Int64> rsid, rlo, rhi;
	std::vector<std::string> rtbl;
	_catalog << "SELECT shard_id, tbl, lo, hi FROM shard_ranges", into(rsid), into(rtbl), into(rlo), into(rhi), now;
	for (std::size_t i = 0; i < rsid.size(); ++i)
	{
		for (auto& s: _shards)
		{
			if (s.id == static_cast<Poco::UInt32>(rsid[i]))
			{
				s.ranges[rtbl[i]] = std::make_pair(rlo[i], rhi[i]);
				break;
			}
		}
	}
	rebuildActiveLo();

	// Snapshot user-created indexes and drop them so the bulk merge below doesn't pay
	// per-row B-tree maintenance for every index. PRIMARY KEY / UNIQUE auto-indexes have
	// sql IS NULL and cannot be dropped; the uniqueness checks they do are part of
	// correctness and stay enabled. We recreate the dropped indexes once at the end,
	// which builds each as a single sort+B-tree pass over the now-populated tables.
	// Indexes on shadow tables belong to the module and must not be dropped
	// behind its back.
	std::vector<std::string> ixNames, ixDdls;
	_persist << ("SELECT name, sql FROM sqlite_master "
		"WHERE type='index' AND sql IS NOT NULL "
		"AND " + shadowExclusion("main", "sqlite_master.tbl_name") + " "
		"ORDER BY rowid"),
		into(ixNames), into(ixDdls), now;
	for (const auto& n: ixNames)
		_persist << ("DROP INDEX " + quoteIdent(n)), now;

	std::vector<std::string> mainVtabs = virtualTables(_persist);
	std::vector<std::string> mainUserTables = userTables(_persist);
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		_virtualNames = std::set<std::string>(mainVtabs.begin(), mainVtabs.end());
		_tableNames = std::set<std::string>(mainUserTables.begin(), mainUserTables.end());
	}

	try
	{
		// merge shard data into memory (active always; sealed only if requested)
		std::vector<std::string> mainTables = userTables(_persist);
		for (const auto& s: _shards)
		{
			bool inMemory = !s.sealed || _opts.loadArchivedShards;
			if (!inMemory || s.file.empty()) continue;

			std::string path = Poco::Path(_dir, s.file).toString();
			if (!Poco::File(path).exists())
				throw Poco::FileNotFoundException("MemoryDB shard missing", path);

			Session ss(Connector::KEY, path);
			ss << ("ATTACH DATABASE " + quoteLit(_memName) + " AS mem"), now;
			try
			{
				std::vector<std::string> shardTables = userTables(ss);
				for (const auto& t: shardTables)
				{
					bool inMain = false;
					for (const auto& mt: mainTables) if (mt == t) { inMain = true; break; }
					if (!inMain) continue;

					// A shard file gives only the rows of its own range. A row
					// that was moved to another shard can linger in the file
					// until it is purged; it must not come back twice.
					std::string where;
					if (s.sealed)
					{
						auto r = s.ranges.find(t);
						if (r == s.ranges.end()) continue;
						where = " WHERE rowid > " + Poco::NumberFormatter::format(r->second.first) +
							" AND rowid <= " + Poco::NumberFormatter::format(r->second.second);
					}
					else
					{
						auto lo = _activeLo.find(t);
						if (lo != _activeLo.end())
							where = " WHERE rowid > " + Poco::NumberFormatter::format(lo->second);
					}

					ColumnCopy cc = columnCopy(ss, t);
					std::string sql = "INSERT INTO mem." + quoteIdent(t);
					if (!cc.insertCols.empty()) sql += " " + cc.insertCols;
					sql += " SELECT " + cc.selectList + " FROM main." + quoteIdent(t) + where;
					ss << sql, now;
				}
			}
			catch (...)
			{
				try { ss << "DETACH DATABASE mem", now; } catch (...) {}
				throw;
			}
			ss << "DETACH DATABASE mem", now;

			// Sealed shard files may hold stale virtual-table copies from
			// before sealing; merge from the active shard only.
			if (!s.sealed)
				copyVirtualTables(path, "shardld", false, mainVtabs);
		}
	}
	catch (...)
	{
		// best-effort: leave the schema consistent even if the merge failed
		for (const auto& d: ixDdls)
		{
			try { _persist << d, now; } catch (...) {}
		}
		throw;
	}

	for (const auto& d: ixDdls)
		_persist << d, now;

	restoreSequences();
	unsealNewestRows();

	cleanOrphans();
}


bool MemoryDB::sampleSequences(TableRowids& sequences)
{
	// sqlite_sequence exists once a table has been declared AUTOINCREMENT
	int exists = 0;
	_persist << "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='sqlite_sequence'",
		into(exists), now;
	if (!exists) return false;

	std::vector<std::string> names;
	std::vector<Poco::Int64> seqs;
	_persist << "SELECT name, seq FROM sqlite_sequence", into(names), into(seqs), now;
	for (std::size_t i = 0; i < names.size(); ++i) sequences[names[i]] = seqs[i];
	return true;
}


bool MemoryDB::isAutoincrement(const std::string& table)
{
	std::string name(table);
	std::string ddl;
	_persist << "SELECT sql FROM sqlite_master WHERE type='table' AND name=?", use(name), into(ddl), now;
	return declaresAutoincrement(ddl);
}


void MemoryDB::restoreSequences()
{
	TableRowids current;
	if (!sampleSequences(current)) return;

	std::vector<std::string> names;
	std::vector<Poco::Int64> seqs;
	_catalog << "SELECT tbl, seq FROM sequences", into(names), into(seqs), now;
	TableRowids stored;
	for (std::size_t i = 0; i < names.size(); ++i) stored[names[i]] = seqs[i];

	std::vector<std::string> tables = userTables(_persist);
	for (const auto& t: tables)
	{
		if (!isAutoincrement(t)) continue;

		// The sequence as it was last saved, and never below a rowid in use:
		// in memory, or archived in a sealed shard.
		Poco::Int64 seq = maxRowid(t);
		auto st = stored.find(t);
		if (st != stored.end() && st->second > seq) seq = st->second;
		auto lo = _activeLo.find(t);
		if (lo != _activeLo.end() && lo->second > seq) seq = lo->second;

		std::string name(t);
		auto cur = current.find(t);
		if (cur == current.end())
		{
			if (seq > 0)
				_persist << "INSERT INTO sqlite_sequence(name, seq) VALUES(?, ?)", use(name), use(seq), now;
		}
		else if (cur->second < seq)
		{
			_persist << "UPDATE sqlite_sequence SET seq = ? WHERE name = ?", use(seq), use(name), now;
		}
	}
}


void MemoryDB::unsealNewestRows()
{
	// With every sealed shard in memory, SQLite already numbers above them.
	if (_opts.loadArchivedShards) return;

	bool changed = false;
	std::vector<std::string> tables = userTables(_persist);
	for (const auto& t: tables)
	{
		auto floor = _activeLo.find(t);
		if (floor == _activeLo.end() || floor->second <= 0) continue; // nothing of it is archived
		if (maxRowid(t) > floor->second) continue;                    // a row above the archive is in memory
		if (isAutoincrement(t)) continue;                             // its sequence stays above the archive

		// The table is empty in memory, so SQLite would number its next row
		// from 1, inside a sealed shard's range. Bring the newest archived row
		// back into the active shard; the next row is then numbered above it.
		for (auto it = _shards.rbegin(); it != _shards.rend(); ++it)
		{
			ShardInfo& s = *it;
			if (!s.sealed || s.file.empty()) continue;
			auto r = s.ranges.find(t);
			if (r == s.ranges.end()) continue;

			std::string path = Poco::Path(_dir, s.file).toString();
			if (!Poco::File(path).exists())
				throw Poco::FileNotFoundException("MemoryDB shard missing", path);

			Session ss(Connector::KEY, path);
			std::string name(t);
			int exists = 0;
			ss << "SELECT count(*) FROM sqlite_master WHERE type='table' AND name=?", use(name), into(exists), now;
			Poco::Int64 newest = 0;
			if (exists)
			{
				ss << ("SELECT IFNULL(MAX(rowid),0) FROM " + quoteIdent(t) +
					" WHERE rowid > " + Poco::NumberFormatter::format(r->second.first) +
					" AND rowid <= " + Poco::NumberFormatter::format(r->second.second)), into(newest), now;
			}
			if (newest == 0)
			{
				// No row of the table is left in this shard: its range reserves
				// rowids for nothing. Drop it and look in the shard before.
				s.ranges.erase(r);
				changed = true;
				continue;
			}

			ss << ("ATTACH DATABASE " + quoteLit(_memName) + " AS mem"), now;
			try
			{
				ColumnCopy cc = columnCopy(ss, t);
				std::string sql = "INSERT INTO mem." + quoteIdent(t);
				if (!cc.insertCols.empty()) sql += " " + cc.insertCols;
				sql += " SELECT " + cc.selectList + " FROM main." + quoteIdent(t) +
					" WHERE rowid = " + Poco::NumberFormatter::format(newest);
				ss << sql, now;
			}
			catch (...)
			{
				try { ss << "DETACH DATABASE mem", now; } catch (...) {}
				throw;
			}
			ss << "DETACH DATABASE mem", now;

			// In memory the row is the active shard's from here on. On disk
			// it is the sealed shard's until the active shard has been
			// written with it: writeCatalog() goes by what is noted here.
			MovedRow moved;
			moved.file = s.file;
			moved.table = t;
			moved.rowid = newest;
			moved.hi = r->second.second;
			if (ShardInfo* a = activeShard(); a != nullptr) moved.shard = a->id;
			_movedRows.push_back(moved);
			r->second.second = newest - 1;
			changed = true;
			break;
		}
	}

	if (changed)
	{
		rebuildActiveLo();
		if (ShardInfo* a = activeShard(); a != nullptr) a->dirty = true;
	}
}


void MemoryDB::purgeMovedRows(const std::vector<MovedRow>& rows)
{
	// The rows are saved in the shard they are in now, and the catalog says so.
	// What is left of them in the sealed files lies outside those shards' ranges
	// and is read by nothing, so a failure here costs only the space.
	for (const auto& r: rows)
	{
		try
		{
			std::string path = Poco::Path(_dir, r.file).toString();
			if (!Poco::File(path).exists()) continue; // the shard was deleted since
			Session ss(Connector::KEY, path);
			Poco::Int64 rowid = r.rowid;
			ss << ("DELETE FROM " + quoteIdent(r.table) + " WHERE rowid = ?"), use(rowid), now;
		}
		catch (...) {}
	}
}


void MemoryDB::cleanOrphans()
{
	std::set<std::string> referenced;
	for (const auto& s: _shards)
		if (!s.file.empty()) referenced.insert(s.file);

	std::vector<std::string> entries;
	Poco::File(_dir).list(entries);
	for (const auto& e: entries)
	{
		if (e.starts_with("manifest.db")) continue; // never touch the catalog or its journal/wal
		// remove stray temp files and unreferenced shard files
		if (!referenced.contains(e))
		{
			try { Poco::File(Poco::Path(_dir, e).toString()).remove(); }
			catch (...) {}
		}
	}
}


//
// session-facing helpers
//
void MemoryDB::throwIfRejected() const
{
	// Fast path: noexcept atomic load. The vast majority of calls hit this
	// and never need the mutex.
	if (!_poisoned.load(std::memory_order_acquire)) return;
	Poco::FastMutex::ScopedLock l(_stateMutex);
	if (!_rejected.empty()) throw Poco::NotImplementedException(_rejected);
	// _poisoned set but _rejected empty: heap was out at the time the trace
	// hook tried to record the message. Throw with a static reason so the
	// caller still sees a clear failure.
	throw Poco::NotImplementedException(
		"MemoryDB rejected a prohibited operation (out of memory recording details)");
}


void MemoryDB::checkSession() const
{
	if (_memClosed.load(std::memory_order_acquire))
		throw Poco::IllegalStateException("MemoryDB: session() was closed");
}


bool MemoryDB::collidesWithVirtualPrefix(const std::string& name)
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	for (const auto& v: _virtualNames)
	{
		if (name.size() > v.size() && name[v.size()] == '_' && name.starts_with(v))
			return true;
	}
	return false;
}


void MemoryDB::checkStatementAllowed(std::string_view sql)
{
	if (mentionsWithoutRowid(sql))
		throw Poco::NotImplementedException("MemoryDB does not support WITHOUT ROWID tables");

	// Names in a virtual table's shadow namespace ("<vtabname>_...") are never
	// persisted as user tables, so creating them would silently lose data.
	// Reject both directions up front; the trace hook poisons the instance as
	// a backstop for statements that bypass operator<<.
	CreateTarget ct = parseCreateTarget(sql);
	if (!ct.valid) return;

	if (ct.isVirtual)
	{
		int cnt = 0;
		std::string prefix = ct.name + "_";
		int len = static_cast<int>(prefix.size());
		_session << "SELECT count(*) FROM pragma_table_list WHERE schema='main' "
			"AND type IN ('table','virtual') AND substr(name, 1, :len) = :p",
			use(len), use(prefix), into(cnt), now;
		if (cnt > 0)
			throw Poco::NotImplementedException(
				"MemoryDB: virtual table name '" + ct.name +
				"' would claim existing tables named '" + prefix + "...'");
	}
	else if (ct.object == "table" && collidesWithVirtualPrefix(ct.name))
	{
		throw Poco::NotImplementedException(
			"MemoryDB: table name '" + ct.name +
			"' collides with a virtual table's shadow-table namespace");
	}
}


bool MemoryDB::dirty() const
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	return _dirty;
}


Poco::Timestamp MemoryDB::lastFlushTime() const
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	return _lastFlush;
}


std::size_t MemoryDB::shardCount() const
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	return _shards.size();
}


void MemoryDB::sealActive()
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	_sealRequested = true;
	_dirty = true;
}


std::vector<Poco::UInt32> MemoryDB::archivedShardIds() const
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	std::vector<Poco::UInt32> ids;
	for (const auto& s: _shards)
		if (s.sealed) ids.push_back(s.id);
	return ids;
}


std::vector<Poco::UInt32> MemoryDB::attachedShardIds() const
{
	Poco::Mutex::ScopedLock al(_attachMutex);
	std::vector<Poco::UInt32> ids;
	ids.reserve(_attached.size());
	// _attached is a std::map keyed by shard id, so this is already ascending.
	for (const auto& a: _attached) ids.push_back(a.first);
	return ids;
}


std::vector<MemoryDB::ShardDescriptor> MemoryDB::shards() const
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	std::vector<ShardDescriptor> out;
	out.reserve(_shards.size());
	for (const auto& s: _shards)
	{
		ShardDescriptor d;
		d.id = s.id;
		d.sealed = s.sealed;
		d.createdAt = s.created;
		// sealedAt is only meaningful once the shard is sealed; report epoch-0 otherwise
		// (Poco::Timestamp's default constructor returns "now", which would be misleading here).
		d.sealedAt = s.sealed ? s.sealedAt : Poco::Timestamp(0);
		d.bytes = s.bytes;
		d.filename = s.file;
		out.push_back(d);
	}
	return out;
}


namespace
{
	// RAII wrapper for sqlite3_db_mutex. In SQLite's serialized threading mode
	// every sqlite3_step (and most other sqlite3_*) call on a connection
	// briefly acquires this mutex; manually holding it across a multi-step
	// operation makes that operation atomic with respect to concurrent steps
	// from other threads on the same connection. We use it to make ATTACH /
	// DETACH happen only when no other thread is mid-step on _session - SQLite
	// otherwise lets ATTACH succeed while another step is in flight, which
	// invalidates that step's prepared statement (schema cookie changes) and
	// surfaces as stale-errmsg failures ("another row available" etc.).
	struct DbMutexGuard
	{
		sqlite3_mutex* m;
		explicit DbMutexGuard(sqlite3* db): m(sqlite3_db_mutex(db)) { if (m != nullptr) sqlite3_mutex_enter(m); }
		~DbMutexGuard() { if (m != nullptr) sqlite3_mutex_leave(m); }
		DbMutexGuard(const DbMutexGuard&) = delete;
		DbMutexGuard& operator=(const DbMutexGuard&) = delete;
	};


	// A Poco::Data statement in manual-commit mode begins a transaction, which
	// takes SessionImpl's own mutex and then the connection mutex. Running such a
	// statement while the connection mutex is already held inverts that order and
	// deadlocks against a concurrent user statement, so every DbMutexGuard region
	// below issues its SQL on the in-memory connection through these two helpers,
	// which stay on the C API and never take the session mutex. Poco::Data
	// statements on _persist inside such a region (removeRanges(),
	// copyVirtualTables()) are safe: _persist is a connection of its own and is
	// used only while the database is opened and under _flushMutex, so no other
	// thread holds its session mutex.
	void execDirect(sqlite3* db, const std::string& sql)
	{
		char* pErrMsg = nullptr;
		int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &pErrMsg);
		std::string errMsg(pErrMsg != nullptr ? pErrMsg : "");
		sqlite3_free(pErrMsg);
		if (rc != SQLITE_OK) Utility::throwException(db, rc, errMsg);
	}


	bool tableExists(sqlite3* db, const std::string& schema, const std::string& table)
	{
		std::string sql = "SELECT count(*) FROM " + schema +
			".sqlite_master WHERE type='table' AND name=:n";
		sqlite3_stmt* pStmt = nullptr;
		int rc = sqlite3_prepare_v2(db, sql.c_str(), -1, &pStmt, nullptr);
		if (rc == SQLITE_OK)
		{
			rc = sqlite3_bind_text(pStmt, 1, table.c_str(), static_cast<int>(table.size()), SQLITE_TRANSIENT);
			if (rc == SQLITE_OK) rc = sqlite3_step(pStmt);
		}
		bool found = (rc == SQLITE_ROW) && (sqlite3_column_int(pStmt, 0) > 0);
		sqlite3_finalize(pStmt); // no-op on the null statement left by a failed prepare
		if (rc != SQLITE_ROW && rc != SQLITE_DONE) Utility::throwException(db, rc);
		return found;
	}
}


bool MemoryDB::tryDetach(Poco::UInt32 shardId)
{
	std::string alias = "arc_" + Poco::NumberFormatter::format(shardId);
	InternalGuard guard;
	DbMutexGuard dbm(_memHandle);
	// The held connection mutex keeps other threads' statements from starting
	// or completing, so the observed state cannot change before the DETACH.
	const int txn = sqlite3_txn_state(_memHandle, alias.c_str());
	if (txn < 0)
		return true;  // not attached (e.g. detached out-of-band via
		              // session()); the end state holds, resync
	if (txn != SQLITE_TXN_NONE)
		return false; // a busy statement holds a transaction; defer
	execDirect(_memHandle, "DETACH DATABASE " + alias); // unexpected failures propagate
	return true;
}


bool MemoryDB::attachedShardBusy(Poco::UInt32 shardId)
{
	Poco::Mutex::ScopedLock al(_attachMutex);
	if (!_attached.contains(shardId)) return false;
	const std::string alias = "arc_" + Poco::NumberFormatter::format(shardId);
	DbMutexGuard dbm(_memHandle);
	return sqlite3_txn_state(_memHandle, alias.c_str()) > SQLITE_TXN_NONE;
}


MemoryDB::Install MemoryDB::installShardFile(Poco::UInt32 shardId, bool sealed,
	const std::string& tmpPath, const std::string& path)
{
	if (!sealed)
	{
		Poco::File(tmpPath).renameTo(path);
		return Install::DONE;
	}

	// A sealed shard attached through attachArchived() has its file open as
	// arc_<id>. Windows refuses to rename over an open file, and elsewhere the
	// attachment would go on reading the old one. The DETACH, the rename and
	// the ATTACH of the new file run under the connection mutex, so no
	// statement on session() runs in between and finds the alias missing;
	// _attachMutex keeps attachArchived() from attaching the old file meanwhile.
	Poco::Mutex::ScopedLock al(_attachMutex);
	auto at = _attached.find(shardId);
	if (at == _attached.end())
	{
		Poco::File(tmpPath).renameTo(path);
		return Install::DONE;
	}

	const std::string alias = "arc_" + Poco::NumberFormatter::format(shardId);
	const std::string attach = "ATTACH DATABASE " + quoteLit("file:" + path + "?mode=ro") + " AS " + alias;
	InternalGuard guard;
	DbMutexGuard dbm(_memHandle);
	const int txn = sqlite3_txn_state(_memHandle, alias.c_str());
	// A statement still reading the shard keeps it attached: the new file is
	// dropped, and the shard waits for a later flush.
	if (txn > SQLITE_TXN_NONE) return Install::BUSY;
	// txn < 0: detached out-of-band through session(); nothing to detach
	if (txn == SQLITE_TXN_NONE)
	{
		try
		{
			execDirect(_memHandle, "DETACH DATABASE " + alias);
		}
		catch (...)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").error(
				"shard %u not written, the flush fails: detaching %s for the rewrite failed: %s",
				shardId, alias, currentExceptionText());
			throw;
		}
	}

	try
	{
		Poco::File(tmpPath).renameTo(path);
	}
	catch (...)
	{
		// the old file is still in place: give its holders their alias back
		if (at->second > 0)
		{
			try
			{
				execDirect(_memHandle, attach);
			}
			catch (...)
			{
				Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
					"shard %u: attaching its old file as %s again failed, statements on %s find no such table: %s",
					shardId, alias, alias, currentExceptionText());
				_attached.erase(at);
			}
		}
		else _attached.erase(at);
		throw;
	}

	if (at->second == 0)
	{
		_attached.erase(at); // a deferred detach, now completed
		return Install::DONE;
	}
	try
	{
		execDirect(_memHandle, attach);
	}
	catch (...)
	{
		// its holders now see "no such table", as after deleteShard's force-detach
		Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
			"shard %u written, but attaching its new file as %s failed, statements on %s find no such table: %s",
			shardId, alias, alias, currentExceptionText());
		_attached.erase(at);
		return Install::DETACHED;
	}
	return Install::DONE;
}


void MemoryDB::sweepDetached()
{
	// Complete deferred detaches (refcount 0, see detachArchived). Failures
	// leave the entry for a later sweep; unexpected DETACH errors are not
	// propagated here because the sweep runs on behalf of unrelated
	// attach/detach calls.
	for (auto it = _attached.begin(); it != _attached.end(); )
	{
		bool detached = false;
		if (it->second == 0)
		{
			try { detached = tryDetach(it->first); }
			catch (const Poco::Exception&) { }
		}
		if (detached) it = _attached.erase(it);
		else ++it;
	}
}


std::string MemoryDB::attachArchived(Poco::UInt32 shardId)
{
	checkSession();

	// Coordination layers (also see the comment block on the mutex declarations
	// in MemoryDB.h):
	//   _attachMutex (recursive) serializes our own attach/detach/historyView
	//     calls against each other AND guards _attached. _attached is
	//     reference-counted (int per shard id) so concurrent callers pair their
	//     attach/detach correctly: the SQLite ATTACH happens on the first call,
	//     the DETACH on the last matching detach.
	//   _stateMutex (FastMutex) guards _shards (the metadata we look up below
	//     to resolve the shard id to a filename and confirm it is sealed).
	//   sqlite3_db_mutex (held during the ATTACH itself) blocks any concurrent
	//     sqlite3_step on _session, so user statements never see the connection
	//     in a half-attached state.
	Poco::Mutex::ScopedLock al(_attachMutex);

	std::string alias = "arc_" + Poco::NumberFormatter::format(shardId);
	auto it = _attached.find(shardId);
	// refcount 0 = deferred detach; the alias is still attached, reuse it
	if (it != _attached.end()) { ++it->second; return alias; }

	// reclaim attach slots held by deferred detaches before taking a new one
	sweepDetached();

	std::string file;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		for (const auto& s: _shards)
		{
			if (s.id == shardId)
			{
				if (!s.sealed) throw Poco::InvalidArgumentException("shard is not sealed");
				file = s.file;
				break;
			}
		}
	}
	if (file.empty()) throw Poco::NotFoundException("no such sealed shard");

	std::string path = Poco::Path(_dir, file).toString();
	{
		// InternalGuard suppresses our own trace callback for the ATTACH stmt;
		// without it onStatement would try to take _stateMutex on the same
		// thread - safe (we don't currently hold it) but pointless work.
		InternalGuard guard;
		DbMutexGuard dbm(_memHandle);
		execDirect(_memHandle, "ATTACH DATABASE " + quoteLit("file:" + path + "?mode=ro") + " AS " + alias);
	}
	_attached[shardId] = 1;
	return alias;
}


void MemoryDB::detachArchived(Poco::UInt32 shardId)
{
	checkSession();

	// SQLite refuses DETACH while the attached btree is in any transaction
	// state, and a busy statement - even one reading only main - holds read
	// transactions on all attached btrees while it steps, so under load the
	// window may never open. Retry briefly, then defer: refcount 0 keeps the
	// alias attached without an owner until sweepDetached(), deleteShard's
	// force-detach, or detachAllArchived completes the DETACH.
	// _attachMutex is released across the sleep so a deleteShard() waiting
	// on it (while holding _flushMutex) does not stall the flush IO loop.
	retryBriefly(BUSY_RETRY_ATTEMPTS, [this, shardId](bool last)
	{
		Poco::Mutex::ScopedLock al(_attachMutex);
		auto it = _attached.find(shardId);
		if (it == _attached.end()) return true;
		if (it->second > 1) { --it->second; return true; }
		// last detacher (refcount 1) or completing a deferred detach (0)
		if (tryDetach(shardId))
		{
			_attached.erase(it);
			return true;
		}
		if (last) it->second = 0; // defer the physical DETACH
		return false;
	});
}


void MemoryDB::deleteShard(Poco::UInt32 shardId)
{
	checkSession();
	Poco::Mutex::ScopedLock fl(_flushMutex);

	std::string file;
	RowidRanges ranges;
	TableRowids floors; // table -> end of the newest other sealed shard
	bool resident = false;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		const ShardInfo* shard = findShard(shardId);
		// Idempotent on a vanished shard: a concurrent retention sweep (or
		// another deleteShard) may have already dropped it between when the
		// caller sampled shards() and now. Silently return rather than throw
		// so user retention loops over a stale snapshot stay correct.
		if (shard == nullptr) return;
		if (!shard->sealed)
			throw Poco::InvalidArgumentException("cannot delete the active shard; seal it first");
		file = shard->file;
		ranges = shard->ranges;
		resident = shard->resident;
		for (const auto& s: _shards)
		{
			if (!s.sealed || s.id == shardId) continue;
			for (const auto& [table, range]: s.ranges)
			{
				Poco::Int64& f = floors[table];
				if (range.second > f) f = range.second;
			}
		}
	}

	// Force-detach if currently attached read-only. Bypass the reference count:
	// we are about to unlink the file, so any holder is going to break either
	// way; better to detach cleanly now than to leave the SQLite ATTACH
	// dangling on a deleted file. The shard's rows in main are removed before
	// the shard leaves the catalog: dropped first, its file would be gone while
	// the rows stay in memory, owned by no shard and never removed.
	// Both happen in one step under the connection mutex, after checking that
	// session() has no transaction open and no statement reads the alias, so
	// that either both happen or neither: a shard that is kept stays attached.
	// A busy session or alias is retried briefly and then reported as
	// TableLockedException with the shard left whole, so retention skips it.
	// Other errors propagate.
	Removal removal = Removal::DONE;
	retryBriefly(BUSY_RETRY_ATTEMPTS, [this, shardId, resident, &ranges, &floors, &removal](bool last)
	{
		Poco::Mutex::ScopedLock al(_attachMutex);
		DbMutexGuard dbm(_memHandle);
		const bool sessionBusy = resident && sqlite3_txn_state(_memHandle, "main") != SQLITE_TXN_NONE;
		const bool attached = _attached.contains(shardId);
		if (!sessionBusy && (!attached || tryDetach(shardId)))
		{
			_attached.erase(shardId);
			if (resident) removal = removeFromMemory(ranges, floors);
			// session() cannot have opened a transaction since the check
			if (removal == Removal::SESSION_BUSY)
				throw Poco::IllegalStateException("MemoryDB: session() became busy under the connection mutex");
			return true;
		}
		if (last)
		{
			throw TableLockedException("MemoryDB: shard " + Poco::NumberFormatter::format(shardId) + (sessionBusy ?
				" kept, its rows cannot be removed from memory while session() has a transaction open" :
				" kept, it is attached and a statement is reading it"));
		}
		return false;
	});

	int schemaVersion;
	std::vector<std::string> schemaLog;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		_shards.erase(std::remove_if(_shards.begin(), _shards.end(),
			[shardId](const ShardInfo& s) { return s.id == shardId; }),
			_shards.end());
		rebuildActiveLo();
		// A row left in memory for the numbering lies above every sealed range
		// now and is the active shard's, which the next flush saves; one at the
		// end of an empty newer range lies in no range and is not saved.
		if (removal == Removal::KEPT_NEWEST)
		{
			if (ShardInfo* a = activeShard(); a != nullptr) a->dirty = true;
			_dirty = true;
		}
		schemaVersion = _schemaVersion;
		schemaLog = _schemaLog;
	}

	writeCatalog(schemaVersion, schemaLog);

	if (!file.empty())
	{
		try { Poco::File(Poco::Path(_dir, file).toString()).remove(); }
		catch (...) {}
	}
}


MemoryDB::Removal MemoryDB::removeFromMemory(const RowidRanges& ranges, const TableRowids& floors)
{
	DbMutexGuard dbm(_memHandle);
	return removeRanges(ranges, floors, OnNumberingRisk::KEEP_NEWEST_ROW).outcome;
}


MemoryDB::RemovalResult MemoryDB::removeRanges(const RowidRanges& ranges, const TableRowids& floors,
	OnNumberingRisk onRisk)
{
	if (ranges.empty()) return {};

	// The rows are deleted on _persist so the update and trace hooks on
	// _session do not fire. Shared-cache locks are per table: while session()
	// has a transaction open - a write, or a statement still stepping over
	// main - the DELETE fails with SQLITE_LOCKED, which the busy timeout does
	// not cover. The connection mutex the caller holds keeps statements on
	// session() from starting or completing, so a session found free stays
	// free until the deletes are done.
	if (sqlite3_txn_state(_memHandle, "main") != SQLITE_TXN_NONE) return {Removal::SESSION_BUSY, {}};

	// The numbering of every table is settled before any row is deleted: one
	// table at risk keeps the whole shard, and deleting the other tables' rows
	// only to roll them back would cost a shard's worth of work at every flush.
	// The connection mutex the caller holds keeps the tables as they are from
	// these reads to the deletes.
	std::vector<std::pair<std::string, std::string> > deletes; // table -> WHERE
	bool keptNewest = false;
	std::vector<std::string> tables = userTables(_persist);
	for (const auto& [t, range]: ranges)
	{
		const auto& [lo, hi] = range;
		if (std::find(tables.begin(), tables.end(), t) == tables.end())
			continue; // dropped since the shard was sealed
		const std::string inRange = "rowid > " + Poco::NumberFormatter::format(lo) +
			" AND rowid <= " + Poco::NumberFormatter::format(hi);

		// The numbering of a table without AUTOINCREMENT needs a row above
		// the sealed ranges that remain (see the class documentation); when
		// none would stay, the range's newest row does.
		std::string where = inRange;
		if (auto f = floors.find(t); f != floors.end() && f->second > 0 && !isAutoincrement(t))
		{
			// The newest row outside the range: two seeks on the rowid, where
			// a NOT over the range would walk every row of it.
			Poco::Int64 above = 0;
			_persist << ("SELECT IFNULL(MAX(rowid), 0) FROM " + quoteIdent(t) +
				" WHERE rowid > " + Poco::NumberFormatter::format(hi)), into(above), now;
			if (above == 0)
			{
				_persist << ("SELECT IFNULL(MAX(rowid), 0) FROM " + quoteIdent(t) +
					" WHERE rowid <= " + Poco::NumberFormatter::format(lo)), into(above), now;
			}
			if (above < f->second)
			{
				// Even with no row of the range left, the next row would be
				// numbered inside the sealed ranges.
				if (onRisk == OnNumberingRisk::KEEP_SHARD) return {Removal::NUMBERING_AT_RISK, t};
				// A newer shard may hold an empty range (floor, floor] of the
				// table, so a row at the floor itself carries the numbering too.
				Poco::Int64 newest = 0;
				_persist << ("SELECT IFNULL(MAX(rowid), 0) FROM " + quoteIdent(t) +
					" WHERE " + inRange), into(newest), now;
				if (newest >= f->second)
				{
					keptNewest = true;
					where += " AND rowid < " + Poco::NumberFormatter::format(newest);
				}
			}
		}
		deletes.emplace_back(t, where);
	}

	_persist.begin();
	try
	{
		for (const auto& [table, where]: deletes)
		{
			_persist << ("DELETE FROM " + quoteIdent(table) + " WHERE " + where), now;

			// The shard is marked non-resident on the strength of this, so a
			// row left behind would be read twice by the history view.
			int left = 0;
			_persist << ("SELECT count(*) FROM " + quoteIdent(table) + " WHERE " + where),
				into(left), now;
			if (left != 0)
			{
				throw Poco::IllegalStateException("MemoryDB: " + Poco::NumberFormatter::format(left) +
					" row(s) of table '" + table + "' remain in memory after their removal");
			}
		}
		_persist.commit();
	}
	catch (...)
	{
		try { _persist.rollback(); } catch (...) {}
		throw;
	}
	return {keptNewest ? Removal::KEPT_NEWEST : Removal::DONE, {}};
}


bool MemoryDB::evictShard(Poco::UInt32 shardId)
{
	// The connection mutex is held from the look at the shard to the flag that
	// says its rows are gone: no statement on session() runs in between, so a
	// write to one of its rows cannot dirty the shard while the rows go, and
	// historyView(), which reads the flag under the same mutex, finds the shard
	// either in main or in its file.
	DbMutexGuard dbm(_memHandle);
	RowidRanges ranges;
	TableRowids floors;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		const ShardInfo* shard = findShard(shardId);
		if (shard == nullptr || !shard->sealed || !shard->resident || shard->dirty || shard->file.empty())
			return false;
		ranges = shard->ranges;
		for (const auto& [table, range]: ranges)
		{
			auto lo = _activeLo.find(table);
			floors[table] = (lo != _activeLo.end()) ? lo->second : 0;
		}
	}

	const auto [removal, atRisk] = removeRanges(ranges, floors, OnNumberingRisk::KEEP_SHARD);
	if (removal == Removal::SESSION_BUSY) _retryPending.store(true, std::memory_order_release);

	// A shard kept in memory is reported once per reason, so that an operator
	// sees when memory is not bounded; the flushes that keep it again are
	// reported at debug level only.
	bool changed = false;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		ShardInfo* shard = findShard(shardId);
		if (shard == nullptr) return false;
		if (removal == Removal::DONE)
		{
			shard->resident = false;
			return true;
		}
		changed = (shard->deferral != removal);
		shard->deferral = removal;
	}

	Poco::Logger& logger = Poco::Logger::get("Poco.Data.SQLite.MemoryDB");
	if (!changed && !logger.debug()) return false;
	const std::string text = (removal == Removal::SESSION_BUSY) ?
		Poco::format("shard %u stays in memory: a statement on session() has a transaction open; "
			"it leaves memory once the session is free", shardId) :
		Poco::format("shard %u stays in memory with the rows of all its tables: table '%s' has no row "
			"in the active shard yet, and the shard's rows carry its numbering; it leaves memory once "
			"'%s' gets a new row", shardId, atRisk, atRisk);
	if (changed) logger.information(text);
	else logger.debug(text);
	return false;
}


void MemoryDB::evictSealedShards()
{
	// With loadArchivedShards off, a sealed shard's rows leave the in-memory
	// tables once its file is written. A shard that cannot go yet (see the
	// loadArchivedShards documentation) stays resident and is tried again at
	// the next flush.
	if (_opts.loadArchivedShards) return;

	std::vector<Poco::UInt32> ids;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		for (const auto& s: _shards)
			if (s.sealed && s.resident && !s.dirty && !s.file.empty()) ids.push_back(s.id);
	}
	// The flush has already succeeded: a failure here leaves the shard resident
	// for the next flush and must not fail the flush itself.
	for (Poco::UInt32 id: ids)
	{
		try
		{
			static_cast<void>(evictShard(id));
		}
		catch (const Poco::Exception& e)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
				"shard %u kept in memory, removing its rows failed: %s", id, e.displayText());
		}
		catch (const std::exception& e)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
				"shard %u kept in memory, removing its rows failed: %s", id, std::string(e.what()));
		}
	}
}


std::size_t MemoryDB::deleteShards(const std::vector<Poco::UInt32>& ids)
{
	std::size_t dropped = 0;
	for (Poco::UInt32 id: ids)
	{
		try
		{
			deleteShard(id);
			++dropped;
		}
		catch (const TableLockedException& e)
		{
			_retryPending.store(true, std::memory_order_release);
			// Retried at every timer tick while session() stays busy: reported
			// once per shard, the retries at debug level only.
			bool first = false;
			{
				Poco::FastMutex::ScopedLock l(_stateMutex);
				if (ShardInfo* shard = findShard(id); shard != nullptr)
				{
					first = !shard->dropDeferred;
					shard->dropDeferred = true;
				}
			}
			Poco::Logger& logger = Poco::Logger::get("Poco.Data.SQLite.MemoryDB");
			if (first) logger.information(e.message() + "; retried later");
			else if (logger.debug()) logger.debug(e.message() + "; retried later");
		}
	}
	return dropped;
}


void MemoryDB::writeCatalog(int schemaVersion, const std::vector<std::string>& schemaLog,
	const TableRowids* pSequences)
{
	// Snapshot the shard list under the lock so the catalog write itself doesn't have
	// to hold _stateMutex (which would block hook callbacks for the duration).
	std::vector<ShardInfo> snapshot;
	Poco::UInt32 nextId;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		snapshot = _shards;
		nextId = _nextShardId;

		// A row that was moved out of a sealed shard is in memory only until
		// the shard it is in now has been written. Until then the catalog
		// keeps the range the sealed shard had: were the program to end, the
		// row would be found where it still is.
		for (const auto& m: _movedRows)
		{
			if (m.saved) continue;
			for (auto& s: snapshot)
			{
				if (!s.sealed || s.file != m.file) continue;
				auto r = s.ranges.find(m.table);
				if (r != s.ranges.end() && r->second.second < m.hi) r->second.second = m.hi;
			}
		}
	}

	_catalog.begin();
	try
	{
		_catalog << "DELETE FROM meta", now;
		_catalog << "DELETE FROM schema_log", now;
		_catalog << "DELETE FROM shards", now;
		_catalog << "DELETE FROM shard_ranges", now;

		std::string kCat("catalogVersion"), kSchema("schemaVersion"), kNext("nextShardId");
		Poco::Int64 vCat = MemoryDB_CATALOG_VERSION;
		Poco::Int64 vSchema = schemaVersion;
		Poco::Int64 vNext = nextId;
		_catalog << "INSERT INTO meta VALUES(?,?)", use(kCat), use(vCat), now;
		_catalog << "INSERT INTO meta VALUES(?,?)", use(kSchema), use(vSchema), now;
		_catalog << "INSERT INTO meta VALUES(?,?)", use(kNext), use(vNext), now;

		for (std::size_t v = 0; v < schemaLog.size(); ++v)
		{
			Poco::Int64 ver = static_cast<Poco::Int64>(v + 1);
			std::string ddl = schemaLog[v];
			_catalog << "INSERT INTO schema_log VALUES(?,?)", use(ver), use(ddl), now;
		}

		for (const auto& s: snapshot)
		{
			Poco::Int64 id = s.id, sealed = s.sealed ? 1 : 0;
			Poco::Int64 created = s.created.epochMicroseconds();
			Poco::Int64 sealedAt = s.sealedAt.epochMicroseconds();
			Poco::Int64 sv = s.schemaVersion, bytes = static_cast<Poco::Int64>(s.bytes);
			std::string file = s.file;
			_catalog << "INSERT INTO shards VALUES(?,?,?,?,?,?,?)",
				use(id), use(file), use(sealed), use(created), use(sealedAt), use(sv), use(bytes), now;
			for (const auto& r: s.ranges)
			{
				Poco::Int64 shardId = s.id, lo = r.second.first, hi = r.second.second;
				std::string tbl = r.first;
				_catalog << "INSERT INTO shard_ranges VALUES(?,?,?,?)",
					use(shardId), use(tbl), use(lo), use(hi), now;
			}
		}

		if (pSequences != nullptr)
		{
			_catalog << "DELETE FROM sequences", now;
			for (const auto& q: *pSequences)
			{
				std::string tbl = q.first;
				Poco::Int64 seq = q.second;
				_catalog << "INSERT INTO sequences VALUES(?,?)", use(tbl), use(seq), now;
			}
		}
		_catalog.commit();
	}
	catch (...)
	{
		_catalog.rollback();
		throw;
	}
}


std::size_t MemoryDB::enforceRetention()
{
	checkSession();
	Poco::Mutex::ScopedLock fl(_flushMutex);

	std::vector<ShardDescriptor> all = shards();
	std::vector<Poco::UInt32> drop;

	if (_opts.retentionMaxAge.totalMicroseconds() > 0)
	{
		Poco::Timestamp cutoff;
		cutoff -= _opts.retentionMaxAge.totalMicroseconds();
		for (const auto& d: all)
			if (d.sealed && d.sealedAt < cutoff) drop.push_back(d.id);
	}

	if (_opts.retentionMaxBytes > 0)
	{
		Poco::UInt64 total = 0;
		for (const auto& d: all) total += d.bytes;
		for (const auto& d: all)
		{
			if (total <= _opts.retentionMaxBytes) break;
			if (d.sealed) { drop.push_back(d.id); total -= d.bytes; }
		}
	}

	std::sort(drop.begin(), drop.end());
	drop.erase(std::unique(drop.begin(), drop.end()), drop.end());

	// Always-on SQLITE_LIMIT_ATTACHED backstop on total shard count.
	// attachAllArchived and wide-range historyView depend on this. The active
	// shard is `main` (no attach slot), POCO's `sys` attach takes 1 slot,
	// leaving `cap-1` slots for arc_<id> attached sealed shards - so `cap`
	// total shards fits the SQLite limit exactly. When the backstop fires,
	// log a warning so the operator can either configure age/bytes retention
	// or raise SQLITE_LIMIT_ATTACHED on session() to avoid the auto-drop.
	const std::size_t cap = static_cast<std::size_t>(
		sqlite3_limit(_memHandle, SQLITE_LIMIT_ATTACHED, -1));
	std::size_t capDropCount = 0;
	if (all.size() > drop.size() && (all.size() - drop.size()) > cap)
	{
		std::size_t excess = all.size() - drop.size() - cap;
		std::set<Poco::UInt32> already(drop.begin(), drop.end());
		for (const auto& d: all)
		{
			if (excess == 0) break;
			if (d.sealed && !already.contains(d.id))
			{
				drop.push_back(d.id);
				--excess;
				++capDropCount;
			}
		}
	}

	if (capDropCount > 0)
	{
		Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
			"dropped %z oldest sealed shard(s) to stay within "
			"SQLITE_LIMIT_ATTACHED (%z). Raise Options::shardMaxBytes so seals "
			"fire less often, set Options::retentionMaxAge or retentionMaxBytes "
			"to drop older shards proactively, or raise SQLITE_LIMIT_ATTACHED "
			"via sqlite3_limit() on session() before adding workload.",
			capDropCount, cap);
	}

	std::sort(drop.begin(), drop.end());
	drop.erase(std::unique(drop.begin(), drop.end()), drop.end());
	return deleteShards(drop);
}


std::size_t MemoryDB::dropOlderThan(const Poco::Timestamp& cutoff)
{
	checkSession();
	Poco::Mutex::ScopedLock fl(_flushMutex);
	std::vector<Poco::UInt32> drop;
	for (const auto& d: shards())
		if (d.sealed && d.sealedAt < cutoff) drop.push_back(d.id);
	return deleteShards(drop);
}


std::size_t MemoryDB::dropToFit(Poco::UInt64 maxTotalBytes)
{
	checkSession();
	Poco::Mutex::ScopedLock fl(_flushMutex);
	std::vector<ShardDescriptor> all = shards();
	Poco::UInt64 total = 0;
	for (const auto& d: all) total += d.bytes;
	std::vector<Poco::UInt32> drop;
	for (const auto& d: all)
	{
		if (total <= maxTotalBytes) break;
		if (d.sealed) { drop.push_back(d.id); total -= d.bytes; }
	}
	return deleteShards(drop);
}


void MemoryDB::attachAllArchived()
{
	checkSession();
	Poco::Mutex::ScopedLock al(_attachMutex);
	std::vector<Poco::UInt32> ids = archivedShardIds();
	for (auto id: ids) attachArchived(id); // attachArchived is no-op-safe if already attached
}


std::string MemoryDB::historyView(const std::string& table)
{
	checkSession();
	Poco::Mutex::ScopedLock al(_attachMutex);
	if (_opts.loadArchivedShards)
	{
		std::string viewName = table + "_history";
		InternalGuard guard;
		DbMutexGuard dbm(_memHandle);
		execDirect(_memHandle, "DROP VIEW IF EXISTS " + quoteIdent(viewName));
		execDirect(_memHandle, "CREATE TEMP VIEW " + quoteIdent(viewName) +
			" AS SELECT * FROM main." + quoteIdent(table));
		return viewName;
	}

	std::vector<Poco::UInt32> attachedIds;
	for (const auto& kv: _attached) attachedIds.push_back(kv.first);
	std::sort(attachedIds.begin(), attachedIds.end());
	return buildHistoryView(table, attachedIds);
}


std::string MemoryDB::historyView(const std::string& table,
	const Poco::Timestamp& from, const Poco::Timestamp& to)
{
	checkSession();
	Poco::Mutex::ScopedLock al(_attachMutex);
	if (_opts.loadArchivedShards) return historyView(table);

	std::vector<ShardDescriptor> all = shards();
	std::vector<Poco::UInt32> matching;
	for (const auto& d: all)
	{
		if (!d.sealed) continue;
		// shard data window = [createdAt, sealedAt]; intersects [from, to] iff
		// createdAt <= to && sealedAt >= from
		if (d.createdAt <= to && d.sealedAt >= from)
			matching.push_back(d.id);
	}

	int maxAttached = sqlite3_limit(_memHandle, SQLITE_LIMIT_ATTACHED, -1) - 1;
	if (maxAttached < 1) maxAttached = 1;
	if (static_cast<int>(matching.size()) > maxAttached)
	{
		throw Poco::RangeException(
			"historyView time range spans " + Poco::NumberFormatter::format(matching.size()) +
			" shards; the connection can have at most " + Poco::NumberFormatter::format(maxAttached) +
			" attached simultaneously. Narrow the range or query in batches.");
	}

	// These attaches are released by detachAllArchived(), not detachArchived():
	// the _attached refcount is intentionally left unbalanced so repeated range
	// queries keep the matching shards (and their page caches) attached. Pairing
	// each with a detachArchived() would leave the refcount above 0.
	for (auto id: matching) attachArchived(id); // recursive _attachMutex -> safe

	return buildHistoryView(table, matching);
}


std::string MemoryDB::buildHistoryView(const std::string& table,
	const std::vector<Poco::UInt32>& shardIds)
{
	std::string viewName = table + "_history";

	// Holding the SQLite connection mutex makes the whole "probe shards + drop
	// old view + create new view" sequence atomic vs concurrent user steps.
	// Without it a user's SELECT FROM <table>_history could see the view mid
	// drop-and-recreate and fail with "no such table".
	InternalGuard guard;
	DbMutexGuard dbm(_memHandle);

	// Virtual tables live whole in the active shard; copies in archived shard
	// files are stale, so their history view is just the base table.
	bool isVirtual = false;
	std::map<Poco::UInt32, std::pair<Poco::Int64, Poco::Int64> > ranges; // shard id -> the table's (lo, hi]
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		isVirtual = _virtualNames.contains(table);
		for (const auto& s: _shards)
		{
			auto r = s.ranges.find(table);
			if (s.sealed && r != s.ranges.end()) ranges[s.id] = r->second;
		}
	}

	// An attached shard is always read from its file, and its range is left
	// out of the base table. The view so reads each row once whether the
	// shard's rows are still in main or have left it, and stays right when a
	// flush moves them out after it was built. Only the shard's own range is
	// read from the file: a row moved to another shard can linger there until
	// it is purged.
	std::string archives;
	std::string excluded;
	if (!isVirtual) for (auto id: shardIds)
	{
		auto r = ranges.find(id);
		if (r == ranges.end()) continue;
		std::string alias = "arc_" + Poco::NumberFormatter::format(id);
		if (tableExists(_memHandle, alias, table))
		{
			const std::string inRange = "(rowid > " + Poco::NumberFormatter::format(r->second.first) +
				" AND rowid <= " + Poco::NumberFormatter::format(r->second.second) + ")";
			archives += " UNION ALL SELECT * FROM " + alias + "." + quoteIdent(table) + " WHERE " + inRange;
			excluded += (excluded.empty() ? "" : " OR ") + inRange;
		}
	}
	std::string sql = "SELECT * FROM main." + quoteIdent(table);
	if (!excluded.empty()) sql += " WHERE NOT (" + excluded + ")";
	sql += archives;

	execDirect(_memHandle, "DROP VIEW IF EXISTS " + quoteIdent(viewName));
	execDirect(_memHandle, "CREATE TEMP VIEW " + quoteIdent(viewName) + " AS " + sql);
	return viewName;
}


void MemoryDB::copyVirtualTables(const std::string& filePath, const std::string& alias,
	bool intoFile, const std::vector<std::string>& vtabs)
{
	// Virtual tables are copied whole through the module's xUpdate (which also
	// rebuilds the shadow tables), always on _persist with the file attached:
	// instantiating a shared-cache virtual table on a transient connection
	// leaves a dangling VTable after DETACH + close (SQLite does not
	// disconnect vtabs of a detached schema) - a use-after-free when the
	// schema is finally cleared. An attached file schema dies at DETACH while
	// _persist is alive. The _session mutex is held so the copy sees only
	// statement-boundary state; read_uncommitted on _persist could otherwise
	// capture a torn multi-shadow-table snapshot mid-INSERT.
	if (vtabs.empty()) return;

	DbMutexGuard dbm(_memHandle);
	_persist << ("ATTACH DATABASE " + quoteLit(filePath) + " AS " + alias), now;
	try
	{
		// reading from the file: only tables present on both sides
		std::vector<std::string> src = intoFile ? vtabs : virtualTables(_persist, alias);
		const std::string dst = intoFile ? alias : std::string("main");
		const std::string from = intoFile ? std::string("main") : alias;
		for (const auto& vt: src)
		{
			if (std::find(vtabs.begin(), vtabs.end(), vt) == vtabs.end()) continue;
			ColumnCopy cc = columnCopy(_persist, vt, true);
			std::string sql = "INSERT INTO " + dst + "." + quoteIdent(vt);
			if (!cc.insertCols.empty()) sql += " " + cc.insertCols;
			sql += " SELECT " + cc.selectList + " FROM " + from + "." + quoteIdent(vt);
			_persist << sql, now;
		}
	}
	catch (...)
	{
		try { _persist << ("DETACH DATABASE " + alias), now; } catch (...) {}
		throw;
	}
	_persist << ("DETACH DATABASE " + alias), now;
}


void MemoryDB::detachAllArchived()
{
	// Force-detach every currently-attached shard regardless of reference
	// count. Caller is responsible for ensuring no other thread still relies
	// on these aliases (the docstring above says "useful after a burst of
	// history queries to release the per-shard SQLite page caches").
	checkSession();
	Poco::Mutex::ScopedLock al(_attachMutex);
	std::vector<Poco::UInt32> ids;
	for (const auto& kv: _attached) ids.push_back(kv.first);
	for (auto id: ids)
	{
		std::string alias = "arc_" + Poco::NumberFormatter::format(id);
		try
		{
			{
				InternalGuard guard;
				DbMutexGuard dbm(_memHandle);
				execDirect(_memHandle, "DETACH DATABASE " + alias);
			}
			_attached.erase(id);
		}
		catch (...) {} // DETACH failed; leave _attached entry alone so it stays
		               // consistent with SQLite and a future detach can retry
	}
}


//
// change detection (SQLite callbacks -> instance methods, on the user thread)
//
int MemoryDB::traceCallback(unsigned type, void* ctx, void* /*p*/, void* x)
{
	if (type == SQLITE_TRACE_STMT && ctx != nullptr && x != nullptr)
	{
		const char* sql = static_cast<const char*>(x);
		try { static_cast<MemoryDB*>(ctx)->onStatement(sql); }
		catch (...) {}
	}
	else if (type == SQLITE_TRACE_CLOSE && ctx != nullptr)
	{
		// session() is closing the connection the hooks are on
		static_cast<MemoryDB*>(ctx)->_memClosed.store(true, std::memory_order_release);
	}
	return 0;
}


void MemoryDB::updateCallback(void* ctx, int op, const char* /*db*/, const char* table, long long row)
{
	if (ctx != nullptr && table != nullptr)
	{
		try { static_cast<MemoryDB*>(ctx)->onRowChange(op, table, static_cast<Poco::Int64>(row)); }
		catch (...) {}
	}
}


void MemoryDB::onStatement(const char* sql)
{
	if (sql == nullptr || !*sql) return;
	if (t_inInternal) return;  // SQL issued by MemoryDB's own bookkeeping, not a user write

	// Skip leading whitespace and SQL comments so the keyword we sample below
	// is the actual first keyword. SQLite emits trace strings beginning with
	// "--" for trigger subprograms; the old single-char "if (sql[0] == '-')"
	// also matched any user statement that began with a "--" comment, letting
	// it bypass the WITHOUT-ROWID rejection. /* ... */ and -- ... \n forms
	// are both handled here. If the statement is comment-only, bail.
	const char* p = sql;
	while (*p)
	{
		while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
		if (p[0] == '-' && p[1] == '-')
		{
			p += 2;
			while (*p && *p != '\n') ++p;
		}
		else if (p[0] == '/' && p[1] == '*')
		{
			p += 2;
			while (*p && !(p[0] == '*' && p[1] == '/')) ++p;
			if (*p) p += 2;
		}
		else break;
	}
	if (!*p) return;
	sql = p;

	std::string kw = firstKeyword(sql);

	// Reads + transaction control: no state change, no parse, no dirty-marking.
	if (kw == "SELECT" || kw == "PRAGMA" || kw == "EXPLAIN" || kw == "WITH" ||
		kw == "BEGIN" || kw == "COMMIT" || kw == "END" || kw == "ROLLBACK" ||
		kw == "SAVEPOINT" || kw == "RELEASE")
		return;

	// WITHOUT ROWID is prohibited; check independently of the parser (it may not accept the clause).
	// Set _poisoned first (noexcept) so that even if the string assignment that follows
	// throws bad_alloc, throwIfRejected() will still surface the failure on the next call -
	// L4 in the threading review. SQLite has already executed the statement by the time
	// the trace hook fires, so silently letting it slide would leave a corrupt shard model.
	if (kw == "CREATE" && mentionsWithoutRowid(sql))
	{
		_poisoned.store(true, std::memory_order_release);
		static const std::string kMsg = "MemoryDB does not support WITHOUT ROWID tables";
		try
		{
			Poco::FastMutex::ScopedLock l(_stateMutex);
			if (_rejected.empty()) _rejected = kMsg;
		}
		catch (...) {} // _poisoned is already set; throwIfRejected uses the static fallback
		return;
	}

	// Hot-path writes (INSERT/UPDATE/REPLACE): per-row dirtying is done by the
	// update hook with exact (table, rowid). The parser would only give us a
	// table name we don't need - skip it entirely. POCO's Statement already
	// parses every statement once; this avoids parsing a second time.
	if (kw == "INSERT" || kw == "UPDATE" || kw == "REPLACE")
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		_dirty = true;
		_lastChange.update();
		return;
	}

	bool wrote = false;
	bool classified = false;

	hsql::SQLParserResult result;
	if (hsql::SQLParser::parse(sql, &result) && result.isValid())
	{
		classified = true;
		for (std::size_t i = 0; i < result.size(); ++i)
		{
			const hsql::SQLStatement* st = result.getStatement(i);
			switch (st->type())
			{
			case hsql::kStmtInsert:
			case hsql::kStmtUpdate:
				wrote = true; // per-row dirtying handled by the update hook
				break;

			case hsql::kStmtDelete:
			{
				const auto* d = static_cast<const hsql::DeleteStatement*>(st);
				wrote = true;
				if (d->expr == nullptr && d->tableName != nullptr)
				{
					// truncate optimization: the update hook does not fire
					Poco::FastMutex::ScopedLock l(_stateMutex);
					markTableDirty(d->tableName);
				}
				break;
			}

			case hsql::kStmtCreate:
			{
				const auto* c = static_cast<const hsql::CreateStatement*>(st);
				// Backstop for statements that bypassed operator<<: a table
				// in a shadow namespace would silently vanish from
				// persistence, and SQLite has already executed the CREATE.
				if (c->type == hsql::kCreateTable && c->tableName != nullptr
					&& collidesWithVirtualPrefix(c->tableName))
				{
					_poisoned.store(true, std::memory_order_release);
					static const std::string kMsg =
						"MemoryDB: table name collides with a virtual table's shadow-table namespace";
					try
					{
						Poco::FastMutex::ScopedLock l(_stateMutex);
						if (_rejected.empty()) _rejected = kMsg;
					}
					catch (...) {} // _poisoned is already set
					return;
				}
				onDDL(sql, (c->type == hsql::kCreateTable) ? c->tableName : nullptr);
				wrote = true;
				break;
			}

			case hsql::kStmtDrop:
			{
				const auto* d = static_cast<const hsql::DropStatement*>(st);
				onDDL(sql, (d->type == hsql::kDropTable) ? d->name : nullptr);
				wrote = true;
				break;
			}

			case hsql::kStmtAlter:
			{
				const auto* a = static_cast<const hsql::AlterStatement*>(st);
				onDDL(sql, a->name);
				wrote = true;
				break;
			}

			default:
				break;
			}
		}
	}

	if (!classified)
	{
		// The parser could not handle this SQL (uncommon - SQLite-specific syntax it
		// doesn't yet support). Fall back to first-keyword classification so a write
		// still marks the db dirty; we just can't extract a table name from DDL.
		if (kw == "INSERT" || kw == "UPDATE" || kw == "DELETE" || kw == "REPLACE")
		{
			wrote = true;
		}
		else if (kw == "CREATE" || kw == "DROP" || kw == "ALTER")
		{
			onDDL(sql, nullptr);
			wrote = true;
		}
	}

	if (wrote)
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		_dirty = true;
		_lastChange.update();
	}
}


void MemoryDB::onDDL(const char* sql, const char* table)
{
	// Normalize CREATE/DROP to their idempotent forms so replays of _schemaLog
	// (both at load() time on a fresh _persist and at migrateShardFile() time
	// on a partially-migrated shard) are safe to run more than once.
	std::string normalized = addIfExistsClause(sql);

	Poco::FastMutex::ScopedLock l(_stateMutex);
	CreateTarget ct = parseCreateTarget(sql);
	// Backstop for a CREATE VIRTUAL TABLE that bypassed operator<< and claims
	// existing tables into its shadow namespace: those tables would silently
	// vanish from persistence, and SQLite has already executed the CREATE.
	// The forward direction (a plain CREATE TABLE inside an existing shadow
	// namespace) is poisoned in onStatement(); this is the reverse one. No SQL
	// can run here (trace-hook context), so the check uses _tableNames.
	if (ct.valid && ct.isVirtual && ct.object == "table")
	{
		const std::string prefix = ct.name + "_";
		auto it = _tableNames.lower_bound(prefix);
		if (it != _tableNames.end() && it->starts_with(prefix))
		{
			_poisoned.store(true, std::memory_order_release);
			static const std::string kMsg =
				"MemoryDB: virtual table name claims existing tables in its shadow-table namespace";
			try { if (_rejected.empty()) _rejected = kMsg; } catch (...) {} // _poisoned is already set
			return;
		}
	}
	// push_back BEFORE ++_schemaVersion so a bad_alloc on vector growth leaves
	// _schemaVersion consistent with _schemaLog.size(). If we incremented first
	// and push_back threw, the catalog write at the next flush would persist
	// schemaVersion=N+1 with only N log entries; on restart migrateShardFile
	// would bump shard.schemaVersion past the missing DDL and lose it
	// permanently. push_back is the only operation here that can throw.
	_schemaLog.push_back(std::move(normalized));
	++_schemaVersion;
	_columnCopyCache.clear();
	// Track table names for shadow-prefix checks (both directions) and
	// historyView. An unclassified DROP (table == nullptr) can leave a stale
	// entry, which only over-rejects (or, for the reverse backstop above,
	// poisons) until the next reopen.
	if (ct.valid && ct.isVirtual && ct.object == "table") _virtualNames.insert(ct.name);
	else if (ct.valid && !ct.isVirtual && ct.object == "table") _tableNames.insert(ct.name);
	else if (table != nullptr && firstKeyword(sql) == "DROP")
	{
		_virtualNames.erase(table);
		_tableNames.erase(table);
	}
	if (table != nullptr) markTableDirty(table);
	else if (ShardInfo* a = activeShard(); a != nullptr) a->dirty = true;
}


void MemoryDB::onRowChange(int op, const char* table, Poco::Int64 row)
{
	Poco::FastMutex::ScopedLock l(_stateMutex);
	_dirty = true;
	_lastChange.update();
	ShardInfo* s = owningShard(table, row);
	if (s == nullptr) return;
	// The active shard saves only the rowids above every sealed range of the
	// table; one at or below them that no sealed shard holds, the range of a
	// deleted shard, is saved by none.
	bool orphan = false;
	if (!s->sealed)
	{
		if (auto lo = _activeLo.find(table); lo != _activeLo.end()) orphan = (row <= lo->second);
	}
	if ((s->sealed && !s->resident) || orphan)
	{
		// The row falls into the range of a sealed shard whose rows are on disk
		// only, which cannot be rebuilt from memory, or into no shard at all, so
		// it has no shard to be saved in. SQLite has already made the change;
		// all that is left is to refuse to go on.
		if (op == SQLITE_INSERT)
		{
			_poisoned.store(true, std::memory_order_release);
			try
			{
				if (_rejected.empty())
				{
					_rejected = "MemoryDB: a row inserted into table '" + std::string(table) +
						"' has rowid " + Poco::NumberFormatter::format(row) + (orphan ?
						", which lies below the active shard's range and in no archived shard" :
						", which belongs to an archived shard that is not loaded");
				}
			}
			catch (...) {} // _poisoned is already set
		}
		if (!orphan) return;
	}
	s->dirty = true;
}


//
// flush
//
void MemoryDB::onTimer(Poco::Timer&)
{
	if (_poisoned.load(std::memory_order_acquire)) return;
	if (_memClosed.load(std::memory_order_acquire)) return; // nothing can be flushed (see session())
	bool go = false;
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		if (_dirty)
		{
			Poco::Timestamp now;
			Poco::Timestamp::TimeDiff idleUs = _opts.idleInterval.totalMicroseconds();
			Poco::Timestamp::TimeDiff maxUs = _opts.maxFlushInterval.totalMicroseconds();
			bool idle = (now - _lastChange) >= idleUs;
			bool maxed = maxUs > 0 && (now - _lastFlush) >= maxUs;
			go = idle || maxed || _sealRequested;
		}
	}
	if (go)
	{
		try { doFlush(); }
		catch (...) {}
	}
	else if (_retryPending.load(std::memory_order_acquire))
	{
		try
		{
			retryDeferredRemovals();
		}
		catch (const Poco::Exception& e)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
				"retrying the deferred shard removals failed, the next flush tries again: %s", e.displayText());
		}
		catch (const std::exception& e)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
				"retrying the deferred shard removals failed, the next flush tries again: %s", std::string(e.what()));
		}
		catch (...)
		{
			Poco::Logger::get("Poco.Data.SQLite.MemoryDB").warning(
				"retrying the deferred shard removals failed, the next flush tries again");
		}
	}
}


void MemoryDB::retryDeferredRemovals()
{
	// A removal deferred because session() was busy is otherwise retried only
	// by the next flush, and with nothing written since, there would be none.
	// The retry leaves _flushing alone: a flush() that comes in meanwhile waits
	// for _flushMutex and then flushes, instead of returning at once. While a
	// flush or another removal holds the mutex, the retry is left to them.
	checkSession();
	Poco::Mutex::ScopedLockWithUnlock fl(_flushMutex, std::try_to_lock);
	if (!fl.ownsLock()) return;
	_retryPending.store(false, std::memory_order_release);
	evictSealedShards();
	enforceRetention(); // an error is logged by onTimer()
}


void MemoryDB::flush()
{
	doFlush();
}


MemoryDB::ShardInfo* MemoryDB::activeShard()
{
	for (auto& s: _shards)
		if (!s.sealed) return &s;
	return nullptr;
}


MemoryDB::ShardInfo* MemoryDB::findShard(Poco::UInt32 shardId)
{
	auto it = std::find_if(_shards.begin(), _shards.end(),
		[shardId](const ShardInfo& s) { return s.id == shardId; });
	return (it != _shards.end()) ? &*it : nullptr;
}


MemoryDB::ShardInfo* MemoryDB::owningShard(const std::string& table, Poco::Int64 row)
{
	// Common case: insert/update of a row newer than any sealed shard's hi.
	// Cached _activeLo[table] = max(over sealed shards) ranges[table].hi, so the
	// branch resolves in O(1) without scanning shards.
	auto loIt = _activeLo.find(table);
	Poco::Int64 lo = (loIt != _activeLo.end()) ? loIt->second : 0;

	ShardInfo* active = nullptr;
	if (row > lo)
	{
		for (auto& s: _shards) if (!s.sealed) { active = &s; break; }
		return active;
	}

	// Rare case: row falls inside a sealed shard's range. Linear scan.
	for (auto& s: _shards)
	{
		if (!s.sealed) { active = &s; continue; }
		auto it = s.ranges.find(table);
		if (it != s.ranges.end() && row > it->second.first && row <= it->second.second)
			return &s;
	}
	return active;
}


void MemoryDB::rebuildActiveLo()
{
	// caller holds _stateMutex
	_activeLo.clear();
	for (const auto& s: _shards)
	{
		if (!s.sealed) continue;
		for (const auto& r: s.ranges)
		{
			auto it = _activeLo.find(r.first);
			if (it == _activeLo.end() || r.second.second > it->second)
				_activeLo[r.first] = r.second.second;
		}
	}
}


void MemoryDB::markTableDirty(const std::string& table)
{
	// Mark every in-memory shard that owns rows of this table. The active shard always
	// owns the open range; sealed shards are relevant only when held in memory.
	for (auto& s: _shards)
	{
		if (!s.sealed) { s.dirty = true; continue; }
		if (!_opts.loadArchivedShards) continue;
		if (s.ranges.contains(table)) s.dirty = true;
	}
}


Poco::Int64 MemoryDB::maxRowid(const std::string& table)
{
	Poco::Int64 mx = 0;
	_persist << ("SELECT IFNULL(MAX(rowid),0) FROM " + quoteIdent(table)), into(mx), now;
	return mx;
}


std::vector<std::string> MemoryDB::userTables(Session& s)
{
	// Virtual tables are persisted whole (copyVirtualTables), not by rowid
	// range; shadow tables are module-managed and never user tables.
	std::vector<std::string> tables;
	s << ("SELECT t.name FROM pragma_table_list t "
		"WHERE t.schema='main' AND t.type='table' AND t.name NOT LIKE 'sqlite_%' "
		"AND " + shadowExclusion("main", "t.name")), into(tables), now;
	return tables;
}


std::vector<std::string> MemoryDB::virtualTables(Session& s, const std::string& schema)
{
	std::vector<std::string> tables;
	s << ("SELECT name FROM pragma_table_list WHERE schema=" + quoteLit(schema) +
		" AND type='virtual' AND name NOT LIKE 'sqlite_%'"), into(tables), now;
	return tables;
}


void MemoryDB::maybeSeal(const std::vector<std::string>& tables,
	const TableRowids& maxRowids)
{
	// caller holds _stateMutex; tables/maxRowids were sampled on _persist by the
	// caller WITHOUT holding _stateMutex. Issuing SQL on _persist here would
	// deadlock against the trace hook on the user thread, which acquires
	// _stateMutex while SQLite holds its shared-cache mutex (classic A->B / B->A
	// inversion confirmed by TSan).
	ShardInfo* a = activeShard();
	if (a == nullptr) return;

	Poco::Timestamp now;
	bool seal = _sealRequested;
	if (_opts.shardMaxBytes > 0 && a->bytes >= _opts.shardMaxBytes) seal = true;
	if (_opts.shardMaxAge.totalMicroseconds() > 0 &&
		(now - a->created) >= _opts.shardMaxAge.totalMicroseconds()) seal = true;
	if (!seal) return;

	// freeze the active shard's per-table ranges (a is not yet sealed -> excluded below)
	RowidRanges frozen;
	for (const auto& t: tables)
	{
		Poco::Int64 lo = 0;
		for (const auto& s: _shards)
		{
			if (s.sealed)
			{
				auto it = s.ranges.find(t);
				if (it != s.ranges.end() && it->second.second > lo) lo = it->second.second;
			}
		}
		auto mi = maxRowids.find(t);
		Poco::Int64 hi = (mi != maxRowids.end()) ? mi->second : 0;
		frozen[t] = std::make_pair(lo, hi);
	}

	a->ranges = frozen;
	a->sealed = true;
	a->sealedAt.update();
	a->dirty = true;

	// the newly-sealed shard may extend _activeLo for any of its tables
	for (const auto& r: frozen)
	{
		auto it = _activeLo.find(r.first);
		if (it == _activeLo.end() || r.second.second > it->second)
			_activeLo[r.first] = r.second.second;
	}

	ShardInfo na;
	na.id = _nextShardId++;
	na.created.update();
	na.sealed = false;
	// Mark na dirty so the current flush includes it. Writes that landed on
	// _session between the caller's maxRowids sample and lock acquisition
	// inserted rows with rowid > maxRowids[t]; those rows belong to na, not
	// to the freshly-sealed shard. Forcing na into the current flush's plan
	// makes its open-range slice (rowid > lo) capture them via SELECT
	// MAX(rowid) in heavy IO. Without this, the gap rows would not be picked
	// up until something else dirtied na on a later cycle.
	na.dirty = true;
	na.schemaVersion = _schemaVersion;
	_shards.push_back(na); // invalidates 'a'
	_sealRequested = false;
}


void MemoryDB::doFlush(bool allowSeal)
{
	checkSession();

	// Skip-if-busy gate: if another doFlush is in progress (timer, user, or
	// destructor), bail immediately rather than queue up on _flushMutex. The
	// in-progress flush will persist everything written before it started; this
	// caller's writes (if any) will land at the next flush. flush()'s contract
	// covers this: callers who need durability loop on dirty().
	bool expected = false;
	if (!_flushing.compare_exchange_strong(expected, true))
		return;
	struct Releaser
	{
		std::atomic<bool>& flag;
		~Releaser() { flag.store(false); }
	} releaser{_flushing};

	Poco::Mutex::ScopedLock fl(_flushMutex);

	// Sample _persist BEFORE taking _stateMutex. Holding _stateMutex across
	// SQL on _persist would deadlock against the trace hook (user thread holds
	// SQLite's shared-cache mutex during sqlite3_step and calls onStatement,
	// which grabs _stateMutex). _flushMutex serializes doFlush calls; any
	// concurrent writes on _session during this sampling land in the
	// open-range slice of the new active shard (see maybeSeal note).
	std::vector<std::string> tables = userTables(_persist);
	std::vector<std::string> vtabs = virtualTables(_persist);
	TableRowids maxRowids;
	for (const auto& t: tables) maxRowids[t] = maxRowid(t);

	struct Slice { std::string table; Poco::Int64 lo; Poco::Int64 hi; bool open; };
	struct Plan { std::size_t idx; std::string finalName; std::vector<Slice> slices; bool copyVtabs = false; };
	std::vector<Plan> writes;
	std::vector<std::size_t> migrates;
	int schemaVersion = 0;
	std::vector<std::string> schemaLog;

	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		if (_poisoned.load(std::memory_order_acquire))
			throw Poco::NotImplementedException(_rejected.empty() ?
				std::string("MemoryDB rejected a prohibited operation") : _rejected);

		if (allowSeal) maybeSeal(tables, maxRowids);
		schemaVersion = _schemaVersion;
		schemaLog = _schemaLog;

		for (std::size_t i = 0; i < _shards.size(); ++i)
		{
			ShardInfo& s = _shards[i];
			bool inMemory = !s.sealed || _opts.loadArchivedShards;
			bool needSchema = s.schemaVersion < schemaVersion;
			bool needData = s.dirty;
			if (needData && s.sealed && !s.resident)
			{
				// Its rows are on disk only: rebuilding the file from memory
				// would write it without them.
				s.dirty = false;
				needData = false;
			}

			if (needData || (needSchema && inMemory))
			{
				Plan p;
				p.idx = i;
				p.finalName = s.file.empty() ? shardPath(s.id, s.created) : s.file;
				if (!s.sealed)
				{
					for (const auto& t: tables)
					{
						Poco::Int64 lo = 0;
						for (const auto& o: _shards)
						{
							if (o.sealed)
							{
								auto it = o.ranges.find(t);
								if (it != o.ranges.end() && it->second.second > lo) lo = it->second.second;
							}
						}
						p.slices.push_back({t, lo, 0, true});
					}
					// virtual tables are written whole, and only into the
					// active shard (no rowid-range partitioning)
					p.copyVtabs = true;
				}
				else
				{
					for (const auto& r: s.ranges)
					{
						bool inMain = false;
						for (const auto& t: tables) if (t == r.first) { inMain = true; break; }
						if (inMain) p.slices.push_back({r.first, r.second.first, r.second.second, false});
					}
				}
				writes.push_back(p);
				s.dirty = false;
			}
			else if (needSchema && !inMemory)
			{
				migrates.push_back(i);
			}
		}
	}

	// heavy IO without the state lock (flushes are serialized by _flushMutex)
	bool ok = true;
	bool putOff = false; // a planned write waits for a later flush
	std::vector<std::pair<std::size_t, std::pair<std::string, Poco::UInt64> > > written; // idx -> (file, bytes)
	std::vector<std::pair<std::size_t, RowidRanges > > newRanges;

	for (const auto& p: writes)
	{
		Poco::UInt32 shardId = 0;
		bool sealed = false;
		{
			Poco::FastMutex::ScopedLock l(_stateMutex);
			shardId = _shards[p.idx].id;
			sealed = _shards[p.idx].sealed;
		}

		try
		{
			// A statement reads the attached shard, so a new file could not be put
			// in place: the shard waits for a later flush without being written.
			// The check in installShardFile() covers a statement that starts meanwhile.
			if (sealed && attachedShardBusy(shardId))
			{
				Poco::FastMutex::ScopedLock l(_stateMutex);
				_shards[p.idx].dirty = true;
				putOff = true;
				continue;
			}

			Poco::TemporaryFile tmp(_dir);
			std::string tmpPath = tmp.path();
			RowidRanges ranges;

			{
				Session ss(Connector::KEY, tmpPath);
				// read_uncommitted lets ss read attached shared-cache tables
				// (mem.<t>) without holding shared-cache read locks that would
				// block concurrent user-thread INSERTs on _session.
				ss << "PRAGMA read_uncommitted = true", now;
				ss << ("ATTACH DATABASE " + quoteLit(_memName) + " AS mem"), now;

				// Shadow tables and their indexes are excluded: the CREATE
				// VIRTUAL TABLE replay recreates them via the module's xCreate.
				std::vector<std::string> ddls;
				ss << ("SELECT m.sql FROM mem.sqlite_master m "
					"WHERE m.type IN ('table','index') AND m.name NOT LIKE 'sqlite_%' "
					"AND m.sql IS NOT NULL "
					"AND " + shadowExclusion("mem", "m.tbl_name") + " "
					"ORDER BY m.rowid"), into(ddls), now;
				for (const auto& d: ddls) ss << d, now;

				for (const auto& sl: p.slices)
				{
					ColumnCopy cc = columnCopy(ss, sl.table);
					std::string where = "rowid > " + Poco::NumberFormatter::format(sl.lo);
					if (!sl.open) where += " AND rowid <= " + Poco::NumberFormatter::format(sl.hi);

					std::string sql = "INSERT INTO " + quoteIdent(sl.table);
					if (!cc.insertCols.empty()) sql += " " + cc.insertCols;
					sql += " SELECT " + cc.selectList + " FROM mem." + quoteIdent(sl.table) + " WHERE " + where;
					ss << sql, now;

					Poco::Int64 hi = sl.hi;
					if (sl.open) ss << ("SELECT IFNULL(MAX(rowid),0) FROM mem." + quoteIdent(sl.table)), into(hi), now;
					ranges[sl.table] = std::make_pair(sl.lo, hi);
				}

				ss << "DETACH DATABASE mem", now;
			}

			// full copy of each virtual table (active shard only; no
			// shard_ranges entry is recorded for them)
			if (p.copyVtabs)
				copyVirtualTables(tmpPath, "shardtmp", true, vtabs);

			const std::string path = Poco::Path(_dir, p.finalName).toString();
			const Install installed = installShardFile(shardId, sealed, tmpPath, path);
			if (installed == Install::BUSY)
			{
				// tmp removes the new file; the shard stays dirty, and so in memory
				Poco::Logger& logger = Poco::Logger::get("Poco.Data.SQLite.MemoryDB");
				if (logger.debug())
					logger.debug(Poco::format("shard %u written, but a statement reads it: the new file is dropped", shardId));
				Poco::FastMutex::ScopedLock l(_stateMutex);
				_shards[p.idx].dirty = true;
				putOff = true;
				continue;
			}
			if (installed == Install::DETACHED) ok = false;
			Poco::UInt64 bytes = Poco::File(path).getSize();

			written.push_back(std::make_pair(p.idx, std::make_pair(p.finalName, bytes)));
			newRanges.push_back(std::make_pair(p.idx, ranges));
		}
		catch (...)
		{
			ok = false;
		}
	}

	for (std::size_t mi: migrates)
	{
		try { migrateShardFile(_shards[mi], schemaVersion, schemaLog); }
		catch (...) { ok = false; }
	}

	// write the catalog (single transaction = the durable commit point)
	std::vector<MovedRow> savedRows;
	bool committed = false;
	try
	{
		// fold IO results into shard state under the lock first, so the catalog reflects it
		{
			Poco::FastMutex::ScopedLock l(_stateMutex);
			for (const auto& w: written)
			{
				_shards[w.first].file = w.second.first;
				_shards[w.first].bytes = w.second.second;
				_shards[w.first].schemaVersion = schemaVersion;
			}
			for (const auto& r: newRanges)
				_shards[r.first].ranges = r.second;

			// A row that was moved out of a sealed shard is saved once the
			// shard it is in now was written; this catalog may then say that
			// it has left the sealed one. Room for those rows is made here,
			// so that nothing can fail once the catalog is committed.
			savedRows.reserve(_movedRows.size());
			for (auto& m: _movedRows)
			{
				for (const auto& w: written)
					if (_shards[w.first].id == m.shard) { m.saved = true; break; }
			}
		}

		// sqlite_sequence is not a user table and is in no shard; the catalog
		// keeps it, so that an AUTOINCREMENT key goes on above the archived rows
		// after a reopen. It is read here, after the plan above has taken the
		// shards' dirty marks: a key that is handed out from now on marks its
		// shard dirty again, and the flush that follows saves the sequence. Read
		// before the plan, a key handed out and deleted again in between would
		// leave nothing dirty and a catalog that does not know of it.
		TableRowids sequences;
		static_cast<void>(sampleSequences(sequences));
		writeCatalog(schemaVersion, schemaLog, &sequences);
		committed = true;
	}
	catch (...)
	{
		ok = false;
	}
	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		if (committed)
		{
			// what the catalog says is saved needs no more keeping track of
			auto firstSaved = std::partition(_movedRows.begin(), _movedRows.end(),
				[](const MovedRow& m) { return !m.saved; });
			std::move(firstSaved, _movedRows.end(), std::back_inserter(savedRows));
			_movedRows.erase(firstSaved, _movedRows.end());
		}
		else
		{
			// the catalog does not say that any of them is saved
			for (auto& m: _movedRows) m.saved = false;
		}
	}
	purgeMovedRows(savedRows);

	// Detect tables that appeared between the initial userTables() sample
	// (line above, outside _stateMutex - the trace-hook A/B inversion forces
	// us to sample without it) and now. A CREATE TABLE + INSERT in that
	// window leaves the new table out of every shard's slice plan; the rows
	// are in the in-memory db but no slice was built for them. Without
	// flagging _dirty here, the recompute below would clear it and the next
	// dtor / dirty()-gated flush would skip, losing the rows on reopen.
	// We can sample userTables on _persist safely here because we are
	// outside _stateMutex (held only briefly above to fold results) and
	// _flushMutex is still held so no second flush can race.
	bool newTablesObserved = false;
	try
	{
		std::vector<std::string> tablesNow = userTables(_persist);
		std::vector<std::string> vtabsNow = virtualTables(_persist);
		if (tablesNow.size() != tables.size() || vtabsNow.size() != vtabs.size())
		{
			std::set<std::string> orig(tables.begin(), tables.end());
			orig.insert(vtabs.begin(), vtabs.end());
			tablesNow.insert(tablesNow.end(), vtabsNow.begin(), vtabsNow.end());
			for (const auto& t: tablesNow)
				if (!orig.contains(t)) { newTablesObserved = true; break; }
		}
	}
	catch (...) { newTablesObserved = true; } // conservative: assume yes

	{
		Poco::FastMutex::ScopedLock l(_stateMutex);
		// lastFlushTime() says that every write before it is saved, which a put
		// off shard's changes are not.
		if (!putOff) _lastFlush.update();
		if (!ok)
		{
			// keep dirty so the next tick retries; re-mark the shards we attempted
			for (const auto& p: writes) _shards[p.idx].dirty = true;
			_dirty = true;
		}
		else
		{
			// dirty only if a concurrent write came in during the flush, a
			// new table appeared in the sampling window (H2), or a seal was
			// requested but swallowed by an in-flight flush (L1).
			_dirty = false;
			for (const auto& s: _shards) if (s.dirty) { _dirty = true; break; }
			if (newTablesObserved) _dirty = true;
			if (_sealRequested) _dirty = true;
		}
	}

	if (!ok)
		throw Poco::IOException("MemoryDB flush failed");

	// The files and the catalog are committed: the rows of the sealed shards
	// may leave memory now. Skipped on the dtor path like the retention below.
	if (allowSeal)
	{
		_retryPending.store(false, std::memory_order_release); // set again by whatever is deferred now
		evictSealedShards();
	}

	// Always run enforceRetention: the SQLITE_LIMIT_ATTACHED backstop on
	// total shard count is unconditional, and age/bytes retention (if
	// configured) is checked here too. With nothing to drop, the call is a
	// cheap no-op (one shards() snapshot + a couple of size comparisons).
	// Skipped on the !allowSeal (dtor) path to keep shutdown bounded:
	// deleteShard's detach retry can take up to ~100 ms per attached shard.
	if (allowSeal) try { enforceRetention(); } catch (...) {}
}


void MemoryDB::migrateShardFile(ShardInfo& shard, int toVersion, const std::vector<std::string>& schemaLog)
{
	if (shard.file.empty()) return;
	std::string path = Poco::Path(_dir, shard.file).toString();
	if (!Poco::File(path).exists()) return;

	Session ss(Connector::KEY, path);
	for (int v = shard.schemaVersion; v < toVersion && v < static_cast<int>(schemaLog.size()); ++v)
	{
		try { ss << schemaLog[v], now; }
		catch (...) {} // best-effort: a DDL step may not apply to this shard's tables
	}
	shard.schemaVersion = toVersion;
}


std::string MemoryDB::shardPath(Poco::UInt32 id, const Poco::Timestamp& createdAt) const
{
	if (_opts.shardNamer != nullptr) return _opts.shardNamer(id, createdAt);
	return "shard-" + Poco::NumberFormatter::format0(static_cast<unsigned>(id), 6) + ".db";
}


} // namespace Poco::Data::SQLite
