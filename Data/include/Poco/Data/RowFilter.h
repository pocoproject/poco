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
#include "Poco/Types.h"
#include "Poco/String.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>


namespace Poco::Data {


class RecordSet;


class Data_API RowFilter: public RefCountedObject
	/// RowFilter class provides row filtering functionality.
	/// A filter contains a set of criteria (field name, value and
	/// logical operation) for row filtering.
	/// Additionally, a row filter contains a list of pointers to other
	/// filters with related logical operations between filters.
	///
	/// The criteria are combined from left to right in the order in which
	/// they were added, without precedence of OP_AND over OP_OR; then the
	/// result is combined with the child filters, also in the order in which
	/// they were added. The operator of the first criterion or child filter has
	/// no effect if there is nothing before it. The NOT operator, which
	/// toggleNot() sets, applies to the result of all this. An ordering comparison
	/// with NULL is false, so a filter with the NOT operator allows such a row.
	///
	/// A criterion for a column that the recordset does not have, and a child
	/// filter without criteria, are ignored. If several columns have the same
	/// name, the first one is compared.
	///
	/// RowFilter is typically added to recordset in order to filter
	/// its content. Since the recordset own iteration is dependent upon
	/// filtering, whenever the filtering criteria is changed,
	/// the filter automatically notifies all associated recordsets
	/// by rewinding them to the first row that it allows. That includes
	/// the copies of a recordset, which share its filter.
	///
	/// A filter keeps its child filters alive, but not its parent. The filters of
	/// a recordset go with it, unless something else refers to them.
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
	using ComparisonList = std::vector<std::pair<std::string, ComparisonEntry>>;
	using FilterList = std::vector<std::pair<AutoPtr<RowFilter>, LogicOperator>>;
	using ComparisonMap POCO_DEPRECATED("use ComparisonList instead") = std::multimap<std::string, ComparisonEntry>;
	using FilterMap POCO_DEPRECATED("use FilterList instead") = std::map<AutoPtr<RowFilter>, LogicOperator>;

	explicit RowFilter(RecordSet* pRecordSet);
		/// Creates the top-level RowFilter and associates it with the recordset.
		/// It replaces the filter the recordset had, which is then no longer
		/// associated with the recordset.

	explicit RowFilter(Ptr pParent, LogicOperator op = OP_OR);
		/// Creates child RowFilter and adds it to the parent filter.
		/// Throws InvalidArgumentException if op is OP_NOT.

	RowFilter(const RowFilter&) = delete;
	RowFilter& operator=(const RowFilter&) = delete;

	~RowFilter() override;
		/// Destroys the RowFilter.

	void addFilter(Ptr pFilter, LogicOperator comparison);
		/// Appends another filter to this one, which becomes its parent.
		/// Does nothing if it is a child of this filter already.
		///
		/// Throws InvalidArgumentException if comparison is OP_NOT, if pFilter
		/// has another parent, or if it is this filter or contains it.

	void removeFilter(Ptr pFilter);
		/// Removes filter from this filter.
		/// Does nothing if it is not a child of this filter.

	[[nodiscard]] bool has(Ptr pFilter) const;
		/// Returns true if this filter is parent of pFilter;

	template <typename T>
	void add(const std::string& name, Comparison comparison, const T& value, LogicOperator op = OP_OR)
		/// Adds value to the filter.
		/// Throws InvalidArgumentException if op is OP_NOT.
	{
		checkOperator(op);
		_comparisonList.emplace_back(toUpper(name), ComparisonEntry(value, comparison, op));
		rewindRecordSet();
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
		/// Returns true if neither this filter nor any of its child
		/// filters has criteria.

	[[nodiscard]] bool isAllowed(std::size_t row) const;
		/// Returns true if the filter allows the given row.

	[[nodiscard]] bool exists(const std::string& name) const;
		/// Returns true if this row filter has a criterion for
		/// the column with the given name (case-insensitive).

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

	RecordSet& recordSet() const;

	[[nodiscard]] bool isAllowed(std::size_t row, const RecordSet& rs) const;
		/// Returns true if the given row of rs passes this filter and its child filters.

	[[nodiscard]] std::optional<bool> evaluate(std::size_t row, const RecordSet& rs) const;
		/// Returns whether the given row of rs passes this filter and its child filters,
		/// or nothing if they have no criteria for rs.

	[[nodiscard]] static bool compare(const Poco::Dynamic::Var& value, const ComparisonEntry& entry);
		/// Returns true if the value meets the criterion.

	[[nodiscard]] Comparison getComparison(const std::string& comp) const;

	static void checkOperator(LogicOperator op);
		/// Throws InvalidArgumentException if op cannot combine two criteria.

	void rewindRecordSet();
		/// Moves the recordset, if any, to the first row that the filter allows.
		/// Its copies find the new revision when their current row is used.

	void setRecordSet(RecordSet* pRecordSet) noexcept;
		/// Associates this filter and its child filters with the given
		/// recordset (or with none); used when a RecordSet is moved, swapped
		/// or destroyed, or when its filter is replaced.

	Comparisons        _comparisons;
	ComparisonList     _comparisonList;
	mutable RecordSet* _pRecordSet;
	RowFilter*         _pParent = nullptr;
		// A filter has at most one parent. The parent owns it, and resets this pointer when it goes.
	FilterList         _filterList;
	bool               _not = false;
	Poco::UInt64       _revision = 0;
		// Grows with each change of this filter or of a filter below it.

	friend class RecordSet;
};


///
/// inlines
///


inline void RowFilter::toggleNot()
{
	_not = !_not;
	rewindRecordSet();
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
