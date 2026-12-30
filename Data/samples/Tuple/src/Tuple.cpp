//
// Tuple.cpp
//
// This sample demonstrates the Data library.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0


#include "Poco/Tuple.h"
#include "Poco/Exception.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/SQLite/Connector.h"
#include <string>
#include <vector>
#include <iostream>


using namespace Poco::Data::Keywords;
using Poco::Data::Session;
using Poco::Data::Statement;


int main(int argc, char** argv)
{
	using Person = Poco::Tuple<std::string, std::string, int>;
	using People = std::vector<Person>;

	try
	{
		// register SQLite connector
		Poco::Data::SQLite::Connector::registerConnector();

		// create a session
		Session session("SQLite", "sample.db");

		// drop sample table, if it exists
		session << "DROP TABLE IF EXISTS Person", now;

		// (re)create table
		session << "CREATE TABLE Person (Name VARCHAR(30), Address VARCHAR, Age INTEGER(3))", now;

		// insert some rows
		People people;
		people.push_back(Person("Bart Simpson",	"Springfield", 12));
		people.push_back(Person("Lisa Simpson",	"Springfield", 10));

		Statement insert(session);
		insert << "INSERT INTO Person VALUES(:name, :address, :age)",
			use(people), now;

		people.clear();

		// a simple query
		Statement select(session);
		select << "SELECT Name, Address, Age FROM Person",
			into(people),
			now;

		for (const auto& person: people)
		{
			std::cout << "Name: " << person.get<0>() <<
				", Address: " << person.get<1>() <<
				", Age: " << person.get<2>() <<std::endl;
		}
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
