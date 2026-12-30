//
// JSONRowFormatter.cpp
//
// Library: Data
// Package: DataCore
// Module:  JSONRowFormatter
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/JSONRowFormatter.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/JSONString.h"
#include "Poco/NumberFormatter.h"
#include "Poco/String.h"


using Poco::toJSON;


namespace Poco::Data {


namespace {


void appendValue(std::string& json, const Poco::Dynamic::Var& value)
	/// Appends value to json; strings are written without leading and trailing whitespace.
{
	if (value.isString()) json.append(toJSON(Poco::trim(value.convert<std::string>())));
	else value.appendJSON(json);
}


} // namespace


JSONRowFormatter::JSONRowFormatter(int mode) : RowFormatter("{", "]}")
{
	if (mode == JSON_FMT_MODE_FULL)
	{
		mode |= JSON_FMT_MODE_ROW_COUNT;
		mode |= JSON_FMT_MODE_COLUMN_NAMES;
	}

	setJSONMode(mode);
}


JSONRowFormatter::~JSONRowFormatter() = default;


void JSONRowFormatter::adjustPrefix() const
{
	if (printRowCount())
		setPrefix("{\"count\":" + NumberFormatter::format(getTotalRowCount()) + ',');
}


void JSONRowFormatter::setJSONMode(int mode)
{
	if (mode < JSON_FMT_MODE_SMALL ||
		mode > (JSON_FMT_MODE_SMALL | JSON_FMT_MODE_ROW_COUNT | JSON_FMT_MODE_COLUMN_NAMES | JSON_FMT_MODE_FULL))
	{
		throw Poco::InvalidArgumentException(
			Poco::format("JSONRowFormatter mode must be between "
			"%d (JSON_FMT_MODE_SMALL) and %d (JSON_FMT_MODE_FULL)",
			JSON_FMT_MODE_SMALL,
			JSON_FMT_MODE_FULL));
	}

	_mode = mode;
	if (!(_mode & JSON_FMT_MODE_SMALL) && !(_mode & JSON_FMT_MODE_FULL))
		_mode |= JSON_FMT_MODE_SMALL;
	else if (_mode & JSON_FMT_MODE_FULL)
	{
		_mode |= JSON_FMT_MODE_ROW_COUNT;
	}
	if (!printRowCount()) setPrefix("{"); // the previous mode can have set a prefix with a row count
}


std::string& JSONRowFormatter::formatValues(const ValueVec& vals, std::string& formattedValues)
{
	formattedValues.clear();
	if (!_firstTime) formattedValues.push_back(',');
	if (isSmall())
	{
		formattedValues.push_back('[');
		for (auto it = vals.begin(); it != vals.end(); ++it)
		{
			if (it != vals.begin()) formattedValues.push_back(',');
			appendValue(formattedValues, *it);
		}
		formattedValues.push_back(']');
	}
	else if (isFull())
	{
		formattedValues.push_back('{');
		auto nIt = _pNames->cbegin();
		for (auto it = vals.begin(); it != vals.end() && nIt != _pNames->cend(); ++it, ++nIt)
		{
			if (it != vals.begin()) formattedValues.push_back(',');
			formattedValues.append(toJSON(*nIt));
			formattedValues.push_back(':');
			appendValue(formattedValues, *it);
		}
		formattedValues.push_back('}');
	}

	_firstTime = false;
	return formattedValues;
}


std::string& JSONRowFormatter::formatNames(const NameVecPtr pNames, std::string& formattedNames)
{
	_firstTime = true;
	_pNames = pNames; // formatValues() writes them in full mode

	formattedNames.clear();
	if (isSmall() && printColumnNames())
	{
		formattedNames.append("\"names\":[");
		for (auto it = pNames->cbegin(); it != pNames->cend(); ++it)
		{
			if (it != pNames->cbegin()) formattedNames.push_back(',');
			formattedNames.append(toJSON(*it));
		}
		formattedNames.append("],");
	}
	return formattedNames.append("\"values\":[");
}


} // namespace Poco::Data
