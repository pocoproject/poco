//
// RowFilter.h
//
// Library: Data
// Package: DataCore
// Module:  RowFilter
//
// Definition of the RowFilter class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_RowFilter_INCLUDED
#define Data_RowFilter_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Tuple.h"
#include "Poco/String.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <map>
#include <list>
#include <utility>


namespace Poco::Data {


class RecordSet;


class Data_API RowFilter: public RefCountedObject
	/// RowFilter class provides row filtering functionality.
	/// A filter contains a set of criteria (field name, value and
	/// logical operation) for row filtering.
	/// Additionally, a row filter contains a map of pointers to other
	/// filters with related logical operations between filters.
	/// RowFilter is typically added to recordset in order to filter
	/// its content. Since the recordset own iteration is dependent upon
	/// filtering, whenever the filtering criteria is changed,
	/// the filter automatically notifies all associated recordsets
	/// by rewinding them to the first position.
{
public:
	enum class Comparison
	{
		VALUE_LESS_THAN,
		VALUE_LESS_THAN_OR_EQUAL,
		VALUE_EQUAL,
		VALUE_GREATER_THAN,
		VALUE_GREATER_THAN_OR_EQUAL,
		VALUE_NOT_EQUAL,
		VALUE_IS_NULL
	};

	using enum Comparison;

	enum class LogicOperator
	{
		OP_AND,
		OP_OR,
		OP_NOT
	};

	using enum LogicOperator;

	using CompT = bool (*)(const Poco::Dynamic::Var&, const Poco::Dynamic::Var&);
	using Ptr = AutoPtr<RowFilter>;
	using Comparisons = std::map<std::string, Comparison>;
	using ComparisonEntry = Tuple<Poco::Dynamic::Var, Comparison, LogicOperator>;
	using ComparisonMap = std::multimap<std::string, ComparisonEntry>;
	using FilterMap = std::map<AutoPtr<RowFilter>, LogicOperator>;

	explicit RowFilter(RecordSet* pRecordSet);
		/// Creates the top-level RowFilter and associates it with the recordset.
		/// It replaces the filter the recordset had, which is then no longer
		/// associated with the recordset.

	explicit RowFilter(Ptr pParent, LogicOperator op = OP_OR);
		/// Creates child RowFilter and associates it with the parent filter.

	RowFilter(const RowFilter&) = delete;
	RowFilter& operator=(const RowFilter&) = delete;

	~RowFilter() override;
		/// Destroys the RowFilter.

	void addFilter(Ptr pFilter, LogicOperator comparison);
		/// Appends another filter to this one.

	void removeFilter(Ptr pFilter);
		/// Removes filter from this filter.

	[[nodiscard]] bool has(Ptr pFilter) const;
		/// Returns true if this filter is parent of pFilter;

	template <typename T>
	void add(const std::string& name, Comparison comparison, const T& value, LogicOperator op = OP_OR)
		/// Adds value to the filter.
	{
		rewindRecordSet();
		_comparisonMap.insert(ComparisonMap::value_type(toUpper(name),
			ComparisonEntry(value, comparison, op)));
	}

	template <typename T>
	void add(const std::string& name, const std::string& comp, const T& value, LogicOperator op = OP_OR)
		/// Adds value to the filter.
	{
		add(name, getComparison(comp), value, op);
	}

	template <typename T>
	void addAnd(const std::string& name, const std::string& comp, const T& value)
		/// Adds logically AND-ed value to the filter.
	{
		add(name, getComparison(comp), value, OP_AND);
	}

	template <typename T>
	void addOr(const std::string& name, const std::string& comp, const T& value)
		/// Adds logically OR-ed value to the filter.
	{
		add(name, getComparison(comp), value, OP_OR);
	}

	int remove(const std::string& name);
		/// Removes named comparisons from the filter.
		/// All comparisons with specified name are removed.
		/// Returns the number of comparisons removed.

	void toggleNot();
		/// Togless the NOT operator for this filter;

	[[nodiscard]] bool isNot() const;
		/// Returns true if filter is NOT-ed, false otherwise.

	[[nodiscard]] bool isEmpty() const;
		/// Returns true if there is not filtering criteria specified.

	[[nodiscard]] bool isAllowed(std::size_t row) const;
		/// Returns true if name and value are allowed.

	[[nodiscard]] bool exists(const std::string& name) const;
		/// Returns true if name is known to this row filter.

private:
	void init();

	[[nodiscard]] static bool equal(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool notEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	// An ordering comparison with NULL (an empty Var) is false, although two empty Vars are equivalent.
	[[nodiscard]] static bool less(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool greater(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool lessOrEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool greaterOrEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool logicalAnd(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool logicalOr(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2);
	[[nodiscard]] static bool isNull(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var&);

	static void doCompare(Poco::Dynamic::Var& ret,
		Poco::Dynamic::Var& val,
		CompT comp,
		const ComparisonEntry& ce);

	RecordSet& recordSet() const;

	[[nodiscard]] bool isAllowed(std::size_t row, const RecordSet& rs) const;
		/// Returns true if the given row of rs passes this filter and its child filters.

	[[nodiscard]] Comparison getComparison(const std::string& comp) const;

	void rewindRecordSet();

	void setRecordSet(RecordSet* pRecordSet);
		/// Associates this filter and its child filters with the given
		/// recordset (or with none); used when a RecordSet is moved or destroyed,
		/// or when its filter is replaced.

	Comparisons        _comparisons;
	ComparisonMap      _comparisonMap;
	mutable RecordSet* _pRecordSet;
	Ptr                _pParent;
	FilterMap          _filterMap;
	bool               _not = false;

	friend class RecordSet;
};


///
/// inlines
///


inline bool RowFilter::has(Ptr pFilter) const
{
	return _filterMap.find(pFilter) != _filterMap.end();
}


inline bool RowFilter::isEmpty() const
{
	return _comparisonMap.size() == 0;
}


inline bool RowFilter::exists(const std::string& name) const
{
	return _comparisonMap.find(name) != _comparisonMap.end();
}


inline void RowFilter::toggleNot()
{
	_not = !_not;
}


inline bool RowFilter::isNot() const
{
	return _not;
}


inline bool RowFilter::equal(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return p1 == p2;
}


inline bool RowFilter::notEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return p1 != p2;
}


inline bool RowFilter::less(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return !p1.isEmpty() && !p2.isEmpty() && p1 < p2;
}


inline bool RowFilter::greater(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return !p1.isEmpty() && !p2.isEmpty() && p1 > p2;
}


inline bool RowFilter::lessOrEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return !p1.isEmpty() && !p2.isEmpty() && p1 <= p2;
}


inline bool RowFilter::greaterOrEqual(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return !p1.isEmpty() && !p2.isEmpty() && p1 >= p2;
}


inline bool RowFilter::logicalAnd(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return p1 && p2;
}


inline bool RowFilter::logicalOr(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var& p2)
{
	return p1 || p2;
}


inline bool RowFilter::isNull(const Poco::Dynamic::Var& p1, const Poco::Dynamic::Var&)
{
	return p1.isEmpty();
}


} // namespace Poco::Data


#endif // Data_RowFilter_INCLUDED
