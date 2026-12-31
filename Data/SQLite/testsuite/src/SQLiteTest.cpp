//
// SQLiteTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SQLiteTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Data/Date.h"
#include "Poco/Data/Time.h"
#include "Poco/Data/LOB.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/Data/JSONRowFormatter.h"
#include "Poco/Data/SimpleRowFormatter.h"
#include "Poco/Data/RowFilter.h"
#include "Poco/Data/RowIterator.h"
#include "Poco/Data/SQLChannel.h"
#include "Poco/Data/ArchiveStrategy.h"
#include "Poco/Data/SessionFactory.h"
#include "Poco/Data/SessionPool.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Utility.h"
#include "Poco/Data/SQLite/Notifier.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Data/TypeHandler.h"
#include "Poco/Nullable.h"
#include "Poco/Data/Transaction.h"
#include "Poco/Data/DataException.h"
#include "Poco/Data/Test/AsyncWait.h"
#include "Poco/Data/Test/SQLExecutor.h"
#include "Poco/Data/SQLite/SQLiteException.h"
#include "Poco/Tuple.h"
#include "Poco/Any.h"
#include "Poco/UUIDGenerator.h"
#include "Poco/SharedPtr.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/DateTime.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Thread.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Stopwatch.h"
#include "Poco/Delegate.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Bugcheck.h"
#include <concepts>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <type_traits>
#include <utility>
#include <vector>


using namespace std::string_literals;
using namespace Poco::Data::Keywords;
using Poco::Data::Session;
using Poco::Data::SessionPool;
using Poco::Data::Statement;
using Poco::Data::RecordSet;
using Poco::Data::JSONRowFormatter;
using Poco::Data::RowFilter;
using Poco::Data::Column;
using Poco::Data::Row;
using Poco::Data::SQLChannel;
using Poco::Data::ArchiveByAgeStrategy;
using Poco::Data::LimitException;
using Poco::Data::ConnectionFailedException;
using Poco::Data::CLOB;
using Poco::Data::Date;
using Poco::Data::Time;
using Poco::Data::Transaction;
using Poco::Data::AbstractExtractionVec;
using Poco::Data::AbstractExtractionVecVec;
using Poco::Data::AbstractBindingVec;
using Poco::Data::NullData;
using Poco::Data::NotConnectedException;
using Poco::Data::Test::AsyncWait;
using Poco::Data::SQLite::Notifier;
using Poco::Nullable;
using Poco::Tuple;
using Poco::Any;
using Poco::AnyCast;
using Poco::Dynamic::Var;
using Poco::DateTime;
using Poco::Logger;
using Poco::Message;
using Poco::AutoPtr;
using Poco::Thread;
using Poco::format;
using Poco::InvalidAccessException;
using Poco::RangeException;
using Poco::BadCastException;
using Poco::NotFoundException;
using Poco::NullPointerException;
using Poco::TimeoutException;
using Poco::NotImplementedException;
using Poco::Data::SQLite::ConstraintViolationException;
using Poco::Data::SQLite::ParameterCountMismatchException;
using Poco::Int32;
using Poco::Int64;
using Poco::Data::SQLite::Utility;
using Poco::delegate;
using Poco::Stopwatch;
using Poco::Data::SQLite::Connector;


class Person
{
public:
	Person(){_age = 0;}
	Person(const std::string& ln, const std::string& fn, const std::string& adr, int a):_lastName(ln), _firstName(fn), _address(adr), _age(a)
	{
	}
	bool operator==(const Person& other) const
	{
		return _lastName == other._lastName && _firstName == other._firstName && _address == other._address && _age == other._age;
	}

	bool operator < (const Person& p) const
	{
		if (_age < p._age)
			return true;
		if (_lastName < p._lastName)
			return true;
		if (_firstName < p._firstName)
			return true;
		return (_address < p._address);
	}

	const std::string& operator () () const
		/// This method is required so we can extract data to a map!
	{
		// we choose the lastName as exemplary key
		return _lastName;
	}

	const std::string& getLastName() const
	{
		return _lastName;
	}

	void setLastName(const std::string& lastName)
	{
		_lastName = lastName;
	}

	const std::string& getFirstName() const
	{
		return _firstName;
	}

	void setFirstName(const std::string& firstName)
	{
		_firstName = firstName;
	}

	const std::string& getAddress() const
	{
		return _address;
	}

	void setAddress(const std::string& address)
	{
		_address = address;
	}

	const int& getAge() const
	{
		return _age;
	}

	void setAge(const int& age)
	{
		_age = age;
	}

private:
	std::string _lastName;
	std::string _firstName;
	std::string _address;
	int         _age;
};


namespace Poco::Data {


template <>
class TypeHandler<Person>
{
public:
	TypeHandler() = delete;
	~TypeHandler() = delete;
	TypeHandler(const TypeHandler&) = delete;
	TypeHandler& operator=(const TypeHandler&) = delete;

	static void bind(std::size_t pos, const Person& obj, AbstractBinder::Ptr pBinder, AbstractBinder::Direction dir)
	{
		// the table is defined as Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))
		poco_assert_dbg (!pBinder.isNull());
		pBinder->bind(pos++, obj.getLastName(), dir);
		pBinder->bind(pos++, obj.getFirstName(), dir);
		pBinder->bind(pos++, obj.getAddress(), dir);
		pBinder->bind(pos++, obj.getAge(), dir);
	}

	static void prepare(std::size_t pos, const Person& obj, AbstractPreparator::Ptr pPrepare)
	{
		// no-op (SQLite is prepare-less connector)
	}

	static std::size_t size()
	{
		return 4;
	}

	static void extract(std::size_t pos, Person& obj, const Person& defVal, AbstractExtractor::Ptr pExt)
	{
		poco_assert_dbg (!pExt.isNull());
		std::string lastName;
		std::string firstName;
		std::string address;
		int age;

		if (pExt->extract(pos++, lastName))
			obj.setLastName(lastName);
		else
			obj.setLastName(defVal.getLastName());

		if (pExt->extract(pos++, firstName))
			obj.setFirstName(firstName);
		else
			obj.setFirstName(defVal.getFirstName());

		if (pExt->extract(pos++, address))
			obj.setAddress(address);
		else
			obj.setAddress(defVal.getAddress());

		if (pExt->extract(pos++, age))
			obj.setAge(age);
		else
			obj.setAge(defVal.getAge());
	}
};


} // namespace Poco::Data


RecordSet getRecordsetMove(Session& session, const std::string& sql)
{
	Statement select(session);
	select << sql;
	select.execute();

	// return directly
	return RecordSet(select);
}


RecordSet getRecordsetCopyRVO(Session& session, const std::string& sql)
{
	Statement select(session);
	select << sql;
	select.execute();

	// return temp copy (RVO)
	RecordSet recordSet(select);
	return recordSet;
}


namespace
{
	class CountingErrorHandler: public Poco::ErrorHandler
		/// Counts the exceptions passed to Poco::ErrorHandler while it exists.
	{
	public:
		CountingErrorHandler();
		~CountingErrorHandler() override;
		CountingErrorHandler(const CountingErrorHandler&) = delete;
		CountingErrorHandler& operator = (const CountingErrorHandler&) = delete;
		CountingErrorHandler(CountingErrorHandler&&) = delete;
		CountingErrorHandler& operator = (CountingErrorHandler&&) = delete;

		void exception(const Poco::Exception&) override;
		void exception(const std::exception&) override;
		void exception() override;

		[[nodiscard]] int count() const;
			/// Returns the number of exceptions counted so far.

	private:
		int _count = 0;
		Poco::ErrorHandler* _pPrevious;
	};


	CountingErrorHandler::CountingErrorHandler():
		_pPrevious(Poco::ErrorHandler::set(this))
	{
	}


	CountingErrorHandler::~CountingErrorHandler()
	{
		try
		{
			Poco::ErrorHandler::set(_pPrevious);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	void CountingErrorHandler::exception(const Poco::Exception&)
	{
		++_count;
	}


	void CountingErrorHandler::exception(const std::exception&)
	{
		++_count;
	}


	void CountingErrorHandler::exception()
	{
		++_count;
	}


	int CountingErrorHandler::count() const
	{
		return _count;
	}


	[[noreturn]] void throwingHandler(const void*)
	{
		throw Poco::RuntimeException("event handler failed");
	}


	class SessionCloser
		/// An event handler that enables and disables the callbacks of a Notifier
		/// on another session, and then closes that session.
	{
	public:
		SessionCloser() = delete;
		explicit SessionCloser(Session& session);
		~SessionCloser() = default;
		SessionCloser(const SessionCloser&) = delete;
		SessionCloser& operator = (const SessionCloser&) = delete;
		SessionCloser(SessionCloser&&) = delete;
		SessionCloser& operator = (SessionCloser&&) = delete;

		void onInsert(const void*);

		[[nodiscard]] int calls() const;
			/// Returns the number of times onInsert() has been called.

	private:
		Session& _session;
		int _calls = 0;
	};


	SessionCloser::SessionCloser(Session& session):
		_session(session)
	{
	}


	void SessionCloser::onInsert(const void*)
	{
		{
			Notifier notifier(_session);
		}
		_session.close();
		++_calls;
	}


	int SessionCloser::calls() const
	{
		return _calls;
	}
}


int SQLiteTest::_insertCounter;
int SQLiteTest::_updateCounter;
int SQLiteTest::_deleteCounter;


SQLiteTest::SQLiteTest(const std::string& name): CppUnit::TestCase(name)
{
	Poco::Data::SQLite::Connector::registerConnector();
}


SQLiteTest::~SQLiteTest()
{
	Poco::Data::SQLite::Connector::unregisterConnector();
}


void SQLiteTest::testBind()
{
	std::vector<int> vf1;
	Session session(Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS test", now;
	session << "CREATE TABLE test (f1 INTEGER)", now;

	Statement statement(session);
	statement << "INSERT INTO test(f1) VALUES(?)";
	statement.addBind(Poco::Data::Keywords::bind(1, "f1"));
	statement.execute();
	session << "SELECT f1 FROM test", into(vf1), now;
	assertTrue (vf1.size() == 1);
	assertTrue (vf1[0] == 1);
	statement.removeBind("f1");
	statement.addBind(Poco::Data::Keywords::bind(2, "f1"));
	statement.execute();
	vf1.clear();
	session << "SELECT f1 FROM test", into(vf1), now;
	assertTrue (vf1.size() == 2);
	assertTrue (vf1[0] == 1);
	assertTrue (vf1[1] == 2);
}


void SQLiteTest::testAddBindingReuse()
{
	Session session(Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS test", now;
	session << "CREATE TABLE test (id INTEGER, name VARCHAR(30))", now;
	session << "INSERT INTO test VALUES(1, 'Alice')", now;
	session << "INSERT INTO test VALUES(2, 'Bob')", now;
	session << "INSERT INTO test VALUES(3, 'Charlie')", now;

	Statement stmt(session);
	stmt << "SELECT name FROM test WHERE id = ?";

	// first execute
	int id = 1;
	Poco::Data::AbstractBindingVec bindings;
	bindings.push_back(Poco::Data::Keywords::bind(id, "id"));
	stmt.addBinding(bindings, true);
	std::string name;
	stmt.addExtract(into(name));
	stmt.execute();
	assertTrue (name == "Alice");

	// second execute with a new binding: addBinding() with reset replaces the first binding
	id = 2;
	Poco::Data::AbstractBindingVec bindings2;
	bindings2.push_back(Poco::Data::Keywords::bind(id, "id"));
	stmt.addBinding(bindings2, true);
	name.clear();
	stmt.execute();
	assertTrue (name == "Bob");

	// third execute to confirm repeated reuse
	id = 3;
	Poco::Data::AbstractBindingVec bindings3;
	bindings3.push_back(Poco::Data::Keywords::bind(id, "id"));
	stmt.addBinding(bindings3, true);
	name.clear();
	stmt.execute();
	assertTrue (name == "Charlie");
}


void SQLiteTest::testBinding()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.getConnectionTimeout() == Session::LOGIN_TIMEOUT_DEFAULT);
	tmp.setConnectionTimeout(5);
	assertTrue (tmp.getConnectionTimeout() == 5);
	assertTrue (tmp.isConnected());
	std::string tableName("Simpsons");
	std::string lastName("Simpson");
	std::string firstName("Bart");
	std::string address("Springfield");
	int age = 12;

	std::string& rLastName(lastName);
	std::string& rFirstName(firstName);
	std::string& rAddress(address);
	int& rAge = age;

	const std::string& crLastName(lastName);
	const std::string& crFirstName(firstName);
	const std::string& crAddress(address);
	const int& crAge = age;

	int count = 0;
	std::string result;

	tmp << "DROP TABLE IF EXISTS Simpsons", now;
	tmp << "CREATE TABLE IF NOT EXISTS Simpsons (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	// following should not compile:
	//tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", use("Simpson"), use("Bart"), use("Springfield"), use(age), now;
	//tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", use(lastName), use(firstName), use(address), use(12), now;
	//tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", useRef(lastName), useRef(firstName), useRef(address), useRef(12), now;

	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", useRef("Simpson"), useRef("Bart"), useRef("Springfield"), useRef(age), now;

	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", use(rLastName), use(rFirstName), use(rAddress), use(rAge), now;
	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", useRef(crLastName), useRef(crFirstName), useRef(crAddress), useRef(crAge), now;
	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", bind("Simpson"), bind("Bart"), bind("Springfield"), bind(12), now;
	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", bind(rLastName), bind(rFirstName), bind(rAddress), bind(rAge), now;
	tmp << "INSERT INTO Simpsons VALUES(?, ?, ?, ?)", bind(crLastName), bind(crFirstName), bind(crAddress), bind(crAge), now;

	tmp << "SELECT COUNT(*) FROM Simpsons", into(count), now;
	assertTrue (6 == count);
}


void SQLiteTest::testZeroRows()
{
	Session db(Connector::KEY, ":memory:");
	db << "CREATE TABLE Person (FirstName VARCHAR(30), Age INTEGER)", now;
	Poco::Data::Test::SQLExecutor executor("testZeroRows", &db);
	executor.zeroRows();
}


void SQLiteTest::testSimpleAccess()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);
	tmp << "UPDATE PERSON SET Age = -1", now;
	tmp << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (-1 == age);
	tmp.close();
	assertTrue (!tmp.isConnected());
}


void SQLiteTest::testInMemory()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;

	// load db from file to memory
	Session mem (Poco::Data::SQLite::Connector::KEY, ":memory:");
	assertTrue (Poco::Data::SQLite::Utility::fileToMemory(mem, "dummy.db"));

	mem << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	mem << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	mem << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);
	mem << "UPDATE PERSON SET Age = -1", now;
	mem << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (-1 == age);

	// save db from memory to file on the disk
	Session dsk (Poco::Data::SQLite::Connector::KEY, "dsk.db");
	assertTrue (Poco::Data::SQLite::Utility::memoryToFile("dsk.db", mem));

	dsk << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	dsk << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	dsk << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);
	dsk << "UPDATE PERSON SET Age = -1", now;
	dsk << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (-1 == age);

	tmp.close();
	mem.close();
	dsk.close();

	assertTrue (!tmp.isConnected());
	assertTrue (!mem.isConnected());
	assertTrue (!dsk.isConnected());
}


void SQLiteTest::testNullCharPointer()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::string lastName("lastname");
	int age = 100;
	int count = 100;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)",
		bind(lastName),
		bind("firstname"),
		bind("Address"),
		bind(0), now;

	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (0 == age);

	try
	{
		const char* pc = nullptr;
		tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)",
			bind("lastname"),
			bind("firstname"),
			bind("Address"), bind(pc), now;
			fail ("must fail");
	} catch (NullPointerException&) { }

	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (0 == age);
}


void SQLiteTest::testInsertCharPointer()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	const char* pc = nullptr;
	try
	{
		tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", bind(pc), now;
		fail ("must fail");
	} catch (NullPointerException&)	{ }

	pc = static_cast<const char*>(std::calloc(9, sizeof(char)));
	poco_check_ptr (pc);
	std::strncpy(const_cast<char*>(pc), "lastname", 9);
	Statement stmt = (tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)",
		bind(pc),
		bind("firstname"),
		bind("Address"),
		bind(133132));

	std::free(const_cast<char*>(pc)); pc = nullptr;
	assertTrue (1 == stmt.execute());

	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);
}


void SQLiteTest::testInsertCharPointer2()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)",
		bind("lastname"),
		bind("firstname"),
		bind("Address"),
		bind(133132), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	Statement stmt1 = (tmp << "SELECT LastName FROM PERSON", into(result));
	stmt1.execute();
	assertTrue (lastName == result);
	count = 0;
	Statement stmt2 = (tmp << "SELECT Age FROM PERSON", into(count));
	stmt2.execute();
	assertTrue (count == age);
}


void SQLiteTest::testComplexType()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(p1), now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(p2), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	Person c1;
	Person c2;
	tmp << "SELECT * FROM PERSON WHERE LASTNAME = :ln", into(c1), useRef(p1.getLastName()), now;
	assertTrue (c1 == p1);

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName1 VARCHAR(30), FirstName1 VARCHAR, Address1 VARCHAR, Age1 INTEGER(3),"
			"LastName2 VARCHAR(30), FirstName2 VARCHAR, Address2 VARCHAR, Age2 INTEGER(3))", now;

	Tuple<Person,Person> t(p1,p2);

	tmp << "INSERT INTO PERSON VALUES(:ln1, :fn1, :ad1, :age1, :ln2, :fn2, :ad2, :age2)", use(t), now;

	Tuple<Person,Person> ret;
	assertTrue (ret != t);
	tmp << "SELECT * FROM PERSON", into(ret), now;
	assertTrue (ret == t);
}



void SQLiteTest::testSimpleAccessVector()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<std::string> lastNames;
	std::vector<std::string> firstNames;
	std::vector<std::string> addresses;
	std::vector<int> ages;
	std::string tableName("Person");
	lastNames.push_back("LN1");
	lastNames.push_back("LN2");
	firstNames.push_back("FN1");
	firstNames.push_back("FN2");
	addresses.push_back("ADDR1");
	addresses.push_back("ADDR2");
	ages.push_back(1);
	ages.push_back(2);
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::vector<std::string> lastNamesR;
	std::vector<std::string> firstNamesR;
	std::vector<std::string> addressesR;
	std::vector<int> agesR;
	tmp << "SELECT * FROM PERSON", into(lastNamesR), into(firstNamesR), into(addressesR), into(agesR), now;
	assertTrue (ages == agesR);
	assertTrue (lastNames == lastNamesR);
	assertTrue (firstNames == firstNamesR);
	assertTrue (addresses == addressesR);
}


void SQLiteTest::testComplexTypeVector()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<Person> people;
	people.push_back(Person("LN1", "FN1", "ADDR1", 1));
	people.push_back(Person("LN2", "FN2", "ADDR2", 2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::vector<Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result == people);
}


void SQLiteTest::testSharedPtrComplexTypeVector()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<Poco::SharedPtr<Person> > people;
	people.push_back(new Person("LN1", "FN1", "ADDR1", 1));
	people.push_back(new Person("LN2", "FN2", "ADDR2", 2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::vector<Poco::SharedPtr<Person> > result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (*result[0] == *people[0]);
	assertTrue (*result[1] == *people[1]);
}


void SQLiteTest::testInsertVector()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<std::string> str;
	str.push_back("s1");
	str.push_back("s2");
	str.push_back("s3");
	str.push_back("s3");
	int count = 100;
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str VARCHAR(30))", now;
	{
		Statement stmt((tmp << "INSERT INTO Strings VALUES(:str)", use(str)));
		tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
		assertTrue (count == 0);
		stmt.execute();
		tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
		assertTrue (count == 4);
	}
	count = 0;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 4);
}


void SQLiteTest::testInsertEmptyVector()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<std::string> str;

	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str VARCHAR(30))", now;
	try
	{
		tmp << "INSERT INTO Strings VALUES(:str)", use(str), now;
		fail("empty collectons should not work");
	}
	catch (Poco::Exception&)
	{
	}
}


void SQLiteTest::testAffectedRows()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<std::string> str;
	str.push_back("s1");
	str.push_back("s2");
	str.push_back("s3");
	str.push_back("s3");
	int count = 100;
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str VARCHAR(30))", now;

	Statement stmt((tmp << "INSERT INTO Strings VALUES(:str)", use(str)));
	count  = -1;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 0);
	assertTrue (4 == stmt.execute());
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 4);

	Statement stmt0(tmp << "DELETE FROM Strings");
	assertTrue (4 == stmt0.execute());
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 0);

	Statement stmt1((tmp << "SELECT * FROM Strings"));
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 0);
	assertTrue (0 == stmt1.execute());

	Statement stmt2((tmp << "INSERT INTO Strings VALUES(:str)", use(str)));
	count  = -1;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 0);
	assertTrue (4 == stmt2.execute());
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 4);

	Statement stmt3(tmp << "UPDATE Strings SET str = 's4' WHERE str = 's3'");
	assertTrue (2 == stmt3.execute());

	Statement stmt4(tmp << "DELETE FROM Strings WHERE str = 's1'");
	assertTrue (1 == stmt4.execute());

	Statement stmt5(tmp << "DELETE FROM Strings WHERE str = 'bad value'");
	assertTrue (0 == stmt5.execute());

	Statement stmt6(tmp << "DELETE FROM Strings");
	assertTrue (3 == stmt6.execute());
}


void SQLiteTest::testInsertSingleBulk()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::size_t x = 0;
	Statement stmt((tmp << "INSERT INTO Strings VALUES(:str)", use(x)));

	for (std::size_t i = 0; x < 100; ++x)
	{
		i = stmt.execute();
		assertTrue (1 == i);
	}

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 100);
	tmp << "SELECT SUM(str) FROM Strings", into(count), now;
	assertTrue (count == ((0+99)*100/2));
}


void SQLiteTest::testInsertSingleBulkVec()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	data.push_back(0);
	data.push_back(1);

	Statement stmt((tmp << "INSERT INTO Strings VALUES(:str)", use(data)));

	for (int x = 0; x < 100; x += 2)
	{
		data[0] = x;
		data[1] = x+1;
		stmt.execute();
	}
	int count = 0;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 100);
	tmp << "SELECT SUM(str) FROM Strings", into(count), now;
	assertTrue (count == ((0+99)*100/2));
}


void SQLiteTest::testLimit()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	for (int x = 0; x < 100; ++x)
	{
		data.push_back(x);
	}

	tmp << "INSERT INTO Strings VALUES(:str)", use(data), now;
	std::vector<int> retData;
	tmp << "SELECT * FROM Strings", into(retData), limit(50), now;
	assertTrue (retData.size() == 50);
	for (int x = 0; x < 50; ++x)
	{
		assertTrue (data[x] == retData[x]);
	}
}


void SQLiteTest::testLimitZero()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	for (int x = 0; x < 100; ++x)
	{
		data.push_back(x);
	}

	tmp << "INSERT INTO Strings VALUES(:str)", use(data), now;
	std::vector<int> retData;
	tmp << "SELECT * FROM Strings", into(retData), limit(0), now; // stupid test, but at least we shouldn't crash
	assertTrue (retData.size() == 0);
}


void SQLiteTest::testLimitOnce()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	for (int x = 0; x < 101; ++x)
	{
		data.push_back(x);
	}

	tmp << "INSERT INTO Strings VALUES(:str)", use(data), now;
	std::vector<int> retData;
	Statement stmt = (tmp << "SELECT * FROM Strings", into(retData), limit(50), now);
	assertTrue (!stmt.done());
	assertTrue (retData.size() == 50);
	stmt.execute();
	assertTrue (!stmt.done());
	assertTrue (retData.size() == 100);
	stmt.execute();
	assertTrue (stmt.done());
	assertTrue (retData.size() == 101);

	for (int x = 0; x < 101; ++x)
	{
		assertTrue (data[x] == retData[x]);
	}
}


void SQLiteTest::testLimitPrepare()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	for (int x = 0; x < 100; ++x)
	{
		data.push_back(x);
	}

	Statement stmtIns = (tmp << "INSERT INTO Strings VALUES(:str)", use(data));
	assertTrue (100 == stmtIns.execute());

	std::vector<int> retData;
	Statement stmt = (tmp << "SELECT * FROM Strings", into(retData), limit(50));
	assertTrue (retData.size() == 0);
	assertTrue (!stmt.done());
	std::size_t rows = stmt.execute();
	assertTrue (50 == rows);
	assertTrue (!stmt.done());
	assertTrue (retData.size() == 50);
	rows = stmt.execute();
	assertTrue (50 == rows);
	assertTrue (stmt.done());
	assertTrue (retData.size() == 100);
	rows = stmt.execute(); // will restart execution!
	assertTrue (50 == rows);
	assertTrue (!stmt.done());
	assertTrue (retData.size() == 150);
	for (int x = 0; x < 150; ++x)
	{
		assertTrue (data[x%100] == retData[x]);
	}
}



void SQLiteTest::testPrepare()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;
	std::vector<int> data;
	for (int x = 0; x < 100; x += 2)
	{
		data.push_back(x);
	}

	{
		Statement stmt((tmp << "INSERT INTO Strings VALUES(:str)", use(data)));
	}
	// stmt should not have been executed when destroyed
	int count = 100;
	tmp << "SELECT COUNT(*) FROM Strings", into(count), now;
	assertTrue (count == 0);
}


void SQLiteTest::testSetSimple()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::set<std::string> lastNames;
	std::set<std::string> firstNames;
	std::set<std::string> addresses;
	std::set<int> ages;
	std::string tableName("Person");
	lastNames.insert("LN1");
	lastNames.insert("LN2");
	firstNames.insert("FN1");
	firstNames.insert("FN2");
	addresses.insert("ADDR1");
	addresses.insert("ADDR2");
	ages.insert(1);
	ages.insert(2);
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::set<std::string> lastNamesR;
	std::set<std::string> firstNamesR;
	std::set<std::string> addressesR;
	std::set<int> agesR;
	tmp << "SELECT * FROM PERSON", into(lastNamesR), into(firstNamesR), into(addressesR), into(agesR), now;
	assertTrue (ages == agesR);
	assertTrue (lastNames == lastNamesR);
	assertTrue (firstNames == firstNamesR);
	assertTrue (addresses == addressesR);
}


void SQLiteTest::testSetComplex()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::set<Person> people;
	people.insert(Person("LN1", "FN1", "ADDR1", 1));
	people.insert(Person("LN2", "FN2", "ADDR2", 2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::set<Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result == people);
}


void SQLiteTest::testSetComplexUnique()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::vector<Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	people.push_back(p1);
	people.push_back(p1);
	people.push_back(p1);
	people.push_back(p1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.push_back(p2);

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 5);

	std::set<Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result.size() == 2);
	assertTrue (*result.begin() == p1);
	assertTrue (*++result.begin() == p2);
}

void SQLiteTest::testMultiSetSimple()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multiset<std::string> lastNames;
	std::multiset<std::string> firstNames;
	std::multiset<std::string> addresses;
	std::multiset<int> ages;
	std::string tableName("Person");
	lastNames.insert("LN1");
	lastNames.insert("LN2");
	firstNames.insert("FN1");
	firstNames.insert("FN2");
	addresses.insert("ADDR1");
	addresses.insert("ADDR2");
	ages.insert(1);
	ages.insert(2);
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::multiset<std::string> lastNamesR;
	std::multiset<std::string> firstNamesR;
	std::multiset<std::string> addressesR;
	std::multiset<int> agesR;
	tmp << "SELECT * FROM PERSON", into(lastNamesR), into(firstNamesR), into(addressesR), into(agesR), now;
	assertTrue (ages.size() == agesR.size());
	assertTrue (lastNames.size() == lastNamesR.size());
	assertTrue (firstNames.size() == firstNamesR.size());
	assertTrue (addresses.size() == addressesR.size());
}


void SQLiteTest::testMultiSetComplex()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multiset<Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	people.insert(p1);
	people.insert(p1);
	people.insert(p1);
	people.insert(p1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(p2);

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 5);

	std::multiset<Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result.size() == people.size());
}


void SQLiteTest::testMapComplex()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::map<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN2", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	std::map<std::string, Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result == people);
}


void SQLiteTest::testMapComplexUnique()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN2", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 5);

	std::map<std::string, Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result.size() == 2);
}


void SQLiteTest::testMultiMapComplex()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN2", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 5);

	std::multimap<std::string, Person> result;
	tmp << "SELECT * FROM PERSON", into(result), now;
	assertTrue (result.size() == people.size());
}


void SQLiteTest::testSelectIntoSingle()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	tmp << "SELECT * FROM PERSON", into(result), limit(1), now; // will return 1 object into one single result
	assertTrue (result == p1);
}


void SQLiteTest::testSelectIntoSingleStep()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	Statement stmt = (tmp << "SELECT * FROM PERSON", into(result), limit(1));
	stmt.execute();
	assertTrue (result == p1);
	assertTrue (!stmt.done());
	stmt.execute();
	assertTrue (result == p2);
	assertTrue (stmt.done());
}


void SQLiteTest::testSelectIntoSingleFail()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), limit(2, true), now;
	assertTrue (count == 2);
	Person result;
	try
	{
		tmp << "SELECT * FROM PERSON", into(result), limit(1, true), now; // will fail now
		fail("hardLimit is set: must fail");
	}
	catch(Poco::Data::LimitException&)
	{
	}
}


void SQLiteTest::testLowerLimitOk()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	try
	{
		tmp << "SELECT * FROM PERSON", into(result), lowerLimit(2), now; // will return 2 objects into one single result but only room for one!
		fail("Not enough space for results");
	}
	catch(Poco::Exception&)
	{
	}
}


void SQLiteTest::testSingleSelect()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	Statement stmt = (tmp << "SELECT * FROM PERSON", into(result), limit(1));
	stmt.execute();
	assertTrue (result == p1);
	assertTrue (!stmt.done());
	stmt.execute();
	assertTrue (result == p2);
	assertTrue (stmt.done());
}


void SQLiteTest::testLowerLimitFail()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	try
	{
		tmp << "SELECT * FROM PERSON", into(result), lowerLimit(3), now; // will fail
		fail("should fail. not enough data");
	}
	catch(Poco::Exception&)
	{
	}
}


void SQLiteTest::testCombinedLimits()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;

	std::string a, b, c;
	Statement stmt = (tmp << "SELECT LastName, FirstName, Address FROM Person WHERE Address = 'invalid value'",
		into(a), into(b), into(c), limit(1));
	assertTrue (!stmt.done() && stmt.execute() == 0);

	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	std::vector <Person> result;
	tmp << "SELECT * FROM PERSON", into(result), lowerLimit(2), upperLimit(2), now; // will return 2 objects
	assertTrue (result.size() == 2);
	assertTrue (result[0] == p1);
	assertTrue (result[1] == p2);
}



void SQLiteTest::testRange()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	std::vector <Person> result;
	tmp << "SELECT * FROM PERSON", into(result), range(2, 2), now; // will return 2 objects
	assertTrue (result.size() == 2);
	assertTrue (result[0] == p1);
	assertTrue (result[1] == p2);
}


void SQLiteTest::testCombinedIllegalLimits()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	try
	{
		tmp << "SELECT * FROM PERSON", into(result), lowerLimit(3), upperLimit(2), now;
		fail("lower > upper is not allowed");
	}
	catch(LimitException&)
	{
	}
}



void SQLiteTest::testIllegalRange()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	std::multimap<std::string, Person> people;
	Person p1("LN1", "FN1", "ADDR1", 1);
	Person p2("LN2", "FN2", "ADDR2", 2);
	people.insert(std::make_pair("LN1", p1));
	people.insert(std::make_pair("LN1", p2));
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(people), now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
	Person result;
	try
	{
		tmp << "SELECT * FROM PERSON", into(result), range(3, 2), now;
		fail("lower > upper is not allowed");
	}
	catch(LimitException&)
	{
	}
}


void SQLiteTest::testEmptyDB()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	int count = 0;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 0);
	Person result;
	Statement stmt = (tmp << "SELECT * FROM PERSON", into(result), limit(1));
	stmt.execute();
	assertTrue (result.getFirstName().empty());
	assertTrue (stmt.done());
}


void SQLiteTest::testNonexistingDB()
{
	try
	{
		Session tmp (Poco::Data::SQLite::Connector::KEY, "foo/bar/nonexisting.db", 1);
		fail("non-existing DB must throw");
	}
	catch(ConnectionFailedException&)
	{
		return;
	}
	fail("non-existing DB must throw ConnectionFailedException");
}


void SQLiteTest::testCLOB()
{
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Image BLOB)", now;
	CLOB img("0123456789", 10);
	int count = 0;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :img)", use(lastName), use(firstName), use(address), use(img), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	CLOB res;
	poco_assert (res.size() == 0);

	tmp << "SELECT Image FROM Person WHERE LastName == :ln", bind("lastname"), into(res), now;
	poco_assert (res == img);

	tmp << "DROP TABLE IF EXISTS BlobTest", now;
	std::vector<CLOB> resVec;
	const int arrSize = 10;
	char val[arrSize];
	for (int i = 0; i < arrSize; ++i)
	{
		val[i] = static_cast<char>(0x30 + i);
	}

	for (int i = 0; i < arrSize; ++i)
	{
		tmp << "CREATE TABLE IF NOT EXISTS BlobTest (idx INTEGER(2), Image BLOB)", now;
		val[0] = static_cast<char>(0x30 + i);
		img.assignRaw(val, arrSize);
		tmp << "INSERT INTO BlobTest VALUES(?, ?)", use(i), use(img), now;
	}
	tmp << "SELECT Image FROM BlobTest", into(resVec), now;
	poco_assert (resVec.size() == arrSize);
	for (int i = 0; i < arrSize; ++i)
	{
		poco_assert (*resVec[i].begin() == static_cast<char>(0x30 + i));
	}
}


void SQLiteTest::testBLOB()
{
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	Session tmp(Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Image BLOB)", now;

	struct DataStruct
	{
		int i = 0;
		Poco::Int64 i64 = 1;
		float f = 2.5;
		double d = 3.5;
		char c[16] = {0};
	};

	DataStruct ds;
	strcpy(ds.c, "123456789ABCDEF");
	Poco::Data::BLOB img(reinterpret_cast<unsigned char*>(&ds), sizeof(ds));
	assertTrue(img.size() == sizeof(ds));
	int count = 0;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :img)", use(lastName), use(firstName), use(address), use(img), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue(count == 1);
	Poco::Data::BLOB res;
	assertTrue(res.size() == 0);

	tmp << "SELECT Image FROM Person WHERE LastName == :ln", bind("lastname"), into(res), now;
	assertTrue(res.size() == img.size());
	assertTrue(0 == std::memcmp(res.rawContent(), img.rawContent(), sizeof(img)));
	assertTrue(0 == std::memcmp(res.rawContent(), &ds, sizeof(ds)));
	DataStruct dsCopy;
	std::memcpy(&dsCopy, res.rawContent(), sizeof(dsCopy));
	assertTrue(ds.i == dsCopy.i);
	assertTrue(ds.i64 == dsCopy.i64);
	assertTrue(ds.f == dsCopy.f);
	assertTrue(ds.d == dsCopy.d);
	assertTrue(std::string(ds.c) == std::string(dsCopy.c));
}


void SQLiteTest::testStdTuple()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(i INTEGER, r REAL, s VARCHAR, d DATETIME)", now;

	using Row = std::tuple<int, double, std::string, DateTime>;
	Row r(1, 2.5, std::string("abc"), DateTime(1965, 6, 18, 5, 35, 1));

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?)", use(r), now;

	Row ret(-1, 3.2, std::string("def"), DateTime());
	assertTrue (ret != r);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == r);
}



void SQLiteTest::testTuple10()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER, int8 INTEGER, int9 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7,8,9);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int,int,int,int,int,int> ret(-10,-11,-12,-13,-14,-15,-16,-17,-18,-19);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector10()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER, int8 INTEGER, int9 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7,8,9);
	Tuple<int,int,int,int,int,int,int,int,int,int> t10(10,11,12,13,14,15,16,17,18,19);
	Tuple<int,int,int,int,int,int,int,int,int,int> t100(100,101,102,103,104,105,106,107,108,109);
	std::vector<Tuple<int,int,int,int,int,int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int,int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple9()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER, int8 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7,8);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int,int,int,int,int> ret(-10,-11,-12,-13,-14,-15,-16,-17,-18);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector9()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER, int8 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7,8);
	Tuple<int,int,int,int,int,int,int,int,int> t10(10,11,12,13,14,15,16,17,18);
	Tuple<int,int,int,int,int,int,int,int,int> t100(100,101,102,103,104,105,106,107,108);
	std::vector<Tuple<int,int,int,int,int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple8()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int,int,int,int> ret(-10,-11,-12,-13,-14,-15,-16,-17);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector8()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int,int> t(0,1,2,3,4,5,6,7);
	Tuple<int,int,int,int,int,int,int,int> t10(10,11,12,13,14,15,16,17);
	Tuple<int,int,int,int,int,int,int,int> t100(100,101,102,103,104,105,106,107);
	std::vector<Tuple<int,int,int,int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple7()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int> t(0,1,2,3,4,5,6);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int,int,int> ret(-10,-11,-12,-13,-14,-15,-16);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector7()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER)", now;

	Tuple<int,int,int,int,int,int,int> t(0,1,2,3,4,5,6);
	Tuple<int,int,int,int,int,int,int> t10(10,11,12,13,14,15,16);
	Tuple<int,int,int,int,int,int,int> t100(100,101,102,103,104,105,106);
	std::vector<Tuple<int,int,int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple6()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER)", now;

	Tuple<int,int,int,int,int,int> t(0,1,2,3,4,5);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int,int> ret(-10,-11,-12,-13,-14,-15);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector6()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER)", now;

	Tuple<int,int,int,int,int,int> t(0,1,2,3,4,5);
	Tuple<int,int,int,int,int,int> t10(10,11,12,13,14,15);
	Tuple<int,int,int,int,int,int> t100(100,101,102,103,104,105);
	std::vector<Tuple<int,int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple5()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER)", now;

	Tuple<int,int,int,int,int> t(0,1,2,3,4);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?)", use(t), now;

	Tuple<int,int,int,int,int> ret(-10,-11,-12,-13,-14);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector5()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER)", now;

	Tuple<int,int,int,int,int> t(0,1,2,3,4);
	Tuple<int,int,int,int,int> t10(10,11,12,13,14);
	Tuple<int,int,int,int,int> t100(100,101,102,103,104);
	std::vector<Tuple<int,int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple4()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER)", now;

	Tuple<int,int,int,int> t(0,1,2,3);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?)", use(t), now;

	Tuple<int,int,int,int> ret(-10,-11,-12,-13);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector4()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER)", now;

	Tuple<int,int,int,int> t(0,1,2,3);
	Tuple<int,int,int,int> t10(10,11,12,13);
	Tuple<int,int,int,int> t100(100,101,102,103);
	std::vector<Tuple<int,int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple3()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER)", now;

	Tuple<int,int,int> t(0,1,2);

	tmp << "INSERT INTO Tuples VALUES (?,?,?)", use(t), now;

	Tuple<int,int,int> ret(-10,-11,-12);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector3()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER)", now;

	Tuple<int,int,int> t(0,1,2);
	Tuple<int,int,int> t10(10,11,12);
	Tuple<int,int,int> t100(100,101,102);
	std::vector<Tuple<int,int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple2()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples (int0 INTEGER, int1 INTEGER)", now;

	Tuple<int,int> t(0,1);

	tmp << "INSERT INTO Tuples VALUES (?,?)", use(t), now;

	Tuple<int,int> ret(-10,-11);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector2()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples (int0 INTEGER, int1 INTEGER)", now;

	Tuple<int,int> t(0,1);
	Tuple<int,int> t10(10,11);
	Tuple<int,int> t100(100,101);
	std::vector<Tuple<int,int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?,?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int,int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testTuple1()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples (int0 INTEGER)", now;

	Tuple<int> t(0);

	tmp << "INSERT INTO Tuples VALUES (?)", use(t), now;

	Tuple<int> ret(-10);
	assertTrue (ret != t);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == t);
}


void SQLiteTest::testTupleVector1()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Tuples", now;
	tmp << "CREATE TABLE Tuples (int0 INTEGER)", now;

	Tuple<int> t(0);
	Tuple<int> t10(10);
	Tuple<int> t100(100);
	std::vector<Tuple<int> > v;
	v.push_back(t);
	v.push_back(t10);
	v.push_back(t100);

	tmp << "INSERT INTO Tuples VALUES (?)", use(v), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Tuples", into(count), now;
	assertTrue (v.size() == static_cast<std::size_t>(count));

	std::vector<Tuple<int> > ret;
	assertTrue (ret != v);
	tmp << "SELECT * FROM Tuples", into(ret), now;
	assertTrue (ret == v);
}


void SQLiteTest::testDateTime()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS DateTimes", now;
	tmp << "CREATE TABLE DateTimes (dt0 DATE)", now;

	DateTime dt(1965, 6, 18, 5, 35, 1);
	tmp << "INSERT INTO DateTimes VALUES (?)", use(dt), now;

	DateTime rdt;
	assertTrue (rdt != dt);
	tmp << "SELECT * FROM DateTimes", into(rdt), now;
	assertTrue (rdt == dt);

	tmp << "DELETE FROM DateTimes", now;

	Date d(dt);
	tmp << "INSERT INTO DateTimes VALUES (?)", use(d), now;

	Date rd;
	assertTrue (rd != d);
	tmp << "SELECT * FROM DateTimes", into(rd), now;
	assertTrue (rd == d);

	tmp << "DELETE FROM DateTimes", now;

	Time t(dt);
	tmp << "INSERT INTO DateTimes VALUES (?)", use(t), now;

	Time rt;
	assertTrue (rt != t);
	tmp << "SELECT * FROM DateTimes", into(rt), now;
	assertTrue (rt == t);
}


void SQLiteTest::testDateTimeVariants()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS DateTimeVariants", now;

	// 1. Extract Date from a column containing a full datetime string
	tmp << "CREATE TABLE DateTimeVariants (dt0 DATE)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05 08:35:00')", now;
	Date rd;
	tmp << "SELECT * FROM DateTimeVariants", into(rd), now;
	assertTrue (rd.year() == 2023);
	assertTrue (rd.month() == 3);
	assertTrue (rd.day() == 5);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 2. Extract Date from ISO 8601 datetime string
	tmp << "CREATE TABLE DateTimeVariants (dt0 DATE)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05T08:35:00')", now;
	rd = Date();
	tmp << "SELECT * FROM DateTimeVariants", into(rd), now;
	assertTrue (rd.year() == 2023);
	assertTrue (rd.month() == 3);
	assertTrue (rd.day() == 5);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 3. Extract Date from datetime with fractional seconds
	tmp << "CREATE TABLE DateTimeVariants (dt0 DATE)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05 08:35:00.123')", now;
	rd = Date();
	tmp << "SELECT * FROM DateTimeVariants", into(rd), now;
	assertTrue (rd.year() == 2023);
	assertTrue (rd.month() == 3);
	assertTrue (rd.day() == 5);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 4. Extract Time from a full datetime string
	tmp << "CREATE TABLE DateTimeVariants (dt0 TIME)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05 08:35:01')", now;
	Time rt;
	tmp << "SELECT * FROM DateTimeVariants", into(rt), now;
	assertTrue (rt.hour() == 8);
	assertTrue (rt.minute() == 35);
	assertTrue (rt.second() == 1);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 5. Extract Nullable<Date> from datetime string
	tmp << "CREATE TABLE DateTimeVariants (dt0 DATE)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05 08:35:00')", now;
	Nullable<Date> nd;
	tmp << "SELECT * FROM DateTimeVariants", into(nd), now;
	assertTrue (!nd.isNull());
	assertTrue (nd.value().year() == 2023);
	assertTrue (nd.value().month() == 3);
	assertTrue (nd.value().day() == 5);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 6. Extract Nullable<Time> from datetime string
	tmp << "CREATE TABLE DateTimeVariants (dt0 TIME)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('2023-03-05 08:35:01')", now;
	Nullable<Time> nt;
	tmp << "SELECT * FROM DateTimeVariants", into(nt), now;
	assertTrue (!nt.isNull());
	assertTrue (nt.value().hour() == 8);
	assertTrue (nt.value().minute() == 35);
	assertTrue (nt.value().second() == 1);
	tmp << "DROP TABLE DateTimeVariants", now;

	// 7. Invalid date string must throw SyntaxException
	tmp << "CREATE TABLE DateTimeVariants (dt0 DATE)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('not-a-date')", now;
	try { tmp << "SELECT * FROM DateTimeVariants", into(rd), now; fail ("must fail"); }
	catch (Poco::SyntaxException&) { }
	tmp << "DROP TABLE DateTimeVariants", now;

	// 8. Invalid time string must throw SyntaxException
	tmp << "CREATE TABLE DateTimeVariants (dt0 TIME)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('not-a-time')", now;
	try { tmp << "SELECT * FROM DateTimeVariants", into(rt), now; fail ("must fail"); }
	catch (Poco::SyntaxException&) { }
	tmp << "DROP TABLE DateTimeVariants", now;

	// 9. A leap second cannot be held by a time and must throw SyntaxException
	tmp << "CREATE TABLE DateTimeVariants (dt0 TIME)", now;
	tmp << "INSERT INTO DateTimeVariants VALUES ('08:35:60')", now;
	try { tmp << "SELECT * FROM DateTimeVariants", into(rt), now; fail ("must fail"); }
	catch (Poco::SyntaxException&) { }
	tmp << "DROP TABLE DateTimeVariants", now;
}


void SQLiteTest::testUUID()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Ids", now;
	tmp << "CREATE TABLE Ids (id0 UUID)", now;

	Poco::UUID uuid = Poco::UUIDGenerator::defaultGenerator().createRandom();
	tmp << "INSERT INTO Ids VALUES (?)", use(uuid), now;

	Poco::UUID ruuid;
	tmp << "SELECT * FROM Ids", into(ruuid), now;
	assertTrue (ruuid == uuid);
}


void SQLiteTest::testInternalExtraction()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Vectors", now;
	tmp << "CREATE TABLE Vectors (int0 INTEGER, flt0 REAL, str0 VARCHAR)", now;

	std::vector<Tuple<int, double, std::string> > v;
	v.push_back(Tuple<int, double, std::string>(1, 1.5, "3"));
	v.push_back(Tuple<int, double, std::string>(2, 2.5, "4"));
	v.push_back(Tuple<int, double, std::string>(3, 3.5, "5"));
	v.push_back(Tuple<int, double, std::string>(4, 4.5, "6"));

	tmp << "INSERT INTO Vectors VALUES (?,?,?)", use(v), now;

	Statement stmt = (tmp << "SELECT * FROM Vectors", now);
	RecordSet rset(stmt);
	assertTrue (3 == rset.columnCount());
	assertTrue (4 == rset.rowCount());

	RecordSet rset2(rset);
	assertTrue (3 == rset2.columnCount());
	assertTrue (4 == rset2.rowCount());

	Int32 a = static_cast<Int32>(rset.value<Int64>(0,2));
	assertTrue (3 == a);

	int c = rset2.value(0);
	assertTrue (1 == c);

	Int32 b = static_cast<Int32>(rset2.value<Int64>("InT0",2));
	assertTrue (3 == b);

	double d = rset.value<double>(1,0);
	assertTrue (1.5 == d);

	std::string s = rset.value<std::string>(2,1);
	assertTrue ("4" == s);

	using IntDeq = std::deque<Int64>;

	const Column<IntDeq>& col = rset.column<IntDeq>(0);
	assertTrue (col[0] == 1);

	try { static_cast<void>(rset.column<IntDeq>(100)); fail ("must fail"); }
	catch (RangeException&) { }

	const Column<IntDeq>& col1 = rset.column<IntDeq>(0);
	assertTrue ("int0" == col1.name());
	Column<IntDeq>::Iterator it = col1.begin();
	Column<IntDeq>::Iterator itEnd = col1.end();
	int counter = 1;
	for (; it != itEnd; ++it, ++counter)
		assertTrue (counter == *it);

	rset = (tmp << "SELECT COUNT(*) FROM Vectors", now);
	s = rset.value<std::string>(0,0);
	assertTrue ("4" == s);

	stmt = (tmp << "DELETE FROM Vectors", now);
	rset = stmt;

	try { static_cast<void>(rset.column<IntDeq>(0)); fail ("must fail"); }
	catch (RangeException&) { }
}


void SQLiteTest::testPrimaryKeyConstraint()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS LogTest", now;
	ses << "CREATE TABLE LogTest (Id INTEGER PRIMARY KEY, Time INTEGER, Value INTEGER)", now;
	const double value = -200000000000.0;
	const Poco::Int64 timeIn = static_cast<Poco::Int64>(22329988776655.0);
	int id = 1;

	ses.begin();

	for(int i = 0; i < 10; i++)
	{
		try
		{
			ses << "INSERT INTO LogTest (Id, [Time], Value) VALUES (:id, :time, :value)", use(id), bind(timeIn), bind(value), now; //lint !e1058
			if (i > 0)
				fail("must fail");
		}
		catch(Poco::Exception&)
		{
			if (i == 0) // the very first insert must work
				throw;
		}
	}

	ses.commit();
}


void SQLiteTest::testOptional()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS OptionalTest", now;

	ses << "CREATE TABLE OptionalTest (i INTEGER, r REAL, s VARCHAR, d DATETIME)", now;

	ses << "INSERT INTO OptionalTest VALUES(:i, :r, :s, :d)", use(null), use(null), use(null), use(null), now;

	std::optional<int> i = 1;
	std::optional<double> f = 1.5;
	std::optional<std::string> s = std::string("abc");
	std::optional<DateTime> d = DateTime();

	assertTrue (i.has_value());
	assertTrue (f.has_value());
	assertTrue (s.has_value());
	assertTrue (d.has_value());

	ses << "SELECT i, r, s, d FROM OptionalTest", into(i), into(f), into(s), into(d), now;

	assertTrue (!i.has_value());
	assertTrue (!f.has_value());
	assertTrue (!s.has_value());
	assertTrue (!d.has_value());

	ses << "DELETE FROM OptionalTest", now;

	i = 1;
	f = 1.5;
	s = std::string("abc");
	d = DateTime(1965, 6, 18, 5, 35, 1);

	ses << "INSERT INTO OptionalTest VALUES(:i, :r, :s, :d)", use(i), use(f), use(s), use(d), now;

	std::optional<int> di;
	std::optional<double> df;
    std::optional<std::string> ds;
    std::optional<DateTime> dd;

    ses << "SELECT i, r, s, d FROM OptionalTest", into(di), into(df), into(ds), into(dd), now;

	assertTrue (i == di);
	assertTrue (f == df);
	assertTrue (s == ds);
	assertTrue (d == dd);
}


void SQLiteTest::testNullable()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS NullableTest", now;

	ses << "CREATE TABLE NullableTest (i INTEGER, r REAL, s VARCHAR, d DATETIME)", now;

	ses << "INSERT INTO NullableTest VALUES(:i, :r, :s, :d)", use(null), use(null), use(null), use(null), now;

	Nullable<int> i = 1;
	Nullable<double> f = 1.5;
	Nullable<std::string> s = std::string("abc");
	Nullable<DateTime> d = DateTime();

	assertTrue (!i.isNull());
	assertTrue (!f.isNull());
	assertTrue (!s.isNull());
	assertTrue (!d.isNull());

	ses << "SELECT i, r, s, d FROM NullableTest", into(i), into(f), into(s), into(d), now;

	assertTrue (i.isNull());
	assertTrue (f.isNull());
	assertTrue (s.isNull());
	assertTrue (d.isNull());

	RecordSet rs(ses, "SELECT * FROM NullableTest");

	rs.moveFirst();
	assertTrue (rs.isNull("i"));
	assertTrue (rs.isNull("r"));
	assertTrue (rs.isNull("s"));
	assertTrue (rs.isNull("d"));

	Var di = 1;
	Var df = 1.5;
	Var ds = "abc";
	Var dd = DateTime();

	assertTrue (!di.isEmpty());
	assertTrue (!df.isEmpty());
	assertTrue (!ds.isEmpty());
	assertTrue (!dd.isEmpty());

	ses << "SELECT i, r, s, d FROM NullableTest", into(di), into(df), into(ds), into(dd), now;

	assertTrue (di.isEmpty());
	assertTrue (df.isEmpty());
	assertTrue (ds.isEmpty());
	assertTrue (dd.isEmpty());
}


void SQLiteTest::testNullableVector()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS NullableTest", now;

	ses << "CREATE TABLE NullableTest (i INTEGER, r REAL, s VARCHAR, d DATETIME)", now;

	const int sz = 3;
	std::vector<NullData> nd(sz, null);
	ses << "INSERT INTO NullableTest VALUES(:i, :r, :s, :d)", use(nd), use(nd), use(nd), use(nd), now;

	std::vector<Nullable<int>> v(sz, 1);
	std::vector<Nullable<double>> f(sz, 1.5);
	std::vector<Nullable<std::string>> s(sz, "abc"s);
	std::vector<Nullable<DateTime>> d(sz, DateTime());

	for (int i = 0; i < sz; ++i)
	{
		assertFalse (v[i].isNull());
		assertFalse (f[i].isNull());
		assertFalse (s[i].isNull());
		assertFalse (d[i].isNull());
	}

	v.clear();
	f.clear();
	s.clear();
	d.clear();

	assertEqual (0, v.size());
	assertEqual (0, f.size());
	assertEqual (0, s.size());
	assertEqual (0, d.size());

	ses << "SELECT i, r, s, d FROM NullableTest", into(v), into(f), into(s), into(d), now;

	assertEqual (sz, v.size());
	assertEqual (sz, f.size());
	assertEqual (sz, s.size());
	assertEqual (sz, d.size());

	for (int i = 0; i < sz; ++i)
	{
		assertTrue (v[i].isNull());
		assertTrue (f[i].isNull());
		assertTrue (s[i].isNull());
		assertTrue (d[i].isNull());
	}

	ses << "DELETE FROM NullableTest", now;
	ses << "SELECT i, r, s, d FROM NullableTest", into(v), into(f), into(s), into(d), now;

	assertEqual (0, v.size());
	assertEqual (0, f.size());
	assertEqual (0, s.size());
	assertEqual (0, d.size());

	const std::vector<Nullable<int>> nv = {null, 2, 3};
	const std::vector<Nullable<double>> nf = {1.5, null, 3.5};
	const std::vector<Nullable<std::string>> ns = {"123"s, "abc"s, null};
	const std::vector<Nullable<DateTime>> ndt = {null, DateTime(1965, 6, 18), null};

	v = nv;
	f = nf;
	s = ns;
	d = ndt;

	ses << "INSERT INTO NullableTest VALUES(:i, :r, :s, :d)", use(v), use(f), use(s), use(d), now;

	v.clear();
	f.clear();
	s.clear();
	d.clear();

	assertEqual (0, v.size());
	assertEqual (0, f.size());
	assertEqual (0, s.size());
	assertEqual (0, d.size());

	ses << "SELECT i, r, s, d FROM NullableTest", into(v), into(f), into(s), into(d), now;

	assertEqual (sz, v.size());
	assertEqual (sz, f.size());
	assertEqual (sz, s.size());
	assertEqual (sz, d.size());

	assertTrue (v == nv);
	assertTrue (f == nf);
	assertTrue (s == ns);
	assertTrue (d == ndt);


	RecordSet rs(ses, "SELECT * FROM NullableTest");

	rs.moveFirst();
	assertTrue (rs.isNull("i"));
	assertTrue (!rs.isNull("r"));
	assertTrue (!rs.isNull("s"));
	assertTrue (rs.isNull("d"));

	assertTrue (rs.moveNext());
	assertTrue (!rs.isNull("i"));
	assertTrue (rs.isNull("r"));
	assertTrue (!rs.isNull("s"));
	assertTrue (!rs.isNull("d"));

	assertTrue (rs.moveNext());
	assertTrue (!rs.isNull("i"));
	assertTrue (!rs.isNull("r"));
	assertTrue (rs.isNull("s"));
	assertTrue (rs.isNull("d"));
}


void SQLiteTest::testNulls()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS NullTest", now;

	ses << "CREATE TABLE NullTest (i INTEGER NOT NULL)", now;

	try
	{
		ses << "INSERT INTO NullTest VALUES(:i)", use(null), now;
		fail ("must fail");
	}catch (ConstraintViolationException&) { }

	ses << "DROP TABLE IF EXISTS NullTest", now;
	ses << "CREATE TABLE NullTest (i INTEGER, r REAL, v VARCHAR)", now;

	ses << "INSERT INTO NullTest VALUES(:i, :r, :v)", use(null), use(null), use(null), now;

	RecordSet rs(ses, "SELECT i, r, v, null as e FROM NullTest");
	rs.moveFirst();
	assertTrue (rs.isNull("i"));
	assertTrue (rs["i"].isEmpty());
	assertTrue (rs.isNull("r"));
	assertTrue (rs.isNull("v"));
	assertTrue (rs["v"].isEmpty());
	assertTrue (rs["e"].isEmpty());

	assertTrue (rs[0].isEmpty());
	assertTrue (rs[1].isEmpty());
	assertTrue (rs[2].isEmpty());
	assertTrue (rs[3].isEmpty());

	ses << "DROP TABLE IF EXISTS NullTest", now;
	ses << "CREATE TABLE NullTest (i INTEGER, r REAL, v VARCHAR)", now;
	int i = 1;
	double f = 1.2;
	std::string s = "123";

	ses << "INSERT INTO NullTest (i, r, v) VALUES (:i, :r, :v)", use(i), use(f), use(s), now;
	rs = (ses << "SELECT * FROM NullTest", now);
	rs.moveFirst();
	assertTrue (!rs.isNull("i"));
	assertTrue (rs["i"] == 1);
	assertTrue (!rs.isNull("v"));
	assertTrue (!rs.isNull("r"));
	assertTrue (rs["v"] == "123");

	ses << "UPDATE NullTest SET v = :n WHERE i == :i", use(null), use(i), now;
	i = 2;
	f = 3.4;
	ses << "INSERT INTO NullTest (i, r, v) VALUES (:i, :r, :v)", use(i), use(null), use(null), now;
	rs = (ses << "SELECT i, r, v FROM NullTest ORDER BY i ASC", now);
	rs.moveFirst();
	assertTrue (!rs.isNull("i"));
	assertTrue (rs["i"] == 1);
	assertTrue (!rs.isNull("r"));
	assertTrue (rs.isNull("v"));
	assertTrue (rs["v"].isEmpty());

	assertTrue (rs.moveNext());
	assertTrue (!rs.isNull("i"));
	assertTrue (rs["i"] == 2);
	Poco::Int64 i64 = 0;
	assertTrue (rs.nvl("i", i64) == 2);
	assertTrue (rs.nvl("i", 123) == 2);

	assertTrue (rs.isNull("r"));
	assertTrue (rs.nvl("r", 123) == 123);
	assertTrue (rs.nvl("r", 1.5) == 1.5);

	assertTrue (rs.isNull("v"));
	assertTrue (rs["v"].isEmpty());
	assertTrue (rs.nvl("v", s) == "123");
}


void SQLiteTest::testIntoWithoutRows()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Strings (str VARCHAR)", now;
	ses << "INSERT INTO Strings VALUES('abc')", now;

	std::string none;
	Statement stmt = (ses << "SELECT str FROM Strings WHERE str = 'xyz'", into(none));
	assertTrue (stmt.execute() == 0);
	assertTrue (none.empty());
}


void SQLiteTest::testRowIterator()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	ses << "DROP TABLE IF EXISTS Vectors", now;
	ses << "CREATE TABLE Vectors (int0 INTEGER, flt0 REAL, str0 VARCHAR)", now;

	std::vector<Tuple<int, double, std::string> > v;
	v.push_back(Tuple<int, double, std::string>(1, 1.5f, "3"));
	v.push_back(Tuple<int, double, std::string>(2, 2.5f, "4"));
	v.push_back(Tuple<int, double, std::string>(3, 3.5f, "5"));
	v.push_back(Tuple<int, double, std::string>(4, 4.5f, "6"));

	ses << "INSERT INTO Vectors VALUES (?,?,?)", use(v), now;

	RecordSet rset(ses, "SELECT * FROM Vectors");

	std::ostringstream osLoop;
	RecordSet::ConstIterator it = rset.begin();
	RecordSet::ConstIterator end = rset.end();
	for (int i = 1; it != end; ++it, ++i)
	{
		assertTrue (it->get(0) == i);
		osLoop << *it;
	}
	assertTrue (!osLoop.str().empty());

	std::ostringstream osCopy;
	std::copy(rset.begin(), rset.end(), std::ostream_iterator<Row>(osCopy));
	assertTrue (osLoop.str() == osCopy.str());
}


void SQLiteTest::testRowIteratorLimit()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Ints (int0 INTEGER)", now;
	std::vector<int> v{1, 2, 3, 4};
	ses << "INSERT INTO Ints VALUES (?)", use(v), now;

	Statement stmt = (ses << "SELECT int0 FROM Ints ORDER BY int0", limit(1));
	std::size_t count = 0;
	while (!stmt.done())
	{
		stmt.execute(false);
		RecordSet rset(stmt);
		++count;
		assertEqual (count, rset.rowCount());

		int expected = 0;
		for (auto& row: rset)
		{
			assertTrue (row["int0"] == ++expected);
		}
		assertTrue (expected == static_cast<int>(count));
	}
	assertTrue (count == v.size());
}


void SQLiteTest::testRowIteratorFilter()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Ints (int0 INTEGER)", now;
	std::vector<int> v{1, 2, 3, 4, 5, 6};
	ses << "INSERT INTO Ints VALUES (?)", use(v), now;

	const auto check = [this](RecordSet& rset, const std::string& expected)
	{
		const RecordSet& constSet = rset;
		const std::size_t count = expected.size();
		assertEqual (count, rset.rowCount());

		std::string forward;
		for (auto& row: rset) forward += row.get(0).toString();
		assertEqual (expected, forward);

		std::string constForward;
		for (auto& row: constSet) constForward += row.get(0).toString();
		assertEqual (expected, constForward);

		std::string backward;
		for (RecordSet::Iterator it = rset.end(); it != rset.begin();)
		{
			--it;
			backward.insert(0, it->get(0).toString());
		}
		assertEqual (expected, backward);

		// an offset counts the rows that the filter allows
		for (std::size_t i = 0; i < count; ++i)
			assertEqual (expected.substr(i, 1), (rset.begin() + i)->get(0).toString());
		for (std::size_t i = 0; i < count; ++i)
			assertEqual (expected.substr(i, 1), (rset.end() - (count - i))->get(0).toString());
		assertTrue (rset.begin() + count == rset.end());
		assertTrue (rset.end() - count == rset.begin());

		// an iterator that cannot move keeps its position
		RecordSet::Iterator first = rset.begin();
		RecordSet::Iterator last = rset.end();
		try { --first; fail("must throw"); }
		catch (const Poco::RangeException&) { }
		try { ++last; fail("must throw"); }
		catch (const Poco::RangeException&) { }
		assertTrue (first == rset.begin());
		assertTrue (last == rset.end());
		try { static_cast<void>(rset.begin() + (count + 1)); fail("must throw"); }
		catch (const Poco::RangeException&) { }
		try { static_cast<void>(rset.end() - (count + 1)); fail("must throw"); }
		catch (const Poco::RangeException&) { }
		try { static_cast<void>(rset.end() + 1); fail("must throw"); }
		catch (const Poco::RangeException&) { }

		std::string rows;
		for (const char c: expected) rows += (rows.empty() ? "[" : ",[") + std::string(1, c) + "]";
		std::ostringstream ostr;
		ostr << rset;
		assertEqual (R"({"values":[)" + rows + "]}", ostr.str());
		if (count > 1)
		{
			std::ostringstream second;
			rset.copy(second, 1, 1);
			assertEqual (R"({"values":[[)" + std::string(1, expected[1]) + "]]}", second.str());
		}
		try { rset.copy(ostr, 0, count + 1); fail("must throw"); }
		catch (const Poco::RangeException&) { }
		try { rset.copy(ostr, count + 1); fail("must throw"); }
		catch (const Poco::RangeException&) { }
	};

	const JSONRowFormatter formatter(JSONRowFormatter::JSON_FMT_MODE_SMALL);
	RecordSet rset(ses, "SELECT int0 FROM Ints ORDER BY int0", formatter);
	check(rset, "123456");
	RowFilter::Ptr pFilter = new RowFilter(&rset);
	check(rset, "123456");
	const std::vector<std::tuple<std::string, int, std::string>> filters
	{
		{"<", 3, "12"}, {">", 4, "56"}, {"=", 3, "3"}, {"<>", 1, "23456"}, {"<>", 4, "12356"}, {"<>", 6, "12345"}, {">", 9, ""}
	};
	for (const auto& [comparison, value, expected]: filters)
	{
		pFilter->add("int0", comparison, value);
		check(rset, expected);
		pFilter->remove("int0");
	}

	// the position of a row is the one in the unfiltered result, as for value()
	pFilter->add("int0", ">", 4);
	assertTrue (rset.row(5).get(0) == 6);
	assertTrue (rset.value(0, 5) == 6);
	try { static_cast<void>(rset.row(0)); fail("must throw"); }
	catch (const Poco::InvalidAccessException&) { }
	try { static_cast<void>(rset.row(6)); fail("must throw"); }
	catch (const Poco::RangeException&) { }

	// an iterator of a const RecordSet is a copy
	const RecordSet& constSet = rset;
	++constSet.begin();
	--constSet.end();
	assertTrue (constSet.begin()->get(0) == 5);
	assertTrue (constSet.end() == rset.end());

	// a copy keeps the filter, a move takes it along
	RecordSet copied(rset);
	check(copied, "56");
	RecordSet moved(std::move(copied));
	check(moved, "56");

	// a result without rows
	RecordSet none(ses, "SELECT int0 FROM Ints WHERE int0 > 9", formatter);
	check(none, "");
	RowFilter::Ptr pNoneFilter = new RowFilter(&none);
	pNoneFilter->add("int0", ">", 4);
	check(none, "");

	// a statement that is executed in steps
	Statement stmt = (ses << "SELECT int0 FROM Ints ORDER BY int0", limit(2));
	stmt.execute(false);
	RecordSet steps(stmt, new JSONRowFormatter(JSONRowFormatter::JSON_FMT_MODE_SMALL));
	RowFilter::Ptr pStepsFilter = new RowFilter(&steps);
	pStepsFilter->add("int0", ">", 3);
	check(steps, "");
	stmt.execute(false);
	check(steps, "4");
	stmt.execute(false);
	check(steps, "456");
}


void SQLiteTest::testRowIteratorFilterManyRows()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	const int count = 100000;
	RecordSet rset(ses, "WITH RECURSIVE Ints(int0) AS (SELECT 1 UNION ALL SELECT int0 + 1 FROM Ints WHERE int0 < " +
		std::to_string(count) + ") SELECT int0 FROM Ints");
	RowFilter::Ptr pFilter = new RowFilter(&rset);
	pFilter->add("int0", RowFilter::VALUE_LESS_THAN, 2);
	pFilter->add("int0", RowFilter::VALUE_EQUAL, count);

	RecordSet::Iterator it = rset.begin();
	assertTrue (it->get(0) == 1);
	++it;
	assertTrue (it->get(0) == count);
	--it;
	assertTrue (it == rset.begin());
}


namespace
{
	std::string allowedRows(const RecordSet& rset)
		/// Returns the first column of all rows that the filter allows.
	{
		std::string rows;
		for (std::size_t row = 0; row < rset.getTotalRowCount(); ++row)
		{
			try { rows += rset.value(0, row).toString(); }
			catch (const Poco::InvalidAccessException&) { }
		}
		return rows;
	}
}


void SQLiteTest::testRowFilterConditions()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Pairs (A INTEGER, B INTEGER)", now;
	ses << "INSERT INTO Pairs VALUES (1, 7), (2, 1), (3, 9), (4, 9)", now;
	RecordSet rset(ses, "SELECT A, B FROM Pairs ORDER BY A");
	RowFilter::Ptr pFilter = new RowFilter(&rset);
	const auto clear = [&]
	{
		pFilter->remove("A");
		pFilter->remove("B");
	};

	// one column
	pFilter->add("A", ">", 1);
	pFilter->addAnd("A", "<", 4);
	assertEqual ("23", allowedRows(rset));
	clear();
	pFilter->add("A", "<", 2);
	pFilter->addOr("A", ">", 3);
	assertEqual ("14", allowedRows(rset));
	clear();

	// each condition applies to its own column only
	pFilter->add("A", "=", 1);
	pFilter->addOr("B", "=", 9);
	assertEqual ("134", allowedRows(rset));
	clear();
	pFilter->add("A", "=", 1);
	pFilter->addAnd("B", "=", 9);
	assertEqual ("", allowedRows(rset));
	clear();

	// from left to right in the order of adding, whatever the names of the columns are
	pFilter->add("B", "=", 9);
	pFilter->addAnd("A", "=", 3);
	assertEqual ("3", allowedRows(rset));
	clear();
	pFilter->add("A", "=", 4);
	pFilter->addOr("B", "=", 1);
	pFilter->addAnd("A", "<", 3);
	assertEqual ("2", allowedRows(rset));
	clear();
	pFilter->add("B", "=", 1);
	pFilter->addAnd("A", "<", 3);
	pFilter->addOr("A", "=", 4);
	assertEqual ("24", allowedRows(rset));

	// NOT applies to the result of all conditions
	pFilter->toggleNot();
	assertTrue (pFilter->isNot());
	assertEqual ("13", allowedRows(rset));
	assertTrue (rset.rowCount() == 2);
	assertTrue (pFilter->isAllowed(0));
	assertTrue (!pFilter->isAllowed(1));
	pFilter->toggleNot();
	assertEqual ("24", allowedRows(rset));

	// the case of a name does not matter
	assertTrue (pFilter->exists("A"));
	assertTrue (pFilter->exists("a"));
	assertTrue (!pFilter->exists("C"));
	assertTrue (pFilter->remove("a") == 2);
	assertTrue (!pFilter->exists("A"));
	assertEqual ("2", allowedRows(rset));
	clear();
	assertTrue (pFilter->isEmpty());
	assertEqual ("1234", allowedRows(rset));

	// a condition on a column that the result does not have is ignored
	pFilter->add("C", "=", 1);
	assertEqual ("1234", allowedRows(rset));
	pFilter->addAnd("A", "=", 1);
	assertEqual ("1", allowedRows(rset));

	// a changed filter moves the RecordSet to the first row that it allows
	clear();
	pFilter->remove("C");
	assertTrue (rset.moveLast());
	pFilter->add("A", ">", 2);
	assertTrue (rset["A"] == 3);
	assertTrue (rset.moveLast());
	pFilter->toggleNot();
	assertTrue (rset["A"] == 1);
	assertTrue (rset.moveNext());
	assertTrue (!rset.moveNext());
	pFilter->toggleNot();
	assertTrue (rset["A"] == 3);
	pFilter->remove("A");
	assertTrue (rset["A"] == 1);

	// OP_NOT cannot combine criteria
	try { pFilter->add("A", "=", 1, RowFilter::OP_NOT); fail("must throw"); }
	catch (const Poco::InvalidArgumentException&) { }
	assertTrue (pFilter->isEmpty());

	// an ordering comparison with NULL is false
	RecordSet nulls(ses, "SELECT A, NULLIF(B, 9) AS B FROM Pairs ORDER BY A");
	RowFilter::Ptr pNulls = new RowFilter(&nulls);
	pNulls->add("B", "<", 5);
	assertEqual ("2", allowedRows(nulls));
	pNulls->toggleNot();
	assertEqual ("134", allowedRows(nulls));

	// of two columns with the same name the first one counts, as for value()
	RecordSet twins(ses, "SELECT A, B AS A FROM Pairs ORDER BY Pairs.A");
	RowFilter::Ptr pTwins = new RowFilter(&twins);
	pTwins->add("A", "=", 1);
	assertEqual ("1", allowedRows(twins));
}


void SQLiteTest::testRowFilterChildren()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Pairs (A INTEGER, B INTEGER)", now;
	ses << "INSERT INTO Pairs VALUES (1, 7), (2, 1), (3, 9), (4, 9)", now;
	RecordSet rset(ses, "SELECT A, B FROM Pairs ORDER BY A");
	RowFilter::Ptr pFilter = new RowFilter(&rset);

	// a filter without conditions of its own, and a child without conditions
	RowFilter::Ptr pChild = new RowFilter(pFilter, RowFilter::OP_AND);
	assertTrue (pFilter->isEmpty());
	assertTrue (!rset.isFiltered());
	assertEqual ("1234", allowedRows(rset));
	pChild->add("B", "=", 9);
	assertTrue (!pFilter->isEmpty());
	assertTrue (rset.isFiltered());
	assertEqual ("34", allowedRows(rset));
	assertTrue (rset.rowCount() == 2);

	const auto visited = [](const RecordSet& rs)
	{
		std::string rows;
		for (auto& row: rs) rows += row.get(0).toString();
		return rows;
	};
	assertEqual ("34", visited(rset));
	assertTrue (rset.moveFirst());
	assertTrue (rset["A"] == 3);
	assertTrue (rset.moveNext());
	assertTrue (!rset.moveNext());
	RecordSet copied(rset);
	assertEqual ("34", visited(copied));
	const RecordSet moved(std::move(copied));
	assertEqual ("34", visited(moved));

	// OP_NOT cannot combine filters, and a filter is added only once
	try { static_cast<void>(new RowFilter(pFilter, RowFilter::OP_NOT)); fail("must throw"); }
	catch (const Poco::InvalidArgumentException&) { }
	pFilter->addFilter(pChild, RowFilter::OP_OR);
	assertTrue (pFilter->has(pChild));
	pFilter->removeFilter(pChild);
	assertTrue (!pFilter->has(pChild));
	assertTrue (pFilter->isEmpty());
	pFilter->addFilter(pChild, RowFilter::OP_AND);

	// conditions come before a child, also if they are added later
	pFilter->add("A", "<", 4);
	assertEqual ("3", allowedRows(rset));
	pChild->toggleNot();
	assertEqual ("12", allowedRows(rset));
	pFilter->toggleNot();
	assertEqual ("34", allowedRows(rset));
	pFilter->toggleNot();
	pChild->toggleNot();

	// a child without conditions does not allow or reject anything
	RowFilter::Ptr pNone = new RowFilter(pFilter, RowFilter::OP_OR);
	assertEqual ("3", allowedRows(rset));
	pNone->toggleNot();
	assertEqual ("3", allowedRows(rset));

	// a child of a child
	RowFilter::Ptr pGrandchild = new RowFilter(pNone, RowFilter::OP_AND);
	pGrandchild->add("A", "=", 1);
	pNone->toggleNot();
	assertEqual ("13", allowedRows(rset));
	pNone->removeFilter(pGrandchild);
	pFilter->removeFilter(pNone);
	pFilter->removeFilter(pChild);
	assertEqual ("123", allowedRows(rset));
	pFilter->remove("A");
	assertTrue (pFilter->isEmpty());

	// children from left to right in the order of adding, wherever they are in memory
	std::vector<RowFilter::Ptr> children;
	for (int i = 0; i < 8; ++i)
	{
		children.push_back(new RowFilter(pFilter, i % 2 == 0 ? RowFilter::OP_OR : RowFilter::OP_AND));
		if (i % 2 == 0) children.back()->add("A", ">", 0);
		else children.back()->add("A", "=", i / 2 + 1);
	}
	assertEqual ("4", allowedRows(rset));
	for (auto& pEntry: children) pFilter->removeFilter(pEntry);
	assertEqual ("1234", allowedRows(rset));
}


void SQLiteTest::testRowFilterDateAndUUID()
{
	// a filter reads the columns that it checks without asking itself whether the row is allowed
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Items (id INTEGER, ts TIMESTAMP, uid UUID, dt DATE, tm TIME)", now;
	DateTime ts(2026, 12, 29, 1, 2, 3);
	Poco::UUID uid = Poco::UUIDGenerator::defaultGenerator().createRandom();
	Date dt(2026, 12, 29);
	Time tm(1, 2, 3);
	ses << "INSERT INTO Items VALUES (1, ?, ?, ?, ?)", use(ts), use(uid), use(dt), use(tm), now;
	ses << "INSERT INTO Items (id) VALUES (2)", now;

	for (const std::string& column: {"ts"s, "uid"s, "dt"s, "tm"s})
	{
		RecordSet rs(ses, "SELECT * FROM Items ORDER BY id");
		RowFilter::Ptr pFilter = new RowFilter(&rs);
		RowFilter::Ptr pChild = new RowFilter(pFilter, RowFilter::OP_AND);
		pChild->add(column, RowFilter::VALUE_IS_NULL, 0);
		assertTrue (rs["id"] == 2);
		assertTrue (rs.rowCount() == 1);
		pChild->toggleNot();
		assertTrue (rs["id"] == 1);
		assertTrue (!rs[column].isEmpty());
		assertTrue (rs.rowCount() == 1);
	}
}


void SQLiteTest::testRowFilterCopiedRecordSet()
{
	// The copies of a recordset share its filter. Each has a cursor of its own, which a change of the
	// filter, also of a child, moves to the first allowed row.
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Items (id INTEGER, name VARCHAR)", now;
	ses << "INSERT INTO Items VALUES (1, NULL), (2, 'b'), (3, 'c')", now;
	auto pOriginal = std::make_unique<RecordSet>(ses, "SELECT id, name FROM Items ORDER BY id");
	RecordSet& rs = *pOriginal;
	RowFilter::Ptr pFilter = new RowFilter(&rs);
	RowFilter::Ptr pChild = new RowFilter(pFilter, RowFilter::OP_AND);
	pChild->add("id", "=", 2);
	RecordSet copy(rs);
	assertTrue (rs["id"] == 2);
	assertTrue (copy["id"] == 2);

	pChild->toggleNot();
	assertTrue (rs["id"] == 1);
	assertTrue (copy["id"] == 1);
	assertTrue (copy[0] == 1);
	assertTrue (copy.value("id") == 1);
	assertTrue (copy.value(0) == 1);
	assertTrue (copy.isNull("name"));
	assertTrue (copy.nvl("name", "none"s) == "none");
	assertTrue (copy.nvl(1, "none"s) == "none");

	// the cursor then moves on from there, and only this one
	assertTrue (copy.moveNext());
	assertTrue (copy["id"] == 3);
	assertTrue (!copy.moveNext());
	assertTrue (copy["id"] == 3);
	assertTrue (rs["id"] == 1);
	assertTrue (copy.movePrevious());
	assertTrue (copy["id"] == 1);
	assertTrue (copy.moveLast());
	assertTrue (copy["id"] == 3);

	// a copy of a copy, and a copy that is moved, before they are used
	pChild->toggleNot();
	RecordSet second(copy);
	RecordSet moved(std::move(copy));
	assertTrue (second["id"] == 2);
	assertTrue (moved["id"] == 2);
	assertTrue (!second.moveNext());

	// no row is allowed, and then some are
	pFilter->add("id", ">", 3);
	assertTrue (!moved.moveNext());
	try { static_cast<void>(moved["id"]); fail("must throw"); }
	catch (const Poco::InvalidAccessException&) { }
	pFilter->remove("id");
	assertTrue (moved["id"] == 2);

	// a filter that is removed or added is a change as well
	pFilter->removeFilter(pChild);
	assertTrue (moved["id"] == 1);
	pChild->toggleNot();
	assertTrue (moved.moveNext());
	pFilter->addFilter(pChild, RowFilter::OP_AND);
	assertTrue (moved["id"] == 1);

	// the filter goes on without the recordset that it was created for
	pOriginal.reset();
	pChild->toggleNot();
	assertTrue (moved["id"] == 2);
	assertTrue (second["id"] == 2);
}


void SQLiteTest::testRecordSetMoveWithoutRows()
{
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Ints (int0 INTEGER)", now;

	RecordSet none(ses, "SELECT int0 FROM Ints");
	assertTrue (!none.moveFirst());
	assertTrue (!none.moveNext());
	assertTrue (!none.movePrevious());
	assertTrue (!none.moveLast());
	RowFilter::Ptr pFilter = new RowFilter(&none);
	pFilter->add("int0", "=", 1);
	assertTrue (!none.moveNext());
	assertTrue (!none.movePrevious());

	ses << "INSERT INTO Ints VALUES (1), (2)", now;
	RecordSet rset(ses, "SELECT int0 FROM Ints ORDER BY int0");
	assertTrue (rset.moveNext());
	assertTrue (rset["int0"] == 2);
	assertTrue (!rset.moveNext());
	assertTrue (rset["int0"] == 2);
}


void SQLiteTest::testRowIteratorSwap()
{
	static_assert(std::is_nothrow_swappable_v<Poco::Data::RowIterator>);

	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Ints (int0 INTEGER)", now;
	std::vector<int> v{1, 2, 3};
	ses << "INSERT INTO Ints VALUES (?)", use(v), now;

	RecordSet rset(ses, "SELECT * FROM Ints");
	RecordSet::Iterator it1 = rset.begin();
	RecordSet::Iterator it2 = rset.end();
	assertTrue (it1 != it2);

	Poco::Data::swap(it1, it2);
	assertTrue (it1 == rset.end());
	assertTrue (it2 == rset.begin());

	using std::swap;
	swap(it1, it2);
	assertTrue (it1 == rset.begin());
	assertTrue (it2 == rset.end());
}


void SQLiteTest::testAsync()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Strings", now;
	tmp << "CREATE TABLE IF NOT EXISTS Strings (str INTEGER(10))", now;

	const std::size_t rowCount = 500;
	std::vector<int> data(rowCount);
	Statement stmt = (tmp << "INSERT INTO Strings VALUES(:str)", use(data));
	AsyncWait waitStmt(stmt);
	Statement::Result result = stmt.executeAsync();
	assertTrue (!stmt.isAsync());
	result.wait();
	assertTrue (500 == result.data());

	Statement stmt1 = (tmp << "SELECT * FROM Strings", into(data), async, now);
	AsyncWait waitStmt1(stmt1);
	assertTrue (stmt1.isAsync());
	assertTrue (stmt1.wait() == rowCount);

	// whether a second execution is refused depends on whether the first one
	// has ended; DataTest::testStatementExecuteWhileExecuting() holds the
	// execution to test the refusal
	stmt1.execute();
	stmt1.wait();
	stmt1.execute();
	stmt1.wait();

	stmt = tmp << "SELECT * FROM Strings", into(data), async, now;
	assertTrue (stmt.isAsync());
	stmt.wait();

	assertTrue (stmt.execute() == 0);
	assertTrue (stmt.isAsync());
	stmt.wait();
	result = stmt.executeAsync();

	assertTrue (stmt.wait() == rowCount);
	assertTrue (result.data() == rowCount);
	stmt.setAsync(false);
	assertTrue (!stmt.isAsync());
	assertTrue (stmt.execute() == rowCount);

	stmt = tmp << "SELECT * FROM Strings", into(data), sync, now;
	assertTrue (!stmt.isAsync());
	assertTrue (stmt.wait() == 0);
	assertTrue (stmt.execute() == rowCount);
	result = stmt.executeAsync();
	assertTrue (!stmt.isAsync());
	result.wait();
	assertTrue (result.data() == rowCount);

	assertTrue (0 == rowCount % 10);
	const std::size_t step = rowCount/10;
	data.clear();
	Statement stmt2 = (tmp << "SELECT * FROM Strings", into(data), async, limit(step));
	AsyncWait waitStmt2(stmt2);
	assertTrue (data.size() == 0);
	assertTrue (!stmt2.done());
	std::size_t rows = 0;

	for (std::size_t i = 0; !stmt2.done(); i += step)
	{
		stmt2.execute();
		rows = stmt2.wait();
		assertTrue (step == rows);
		assertTrue (step + i == data.size());
	}
	assertTrue (stmt2.done());
	assertTrue (rowCount == data.size());

	stmt2 = tmp << "SELECT * FROM Strings", reset;
	assertTrue (!stmt2.isAsync());
	assertTrue ("deque" == stmt2.getStorage());
	assertTrue (stmt2.execute() == rowCount);
}


void SQLiteTest::testAny()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Anys", now;
	tmp << "CREATE TABLE Anys (int0 INTEGER, flt0 REAL, str0 VARCHAR)", now;

	Any i = static_cast<Int32>(42);
	Any f = static_cast<double>(42.5);
	Any s = std::string("42");

	tmp << "INSERT INTO Anys VALUES (?, ?, ?)", use(i), use(f), use(s), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Anys", into(count), now;
	assertTrue (1 == count);

	i = 0;
	f = 0.0;
	s = std::string("");
	tmp << "SELECT * FROM Anys", into(i), into(f), into(s), now;
	assertTrue (AnyCast<Int64>(i) == 42);
	assertTrue (AnyCast<double>(f) == 42.5);
	assertTrue (AnyCast<std::string>(s) == "42");
}


void SQLiteTest::testDynamicAny()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Anys", now;
	tmp << "CREATE TABLE Anys (int0 INTEGER, flt0 REAL, str0 VARCHAR, empty INTEGER)", now;

	Var i = static_cast<Int32>(42);
	Var f = static_cast<double>(42.5);
	Var s = std::string("42");
	Var e;
	assertTrue (e.isEmpty());

	tmp << "INSERT INTO Anys VALUES (?, ?, ?, null)", use(i), use(f), use(s), now;

	int count = 0;
	tmp << "SELECT COUNT(*) FROM Anys", into(count), now;
	assertTrue (1 == count);

	i = 0;
	f = 0.0;
	s = std::string("");
	e = 1;
	assertTrue (!e.isEmpty());
	tmp << "SELECT * FROM Anys", into(i), into(f), into(s), into(e), now;
	assertTrue (42 == i);
	assertTrue (42.5 == f);
	assertTrue ("42" == s);
	assertTrue (e.isEmpty());
}


void SQLiteTest::testPair()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	std::string tableName("Simpsons");
	std::pair<std::string, int> junior = std::make_pair("Junior", 12);
	std::pair<std::string, int> senior = std::make_pair("Senior", 99);

	int count = 0;
	std::string result;

	tmp << "DROP TABLE IF EXISTS Simpsons", now;
	tmp << "CREATE TABLE IF NOT EXISTS Simpsons (LastName VARCHAR(30), Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	// these are fine
	tmp << "INSERT INTO Simpsons VALUES(?, ?)", use(junior), now;
	tmp << "INSERT INTO Simpsons VALUES(?, ?)", useRef(senior), now;

	tmp << "SELECT COUNT(*) FROM Simpsons", into(count), now;
	assertTrue (2 == count);

	std::vector<std::pair<std::string, int> > ret;
	tmp << "SELECT * FROM Simpsons", into(ret), range(2,2), now;
	assertTrue (ret[0].second == 12 || ret[1].second == 12);
	assertTrue (ret[0].second == 99 || ret[1].second == 99);
	assertTrue (ret[0].first == "Junior" || ret[1].first == "Junior");
	assertTrue (ret[0].first == "Senior" || ret[1].first == "Senior");
}


void SQLiteTest::testSQLChannel()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS T_POCO_LOG", now;
	tmp << "CREATE TABLE T_POCO_LOG (Source VARCHAR,"
		"Name VARCHAR,"
		"ProcessId INTEGER,"
		"Thread VARCHAR, "
		"ThreadId INTEGER,"
		"Priority INTEGER,"
		"Text VARCHAR,"
		"DateTime DATETIME)", now;

	tmp << "DROP TABLE IF EXISTS T_POCO_LOG_ARCHIVE", now;
	tmp << "CREATE TABLE T_POCO_LOG_ARCHIVE (Source VARCHAR,"
		"Name VARCHAR,"
		"ProcessId INTEGER,"
		"Thread VARCHAR, "
		"ThreadId INTEGER,"
		"Priority INTEGER,"
		"Text VARCHAR,"
		"DateTime DATETIME)", now;

	AutoPtr<SQLChannel> pChannel = new SQLChannel(Poco::Data::SQLite::Connector::KEY, "dummy.db", "TestSQLChannel");
	Stopwatch sw; sw.start();
	while (!pChannel->isRunning())
	{
		Thread::sleep(10);
		if (sw.elapsedSeconds() > 3)
			fail ("SQLChannel timed out");
	}
	// bulk binding mode is not supported by SQLite, but SQLChannel should handle it internally
	pChannel->setProperty("bulk", "true");
	pChannel->setProperty("keep", "2 seconds");

	Message msgInf("InformationSource", "a Informational async message", Message::PRIO_INFORMATION);
	pChannel->log(msgInf);
	while (pChannel->logged() != 1) Thread::sleep(100);

	Message msgWarn("WarningSource", "b Warning async message", Message::PRIO_WARNING);
	pChannel->log(msgWarn);
	while (pChannel->logged() != 2) Thread::sleep(10);

	Message msgInfS("InformationSource", "c Informational sync message", Message::PRIO_INFORMATION);
	pChannel->log(msgInfS);
	while (pChannel->logged() != 3) Thread::sleep(10);
	Message msgWarnS("WarningSource", "d Warning sync message", Message::PRIO_WARNING);
	pChannel->log(msgWarnS);
	while (pChannel->logged() != 4) Thread::sleep(10);

	RecordSet rs(tmp, "SELECT * FROM T_POCO_LOG ORDER by Text");
	size_t rc = rs.rowCount();
	assertTrue(4 == rc);
	assertTrue("InformationSource" == rs["Source"]);
	assertTrue("a Informational async message" == rs["Text"]);
	rs.moveNext();
	assertTrue("WarningSource" == rs["Source"]);
	assertTrue("b Warning async message" == rs["Text"]);
	rs.moveNext();
	assertTrue("InformationSource" == rs["Source"]);
	assertTrue("c Informational sync message" == rs["Text"]);
	rs.moveNext();
	assertTrue("WarningSource" == rs["Source"]);
	assertTrue("d Warning sync message" == rs["Text"]);

	Thread::sleep(3000); // give it time to archive

	Message msgInfA("InformationSource", "e Informational sync message", Message::PRIO_INFORMATION);
	pChannel->log(msgInfA);
	while (pChannel->logged() != 5) Thread::sleep(10);
	Message msgWarnA("WarningSource", "f Warning sync message", Message::PRIO_WARNING);
	pChannel->log(msgWarnA);
	while (pChannel->logged() != 6) Thread::sleep(10);

	RecordSet rs1(tmp, "SELECT * FROM T_POCO_LOG_ARCHIVE");
	assertTrue(4 == rs1.rowCount());

	pChannel->setProperty("keep", "");
	assertTrue("forever" == pChannel->getProperty("keep"));
	RecordSet rs2(tmp, "SELECT * FROM T_POCO_LOG ORDER by Text");
	assertTrue(2 == rs2.rowCount());
	assertTrue("InformationSource" == rs2["Source"]);
	assertTrue("e Informational sync message" == rs2["Text"]);
	rs2.moveNext();
	assertTrue("WarningSource" == rs2["Source"]);
	assertTrue("f Warning sync message" == rs2["Text"]);

	pChannel->setProperty("minBatch", "1024");
	constexpr int mcount { 2000 };
	for (int i = 0; i < mcount; i++)
	{
		Message msgInfG("InformationSource", "g Informational sync message", Message::PRIO_INFORMATION);
		pChannel->log(msgInfG);
	}
	pChannel.reset();
	RecordSet rsl(tmp, "SELECT * FROM T_POCO_LOG");
	assertEquals(2+mcount, rsl.rowCount());
}


void SQLiteTest::testSQLLogger()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS T_POCO_LOG", now;
	tmp << "CREATE TABLE T_POCO_LOG (Source VARCHAR,"
		"Name VARCHAR,"
		"ProcessId INTEGER,"
		"Thread VARCHAR, "
		"ThreadId INTEGER,"
		"Priority INTEGER,"
		"Text VARCHAR,"
		"DateTime DATETIME)", now;

	Logger& root = Logger::root();
	AutoPtr<SQLChannel> pSQLChannel = new SQLChannel(Poco::Data::SQLite::Connector::KEY, "dummy.db", "TestSQLChannel");
	Stopwatch sw; sw.start();
	while (!pSQLChannel->isRunning())
	{
		Thread::sleep(10);
		if (sw.elapsedSeconds() > 3)
			fail ("SQLExecutor::sqlLogger(): SQLChannel timed out");
	}
	root.setChannel(pSQLChannel);
	root.setLevel(Message::PRIO_INFORMATION);

	root.information("a Informational message");
	root.warning("b Warning message");
	root.debug("Debug message");

	while (pSQLChannel->logged() != 2) Thread::sleep(100);
	RecordSet rs(tmp, "SELECT * FROM T_POCO_LOG ORDER by Text");
	assertTrue(2 == rs.rowCount());
	assertTrue("TestSQLChannel" == rs["Source"]);
	assertTrue("a Informational message" == rs["Text"]);
	rs.moveNext();
	assertTrue("TestSQLChannel" == rs["Source"]);
	assertTrue("b Warning message" == rs["Text"]);
}


void SQLiteTest::testArchiveByAgeNothingToArchive()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS T_POCO_LOG", now;
	tmp << "CREATE TABLE T_POCO_LOG (Source VARCHAR,"
		"Name VARCHAR,"
		"ProcessId INTEGER,"
		"Thread VARCHAR, "
		"ThreadId INTEGER,"
		"Priority INTEGER,"
		"Text VARCHAR,"
		"DateTime DATETIME)", now;
	DateTime logged;
	tmp << "INSERT INTO T_POCO_LOG (Text, DateTime) VALUES ('fresh message', ?)", use(logged), now;

	// Without the destination table, running the copy statement would throw.
	tmp << "DROP TABLE IF EXISTS T_POCO_LOG_ARCHIVE", now;

	ArchiveByAgeStrategy strategy(Poco::Data::SQLite::Connector::KEY, "dummy.db", "T_POCO_LOG", "T_POCO_LOG_ARCHIVE", "1 days");
	strategy.archive();

	int count = 0;
	tmp << "SELECT COUNT(*) FROM T_POCO_LOG", into(count), now;
	assertTrue (1 == count);
}


void SQLiteTest::testExternalBindingAndExtraction()
{
	AbstractExtractionVecVec extractionVec;
	AbstractExtractionVec extraction;
	AbstractBindingVec binding;

	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	tmp << "DROP TABLE IF EXISTS Ints", now;
	tmp << "CREATE TABLE Ints (int0 INTEGER, int1 INTEGER, int2 INTEGER)", now;

	int x = 1, y = 2, z = 3;
	binding.push_back(use(x));
	binding.push_back(use(y));
	binding.push_back(use(z));

	tmp << "INSERT INTO Ints VALUES (?,?,?)", use(binding), now;

	Poco::Int64 a = 0, b = 0, c = 0;
	extraction.push_back(into(a));
	extraction.push_back(into(b));
	extraction.push_back(into(c));
	tmp << "SELECT * FROM Ints", into(extraction), now;
	assertTrue (a == x);
	assertTrue (b == y);
	assertTrue (c == z);

	a = 0, b = 0, c = 0;
	extractionVec.push_back(extraction);
	tmp << "SELECT * FROM Ints", into(extractionVec), now;
	assertTrue (a == x);
	assertTrue (b == y);
	assertTrue (c == z);
}


void SQLiteTest::testBindingCount()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	tmp << "DROP TABLE IF EXISTS Ints", now;
	tmp << "CREATE TABLE Ints (int0 INTEGER)", now;

	int i = 42;
	try { tmp << "INSERT INTO Ints VALUES (?)", now; fail("must fail"); }
	catch (ParameterCountMismatchException&) { }
	tmp << "INSERT INTO Ints VALUES (?)", use(i), now;

	i = 0;
	try { tmp << "SELECT int0 from Ints where int0 = ?", into(i), now; fail("must fail"); }
	catch (ParameterCountMismatchException&) { }
	tmp << "SELECT int0 from Ints where int0 = ?", bind(42), into(i), now;
	assertTrue (42 == i);

	tmp << "DROP TABLE IF EXISTS Ints", now;
	tmp << "CREATE TABLE Ints (int0 INTEGER, int1 INTEGER, int2 INTEGER)", now;

	try { tmp << "INSERT INTO Ints VALUES (?,?,?)", bind(42), bind(42), now; fail("must fail"); }
	catch (ParameterCountMismatchException&) { }
}


void SQLiteTest::testMultipleResults()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;

	using Person = Tuple<std::string, std::string, std::string, Poco::UInt32>;
	std::vector<Person> people, people2;
	people.push_back(Person("Simpson", "Homer", "Springfield", 42));
	people.push_back(Person("Simpson", "Bart", "Springfield", 12));
	people.push_back(Person("Simpson", "Lisa", "Springfield", 10));

	Person pHomer;
	int aHomer = 42, aLisa = 10;
	Poco::UInt32 aBart = 0;

	Poco::UInt32 pos1 = 1;
	int pos2 = 2;

	Statement stmt(tmp);
	stmt << "INSERT INTO Person VALUES (?, ?, ?, ?);"
		"SELECT * FROM Person WHERE Age = ?; "
		"SELECT Age FROM Person WHERE FirstName = 'Bart'; "
		"SELECT * FROM Person WHERE Age = ? OR Age = ? ORDER BY Age;"
		, use(people)
		, into(pHomer, from(0)), use(aHomer)
		, into(aBart, from(pos1))
		, into(people2, from(pos2)), use(aLisa), use(aHomer);

	assertTrue (7 == stmt.execute());
	assertTrue (Person("Simpson", "Homer", "Springfield", 42) == pHomer);
	assertTrue (12 == aBart);
	assertTrue (2 == people2.size());
	assertTrue (Person("Simpson", "Lisa", "Springfield", 10) == people2[0]);
	assertTrue (Person("Simpson", "Homer", "Springfield", 42) == people2[1]);

	tmp << "DELETE FROM Person", now;
	pHomer = Person();
	aBart = 0;
	people2.clear();

	assertTrue (7 == stmt.execute());
	assertTrue (Person("Simpson", "Homer", "Springfield", 42) == pHomer);
	assertTrue (12 == aBart);
	assertTrue (2 == people2.size());
	assertTrue (Person("Simpson", "Lisa", "Springfield", 10) == people2[0]);
	assertTrue (Person("Simpson", "Homer", "Springfield", 42) == people2[1]);

	// re-execution after a failed batch
	tmp << "DROP TABLE IF EXISTS TabA", now;
	tmp << "DROP TABLE IF EXISTS TabB", now;
	tmp << "CREATE TABLE TabA (x INTEGER)", now;
	tmp << "CREATE TABLE TabB (z INTEGER)", now;
	tmp << "INSERT INTO TabA VALUES (1)", now;
	tmp << "INSERT INTO TabB VALUES (7)", now;

	std::vector<int> resA, resB;
	Statement batchStmt(tmp);
	batchStmt << "SELECT x FROM TabA; SELECT z FROM TabB", into(resA), into(resB, from(1));

	assertTrue (2 == batchStmt.execute());
	assertTrue (1 == resA.size() && 1 == resA[0]);
	assertTrue (1 == resB.size() && 7 == resB[0]);

	tmp << "DROP TABLE TabB", now;
	resA.clear();
	resB.clear();
	try
	{
		batchStmt.execute();
		fail("must fail because TabB was dropped");
	}
	catch (Poco::Exception&)
	{
	}

	tmp << "CREATE TABLE TabB (z INTEGER)", now;
	tmp << "INSERT INTO TabB VALUES (7)", now;
	resA.clear();
	resB.clear();

	assertTrue (2 == batchStmt.execute());
	assertTrue (1 == resA.size() && 1 == resA[0]);
	assertTrue (1 == resB.size() && 7 == resB[0]);

	tmp << "DROP TABLE IF EXISTS TabA", now;
	tmp << "DROP TABLE IF EXISTS TabB", now;
}


void SQLiteTest::testReconnect()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;

	std::string lastName = "lastName";
	std::string firstName("firstName");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;

	session << "INSERT INTO PERSON VALUES (?,?,?,?)", use(lastName), use(firstName), use(address), use(age), now;

	count = 0;
	session << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);

	assertTrue (session.isConnected());
	session.close();
	assertTrue (!session.isConnected());
	try
	{
		session << "SELECT LastName FROM PERSON", into(result), now;
		fail ("must fail");
	}
	catch(NotConnectedException&){ }
	assertTrue (!session.isConnected());

	session.open();
	assertTrue (session.isConnected());
	session << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);
	assertTrue (session.isConnected());
}


void SQLiteTest::testClosedSession()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;

	int count = -1;
	Statement stmt = (session << "SELECT COUNT(*) FROM PERSON", into(count));
	stmt.execute();
	assertTrue (count == 0);

	// closing the session ends the transaction in progress
	session.begin();
	assertTrue (session.isTransaction());
	session.close();
	assertTrue (!session.isConnected());
	assertTrue (!session.isTransaction());

	try
	{
		stmt.execute();
		fail ("must fail");
	}
	catch (NotConnectedException&) { }

	try
	{
		session.begin();
		fail ("must fail");
	}
	catch (NotConnectedException&) { }

	// without a connection, no transaction can be open
	assertTrue (session.getFeature("autoCommit"));
	{
		Transaction trans(session, false);
		assertTrue (!trans.isActive());
	}

	try
	{
		Transaction trans(session);
		fail ("must fail");
	}
	catch (NotConnectedException&) { }

	try
	{
		session.setConnectionTimeout(5);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	session.open();
	assertTrue (session.isConnected());
	assertTrue (!session.isTransaction());
	assertTrue (session.getFeature("autoCommit"));
	session.setConnectionTimeout(5);
	assertTrue (session.getConnectionTimeout() == 5);

	// the statement compiled before close() runs on the new connection
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	stmt.execute();
	assertTrue (count == 1);

	Transaction trans(session);
	assertTrue (trans.isActive());
	trans.rollback();
}


void SQLiteTest::testSessionHandle()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;
	assertTrue (Utility::dbHandle(session) != nullptr);

	session.close();
	assertTrue (Utility::dbHandle(session) == nullptr);

	try
	{
		Utility::setAttachedLimit(session, 5);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	try
	{
		Utility::fileToMemory(session, "dummy.db");
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	try
	{
		Utility::memoryToFile("dsk.db", session);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	Poco::Int64 val = 2;
	try
	{
		Utility::registerUpdateHandler(session, &sqliteUpdateCallbackFn, &val);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	// disabling needs no connection: close() has disabled everything
	assertTrue (!Utility::registerUpdateHandler(session, static_cast<Utility::UpdateCallbackType>(nullptr), &val));

	try
	{
		Notifier notifier(session);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	{
		// nothing to enable, so nothing needs the connection
		Notifier notifier(session, static_cast<Notifier::EnabledEventType>(0));
		assertTrue (!notifier.updateEnabled());
		assertTrue (notifier.disableAll());
	}

	// after open(), dbHandle() returns the handle of the new connection
	session.open();
	assertTrue (Utility::dbHandle(session) != nullptr);
	_insertCounter = 0;
	assertTrue (Utility::registerUpdateHandler(session, &sqliteUpdateCallbackFn, &val));
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);
	assertTrue (Utility::registerUpdateHandler(session, static_cast<Utility::UpdateCallbackType>(nullptr), &val));

	Session moved(std::move(session));
	assertTrue (Utility::dbHandle(moved) != nullptr);
	try
	{
		static_cast<void>(Utility::dbHandle(session));
		fail ("must fail");
	}
	catch (NullPointerException&) { }
}


void SQLiteTest::testRecordSetCopyFilter()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Ages", now;
	session << "CREATE TABLE Ages (Name VARCHAR(30), Age INTEGER)", now;
	session << "INSERT INTO Ages VALUES ('Lisa', 10), ('Marge', 40)", now;

	Statement stmt = (session << "SELECT Name, Age FROM Ages ORDER BY Age", now);
	RecordSet rs(stmt);
	RowFilter::Ptr pYoung = new RowFilter(&rs);
	pYoung->add("Age", RowFilter::VALUE_LESS_THAN, 30);
	RecordSet young(rs);
	assertTrue (1 == young.rowCount());

	// another filter for the original leaves the copy filtered by the first one
	RowFilter::Ptr pOld = new RowFilter(&rs);
	pOld->add("Age", RowFilter::VALUE_GREATER_THAN, 30);
	assertTrue (1 == young.rowCount());
	assertTrue (young.moveFirst());
	assertTrue (young["Name"].convert<std::string>() == "Lisa");
	assertTrue (1 == rs.rowCount());
	assertTrue (rs.moveFirst());
	assertTrue (rs["Name"].convert<std::string>() == "Marge");
}


void SQLiteTest::testRecordSetCopyWithoutRows()
{
	Session session (Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE Ages (Name VARCHAR(30), Age INTEGER)", now;
	session << "INSERT INTO Ages VALUES ('Lisa', 10), ('Marge', 40)", now;
	const std::string query = "SELECT Name, Age FROM Ages WHERE Age > 90";
	const auto output = [](const RecordSet& rs)
	{
		std::ostringstream ostr;
		ostr << rs;
		return ostr.str();
	};

	RecordSet withRows(session, "SELECT Name, Age FROM Ages");
	RecordSet withoutRows(session, query);
	const std::string table = output(withRows);
	const std::string header = table.substr(0, table.find("Lisa"));
	assertTrue (!header.empty());
	assertEqual (header, output(withoutRows));

	// As for a result with rows, the range must not end after the last row.
	std::ostringstream ostr;
	withoutRows.copy(ostr, 0, 0);
	assertEqual (header, ostr.str());
	try { withoutRows.copy(ostr, 1); fail("must throw"); }
	catch (const Poco::RangeException&) { }
	try { withoutRows.copy(ostr, 0, 1); fail("must throw"); }
	catch (const Poco::RangeException&) { }

	assertEqual (R"({"names":["Name","Age"],"values":[]})", output(RecordSet(session, query, JSONRowFormatter())));
	assertEqual (R"({"values":[]})",
		output(RecordSet(session, query, JSONRowFormatter(JSONRowFormatter::JSON_FMT_MODE_SMALL))));
	assertEqual (R"({"count":0,"values":[]})",
		output(RecordSet(session, query, JSONRowFormatter(JSONRowFormatter::JSON_FMT_MODE_FULL))));

	// a filter that allows no row
	RecordSet filtered(session, "SELECT Name, Age FROM Ages");
	RowFilter::Ptr pFilter = new RowFilter(&filtered);
	pFilter->add("Age", RowFilter::VALUE_GREATER_THAN, 90);
	assertTrue (filtered.rowCount() == 0);
	assertEqual (header, output(filtered));

	// a bulk formatter
	class BulkFormatter: public Poco::Data::RowFormatter
	{
	public:
		BulkFormatter(): Poco::Data::RowFormatter("", "", FORMAT_BULK)
		{
		}

		using Poco::Data::RowFormatter::formatNames;
		using Poco::Data::RowFormatter::formatValues;

		void formatNames(const NameVecPtr pNames) override
		{
			_text = std::to_string(pNames->size()) + " names";
		}

		void formatValues(const ValueVec& vals) override
		{
			_text += ", a row";
		}

		[[nodiscard]] const std::string& toString() override
		{
			return _text;
		}

	private:
		std::string _text;
	};
	assertEqual ("2 names", output(RecordSet(session, query, BulkFormatter())));
	assertEqual ("2 names, a row, a row", output(RecordSet(session, "SELECT Name, Age FROM Ages", BulkFormatter())));

	// The rows count, not whether the statement had rows when the RecordSet was created.
	Statement statement(session);
	int age = 90;
	statement << "SELECT Name, Age FROM Ages WHERE Age > ?", use(age);
	statement.execute();
	RecordSet changing(statement);
	assertEqual (header, output(changing));
	age = 0;
	statement.execute();
	assertTrue (changing.rowCount() == 2);
	try { static_cast<void>(output(changing)); fail("must throw"); }
	catch (const Poco::InvalidAccessException&) { }
	changing.reset(statement);
	assertEqual (table, output(changing));

	// a statement without a result
	RecordSet noResult(session, "CREATE TABLE Names (Name VARCHAR(30))");
	try { static_cast<void>(output(noResult)); fail("must throw"); }
	catch (const Poco::InvalidAccessException&) { }
}


void SQLiteTest::testRecordSetConstOutput()
{
	// the row formatter and the rows are created on demand, also for a recordset that is const
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Items (id INTEGER)", now;
	ses << "INSERT INTO Items VALUES (1), (2)", now;
	for (const std::string& query: {"SELECT id FROM Items WHERE 1 = 0"s, "SELECT id FROM Items"s})
	{
		const RecordSet constant(ses, query);
		RecordSet changing(ses, query, Poco::Data::SimpleRowFormatter());
		std::ostringstream ofConstant;
		std::ostringstream ofChanging;
		ofConstant << constant;
		ofChanging << changing;
		assertTrue (ofConstant.str().find("id") != std::string::npos);
		assertEqual (ofChanging.str(), ofConstant.str());
	}
}


void SQLiteTest::testRecordSetNamesWithoutRows()
{
	class NamesFormatter: public Poco::Data::RowFormatter
		/// Returns the names in a string of its own.
	{
	public:
		using Poco::Data::RowFormatter::formatNames;

		std::string& formatNames(const NameVecPtr pNames, std::string&) override
		{
			_names.clear();
			for (const std::string& name: *pNames) _names += name + ',';
			return _names;
		}

	private:
		std::string _names;
	};

	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Items (a INTEGER, b VARCHAR)", now;
	ses << "INSERT INTO Items VALUES (1, 'x')", now;
	const auto text = [](RecordSet& rs)
	{
		std::ostringstream out;
		out << rs;
		return out.str();
	};
	RecordSet some(ses, "SELECT a, b FROM Items", NamesFormatter());
	RecordSet none(ses, "SELECT a, b FROM Items WHERE 1 = 0", NamesFormatter());
	assertEqual ("a,b,", text(some));
	assertEqual ("a,b,", text(none));

	// one extraction for both columns
	std::tuple<int, std::string> row;
	Statement stmt(ses);
	stmt << "SELECT a, b FROM Items WHERE 1 = 0", into(row), now;
	RecordSet composite(stmt, new Poco::Data::JSONRowFormatter);
	assertEqual (R"({"names":["a","b"],"values":[]})", text(composite));
}


void SQLiteTest::testRecordSetFormatterOfCopy()
{
	// a formatter that a copy gets leaves the rows that it shares with the original as they are
	Session ses (Poco::Data::SQLite::Connector::KEY, ":memory:");
	ses << "CREATE TABLE Items (id INTEGER)", now;
	ses << "INSERT INTO Items VALUES (1), (2), (3)", now;
	const auto text = [](RecordSet& rs)
	{
		std::ostringstream out;
		out << rs;
		return out.str();
	};
	RecordSet rs(ses, "SELECT id FROM Items ORDER BY id", Poco::Data::JSONRowFormatter());
	assertTrue (rs.row(2).get(0) == 3);
	RecordSet copy(rs);
	copy.setRowFormatter(new Poco::Data::JSONRowFormatter);
	RowFilter::Ptr pFilter = new RowFilter(&rs);
	pFilter->add("id", ">", 1);
	assertEqual (R"({"names":["id"],"values":[[2],[3]]})", text(rs));
	assertEqual (R"({"names":["id"],"values":[[1],[2],[3]]})", text(copy));

	// and the other way round
	rs.setRowFormatter(new Poco::Data::SimpleRowFormatter);
	assertEqual (R"({"names":["id"],"values":[[1],[2],[3]]})", text(copy));
	assertTrue (text(rs).find('{') == std::string::npos);
}


void SQLiteTest::testRecordSetToJSON()
{
	Session session (Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE Items (\"the \"\"name\"\"\" VARCHAR(30), Data BLOB, Price REAL)", now;
	session << "INSERT INTO Items VALUES ('a\"b', x'00FF22', 0.5), (NULL, NULL, 9e999)", now;

	RecordSet rs(session, "SELECT * FROM Items", JSONRowFormatter(JSONRowFormatter::JSON_FMT_MODE_FULL));
	for (int i = 0; i < 2; ++i)
	{
		std::ostringstream ostr;
		ostr << rs;
		assertEqual (R"({"count":2,"values":[{"the \"name\"":"a\"b","Data":"AP8i","Price":0.5},)"
			R"({"the \"name\"":null,"Data":null,"Price":null}]})", ostr.str());
	}
}


void SQLiteTest::testRecordSetFilterOwnRows()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Ages", now;
	session << "CREATE TABLE Ages (Name VARCHAR(30), Age INTEGER)", now;
	session << "INSERT INTO Ages VALUES ('Lisa', 10), ('Marge', 40)", now;

	Statement stmt = (session << "SELECT Name, Age FROM Ages ORDER BY Age", now);
	RecordSet rs(stmt);
	RowFilter::Ptr pYoung = new RowFilter(&rs);
	pYoung->add("Age", RowFilter::VALUE_LESS_THAN, 30);
	RecordSet young(rs);

	// the original gets the rows of another query; the copy keeps its rows and
	// shares the filter, which each recordset applies to its own rows
	Statement desc = (session << "SELECT Name, Age FROM Ages ORDER BY Age DESC", now);
	rs.reset(desc);
	assertTrue (1 == young.rowCount());
	assertTrue (young.moveFirst());
	assertTrue (young["Name"].convert<std::string>() == "Lisa");
	assertTrue (1 == rs.rowCount());
	assertTrue (rs.moveFirst());
	assertTrue (rs["Name"].convert<std::string>() == "Lisa");
}


void SQLiteTest::testRecordSetFilterNull()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Ages", now;
	session << "CREATE TABLE Ages (Name VARCHAR(30), Age INTEGER)", now;
	session << "INSERT INTO Ages VALUES ('Lisa', 10), ('Marge', 40), ('Bart', NULL)", now;

	const Statement stmt = (session << "SELECT Name, Age FROM Ages", now);
	RecordSet rs(stmt);
	assertTrue (3 == rs.rowCount());

	// an ordering comparison with NULL is false; NULL differs from every value
	const std::vector<std::pair<RowFilter::Comparison, std::size_t>> expected = {
		{RowFilter::VALUE_LESS_THAN, 1},
		{RowFilter::VALUE_LESS_THAN_OR_EQUAL, 1},
		{RowFilter::VALUE_GREATER_THAN, 1},
		{RowFilter::VALUE_GREATER_THAN_OR_EQUAL, 1},
		{RowFilter::VALUE_EQUAL, 0},
		{RowFilter::VALUE_NOT_EQUAL, 3},
		{RowFilter::VALUE_IS_NULL, 1}
	};
	for (const auto& [comparison, rows]: expected)
	{
		RowFilter::Ptr pFilter = new RowFilter(&rs);
		pFilter->add("Age", comparison, 30);
		assertEqual (rows, rs.rowCount());
	}

	// two empty Vars are equivalent, but an ordering comparison with NULL stays false
	for (const auto comparison: {RowFilter::VALUE_LESS_THAN, RowFilter::VALUE_LESS_THAN_OR_EQUAL,
		RowFilter::VALUE_GREATER_THAN, RowFilter::VALUE_GREATER_THAN_OR_EQUAL})
	{
		RowFilter::Ptr pFilter = new RowFilter(&rs);
		pFilter->add("Age", comparison, Poco::Dynamic::Var());
		assertTrue (0 == rs.rowCount());
	}
}


void SQLiteTest::testRecordSetFilterComparandOfOtherKind()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Ages", now;
	session << "CREATE TABLE Ages (Name VARCHAR(30), Age INTEGER)", now;
	session << "INSERT INTO Ages VALUES ('Lisa', 10), ('Marge', 40)", now;

	// the text of a number compares as the number
	const Statement stmt = (session << "SELECT Name, Age FROM Ages", now);
	RecordSet rs(stmt);
	RowFilter::Ptr pFilter = new RowFilter(&rs);
	pFilter->add("Age", RowFilter::VALUE_EQUAL, "40");
	assertTrue (1 == rs.rowCount());
	assertTrue (rs.moveFirst());
	assertTrue (rs["Name"].convert<std::string>() == "Marge");
	pFilter = new RowFilter(&rs);
	pFilter->add("Age", RowFilter::VALUE_LESS_THAN, "100");
	assertTrue (2 == rs.rowCount());

	// SQLite declares no type for an expression, so its values are strings
	const Statement twice = (session << "SELECT Name, Age * 2 AS Twice FROM Ages", now);
	RecordSet rsTwice(twice);
	pFilter = new RowFilter(&rsTwice);
	pFilter->add("Twice", RowFilter::VALUE_EQUAL, 80);
	assertTrue (1 == rsTwice.rowCount());
	assertTrue (rsTwice.moveFirst());
	assertTrue (rsTwice["Name"].convert<std::string>() == "Marge");
	pFilter = new RowFilter(&rsTwice);
	pFilter->add("Twice", RowFilter::VALUE_LESS_THAN, 100);
	assertTrue (2 == rsTwice.rowCount());
}


void SQLiteTest::testRecordSetValueComparisonConverts()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Flags", now;
	session << "CREATE TABLE Flags (Name VARCHAR(30), Active BOOLEAN, Flag INTEGER)", now;
	session << "INSERT INTO Flags VALUES ('Lisa', 1, 1), ('Marge', 0, 0)", now;

	// SQLite declares no type for COUNT(*), so its value is a string
	const Statement count = (session << "SELECT COUNT(*) AS n FROM Flags", now);
	RecordSet rsCount(count);
	assertTrue (rsCount.moveFirst());
	assertTrue (rsCount["n"].isString());
	assertTrue (rsCount["n"] == 2);
	assertTrue (2 == rsCount["n"]);
	assertTrue (rsCount["n"] != 1);
	assertTrue (rsCount["n"] > 0);
	assertTrue (rsCount["n"] < 5);
	assertTrue (rsCount["n"] < 10);
	assertTrue (!(rsCount["n"] > 5));

	const Statement flags = (session << "SELECT Active, Flag FROM Flags ORDER BY Name", now);
	RecordSet rsFlags(flags);
	assertTrue (rsFlags.moveFirst());
	assertTrue (rsFlags["Active"] == 1);
	assertTrue (rsFlags["Flag"] == true);
	assertTrue (rsFlags.moveNext());
	assertTrue (rsFlags["Active"] == 0);
	assertTrue (rsFlags["Active"] != 1);
	assertTrue (rsFlags["Flag"] == false);
	assertTrue (rsFlags["Flag"] != true);
}


void SQLiteTest::testRecordSetSwap()
{
	static_assert(std::is_nothrow_swappable_v<RecordSet>);

	Session session(Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS SwapPeople", now;
	session << "DROP TABLE IF EXISTS SwapCities", now;
	session << "CREATE TABLE SwapPeople (Name VARCHAR(30), Age INTEGER)", now;
	session << "CREATE TABLE SwapCities (City VARCHAR(30), Code VARCHAR(10), Pop INTEGER)", now;
	session << "INSERT INTO SwapPeople VALUES ('Lisa', 10), ('Bart', 12), ('Marge', 40)", now;
	session << "INSERT INTO SwapCities VALUES ('Shelbyville', 'SH', 25000), ('Springfield', 'SP', 30000)", now;

	Statement peopleStmt = (session << "SELECT Name, Age FROM SwapPeople ORDER BY Age", now);
	Statement citiesStmt = (session << "SELECT City, Code, Pop FROM SwapCities ORDER BY City", now);

	RecordSet rs1(peopleStmt);
	RowFilter::Ptr pFilter1 = new RowFilter(&rs1);
	pFilter1->add("Age", RowFilter::VALUE_LESS_THAN, 30);
	rs1.setTotalRowCount(300);
	// populate cached rows and move cursor to row 1 ("Bart")
	const Row* pPeopleRow0 = &rs1.row(0);
	assertEqual ("Lisa"s, rs1.row(0)[0].convert<std::string>());
	assertEqual ("Bart"s, rs1.row(1)[0].convert<std::string>());
	assertTrue (rs1.moveFirst());
	assertTrue (rs1.moveNext());
	assertEqual ("Bart"s, rs1["Name"].convert<std::string>());

	RecordSet rs2(citiesStmt);
	rs2.setTotalRowCount(200);
	// populate cached row and move cursor to row 1 ("Springfield")
	const Row* pCitiesRow0 = &rs2.row(0);
	assertEqual ("Shelbyville"s, rs2.row(0)[0].convert<std::string>());
	assertTrue (rs2.moveLast());
	assertEqual ("Springfield"s, rs2["City"].convert<std::string>());

	auto assertHasPeople = [&](RecordSet& rs)
	{
		assertEqual (2u, rs.columnCount());
		assertEqual ("Name"s, rs.columnName(0));
		assertEqual (3u, rs.extractedRowCount());
		assertEqual (2u, rs.rowCount());
		assertEqual (300u, rs.getTotalRowCount());
		assertTrue (rs.isFiltered());
		assertEqual ("Bart"s, rs["Name"].convert<std::string>());
		assertEqual (12, rs["Age"].convert<int>());
		assertTrue (pPeopleRow0 == &rs.row(0));
		assertEqual ("Lisa"s, rs.row(0)[0].convert<std::string>());
		assertEqual ("Bart"s, rs.row(1)[0].convert<std::string>());

		const RecordSet& crs = rs;
		assertTrue (crs.begin() != crs.end());
		std::vector<std::string> names;
		for (auto& row: rs)
		{
			names.push_back(row[0].convert<std::string>());
		}
		assertEqual (2u, names.size());
		assertEqual ("Lisa"s, names[0]);
		assertEqual ("Bart"s, names[1]);
	};

	auto assertHasCities = [&](RecordSet& rs)
	{
		assertEqual (3u, rs.columnCount());
		assertEqual ("City"s, rs.columnName(0));
		assertEqual (2u, rs.extractedRowCount());
		assertEqual (2u, rs.rowCount());
		assertEqual (200u, rs.getTotalRowCount());
		assertFalse (rs.isFiltered());
		assertEqual ("Springfield"s, rs["City"].convert<std::string>());
		assertEqual ("SP"s, rs["Code"].convert<std::string>());
		assertTrue (pCitiesRow0 == &rs.row(0));
		assertEqual ("Shelbyville"s, rs.row(0)[0].convert<std::string>());
		assertEqual ("Springfield"s, rs.row(1)[0].convert<std::string>());

		const RecordSet& crs = rs;
		assertTrue (crs.begin() != crs.end());
		std::vector<std::string> cities;
		for (auto& row: rs)
		{
			cities.push_back(row[0].convert<std::string>());
		}
		assertEqual (2u, cities.size());
		assertEqual ("Shelbyville"s, cities[0]);
		assertEqual ("Springfield"s, cities[1]);
	};

	// 1. member swap; an iterator taken before stays with its recordset object
	RecordSet::Iterator rs1First = rs1.begin();
	assertEqual ("Lisa"s, (*rs1First)[0].convert<std::string>());
	rs1.swap(rs2);
	assertEqual ("Shelbyville"s, (*rs1First)[0].convert<std::string>());
	assertHasCities(rs1);
	assertHasPeople(rs2);
	assertEqual ("Shelbyville"s, (*rs1.begin())[0].convert<std::string>());
	assertEqual ("Lisa"s, (*rs2.begin())[0].convert<std::string>());

	// 2. qualified free swap
	Poco::Data::swap(rs1, rs2);
	assertHasPeople(rs1);
	assertHasCities(rs2);

	// 3. unqualified ADL swap (no using namespace Poco::Data here)
	swap(rs1, rs2);
	assertHasCities(rs1);
	assertHasPeople(rs2);

	// 4. using std::swap + unqualified swap
	using std::swap;
	swap(rs1, rs2);
	assertHasPeople(rs1);
	assertHasCities(rs2);

	// 5. std::ranges::swap
	std::ranges::swap(rs1, rs2);
	assertHasCities(rs1);
	assertHasPeople(rs2);

	// 6. swap populated with empty recordset
	Statement emptyStmt = (session << "SELECT Name, Age FROM SwapPeople WHERE Age > 100", now);
	RecordSet emptyRs(emptyStmt);
	assertTrue (emptyRs.begin() == emptyRs.end());
	assertEqual (0u, emptyRs.rowCount());

	emptyRs.swap(rs2);
	assertHasPeople(emptyRs);
	assertTrue (emptyRs.begin() != emptyRs.end());
	assertEqual ("Lisa"s, (*emptyRs.begin())[0].convert<std::string>());
	assertTrue (rs2.begin() == rs2.end());
	assertEqual (0u, rs2.rowCount());
	assertFalse (rs2.isFiltered());

	// 7. the filter stays bound to the survivor after temp is destroyed
	Statement byNameStmt = (session << "SELECT Name, Age FROM SwapPeople ORDER BY Name", now);
	RecordSet survivor(emptyStmt);
	assertTrue (survivor.begin() == survivor.end());
	RowFilter::Ptr pSurvFilter;
	RowFilter::Ptr pSurvChild;
	{
		RecordSet temp(byNameStmt);
		pSurvFilter = new RowFilter(&temp);
		pSurvFilter->add("Age", RowFilter::VALUE_LESS_THAN, 30);
		pSurvChild = new RowFilter(pSurvFilter, RowFilter::OP_AND);
		pSurvChild->add("Age", RowFilter::VALUE_GREATER_THAN, 10);
		assertEqual (1u, temp.rowCount());
		assertEqual ("Bart"s, temp.row(0)[0].convert<std::string>());
		assertTrue (temp.moveFirst());
		assertEqual ("Bart"s, temp["Name"].convert<std::string>());
		survivor.swap(temp);
	}

	assertEqual (1u, survivor.rowCount());
	assertTrue (survivor.isFiltered());
	assertEqual ("Bart"s, survivor["Name"].convert<std::string>());
	assertEqual ("Bart"s, (*survivor.begin())[0].convert<std::string>());
	std::vector<std::string> survivorNames;
	for (RecordSet::Iterator it = survivor.begin(); it != survivor.end(); ++it)
	{
		survivorNames.push_back((*it)[0].convert<std::string>());
	}
	assertEqual (1u, survivorNames.size());
	assertEqual ("Bart"s, survivorNames[0]);
	assertTrue (survivor.begin() != survivor.end());
	assertTrue (pSurvFilter->isAllowed(0));
	assertFalse (pSurvFilter->isAllowed(1));
	assertFalse (pSurvFilter->isAllowed(2));
	std::ostringstream os;
	os << survivor;
	assertTrue (os.str().find("Bart") != std::string::npos);
	assertTrue (os.str().find("Lisa") == std::string::npos);
	assertTrue (os.str().find("Marge") == std::string::npos);

	// mutating the filter rewinds the surviving recordset without touching destroyed temp
	pSurvFilter->removeFilter(pSurvChild);
	assertEqual (2u, survivor.rowCount());
	assertEqual ("Bart"s, survivor["Name"].convert<std::string>());
	assertTrue (survivor.moveNext());
	assertEqual ("Lisa"s, survivor["Name"].convert<std::string>());
	assertFalse (survivor.moveNext());
	assertTrue (1 == pSurvChild->referenceCount());
}


void SQLiteTest::testOpenConnected()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	sqlite3* pDB = Utility::dbHandle(session);

	try
	{
		session.open();
		fail ("must fail");
	}
	catch (InvalidAccessException&) { }

	// the session's own connection string does not open a second connection either
	try
	{
		session.open(session.impl()->connectionString());
		fail ("must fail");
	}
	catch (InvalidAccessException&) { }

	assertTrue (session.isConnected());
	assertTrue (Utility::dbHandle(session) == pDB);
	int one = 0;
	session << "SELECT 1", into(one), now;
	assertTrue (one == 1);
}


void SQLiteTest::testReconnectTimeout()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session.setConnectionTimeout(5);

	session.reconnect();
	assertTrue (session.getConnectionTimeout() == 5);

	// the new connection waits for a lock as long as the old one did
	int timeout = 0;
	session << "PRAGMA busy_timeout", into(timeout), now;
	assertTrue (timeout == 5000);
}


void SQLiteTest::testStatementAfterReconnect()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;

	// not compiled yet: nothing keeps the old connection after reconnect()
	int count = -1;
	Statement stmt = (session << "SELECT COUNT(*) FROM PERSON", into(count));
	session.reconnect();
	stmt.execute();
	assertTrue (count == 0);

	// compiled: runs on the connection the session has now
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	session.reconnect();
	stmt.execute();
	assertTrue (count == 1);
}


void SQLiteTest::testPausedStatementAfterReconnect()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");

	session << "DROP TABLE IF EXISTS Strings", now;
	session << "CREATE TABLE Strings (str VARCHAR(30))", now;
	session << "INSERT INTO Strings VALUES ('a'), ('b'), ('c')", now;

	std::string str;
	Statement stmt = (session << "SELECT str FROM Strings ORDER BY str", into(str), limit(1));
	stmt.execute();
	assertTrue (stmt.paused());
	assertTrue (str == "a");

	// the rest of the result is not read through the connection that reconnect() closed
	session.reconnect();
	try
	{
		stmt.execute();
		fail ("must fail");
	}
	catch (NotConnectedException&) { }
	assertTrue (stmt.done());

	// nor does that connection keep its lock on the database:
	// without a busy timeout, a write would fail at once
	session.setConnectionTimeout(0);
	session << "DELETE FROM Strings WHERE str = 'b'", now;

	// executed again, the query starts over on the connection the session has now,
	// and goes on there after a pause
	stmt.execute();
	assertTrue (stmt.paused());
	assertTrue (str == "a");
	stmt.execute();
	assertTrue (stmt.done());
	assertTrue (str == "c");
}


void SQLiteTest::testCloseRollsBack()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	// a lock still held makes a write fail at once, not after the busy timeout
	session.setConnectionTimeout(0);

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE Person (LastName VARCHAR(30),"
		"FirstName VARCHAR(30),"
		"Address VARCHAR(30),"
		"Age INTEGER)", now;

	Notifier notifier(session, Notifier::SQLITE_NOTIFY_ROLLBACK);
	notifier.rollback += delegate(this, &SQLiteTest::onRollback);
	_rollbackCounter = 0;

	// the statement is still compiled on the connection when the session is closed
	session.begin();
	Statement insert(session);
	insert << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	session.close();
	// close() disables the callbacks before it rolls back
	assertTrue (_rollbackCounter == 0);
	notifier.rollback -= delegate(this, &SQLiteTest::onRollback);

	// the transaction has released its lock: another connection can write
	Session other (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	other.setConnectionTimeout(0);
	try
	{
		other << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 8)", now;
	}
	catch (Poco::Data::SQLite::DBLockedException&)
	{
		fail ("the transaction of the closed session still holds its lock");
	}

	// and so can the session opened again
	session.open();
	session << "INSERT INTO PERSON VALUES('Simpson', 'Maggie', 'Springfield', 1)", now;

	// what the transaction inserted is rolled back
	int count = -1;
	other << "SELECT COUNT(*) FROM PERSON WHERE FirstName = 'Bart'", into(count), now;
	assertTrue (count == 0);
	other << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);

	// a transaction begun with SQL, not with begin(), is rolled back too
	session << "BEGIN", now;
	Statement insertHomer(session);
	insertHomer << "INSERT INTO PERSON VALUES('Simpson', 'Homer', 'Springfield', 39)", now;
	assertTrue (!session.isTransaction());
	session.close();
	try
	{
		other << "INSERT INTO PERSON VALUES('Simpson', 'Marge', 'Springfield', 36)", now;
	}
	catch (Poco::Data::SQLite::DBLockedException&)
	{
		fail ("the transaction begun with SQL still holds its lock");
	}
	other << "SELECT COUNT(*) FROM PERSON WHERE FirstName = 'Homer'", into(count), now;
	assertTrue (count == 0);
}


void SQLiteTest::testColumnTypeNullStatement()
{
	try
	{
		static_cast<void>(Utility::getColumnType(nullptr, 0));
		fail ("must fail");
	}
	catch (NullPointerException&) { }
}


void SQLiteTest::testFileToMemoryError()
{
	{
		Session file (Poco::Data::SQLite::Connector::KEY, "dummy.db");
		file << "DROP TABLE IF EXISTS Person", now;
		file << "CREATE TABLE Person (LastName VARCHAR(30),"
			"FirstName VARCHAR(30),"
			"Address VARCHAR(30),"
			"Age INTEGER)", now;
	}

	// the backup cannot write into a database that has a transaction open
	Session mem (Poco::Data::SQLite::Connector::KEY, ":memory:");
	mem << "CREATE TABLE Strings (str VARCHAR(30))", now;
	mem.begin();
	mem << "INSERT INTO Strings VALUES('busy')", now;
	assertTrue (!Utility::fileToMemory(mem, "dummy.db"));
	mem.rollback();

	assertTrue (Utility::fileToMemory(mem, "dummy.db"));
}


void SQLiteTest::testPooledConnectionTimeout()
{
	SessionPool pool(Poco::Data::SQLite::Connector::KEY, "dummy.db", 1, 1, 60, 3);
	{
		// the property reads back as an int, which the pool sets back when the session is returned
		CountingErrorHandler errorHandler;
		{
			Session session(pool.get("connectionTimeout", static_cast<std::size_t>(5)));
			assertTrue (session.getConnectionTimeout() == 5);
		}
		assertTrue (errorHandler.count() == 0);
	}
	assertTrue (pool.allocated() == 1);
	assertTrue (pool.idle() == 1);

	Session session(pool.get());
	assertTrue (session.getConnectionTimeout() == 3);
	assertTrue (AnyCast<int>(session.getProperty("connectionTimeout")) == 3);
	session.setProperty("connectionTimeout", 7);
	assertTrue (session.getConnectionTimeout() == 7);
}


void SQLiteTest::testConnectionTimeoutOverflow()
{
	constexpr std::size_t MAX_TIMEOUT = std::numeric_limits<int>::max() / 1000;

	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session.setConnectionTimeout(MAX_TIMEOUT);
	assertTrue (session.getConnectionTimeout() == MAX_TIMEOUT);

	session.setConnectionTimeout(5);
	try
	{
		session.setConnectionTimeout(MAX_TIMEOUT + 1);
		fail ("must fail");
	}
	catch (RangeException&) { }
	assertTrue (session.getConnectionTimeout() == 5);

	try
	{
		session.setProperty("connectionTimeout", -1);
		fail ("must fail");
	}
	catch (RangeException&) { }
	assertTrue (session.getConnectionTimeout() == 5);

	try
	{
		Session tooLong(Poco::Data::SQLite::Connector::KEY, ":memory:", MAX_TIMEOUT + 1);
		fail ("must fail");
	}
	catch (RangeException&) { }
}


void SQLiteTest::testIncrementalVacuum()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "PRAGMA auto_vacuum = INCREMENTAL", now;
	int autoVacuum = 0;
	session << "PRAGMA auto_vacuum", into(autoVacuum), now;
	assertTrue (autoVacuum == 2);

	session << "CREATE TABLE Strings (str VARCHAR)", now;
	std::vector<std::string> data(1000, std::string(1000, 'x'));
	session << "INSERT INTO Strings VALUES(?)", use(data), now;
	session << "DELETE FROM Strings", now;

	int freePages = 0;
	session << "PRAGMA freelist_count", into(freePages), now;
	assertTrue (freePages > 1);

	// the pragma frees one page per result row, so all rows must be stepped through
	session << "PRAGMA incremental_vacuum", now;
	session << "PRAGMA freelist_count", into(freePages), now;
	assertTrue (freePages == 0);
}


void SQLiteTest::testThreadModes()
{
	using namespace Poco::Data::SQLite;
	using ModeVec = std::vector<int>;

	assertTrue (Utility::isThreadSafe());
	assertEqual (Utility::getThreadMode(), Utility::THREAD_MODE_SERIAL);

	const int datasize = 100;
	ModeVec mode;
	mode.push_back(Utility::THREAD_MODE_SINGLE);
	mode.push_back(Utility::THREAD_MODE_MULTI);
	mode.push_back(Utility::THREAD_MODE_SERIAL);

	Poco::Stopwatch sw;
	for (const int threadMode: mode)
	{
		sw.restart();
		assertTrue (Utility::setThreadMode(threadMode));
		{
			Session tmp (Connector::KEY, "dummy.db");
			std::vector<int> iv(datasize);
			int count = 0;

			tmp << "DROP TABLE IF EXISTS Ints", now;
			tmp << "CREATE TABLE IF NOT EXISTS Ints (theInt INTEGER)", now;
			Statement stmt((tmp << "INSERT INTO Ints VALUES(?)", use(iv)));
			tmp << "SELECT COUNT(*) FROM Ints", into(count), now;
			assertTrue (count == 0);
			stmt.execute();
			tmp << "SELECT COUNT(*) FROM Ints", into(count), now;
			assertTrue (count == datasize);
			count = 0;
			tmp << "SELECT COUNT(*) FROM Ints", into(count), now;
			assertTrue (count == datasize);
		}
		sw.stop();
		std::cout << "Mode: " << ((threadMode == Utility::THREAD_MODE_SINGLE) ? "single,"
								:(threadMode == Utility::THREAD_MODE_MULTI) ? "multi,"
								:(threadMode == Utility::THREAD_MODE_SERIAL) ? "serial,"
								: "unknown,") << " Time: " << sw.elapsed() / 1000.0 << " [ms]" << std::endl;
	}

	assertTrue (Utility::setThreadMode(Utility::THREAD_MODE_SERIAL));
	assertTrue (Utility::isThreadSafe());
	assertTrue (Utility::getThreadMode() == Utility::THREAD_MODE_SERIAL);
}


void SQLiteTest::sqliteUpdateCallbackFn(void* pVal, int opCode, const char* pDB, const char* pTable, long long row)
{
	poco_check_ptr(pVal);
	Poco::Int64* pV = reinterpret_cast<Poco::Int64*>(pVal);
	if (opCode == Utility::OPERATION_INSERT)
	{
		poco_assert (*pV == 2);
		poco_assert (row == 1);
		std::cout << "Inserted " << pDB << '.' << pTable << ", RowID=" << row << std::endl;
		++_insertCounter;
	}
	else if (opCode == Utility::OPERATION_UPDATE)
	{
		poco_assert (*pV == 3);
		poco_assert (row == 1);
		std::cout << "Updated " << pDB << '.' << pTable << ", RowID=" << row << std::endl;
		++_updateCounter;
	}
	else if (opCode == Utility::OPERATION_DELETE)
	{
		poco_assert (*pV == 4);
		poco_assert (row == 1);
		std::cout << "Deleted " << pDB << '.' << pTable << ", RowID=" << row << std::endl;
		++_deleteCounter;
	}
}


void SQLiteTest::testUpdateCallback()
{
	// will be updated by callback
	_insertCounter = 0;
	_updateCounter = 0;
	_deleteCounter = 0;

	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	Poco::Int64 val = 1;
	assertTrue (Utility::registerUpdateHandler(tmp, &sqliteUpdateCallbackFn, &val));

	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	int count = 0;
	std::string result;
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	// insert
	val = 2;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	assertTrue (_insertCounter == 1);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);

	// update
	val = 3;
	tmp << "UPDATE PERSON SET Age = -1", now;
	tmp << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (-1 == age);
	assertTrue (_updateCounter == 1);

	// delete
	val =4;
	tmp << "DELETE FROM Person WHERE Age = -1", now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 0);
	assertTrue (_deleteCounter == 1);

	// disarm callback and do the same drill
	assertTrue (Utility::registerUpdateHandler(tmp, static_cast<Utility::UpdateCallbackType>(nullptr), &val));

	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "SELECT name FROM sqlite_master WHERE tbl_name=?", use(tableName), into(result), now;
	assertTrue (result == tableName);

	// must remain zero now
	_insertCounter = 0;
	_updateCounter = 0;
	_deleteCounter = 0;

	// insert
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
	assertTrue (_insertCounter == 0);
	tmp << "SELECT LastName FROM PERSON", into(result), now;
	assertTrue (lastName == result);
	tmp << "SELECT Age FROM PERSON", into(count), now;
	assertTrue (count == age);

	// update
	tmp << "UPDATE PERSON SET Age = -1", now;
	tmp << "SELECT Age FROM PERSON", into(age), now;
	assertTrue (-1 == age);
	assertTrue (_updateCounter == 0);

	// delete
	tmp << "DELETE FROM Person WHERE Age = -1", now;
	tmp << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 0);
	assertTrue (_deleteCounter == 0);

	tmp.close();
	assertTrue (!tmp.isConnected());
}


int SQLiteTest::sqliteCommitCallbackFn(void* pVal)
{
	poco_check_ptr(pVal);
	Poco::Int64* pV = reinterpret_cast<Poco::Int64*>(pVal);
	poco_assert ((*pV) == 1);
	++(*pV);
	return 0;
}


void SQLiteTest::testCommitCallback()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	Poco::Int64 val = 1;
	assertTrue (Utility::registerUpdateHandler(tmp, &sqliteCommitCallbackFn, &val));

	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	std::string result;
	tmp.begin();
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp.commit();
	assertTrue (val == 2);

	assertTrue (Utility::registerUpdateHandler(tmp, static_cast<Utility::CommitCallbackType>(nullptr), &val));
	val = 0;
	tmp.begin();
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp.commit();
	assertTrue (val == 0);

}


void SQLiteTest::sqliteRollbackCallbackFn(void* pVal)
{
	poco_check_ptr(pVal);
	Poco::Int64* pV = reinterpret_cast<Poco::Int64*>(pVal);
	poco_assert ((*pV) == 1);
	++(*pV);
}


void SQLiteTest::testRollbackCallback()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (tmp.isConnected());
	Poco::Int64 val = 1;
	assertTrue (Utility::registerUpdateHandler(tmp, &sqliteRollbackCallbackFn, &val));

	std::string tableName("Person");
	std::string lastName("lastname");
	std::string firstName("firstname");
	std::string address("Address");
	int age = 133132;
	std::string result;
	tmp.begin();
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp.rollback();
	assertTrue (val == 2);

	assertTrue (Utility::registerUpdateHandler(tmp, static_cast<Utility::RollbackCallbackType>(nullptr), &val));
	val = 0;
	tmp.begin();
	tmp << "DROP TABLE IF EXISTS Person", now;
	tmp << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	tmp << "INSERT INTO PERSON VALUES(:ln, :fn, :ad, :age)", use(lastName), use(firstName), use(address), use(age), now;
	tmp.rollback();
	assertTrue (val == 0);
}


void SQLiteTest::testNotifier()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	notifier.update += delegate(this, &SQLiteTest::onUpdate);
	notifier.erase += delegate(this, &SQLiteTest::onDelete);

	_insertCounter = 0;
	_updateCounter = 0;
	_deleteCounter = 0;

	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);
	assertTrue (notifier.getRow() == 1);
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 2);
	assertTrue (notifier.getRow() == 2);
	session << "INSERT INTO PERSON VALUES('Simpson', 'Homer', 'Springfield', 42)", now;
	assertTrue (_insertCounter == 3);
	assertTrue (notifier.getRow() == 3);
	assertTrue (notifier.getTable() == "Person");

	session << "UPDATE PERSON SET Age = 11 WHERE FirstName = 'Bart'", now;
	assertTrue (_updateCounter == 1);
	assertTrue (notifier.getRow() == 1);
	session << "UPDATE PERSON SET Age = 9 WHERE FirstName = 'Lisa'", now;
	assertTrue (_updateCounter == 2);
	assertTrue (notifier.getRow() == 2);
	session << "UPDATE PERSON SET Age = 41 WHERE FirstName = 'Homer'", now;
	assertTrue (_updateCounter == 3);
	assertTrue (notifier.getRow() == 3);

	notifier.setRow(0);
	// SQLite optimizes DELETE so here we must have
	// the WHERE clause to trigger per-row notifications
	session << "DELETE FROM PERSON WHERE 1=1", now;
	assertTrue (_deleteCounter == 3);
	assertTrue (notifier.getRow() == 3);

	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
	notifier.update -= delegate(this, &SQLiteTest::onUpdate);
	notifier.erase -= delegate(this, &SQLiteTest::onDelete);

	notifier.disableUpdate();

	notifier.setRow(0);
	_commitCounter = 0;
	notifier.commit += delegate(this, &SQLiteTest::onCommit);
	session.begin();
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Homer', 'Springfield', 42)", now;
	session.commit();
	assertTrue (_commitCounter == 1);
	assertTrue (notifier.getRow() == 0);
	notifier.commit -= delegate(this, &SQLiteTest::onCommit);

	session << "DELETE FROM PERSON", now;

	notifier.setRow(0);
	_rollbackCounter = 0;
	notifier.rollback += delegate(this, &SQLiteTest::onRollback);
	session.begin();
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Homer', 'Springfield', 42)", now;
	session.rollback();
	assertTrue (_rollbackCounter == 1);
	assertTrue (notifier.getRow() == 0);
	notifier.rollback -= delegate(this, &SQLiteTest::onRollback);
}


void SQLiteTest::testNotifierClose()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.rollback += delegate(this, &SQLiteTest::onRollback);
	_rollbackCounter = 0;
	{
		// a statement keeps the closed connection until it is destroyed
		int count = -1;
		Statement stmt = (session << "SELECT COUNT(*) FROM PERSON", into(count));
		stmt.execute();
		session.begin();
		session.close();
	}
	// close() rolled the transaction back after it had disabled the callbacks
	assertTrue (_rollbackCounter == 0);

	// enabling registers the callbacks with the new connection
	session.open();
	assertTrue (notifier.enableAll());
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	_insertCounter = 0;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);
	session.begin();
	session.rollback();
	assertTrue (_rollbackCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
	notifier.rollback -= delegate(this, &SQLiteTest::onRollback);

	// the destructor of notifier runs after this close()
	session.close();
}


void SQLiteTest::testNotifierReconnect()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	{
		Notifier notifier(session);
		session.reconnect();
	} // the destructor leaves the new connection alone

	Notifier notifier(session);
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	_insertCounter = 0;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
}


void SQLiteTest::testNotifierMovedSession()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	Session moved(std::move(session));
	_insertCounter = 0;
	moved << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);

	// disabling uses the connection the callbacks were registered with, not the moved-from session
	assertTrue (notifier.disableAll());
	moved << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
}


void SQLiteTest::testNotifierRegistry()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	{
		Notifier first(session, Notifier::SQLITE_NOTIFY_UPDATE);
		assertTrue (first.updateEnabled());
		assertTrue (!first.commitEnabled());
		assertTrue (!first.rollbackEnabled());
	} // disabling commit and rollback, never enabled, registers nothing

	Notifier notifier(session);
	assertTrue (notifier.updateEnabled());
	assertTrue (notifier.commitEnabled());
	assertTrue (notifier.rollbackEnabled());
	notifier.insert += delegate(this, &SQLiteTest::onInsert);

	// other replaces the update callback of notifier
	Notifier other(session, Notifier::SQLITE_NOTIFY_UPDATE);
	_insertCounter = 0;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 0);

	// notifier takes it back; disabling other then leaves the callback of notifier in place
	assertTrue (notifier.enableUpdate());
	assertTrue (other.disableUpdate());
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
}


void SQLiteTest::testNotifierPooledSession()
{
	SessionPool pool(Poco::Data::SQLite::Connector::KEY, "dummy.db", 1, 1);
	Session session(pool.get());
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	notifier.rollback += delegate(this, &SQLiteTest::onRollback);
	_insertCounter = 0;
	_rollbackCounter = 0;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);

	// closing rolls back the transaction in progress, which is notified,
	// and the connection goes back to the pool without the callbacks
	session.begin();
	session.close();
	assertTrue (_rollbackCounter == 1);
	assertTrue (!notifier.updateEnabled());
	assertTrue (!notifier.rollbackEnabled());
	Session next(pool.get());
	next << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 1);
	next.begin();
	next.rollback();
	assertTrue (_rollbackCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
	notifier.rollback -= delegate(this, &SQLiteTest::onRollback);

	// a transaction begun with SQL is rolled back on closing too, before the callbacks are removed
	Notifier nextNotifier(next);
	nextNotifier.rollback += delegate(this, &SQLiteTest::onRollback);
	assertTrue (!next.impl()->canAutoBegin());
	next << "BEGIN", now;
	next << "INSERT INTO PERSON VALUES('Simpson', 'Maggie', 'Springfield', 1)", now;
	assertTrue (!next.isTransaction());
	next.close();
	assertTrue (_rollbackCounter == 2);
	nextNotifier.rollback -= delegate(this, &SQLiteTest::onRollback);
	Session last(pool.get());
	int count = -1;
	last << "SELECT COUNT(*) FROM PERSON WHERE FirstName = 'Maggie'", into(count), now;
	assertTrue (0 == count);
}


void SQLiteTest::testNotifierRegisteredConnection()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	Notifier notifier(session);
	Notifier other(session, Notifier::SQLITE_NOTIFY_UPDATE);
	assertTrue (notifier == other);

	{
		// the statement keeps the first connection, so the next one has another address
		int one = 0;
		Statement stmt = (session << "SELECT 1", into(one));
		stmt.execute();
		session.close();
		session.open();
	}
	// other registers its callback with the connection the session has now
	assertTrue (other.enableUpdate());
	assertTrue (!(notifier == other));

	// the comparison does not use the session, which may have been moved from
	Session moved(std::move(session));
	const Notifier& same = other;
	assertTrue (other == same);
	assertTrue (!(notifier == other));

	// enabling needs the connection of the session
	try
	{
		Notifier fromMoved(session);
		fail ("must fail");
	}
	catch (NullPointerException&) { }

	moved.close();
	try
	{
		Notifier withValue(moved, Any(42));
		fail ("must fail");
	}
	catch (NullPointerException&) { }
}


void SQLiteTest::testNotifierCallbackException()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.insert += Poco::delegate(&throwingHandler);
	notifier.rollback += Poco::delegate(&throwingHandler);
	{
		// the exceptions go to the ErrorHandler, not through SQLite
		CountingErrorHandler errorHandler;
		session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
		session.begin();
		session.rollback();
		assertTrue (errorHandler.count() == 2);
	}
	notifier.insert -= Poco::delegate(&throwingHandler);
	notifier.rollback -= Poco::delegate(&throwingHandler);

	int count = 0;
	session << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 1);
}


void SQLiteTest::testNotifierEnabledAfterClose()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	Notifier notifier(session);
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	notifier.commit += delegate(this, &SQLiteTest::onCommit);
	_insertCounter = 0;
	_commitCounter = 0;

	// reset(), which a pool calls on a session returned to it, removes the
	// callbacks from the connection and keeps the connection
	session.impl()->reset();
	assertTrue (!notifier.updateEnabled());
	assertTrue (!notifier.commitEnabled());
	assertTrue (!notifier.rollbackEnabled());

	// enabling one of them again on that connection enables that one only
	assertTrue (notifier.enableUpdate());
	assertTrue (notifier.updateEnabled());
	assertTrue (!notifier.commitEnabled());
	assertTrue (!notifier.rollbackEnabled());
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	assertTrue (_insertCounter == 1);
	assertTrue (_commitCounter == 0);

	// closing removes them as well; the new connection may have the address of the old one
	session.close();
	assertTrue (!notifier.updateEnabled());
	assertTrue (!notifier.commitEnabled());
	assertTrue (!notifier.rollbackEnabled());
	session.open();
	assertTrue (notifier.enableCommit());
	assertTrue (!notifier.updateEnabled());
	assertTrue (notifier.commitEnabled());
	assertTrue (!notifier.rollbackEnabled());
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 1);
	assertTrue (_commitCounter == 1);

	notifier.insert -= delegate(this, &SQLiteTest::onInsert);
	notifier.commit -= delegate(this, &SQLiteTest::onCommit);
}


void SQLiteTest::testNotifierFromHandler()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;
	Session other (Poco::Data::SQLite::Connector::KEY, ":memory:");

	// SQLite runs the handler with the mutex of the connection held, and the handler
	// takes the registry mutex; Notifier below takes them in the same order
	SessionCloser closer(other);
	Notifier notifier(session);
	notifier.insert += Poco::delegate(&closer, &SessionCloser::onInsert);
	session << "INSERT INTO PERSON VALUES('Simpson', 'Bart', 'Springfield', 12)", now;
	notifier.insert -= Poco::delegate(&closer, &SessionCloser::onInsert);
	assertTrue (closer.calls() == 1);
	assertTrue (!other.isConnected());

	assertTrue (notifier.updateEnabled());
	notifier.insert += delegate(this, &SQLiteTest::onInsert);
	_insertCounter = 0;
	session << "INSERT INTO PERSON VALUES('Simpson', 'Lisa', 'Springfield', 10)", now;
	assertTrue (_insertCounter == 1);
	notifier.insert -= delegate(this, &SQLiteTest::onInsert);

	int count = 0;
	session << "SELECT COUNT(*) FROM PERSON", into(count), now;
	assertTrue (count == 2);
}


void SQLiteTest::onInsert(const void* pSender)
{
	Notifier* pN = reinterpret_cast<Notifier*>(const_cast<void*>(pSender));
	std::cout << "onInsert, table:" << pN->getTable() << ", row:" << pN->getRow() << std::endl;
	++_insertCounter;
}


void SQLiteTest::onUpdate(const void* pSender)
{
	Notifier* pN = reinterpret_cast<Notifier*>(const_cast<void*>(pSender));
	std::cout << "onUpdate, table:" << pN->getTable() << ", row:" << pN->getRow() << std::endl;
	++_updateCounter;
}


void SQLiteTest::onDelete(const void* pSender)
{
	Notifier* pN = reinterpret_cast<Notifier*>(const_cast<void*>(pSender));
	std::cout << "onDelete, table:" << pN->getTable() << ", row:" << pN->getRow() << std::endl;
	++_deleteCounter;
}


void SQLiteTest::onCommit(const void* pSender)
{
	Notifier* pN = reinterpret_cast<Notifier*>(const_cast<void*>(pSender));
	std::cout << "onCommit, table:" << pN->getTable() << ", row:" << pN->getRow() << std::endl;
	++_commitCounter;
}


void SQLiteTest::onRollback(const void* pSender)
{
	Notifier* pN = reinterpret_cast<Notifier*>(const_cast<void*>(pSender));
	std::cout << "onRollback, table:" << pN->getTable() << ", row:" << pN->getRow() << std::endl;
	++_rollbackCounter;
}


void SQLiteTest::setTransactionIsolation(Session& session, Poco::UInt32 ti)
{
	if (session.hasTransactionIsolation(ti))
	{
		std::string funct = "setTransactionIsolation()";

		try
		{
			Transaction t(session, false);
			t.setIsolation(ti);

			assertTrue (ti == t.getIsolation());
			assertTrue (t.isIsolation(ti));

			assertTrue (ti == session.getTransactionIsolation());
			assertTrue (session.isTransactionIsolation(ti));
		}
		catch(Poco::Exception& e){ std::cout << funct << ':' << e.displayText() << std::endl;}
	}
	else
	{
		std::cerr << '[' << name() << ']' << " Warning, transaction isolation not supported: ";
		switch (ti)
		{
		case Session::TRANSACTION_READ_COMMITTED:
			std::cerr << "READ COMMITTED"; break;
		case Session::TRANSACTION_READ_UNCOMMITTED:
			std::cerr << "READ UNCOMMITTED"; break;
		case Session::TRANSACTION_REPEATABLE_READ:
			std::cerr << "REPEATABLE READ"; break;
		case Session::TRANSACTION_SERIALIZABLE:
			std::cerr << "SERIALIZABLE"; break;
		default:
			std::cerr << "UNKNOWN"; break;
		}
		std::cerr << std::endl;
	}
}


void SQLiteTest::testSessionTransactionReadCommitted()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	if (!session.canTransact())
	{
		std::cout << "Session not capable of transactions." << std::endl;
		return;
	}

	Session local (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (local.isConnected());

	assertTrue (local.getFeature("autoCommit"));

	std::string funct = "transaction()";
	std::vector<std::string> lastNames;
	std::vector<std::string> firstNames;
	std::vector<std::string> addresses;
	std::vector<int> ages;
	std::string tableName("Person");
	lastNames.push_back("LN1");
	lastNames.push_back("LN2");
	firstNames.push_back("FN1");
	firstNames.push_back("FN2");
	addresses.push_back("ADDR1");
	addresses.push_back("ADDR2");
	ages.push_back(1);
	ages.push_back(2);
	int count = 0, locCount = 0;
	std::string result;

	setTransactionIsolation(session, Session::TRANSACTION_READ_COMMITTED);

	session.begin();
	assertTrue (!session.getFeature("autoCommit"));
	assertTrue (session.isTransaction());
	session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	assertTrue (session.isTransaction());

	Statement stmt = (local << "SELECT COUNT(*) FROM Person", into(locCount), async, now);

	session << "SELECT COUNT(*) FROM Person", into(count), now;
	assertTrue (2 == count);
	assertTrue (session.isTransaction());
	session.rollback();
	assertTrue (!session.isTransaction());
	assertTrue (session.getFeature("autoCommit"));

	stmt.wait();
	assertTrue (0 == locCount);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);
	assertTrue (!session.isTransaction());

	session.begin();
	session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	assertTrue (session.isTransaction());
	assertTrue (!session.getFeature("autoCommit"));

	Statement stmt1 = (local << "SELECT COUNT(*) FROM Person", into(locCount), now);
	assertTrue (0 == locCount);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	session.commit();
	assertTrue (!session.isTransaction());
	assertTrue (session.getFeature("autoCommit"));

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	session.close();
	assertTrue (!session.isConnected());

	local.close();
	assertTrue (!local.isConnected());
}


void SQLiteTest::testSessionTransactionSerializable()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());
	setTransactionIsolation(session, Session::TRANSACTION_SERIALIZABLE);
}


void SQLiteTest::testSessionTransactionRepeatableRead()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());
	setTransactionIsolation(session, Session::TRANSACTION_REPEATABLE_READ);
}


void SQLiteTest::testSessionTransactionReadUncommitted()
{
	Connector::enableSharedCache();
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	if (!session.canTransact())
	{
		std::cout << "Session not capable of transactions." << std::endl;
		return;
	}

	Session local (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (local.isConnected());

	assertTrue (local.getFeature("autoCommit"));

	std::string funct = "transaction()";
	std::vector<std::string> lastNames;
	std::vector<std::string> firstNames;
	std::vector<std::string> addresses;
	std::vector<int> ages;
	std::string tableName("Person");
	lastNames.push_back("LN1");
	lastNames.push_back("LN2");
	firstNames.push_back("FN1");
	firstNames.push_back("FN2");
	addresses.push_back("ADDR1");
	addresses.push_back("ADDR2");
	ages.push_back(1);
	ages.push_back(2);
	int count = 0, locCount = 0;
	std::string result;

	setTransactionIsolation(session, Session::TRANSACTION_READ_UNCOMMITTED);
	setTransactionIsolation(local, Session::TRANSACTION_READ_UNCOMMITTED);

	session.begin();
	assertTrue (!session.getFeature("autoCommit"));
	assertTrue (session.isTransaction());
	session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	assertTrue (session.isTransaction());

	Statement stmt = (local << "SELECT COUNT(*) FROM Person", into(locCount), async, now);

	session << "SELECT COUNT(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	stmt.wait();
	assertTrue (session.isTransaction());
	session.rollback();

	assertTrue (!session.isTransaction());
	assertTrue (session.getFeature("autoCommit"));

	assertEqual(2, locCount);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);
	assertTrue (!session.isTransaction());

	session.begin();
	session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;
	assertTrue (session.isTransaction());
	assertTrue (!session.getFeature("autoCommit"));

	Statement stmt1 = (local << "SELECT COUNT(*) FROM Person", into(locCount), now);
	assertTrue (2 == locCount);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	session.commit();
	assertTrue (!session.isTransaction());
	assertTrue (session.getFeature("autoCommit"));

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	session.close();
	assertTrue (!session.isConnected());

	local.close();
	assertTrue (!local.isConnected());
}


void SQLiteTest::testTransaction()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	if (!session.canTransact())
	{
		std::cout << "Session not transaction-capable." << std::endl;
		return;
	}

	Session local(Poco::Data::SQLite::Connector::KEY, "dummy.db");

	setTransactionIsolation(session, Session::TRANSACTION_READ_COMMITTED);

	std::string funct = "transaction()";
	std::vector<std::string> lastNames;
	std::vector<std::string> firstNames;
	std::vector<std::string> addresses;
	std::vector<int> ages;
	std::string tableName("Person");
	lastNames.push_back("LN1");
	lastNames.push_back("LN2");
	lastNames.push_back("LN3");
	firstNames.push_back("FN1");
	firstNames.push_back("FN2");
	firstNames.push_back("FN3");
	addresses.push_back("ADDR1");
	addresses.push_back("ADDR2");
	addresses.push_back("ADDR3");
	ages.push_back(1);
	ages.push_back(2);
	ages.push_back(3);
	int count = 0, locCount = 0;
	std::string result;

	session.setTransactionIsolation(Session::TRANSACTION_READ_COMMITTED);
	session.setProperty(Poco::Data::SQLite::Utility::TRANSACTION_TYPE_PROPERTY_KEY,
		Poco::Data::SQLite::TransactionType::EXCLUSIVE);
	{
		Transaction trans(session);
		assertTrue (trans.isActive());
		assertTrue (session.isTransaction());

		session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;

		assertTrue (session.isTransaction());
		assertTrue (trans.isActive());

		session << "SELECT COUNT(*) FROM Person", into(count), now;
		assertTrue (3 == count);
		assertTrue (session.isTransaction());
		assertTrue (trans.isActive());
		// no explicit commit, so transaction RAII must roll back here
	}
	assertTrue (!session.isTransaction());

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);
	assertTrue (!session.isTransaction());
	session.setProperty(Utility::TRANSACTION_TYPE_PROPERTY_KEY,
		Poco::Data::SQLite::TransactionType::IMMEDIATE);
	{
		Transaction trans(session);
		session << "INSERT INTO Person VALUES (?,?,?,?)", use(lastNames), use(firstNames), use(addresses), use(ages), now;

		Statement stmt1 = (local << "SELECT COUNT(*) FROM Person", into(locCount), now);

		assertTrue (session.isTransaction());
		assertTrue (trans.isActive());
		trans.commit();
		assertTrue (!session.isTransaction());
		assertTrue (!trans.isActive());
		assertTrue (0 == locCount);
	}

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (3 == count);
	local << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (3 == count);

	session << "DELETE FROM Person", now;

	std::string sql1 = format("INSERT INTO Person VALUES ('%s','%s','%s',%d)", lastNames[0], firstNames[0], addresses[0], ages[0]);
	std::string sql2 = format("INSERT INTO Person VALUES ('%s','%s','%s',%d)", lastNames[1], firstNames[1], addresses[1], ages[1]);
	std::vector<std::string> sql;
	sql.push_back(sql1);
	sql.push_back(sql2);

	Transaction trans(session);

	trans.execute(sql1, false);
	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (1 == count);
	trans.execute(sql2, false);
	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	Statement stmt2 = (local << "SELECT COUNT(*) FROM Person", into(locCount), now);
	assertTrue (0 == locCount);

	trans.rollback();

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	bool status = trans.execute(sql);
	assertTrue (status);

	Statement stmt3 = (local << "SELECT COUNT(*) FROM Person", into(locCount), now);
	assertTrue (2 == locCount);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (2 == count);

	session << "DELETE FROM Person", now;

	std::string sql3 = format("INSERT INTO Pers VALUES ('%s','%s','%s',%d)", lastNames[2], firstNames[2], addresses[2], ages[2]);
	// Table name is misspelled, should cause transaction rollback
	sql.push_back(sql3);

	std::string info;
	status = trans.execute(sql, &info);

	assertFalse (status);
#ifndef POCO_ENABLE_TRACE
	assertEqual ("Invalid SQL statement: no such table: Pers", info);
#endif
	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	session.close();
	assertTrue (!session.isConnected());

	local.close();
	assertTrue (!local.isConnected());
}


void SQLiteTest::testSQLBeginTransaction()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE t (i INTEGER)", now;

	session << "BEGIN", now;
	session << "INSERT INTO t VALUES (42)", now;
	assertTrue (!session.isTransaction());
	assertTrue (!session.isAutocommit());
	int value = 0;
	session << "SELECT i FROM t", into(value), now;
	assertEqual (42, value);

	session << "COMMIT", now;
	assertTrue (session.isAutocommit());
	value = 0;
	session << "SELECT i FROM t", into(value), now;
	assertEqual (42, value);

	session << "BEGIN", now;
	session << "UPDATE t SET i = 43", now;
	assertTrue (!session.isTransaction());
	assertTrue (!session.isAutocommit());
	session << "SELECT i FROM t", into(value), now;
	assertEqual (43, value);

	session << "ROLLBACK", now;
	assertTrue (session.isAutocommit());
	session << "SELECT i FROM t", into(value), now;
	assertEqual (42, value);
}


void SQLiteTest::testSQLSavepointTransaction()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE t (i INTEGER)", now;
	session << "SAVEPOINT outer_transaction", now;
	session << "INSERT INTO t VALUES (42)", now;
	assertTrue (!session.isTransaction());
	assertTrue (!session.isAutocommit());

	session << "SAVEPOINT inner_transaction", now;
	session << "UPDATE t SET i = 43", now;
	int value = 0;
	session << "SELECT i FROM t", into(value), now;
	assertEqual (43, value);
	session << "ROLLBACK TO inner_transaction", now;
	session << "RELEASE inner_transaction", now;
	assertTrue (!session.isAutocommit());

	session << "RELEASE outer_transaction", now;
	assertTrue (session.isAutocommit());
	session << "SELECT i FROM t", into(value), now;
	assertEqual (42, value);
}


struct TestCommitTransactor
{
	void operator () (Session& session) const
	{
		session << "INSERT INTO Person VALUES ('lastName','firstName','address',10)", now;
	}
};


struct TestRollbackTransactor
{
	void operator () (Session& session) const
	{
		session << "INSERT INTO Person VALUES ('lastName','firstName','address',10)", now;
		throw Poco::Exception("test");
	}
};


void SQLiteTest::testTransactor()
{
	Session session (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue (session.isConnected());

	session << "DROP TABLE IF EXISTS Person", now;
	session << "CREATE TABLE IF NOT EXISTS Person (LastName VARCHAR(30), FirstName VARCHAR, Address VARCHAR, Age INTEGER(3))", now;

	std::string funct = "transaction()";
	int count = 0;

	assertTrue (session.getFeature("autoCommit"));
	session.setTransactionIsolation(Session::TRANSACTION_READ_COMMITTED);

	TestCommitTransactor ct;
	Transaction t1(session, ct);

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (1 == count);

	session << "DELETE FROM Person", now;
	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	try
	{
		TestRollbackTransactor rt;
		Transaction t(session, rt);
		fail ("must fail");
	} catch (Poco::Exception&) { }

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	try
	{
		TestRollbackTransactor rt;
		Transaction t(session);
		t.transact(rt);
		fail ("must fail");
	} catch (Poco::Exception&) { }

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	try
	{
		TestRollbackTransactor rt;
		Transaction t(session, false);
		t.transact(rt);
		fail ("must fail");
	} catch (Poco::Exception&) { }

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	try
	{
		TestRollbackTransactor rt;
		Transaction t(session, true);
		t.transact(rt);
		fail ("must fail");
	} catch (Poco::Exception&) { }

	session << "SELECT count(*) FROM Person", into(count), now;
	assertTrue (0 == count);

	session.close();
	assertTrue (!session.isConnected());
}


void SQLiteTest::testFTS()
{
	Session session(Poco::Data::SQLite::Connector::KEY, "dummy.db");
	assertTrue(session.isConnected());

	// Ask the library instead of testing SQLITE_ENABLE_FTS* here: the testsuite
	// does not see the options SQLite was compiled with, and a system SQLite
	// (POCO_SQLITE_UNBUNDLED) is configured outside the POCO build.
	int fts5 = 0;
	int fts3 = 0;
	session << "SELECT sqlite_compileoption_used('ENABLE_FTS5'), sqlite_compileoption_used('ENABLE_FTS3')",
		into(fts5), into(fts3), now;
	if (!fts5 && !fts3)
	{
		std::cout << "SQLite FTS not enabled, test not executed." << std::endl;
		return;
	}

	session << "DROP TABLE IF EXISTS docs", now;

	const std::string idColumn = fts5 ? "rowid" : "docid";
	if (fts5)
		session << "CREATE VIRTUAL TABLE docs USING fts5(content)", now;
	else
		session << "CREATE VIRTUAL TABLE docs USING fts3()", now;

	session << "INSERT INTO docs(" << idColumn << ", content) VALUES(1, 'a database is a software system')", now;
	session << "INSERT INTO docs(" << idColumn << ", content) VALUES(2, 'sqlite is a software system')", now;
	session << "INSERT INTO docs(" << idColumn << ", content) VALUES(3, 'sqlite is a database')", now;

	int id = 0;
	session << "SELECT " << idColumn << " FROM docs WHERE docs MATCH 'sqlite AND database'", into(id), now;
	assertTrue(id == 3);

	id = 0;
	session << "SELECT " << idColumn << " FROM docs WHERE docs MATCH 'database sqlite'", into(id), now;
	assertTrue(id == 3);

	std::vector<int> ids;
	session << "SELECT " << idColumn << " FROM docs WHERE docs MATCH 'sqlite OR database' ORDER BY " << idColumn,
		into(ids), now;
	assertTrue(ids.size() == 3);
	assertTrue(ids[0] == 1);
	assertTrue(ids[1] == 2);
	assertTrue(ids[2] == 3);

	std::string content;
	id = 0;
	session << "SELECT " << idColumn << ", content FROM docs WHERE docs MATCH 'database NOT sqlite'",
		into(id), into(content), now;
	assertTrue(id == 1);
	assertTrue(content == "a database is a software system");

	id = 0;
	session << "SELECT count(*) FROM docs WHERE docs MATCH 'database and sqlite'", into(id), now;
	assertTrue(id == 0);
}


void SQLiteTest::testVec()
{
#ifdef POCO_ENABLE_SQLITE_VEC
	std::string version;
	{
		Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
		assertTrue(session.isConnected());

		session << "SELECT vec_version()", into(version), now;
		assertTrue(!version.empty());
		assertTrue(version[0] == 'v');

		session << "CREATE VIRTUAL TABLE docs USING vec0(embedding float[4])", now;
		session << "INSERT INTO docs(rowid, embedding) VALUES(1, '[1.0, 0.0, 0.0, 0.0]')", now;
		session << "INSERT INTO docs(rowid, embedding) VALUES(2, '[0.0, 1.0, 0.0, 0.0]')", now;
		session << "INSERT INTO docs(rowid, embedding) VALUES(3, '[0.9, 0.1, 0.0, 0.0]')", now;

		std::vector<int> ids;
		session << "SELECT rowid FROM docs WHERE embedding MATCH '[1.0, 0.0, 0.0, 0.0]' "
			"ORDER BY distance LIMIT 2", into(ids), now;
		assertTrue(ids.size() == 2);
		assertTrue(ids[0] == 1);
		assertTrue(ids[1] == 3);

		double dist = -1.0;
		session << "SELECT vec_distance_l2('[0.0, 0.0]', '[3.0, 4.0]')", into(dist), now;
		assertTrue(dist > 4.999 && dist < 5.001);
	}

	// setThreadMode() calls sqlite3_shutdown(), which drops registered auto
	// extensions; a session opened afterwards must still have sqlite-vec.
	// All sessions must be closed across a shutdown (see testThreadModes).
	int mode = Utility::getThreadMode();
	assertTrue(Utility::setThreadMode(mode));
	Session session2(Poco::Data::SQLite::Connector::KEY, ":memory:");
	std::string version2;
	session2 << "SELECT vec_version()", into(version2), now;
	assertTrue(version2 == version);
#else
	std::cout << "sqlite-vec not enabled, test not executed." << std::endl;
#endif
}


void SQLiteTest::testIllegalFilePath()
{
	try
	{
		Session tmp(Poco::Data::SQLite::Connector::KEY, "\\/some\\/illegal\\/path\\/dummy.db", 1);
		fail("must fail");
	}
	catch (ConnectionFailedException&)
	{
	}
}


void SQLiteTest::testTransactionTypeProperty()
{
	try {
		using namespace Poco::Data::SQLite;

		Session tmp(Connector::KEY, "dummy.db");
		tmp.setProperty(Utility::TRANSACTION_TYPE_PROPERTY_KEY, TransactionType::EXCLUSIVE);
		Poco::Any property = tmp.getProperty(Utility::TRANSACTION_TYPE_PROPERTY_KEY);
		TransactionType value = Poco::RefAnyCast<TransactionType>(property);
		assertTrue(value == TransactionType::EXCLUSIVE);
	} catch (Poco::Exception&) {}
}


void SQLiteTest::testRecordsetCopyMove()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");

	{
		auto recordSet = getRecordsetMove(session, "SELECT sqlite_version()");
		assertTrue(recordSet.moveFirst());
	}

	{
		auto recordSet = getRecordsetCopyRVO(session, "SELECT sqlite_version()");
		assertTrue(recordSet.moveFirst());
	}

	session << "CREATE TABLE Vectors (int0 INTEGER, flt0 REAL, str0 VARCHAR)", now;

	std::vector<Tuple<int, double, std::string> > v;
	v.push_back(Tuple<int, double, std::string>(1, 1.5f, "3"));
	v.push_back(Tuple<int, double, std::string>(2, 2.5f, "4"));
	v.push_back(Tuple<int, double, std::string>(3, 3.5f, "5"));
	v.push_back(Tuple<int, double, std::string>(4, 4.5f, "6"));

	session << "INSERT INTO Vectors VALUES (?,?,?)", use(v), now;

	RecordSet rset(session, "SELECT * FROM Vectors");
	std::ostringstream osLoop;
	RecordSet::Iterator it = rset.begin();
	RecordSet::Iterator end = rset.end();
	for (int i = 1; it != end; ++it, ++i)
	{
		assertTrue(it->get(0) == i);
		osLoop << *it;
	}
	assertTrue(!osLoop.str().empty());
	std::ostringstream osCopy;
	std::copy(rset.begin(), rset.end(), std::ostream_iterator<Row>(osCopy));
	assertTrue(osLoop.str() == osCopy.str());

	// copy
	RecordSet rsetCopy(rset);
	osLoop.str("");
	it = rsetCopy.begin();
	end = rsetCopy.end();
	for (int i = 1; it != end; ++it, ++i)
	{
		assertTrue(it->get(0) == i);
		osLoop << *it;
	}
	assertTrue(!osLoop.str().empty());

	osCopy.str("");
	std::copy(rsetCopy.begin(), rsetCopy.end(), std::ostream_iterator<Row>(osCopy));
	assertTrue(osLoop.str() == osCopy.str());

	// move
	RecordSet rsetMove(std::move(rsetCopy));
	osLoop.str("");
	it = rsetMove.begin();
	end = rsetMove.end();
	for (int i = 1; it != end; ++it, ++i)
	{
		assertTrue(it->get(0) == i);
		osLoop << *it;
	}
	assertTrue(!osLoop.str().empty());

	osCopy.str("");
	std::copy(rsetMove.begin(), rsetMove.end(), std::ostream_iterator<Row>(osCopy));
	assertTrue(osLoop.str() == osCopy.str());

	// moved from object must remain in valid unspecified state
	// and can be reused
	assertEqual(0, rsetCopy.rowCount());
	rsetCopy = (session << "SELECT * FROM Vectors", now);
	assertEqual(v.size(), rsetCopy.rowCount());
	osLoop.str("");
	it = rsetCopy.begin();
	end = rsetCopy.end();
	for (int i = 1; it != end; ++it, ++i)
	{
		assertTrue(it->get(0) == i);
		osLoop << *it;
	}
	assertTrue(!osLoop.str().empty());
	osCopy.str("");
	std::copy(rsetCopy.begin(), rsetCopy.end(), std::ostream_iterator<Row>(osCopy));
	assertTrue(osLoop.str() == osCopy.str());
}


void SQLiteTest::testRecordSetColumnPosition()
{
	Session tmp (Poco::Data::SQLite::Connector::KEY, "dummy.db");
	tmp << "DROP TABLE IF EXISTS Vectors", now;
	tmp << "CREATE TABLE Vectors (int0 INTEGER, flt0 REAL, str0 VARCHAR)", now;
	tmp << "INSERT INTO Vectors VALUES (1, 1.5, '3')", now;

	RecordSet rset(tmp, "SELECT * FROM Vectors");
	assertEqual (3, rset.columnCount());
	assertEqual ("str0"s, rset.columnName(2));
	// the position after the last column is out of range, like every later one
	try { static_cast<void>(rset.columnName(3)); fail ("must fail"); }
	catch (Poco::AssertionViolationException&) { }
}


void SQLiteTest::testScriptResultMetadata()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");

	// the first statement that returns columns describes the result set,
	// the later ones add their rows to it
	Statement stmt(session);
	stmt << "CREATE TABLE t(d DATE);SELECT 'x';SELECT d FROM t;";
	stmt.execute();
	RecordSet rs(stmt);
	assertEqual (1, rs.rowCount());
	assertEqual (1, rs.columnCount());
	assertEqual ("'x'"s, rs.columnName(0));
	assertTrue (Poco::Data::MetaColumn::FDT_STRING == rs.columnType(0));
	assertEqual ("x"s, rs.value(0, 0).convert<std::string>());

	Statement stmt1(session);
	stmt1 << "SELECT 'x';SELECT 1, 2;";
	stmt1.execute();
	RecordSet rs1(stmt1);
	assertEqual (2, rs1.rowCount());
	assertEqual (1, rs1.columnCount());
	assertEqual ("'x'"s, rs1.columnName(0));
	assertEqual ("x"s, rs1.value(0, 0).convert<std::string>());
	assertEqual ("1"s, rs1.value(0, 1).convert<std::string>());

	// a later statement with fewer columns leaves the missing ones null
	Statement stmt2(session);
	stmt2 << "SELECT 1, 2;SELECT 'x';";
	stmt2.execute();
	RecordSet rs2(stmt2);
	assertEqual (2, rs2.rowCount());
	assertEqual (2, rs2.columnCount());
	assertEqual ("1"s, rs2.columnName(0));
	assertEqual ("2"s, rs2.columnName(1));
	assertEqual ("x"s, rs2.value(0, 1).convert<std::string>());
	assertTrue (rs2.isNull(1, 1));

	// with explicit extractions, the column count of the first statement does not matter
	std::vector<int> ints;
	session << "SELECT 1, 2 WHERE 0;SELECT 3;", into(ints), now;
	assertEqual (1, ints.size());
	assertEqual (3, ints[0]);
}


void SQLiteTest::testScriptDataSetMetadata()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE Ints (i INTEGER)", now;
	session << "CREATE TABLE Strings (s TEXT)", now;
	session << "INSERT INTO Ints VALUES (1), (2), (3)", now;
	session << "INSERT INTO Strings VALUES ('a'), ('b')", now;

	// column names longer than the inline buffer of std::string make a read of released
	// metadata a read of freed memory, which memory checkers report
	std::vector<int> ints;
	std::vector<std::string> strings;
	Statement stmt(session);
	stmt << "SELECT i AS integer_column_of_the_first_data_set FROM Ints;"
		"SELECT s AS string_column_of_the_second_data_set FROM Strings;",
		into(ints), into(strings, from(1));
	stmt.execute();
	assertEqual (3, ints.size());
	assertEqual (2, strings.size());

	RecordSet second(stmt);
	assertEqual (1, second.columnCount());
	assertEqual ("string_column_of_the_second_data_set"s, second.columnName(0));
	assertTrue (Poco::Data::MetaColumn::FDT_STRING == second.columnType(0));

	static_cast<void>(stmt.previousDataSet());
	RecordSet first(stmt);
	assertEqual (1, first.columnCount());
	assertEqual ("integer_column_of_the_first_data_set"s, first.columnName(0));
	assertTrue (Poco::Data::MetaColumn::FDT_INT64 == first.columnType(0));
}


void SQLiteTest::testTrailingComment()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");

	Statement stmt(session);
	stmt << "SELECT 1;--c";
	stmt.execute();
	RecordSet rs(stmt);
	assertEqual (1, rs.columnCount());
	assertEqual (1, rs.rowCount());
	assertEqual ("1"s, rs.columnName(0));
	assertEqual (1, rs.value("1", 0).convert<int>());
}


void SQLiteTest::testSelectAffectedRowCount()
{
	Session session(Poco::Data::SQLite::Connector::KEY, ":memory:");
	session << "CREATE TABLE Ints (i INTEGER)", now;
	std::vector<int> ints{1, 2, 3};
	session << "INSERT INTO Ints VALUES (?)", use(ints), now;

	std::vector<int> result;
	Statement stmt = (session << "SELECT i FROM Ints", into(result), now);
	assertEqual (3, result.size());
	assertEqual (3, stmt.affectedRowCount());

	Statement autoStmt = (session << "SELECT i FROM Ints", now);
	RecordSet rs(autoStmt);
	assertEqual (3, rs.rowCount());
	assertEqual (3, autoStmt.affectedRowCount());
}


void SQLiteTest::setUp()
{
}


void SQLiteTest::tearDown()
{
	Connector::enableSharedCache(false);
}


CppUnit::Test* SQLiteTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SQLiteTest");

	CppUnit_addTest(pSuite, SQLiteTest, testBind);
	CppUnit_addTest(pSuite, SQLiteTest, testBinding);
	CppUnit_addTest(pSuite, SQLiteTest, testZeroRows);
	CppUnit_addTest(pSuite, SQLiteTest, testSimpleAccess);
	CppUnit_addTest(pSuite, SQLiteTest, testInMemory);
	CppUnit_addTest(pSuite, SQLiteTest, testNullCharPointer);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertCharPointer);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertCharPointer2);
	CppUnit_addTest(pSuite, SQLiteTest, testComplexType);
	CppUnit_addTest(pSuite, SQLiteTest, testSimpleAccessVector);
	CppUnit_addTest(pSuite, SQLiteTest, testComplexTypeVector);
	CppUnit_addTest(pSuite, SQLiteTest, testSharedPtrComplexTypeVector);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertVector);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertEmptyVector);
	CppUnit_addTest(pSuite, SQLiteTest, testAffectedRows);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertSingleBulk);
	CppUnit_addTest(pSuite, SQLiteTest, testInsertSingleBulkVec);
	CppUnit_addTest(pSuite, SQLiteTest, testLimit);
	CppUnit_addTest(pSuite, SQLiteTest, testLimitOnce);
	CppUnit_addTest(pSuite, SQLiteTest, testLimitPrepare);
	CppUnit_addTest(pSuite, SQLiteTest, testLimitZero);
	CppUnit_addTest(pSuite, SQLiteTest, testPrepare);
	CppUnit_addTest(pSuite, SQLiteTest, testSetSimple);
	CppUnit_addTest(pSuite, SQLiteTest, testSetComplex);
	CppUnit_addTest(pSuite, SQLiteTest, testSetComplexUnique);
	CppUnit_addTest(pSuite, SQLiteTest, testMultiSetSimple);
	CppUnit_addTest(pSuite, SQLiteTest, testMultiSetComplex);
	CppUnit_addTest(pSuite, SQLiteTest, testMapComplex);
	CppUnit_addTest(pSuite, SQLiteTest, testMapComplexUnique);
	CppUnit_addTest(pSuite, SQLiteTest, testMultiMapComplex);
	CppUnit_addTest(pSuite, SQLiteTest, testSelectIntoSingle);
	CppUnit_addTest(pSuite, SQLiteTest, testSelectIntoSingleStep);
	CppUnit_addTest(pSuite, SQLiteTest, testSelectIntoSingleFail);
	CppUnit_addTest(pSuite, SQLiteTest, testLowerLimitOk);
	CppUnit_addTest(pSuite, SQLiteTest, testLowerLimitFail);
	CppUnit_addTest(pSuite, SQLiteTest, testCombinedLimits);
	CppUnit_addTest(pSuite, SQLiteTest, testCombinedIllegalLimits);
	CppUnit_addTest(pSuite, SQLiteTest, testRange);
	CppUnit_addTest(pSuite, SQLiteTest, testIllegalRange);
	CppUnit_addTest(pSuite, SQLiteTest, testSingleSelect);
	CppUnit_addTest(pSuite, SQLiteTest, testEmptyDB);
	CppUnit_addTest(pSuite, SQLiteTest, testNonexistingDB);
	CppUnit_addTest(pSuite, SQLiteTest, testCLOB);
	CppUnit_addTest(pSuite, SQLiteTest, testBLOB);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple10);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector10);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple9);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector9);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple8);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector8);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple7);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector7);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple6);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector6);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple5);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector5);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple4);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector4);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple3);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector3);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple2);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector2);
	CppUnit_addTest(pSuite, SQLiteTest, testTuple1);
	CppUnit_addTest(pSuite, SQLiteTest, testTupleVector1);
	CppUnit_addTest(pSuite, SQLiteTest, testDateTime);
	CppUnit_addTest(pSuite, SQLiteTest, testDateTimeVariants);
	CppUnit_addTest(pSuite, SQLiteTest, testUUID);
	CppUnit_addTest(pSuite, SQLiteTest, testInternalExtraction);
	CppUnit_addTest(pSuite, SQLiteTest, testPrimaryKeyConstraint);
	CppUnit_addTest(pSuite, SQLiteTest, testOptional);
	CppUnit_addTest(pSuite, SQLiteTest, testNullable);
	CppUnit_addTest(pSuite, SQLiteTest, testNullableVector);
	CppUnit_addTest(pSuite, SQLiteTest, testNulls);
	CppUnit_addTest(pSuite, SQLiteTest, testIntoWithoutRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRowIterator);
	CppUnit_addTest(pSuite, SQLiteTest, testRowIteratorLimit);
	CppUnit_addTest(pSuite, SQLiteTest, testRowIteratorFilter);
	CppUnit_addTest(pSuite, SQLiteTest, testRowIteratorFilterManyRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRowFilterConditions);
	CppUnit_addTest(pSuite, SQLiteTest, testRowFilterChildren);
	CppUnit_addTest(pSuite, SQLiteTest, testRowFilterDateAndUUID);
	CppUnit_addTest(pSuite, SQLiteTest, testRowFilterCopiedRecordSet);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetMoveWithoutRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRowIteratorSwap);
	CppUnit_addTest(pSuite, SQLiteTest, testAsync);
	CppUnit_addTest(pSuite, SQLiteTest, testAny);
	CppUnit_addTest(pSuite, SQLiteTest, testDynamicAny);
	CppUnit_addTest(pSuite, SQLiteTest, testSQLChannel);
	CppUnit_addTest(pSuite, SQLiteTest, testSQLLogger);
	CppUnit_addTest(pSuite, SQLiteTest, testArchiveByAgeNothingToArchive);
	CppUnit_addTest(pSuite, SQLiteTest, testExternalBindingAndExtraction);
	CppUnit_addTest(pSuite, SQLiteTest, testBindingCount);
	CppUnit_addTest(pSuite, SQLiteTest, testMultipleResults);
	CppUnit_addTest(pSuite, SQLiteTest, testPair);
	CppUnit_addTest(pSuite, SQLiteTest, testReconnect);
	CppUnit_addTest(pSuite, SQLiteTest, testClosedSession);
	CppUnit_addTest(pSuite, SQLiteTest, testSessionHandle);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetCopyFilter);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetCopyWithoutRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetConstOutput);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetNamesWithoutRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetFormatterOfCopy);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetToJSON);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetFilterOwnRows);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetFilterNull);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetFilterComparandOfOtherKind);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetValueComparisonConverts);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetSwap);
	CppUnit_addTest(pSuite, SQLiteTest, testOpenConnected);
	CppUnit_addTest(pSuite, SQLiteTest, testReconnectTimeout);
	CppUnit_addTest(pSuite, SQLiteTest, testStatementAfterReconnect);
	CppUnit_addTest(pSuite, SQLiteTest, testPausedStatementAfterReconnect);
	CppUnit_addTest(pSuite, SQLiteTest, testCloseRollsBack);
	CppUnit_addTest(pSuite, SQLiteTest, testColumnTypeNullStatement);
	CppUnit_addTest(pSuite, SQLiteTest, testFileToMemoryError);
	CppUnit_addTest(pSuite, SQLiteTest, testPooledConnectionTimeout);
	CppUnit_addTest(pSuite, SQLiteTest, testConnectionTimeoutOverflow);
	CppUnit_addTest(pSuite, SQLiteTest, testIncrementalVacuum);
	CppUnit_addTest(pSuite, SQLiteTest, testThreadModes);
	CppUnit_addTest(pSuite, SQLiteTest, testUpdateCallback);
	CppUnit_addTest(pSuite, SQLiteTest, testCommitCallback);
	CppUnit_addTest(pSuite, SQLiteTest, testRollbackCallback);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifier);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierClose);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierReconnect);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierMovedSession);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierRegistry);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierPooledSession);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierCallbackException);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierEnabledAfterClose);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierFromHandler);
	CppUnit_addTest(pSuite, SQLiteTest, testNotifierRegisteredConnection);
	CppUnit_addTest(pSuite, SQLiteTest, testSessionTransactionReadCommitted);
	CppUnit_addTest(pSuite, SQLiteTest, testSessionTransactionReadUncommitted);
	CppUnit_addTest(pSuite, SQLiteTest, testSessionTransactionSerializable);
	CppUnit_addTest(pSuite, SQLiteTest, testSessionTransactionRepeatableRead);
	CppUnit_addTest(pSuite, SQLiteTest, testTransaction);
	CppUnit_addTest(pSuite, SQLiteTest, testSQLBeginTransaction);
	CppUnit_addTest(pSuite, SQLiteTest, testSQLSavepointTransaction);
	CppUnit_addTest(pSuite, SQLiteTest, testTransactor);
	CppUnit_addTest(pSuite, SQLiteTest, testFTS);
	CppUnit_addTest(pSuite, SQLiteTest, testVec);
	CppUnit_addTest(pSuite, SQLiteTest, testIllegalFilePath);
	CppUnit_addTest(pSuite, SQLiteTest, testTransactionTypeProperty);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordsetCopyMove);
	CppUnit_addTest(pSuite, SQLiteTest, testAddBindingReuse);
	CppUnit_addTest(pSuite, SQLiteTest, testRecordSetColumnPosition);
	CppUnit_addTest(pSuite, SQLiteTest, testScriptResultMetadata);
	CppUnit_addTest(pSuite, SQLiteTest, testScriptDataSetMetadata);
	CppUnit_addTest(pSuite, SQLiteTest, testTrailingComment);
	CppUnit_addTest(pSuite, SQLiteTest, testSelectAffectedRowCount);

	return pSuite;
}
