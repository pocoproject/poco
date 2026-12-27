//
// RowFormatter.cpp
//
// This sample demonstrates the Data library recordset row formatting
// and streaming capabilities.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0


#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/Data/RowFormatter.h"
#include "Poco/Data/JSONRowFormatter.h"
#include "Poco/Data/SQLite/Connector.h"
#include <string>
#include <sstream>
#include <iostream>


using namespace Poco::Data::Keywords;
using Poco::DateTime;
using Poco::Data::Session;
using Poco::Data::Statement;
using Poco::Data::RecordSet;
using Poco::Data::RowFormatter;
using Poco::Data::JSONRowFormatter;


class HTMLTableFormatter : public RowFormatter
{
public:
	HTMLTableFormatter();
	std::string& formatNames(const NameVecPtr pNames, std::string& formattedNames) override;
	std::string& formatValues(const ValueVec& vals, std::string& formattedValues) override;

private:
	[[nodiscard]] static std::string escape(const std::string& text);
		/// Replaces the characters that have a meaning in HTML.
};


HTMLTableFormatter::HTMLTableFormatter()
{
	std::ostringstream os;
	os << "<TABLE border=\"1\" cellspacing=\"0\">" << std::endl;
	setPrefix(os.str());

	os.str("");
	os << "</TABLE>" << std::endl;
	setPostfix(os.str());
}


std::string& HTMLTableFormatter::formatNames(const NameVecPtr pNames, std::string& formattedNames)
{
	std::ostringstream str;

	str << "\t<TR>" << std::endl;
	for (const auto& name: *pNames) str << "\t\t<TH align=\"center\">" << escape(name) << "</TH>" << std::endl;
	str << "\t</TR>" << std::endl;

	return formattedNames = str.str();
}


std::string& HTMLTableFormatter::formatValues(const ValueVec& vals, std::string& formattedValues)
{
	std::ostringstream str;

	str << "\t<TR>" << std::endl;
	for (const auto& value: vals)
	{
		if (value.isNumeric() || value.isBoolean())
			str << "\t\t<TD align=\"right\">";
		else
			str << "\t\t<TD align=\"left\">";

		if (!value.isEmpty()) str << escape(value.convert<std::string>()); // a NULL value gives an empty cell
		str << "</TD>" << std::endl;
	}
	str << "\t</TR>" << std::endl;

	return formattedValues = str.str();
}


std::string HTMLTableFormatter::escape(const std::string& text)
{
	std::string html = Poco::replace(text, "&", "&amp;"); // first, because the other replacements contain it
	Poco::replaceInPlace(html, "<", "&lt;");
	Poco::replaceInPlace(html, ">", "&gt;");
	Poco::replaceInPlace(html, "\"", "&quot;");
	Poco::replaceInPlace(html, "'", "&#39;");
	return html;
}


int main(int argc, char** argv)
{
	try
	{
		// register SQLite connector
		Poco::Data::SQLite::Connector::registerConnector();

		// create a session
		Session session("SQLite", "sample.db");

		// drop sample table, if it exists
		session << "DROP TABLE IF EXISTS Simpsons", now;

		// (re)create table
		session << "CREATE TABLE Simpsons (Name VARCHAR(30), Address VARCHAR, Age INTEGER(3), Birthday DATE)", now;

		// insert some rows
		DateTime hd(1956, 3, 1);
		session << "INSERT INTO Simpsons VALUES('Homer Simpson', 'Springfield', 42, ?)", use(hd), now;
		hd.assign(1954, 10, 1);
		session << "INSERT INTO Simpsons VALUES('Marge Simpson', 'Springfield', 38, ?)", use(hd), now;
		hd.assign(1980, 4, 1);
		session << "INSERT INTO Simpsons VALUES('Bart Simpson', 'Springfield', 12, ?)", use(hd), now;
		hd.assign(1982, 5, 9);
		session << "INSERT INTO Simpsons VALUES('Lisa Simpson', 'Springfield', 10, ?)", use(hd), now;

		// create a statement and print the column names and data as HTML table
		HTMLTableFormatter tf;
		Statement stmt = (session << "SELECT * FROM Simpsons", format(tf), now);
		RecordSet rs(stmt);
		std::cout << rs << std::endl;

		// Note: The code above is divided into individual steps for clarity purpose.
		// The four lines can be reduced to the following single line:
		std::cout << RecordSet(session, "SELECT * FROM Simpsons", HTMLTableFormatter());

		// simple formatting example (uses the default SimpleRowFormatter provided by framework)
		std::cout << std::endl << "Simple formatting:" << std::endl << std::endl;
		std::cout << RecordSet(session, "SELECT * FROM Simpsons");

		// JSON formatting example (uses the JSONRowFormatter provided by framework)
		std::cout << std::endl << "JSON formatting:" << std::endl << std::endl;
		JSONRowFormatter jsonRowFormatter;
		jsonRowFormatter.setJSONMode(JSONRowFormatter::JSON_FMT_MODE_ROW_COUNT |
			JSONRowFormatter::JSON_FMT_MODE_COLUMN_NAMES);
		std::cout << RecordSet(session, "SELECT * FROM Simpsons", jsonRowFormatter);
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
