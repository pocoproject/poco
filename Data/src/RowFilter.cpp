//
// RowFilter.cpp
//
// Library: Data
// Package: DataCore
// Module:  RowFilter
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/RowFilter.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <functional>


namespace Poco::Data {


RowFilter::RowFilter(RecordSet* pRecordSet): _pRecordSet(pRecordSet)
{
	poco_check_ptr(pRecordSet);
	init();
	duplicate();
	_pRecordSet->filter(this);
}


RowFilter::RowFilter(Ptr pParent, LogicOperator op): _pRecordSet(nullptr)
{
	poco_check_ptr(pParent.get());
	init();
	duplicate();
	pParent->addFilter(this, op);
}


void RowFilter::init()
{
	_comparisons.insert(Comparisons::value_type("<", VALUE_LESS_THAN));
	_comparisons.insert(Comparisons::value_type("<=", VALUE_LESS_THAN_OR_EQUAL));
	_comparisons.insert(Comparisons::value_type("=", VALUE_EQUAL));
	_comparisons.insert(Comparisons::value_type("==", VALUE_EQUAL));
	_comparisons.insert(Comparisons::value_type(">", VALUE_GREATER_THAN));
	_comparisons.insert(Comparisons::value_type(">=", VALUE_GREATER_THAN_OR_EQUAL));
	_comparisons.insert(Comparisons::value_type("<>", VALUE_NOT_EQUAL));
	_comparisons.insert(Comparisons::value_type("!=", VALUE_NOT_EQUAL));
	_comparisons.insert(Comparisons::value_type("IS NULL", VALUE_IS_NULL));
}


RowFilter::~RowFilter()
{
	try
	{
		if (_pRecordSet != nullptr) _pRecordSet->filter(nullptr);
		for (auto& entry: _filterList)
		{
			if (entry.first->_pParent == this) entry.first->_pParent = nullptr;
		}
		release();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


bool RowFilter::isAllowed(std::size_t row) const
{
	return isAllowed(row, recordSet());
}


bool RowFilter::isAllowed(std::size_t row, const RecordSet& rs) const
{
	return evaluate(row, rs).value_or(true);
}


std::optional<bool> RowFilter::evaluate(std::size_t row, const RecordSet& rs) const
{
	std::optional<bool> result;
	const auto combine = [&result](bool allowed, LogicOperator op)
	{
		if (OP_AND == op) result = result.value_or(true) && allowed;
		else result = result.value_or(false) || allowed;
	};

	const std::size_t columns = rs.columnCount();
	for (const auto& [name, entry]: _comparisonList)
	{
		for (std::size_t col = 0; col < columns; ++col)
		{
			if (icompare(rs.metaColumn(static_cast<UInt32>(col)).name(), name) != 0) continue;

			combine(compare(rs.value(col, row, false), entry), entry.get<2>());
			break;
		}
	}

	for (const auto& [pFilter, op]: _filterList)
	{
		const std::optional<bool> allowed = pFilter->evaluate(row, rs);
		if (allowed) combine(*allowed, op);
	}

	if (_not && result) result = !*result;
	return result;
}


bool RowFilter::compare(const Poco::Dynamic::Var& value, const ComparisonEntry& entry)
{
	CompT compOp = nullptr;
	switch (entry.get<1>())
	{
	case VALUE_LESS_THAN:
		compOp = less; break;
	case VALUE_LESS_THAN_OR_EQUAL:
		compOp = lessOrEqual; break;
	case VALUE_EQUAL:
		compOp = equal; break;
	case VALUE_GREATER_THAN:
		compOp = greater; break;
	case VALUE_GREATER_THAN_OR_EQUAL:
		compOp = greaterOrEqual; break;
	case VALUE_NOT_EQUAL:
		compOp = notEqual; break;
	case VALUE_IS_NULL:
		compOp = isNull; break;
	default:
		throw IllegalStateException("Unsupported comparison criteria.");
	}
	return compOp(value, entry.get<0>());
}


bool RowFilter::has(Ptr pFilter) const
{
	return std::ranges::any_of(_filterList, [&pFilter](const auto& entry) { return entry.first == pFilter; });
}


bool RowFilter::isEmpty() const
{
	return _comparisonList.empty() &&
		std::ranges::all_of(_filterList, [](const auto& entry) { return entry.first->isEmpty(); });
}


bool RowFilter::exists(const std::string& name) const
{
	return std::ranges::any_of(_comparisonList, [&name](const auto& entry) { return icompare(entry.first, name) == 0; });
}


int RowFilter::remove(const std::string& name)
{
	const auto removed = std::erase_if(_comparisonList,
		[&name](const auto& entry) { return icompare(entry.first, name) == 0; });
	rewindRecordSet();
	return static_cast<int>(removed);
}


RowFilter::Comparison RowFilter::getComparison(const std::string& comp) const
{
	Comparisons::const_iterator it = _comparisons.find(toUpper(comp));
	if (it == _comparisons.end())
		throw NotFoundException("Comparison not found", comp);

	return it->second;
}


void RowFilter::addFilter(Ptr pFilter, LogicOperator comparison)
{
	checkOperator(comparison);
	if (has(pFilter)) return;
	if (pFilter->_pParent != nullptr)
		throw InvalidArgumentException("The filter has another parent.");
	for (const RowFilter* pAncestor = this; pAncestor != nullptr; pAncestor = pAncestor->_pParent)
	{
		if (pFilter == pAncestor) throw InvalidArgumentException("A filter cannot contain itself.");
	}

	_filterList.emplace_back(pFilter, comparison);
	pFilter->_pParent = this;
	pFilter->setRecordSet(_pRecordSet);
	rewindRecordSet();
}


void RowFilter::removeFilter(Ptr pFilter)
{
	if (!has(pFilter)) return;
	std::erase_if(_filterList, [&pFilter](const auto& entry) { return entry.first == pFilter; });
	pFilter->setRecordSet(nullptr);
	pFilter->_pParent = nullptr;
	rewindRecordSet();
}


RecordSet& RowFilter::recordSet() const
{
	if (_pRecordSet == nullptr)
	{
		const RowFilter* pParent = _pParent;
		while (pParent != nullptr && _pRecordSet == nullptr)
		{
			_pRecordSet = pParent->_pRecordSet;
			pParent = pParent->_pParent;
		}
	}
	poco_check_ptr (_pRecordSet);
	return *_pRecordSet;
}


void RowFilter::checkOperator(LogicOperator op)
{
	if (OP_AND != op && OP_OR != op)
		throw InvalidArgumentException("Only OP_AND and OP_OR can combine filter criteria.");
}


void RowFilter::rewindRecordSet()
{
	for (RowFilter* pFilter = this; pFilter != nullptr; pFilter = pFilter->_pParent) ++pFilter->_revision;
	if (_pRecordSet != nullptr) _pRecordSet->moveFirst();
}


void RowFilter::setRecordSet(RecordSet* pRecordSet) noexcept
{
	_pRecordSet = pRecordSet;
	for (const auto& entry: _filterList)
	{
		Ptr pFilter = entry.first;
		RowFilter* pChild = pFilter.get();
		if (pChild != nullptr)
			pChild->setRecordSet(pRecordSet);
	}
}


} // namespace Poco::Data
