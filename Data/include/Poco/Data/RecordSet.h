//
// RecordSet.h
//
// Library: Data
// Package: DataCore
// Module:  RecordSet
//
// Definition of the RecordSet class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_RecordSet_INCLUDED
#define Data_RecordSet_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/RowIterator.h"
#include "Poco/Data/RowFilter.h"
#include "Poco/String.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/Debugger.h"
#include "Poco/AutoPtr.h"
#include "Poco/Types.h"
#include <ostream>
#include <limits>


POCO_CHECK_MINMAX_MACROS


namespace Poco::Data {


class RowFilter;


class Data_API RecordSet: private Statement
	/// RecordSet provides access to data returned from a query.
	/// Data access indices (row and column) are 0-based, as usual in C++.
	///
	/// Recordset provides navigation methods to iterate through the
	/// recordset, retrieval methods to extract data, and methods
	/// to get metadata (type, etc.) about columns.
	///
	/// To work with a RecordSet, first create a Statement, execute it, and
	/// create the RecordSet from the Statement, as follows:
	///
	///     Statement select(session);
	///     select << "SELECT * FROM Person";
	///     select.execute();
	///     RecordSet rs(select);
	///
	/// The shorter way to do the above is following:
	///
	///     RecordSet rs(session, "SELECT * FROM Person"[, new SimpleRowFormatter]);
	///
	/// The third (optional) argument passed to the Recordset constructor is a RowFormatter
	/// implementation. The formatter is used in conjunction with << operator for recordset
	/// data formatting.
	///
	/// The number of rows in the RecordSet can be limited by specifying
	/// a limit for the Statement.
	///
	/// The rows that row() and the row iterators return are created on first
	/// access and cached. After the statement has been executed again, call
	/// reset() with it before reading rows. Column references that column()
	/// returns are no longer valid after Statement::executeDirect().
{
public:
	using RowMap = std::map<std::size_t, std::shared_ptr<Row>>;
	using ConstIterator = const RowIterator;
	using Iterator = RowIterator;

	using Statement::isNull;
	using Statement::subTotalRowCount;

	static constexpr std::size_t UNKNOWN_TOTAL_ROW_COUNT = std::numeric_limits<std::size_t>::max();

	explicit RecordSet(const Statement& rStatement,
		RowFormatter::Ptr pRowFormatter = nullptr);
		/// Creates the RecordSet.

	RecordSet(Session& rSession,
		const std::string& query,
		RowFormatter::Ptr pRowFormatter = nullptr);
		/// Creates the RecordSet.

	RecordSet(Session& rSession,
		const std::string& query,
		const RowFormatter& rowFormatter);
		/// Creates the RecordSet.

	template <class RF>
	RecordSet(Session& rSession, const std::string& query, const RF& rowFormatter):
		Statement((rSession << query, Keywords::now)),
		_pBegin(new RowIterator(this, 0 == rowsExtracted())),
		_pEnd(new RowIterator(this, true))
		/// Creates the RecordSet.
	{
		setRowFormatter(Keywords::format(rowFormatter));
	}

	RecordSet(const RecordSet& other);
		/// Copy-creates the recordset.

	RecordSet(RecordSet&& other) noexcept;
		/// Move-creates the recordset. The RowFilter of other, if any, moves with it.
		/// The moved-from recordset has no implementation, as a moved-from Statement:
		/// it can be copied, assigned, swapped and destroyed, and calls that need the
		/// implementation throw NullPointerException.

	RecordSet() = delete;

	~RecordSet();
		/// Destroys the RecordSet.

	void setRowFormatter(RowFormatter::Ptr pRowFormatter);
		/// Assigns the row formatter to the statement and all recordset rows.
		/// Copies of the recordset keep theirs.

	RecordSet& operator = (const Statement& stmt);
		/// Assignment operator.

	RecordSet& operator = (const RecordSet& other);
		/// Assignment operator.

	RecordSet& operator = (RecordSet&& other) noexcept;
		/// Move assignment. The RowFilter of other, if any, replaces the one of
		/// this recordset; a self-move leaves the recordset unchanged.
		/// The moved-from recordset has no implementation (see the move constructor).

	void swap(RecordSet& other) noexcept;
		/// Swaps the RecordSet with another one, including the rows, the
		/// current row and the RowFilter, if any.
		/// Iterators obtained before the swap stay with the RecordSet object
		/// they came from; get new ones from begin() and end() afterwards.

	[[nodiscard]] std::size_t rowCount() const;
		/// Returns the number of rows in the RecordSet.
		/// Each execution with bulk extraction replaces the rows; subTotalRowCount()
		/// also counts those of the earlier ones.
		/// The number of rows reported is dependent on filtering.
		/// Due to the need for filter conditions checking,
		/// this function may suffer significant performance penalty
		/// for large recordsets, so it should be used judiciously.
		/// Use getTotalRowCount() to obtain the total number of rows.

	[[nodiscard]] std::size_t affectedRowCount() const;
		/// Returns the number of rows affected by the statement execution.

	[[nodiscard]] std::size_t extractedRowCount() const;
		/// Returns the number of rows extracted during the last statement
		/// execution.
		/// The number of rows reported is independent of filtering.

	[[nodiscard]] std::size_t getTotalRowCount() const;
		/// Returns the total number of rows in the RecordSet.
		/// The number of rows reported is independent of filtering.
		/// If the total row count has not been set externally
		/// (either explicitly or implicitly through SQL), the value
		/// returned shall only be accurate if the statement limit
		/// is less or equal to the total row count.

	void setTotalRowCount(std::size_t totalRowCount);
		/// Explicitly sets the total row count.

	void setTotalRowCount(const std::string& sql);
		/// Implicitly sets the total row count.
		/// The supplied sql must return exactly one column
		/// and one row. The returned value must be an unsigned
		/// integer. The value is set as the total number of rows.

	[[nodiscard]] std::size_t columnCount() const;
		/// Returns the number of columns in the recordset.

	template <class C>
	[[nodiscard]] const Column<C>& column(const std::string& name) const;
		/// Returns the reference to the first Column with the specified name.

	template <class C>
	[[nodiscard]] const Column<C>& column(std::size_t pos) const;

	[[nodiscard]] Row& row(std::size_t pos);
		/// Returns reference to row at position pos.
		/// Rows are lazy-created and cached.
		/// As for value(), pos is the position in the unfiltered result.
		/// Throws RangeException if there is no such row, and
		/// InvalidAccessException if the filter does not allow it.

	template <class T>
	[[nodiscard]] const T& value(std::size_t col, std::size_t row, bool useFilter = true) const;
		/// Returns the reference to data value at [col, row] location.

	template <class T>
	[[nodiscard]] const T& value(const std::string& name, std::size_t row, bool useFilter = true) const;
		/// Returns the reference to data value at named column, row location.

	[[nodiscard]] Poco::Dynamic::Var value(std::size_t col, std::size_t row, bool checkFiltering = true) const;
		/// Returns the data value at column, row location.

	[[nodiscard]] Poco::Dynamic::Var value(const std::string& name, std::size_t row, bool checkFiltering = true) const;
		/// Returns the data value at named column, row location.

	template <typename T>
	[[nodiscard]] Poco::Dynamic::Var nvl(const std::string& name, const T& deflt = T()) const
		/// Returns the value in the named column of the current row
		/// if the value is not NULL, or deflt otherwise.
	{
		if (isNull(name))
			return Poco::Dynamic::Var(deflt);
		else
			return value(name, currentRow());
	}

	template <typename T>
	Poco::Dynamic::Var nvl(std::size_t index, const T& deflt = T()) const
		/// Returns the value in the given column of the current row
		/// if the value is not NULL, or deflt otherwise.
	{
		const std::size_t row = currentRow();
		if (isNull(index, row))
			return Poco::Dynamic::Var(deflt);
		else
			return value(index, row);
	}

	[[nodiscard]] ConstIterator begin() const;
		/// Returns an iterator to the first row that the filter allows,
		/// or end() if there is none.
		/// With a filter, each call checks the rows before that row again.
		/// It is also end() if the statement had no rows when this
		/// recordset was created or reset; see reset().

	[[nodiscard]] ConstIterator end() const;
		/// Returns the iterator behind the last row.

	[[nodiscard]] Iterator begin();
		/// Returns an iterator to the first row that the filter allows,
		/// or end() if there is none.

	[[nodiscard]] Iterator end();
		/// Returns the iterator behind the last row.

	bool moveFirst();
		/// Moves the row cursor to the first row.
		///
		/// Returns true if there is at least one row in the RecordSet,
		/// false otherwise.

	bool moveNext();
		/// Moves the row cursor to the next row.
		///
		/// Returns true if the row is available, or false
		/// if the end of the record set has been reached and
		/// no more rows are available.

	bool movePrevious();
		/// Moves the row cursor to the previous row.
		///
		/// Returns true if the row is available, or false
		/// if there are no more rows available.

	bool moveLast();
		/// Moves the row cursor to the last row.
		///
		/// Returns true if there is at least one row in the RecordSet,
		/// false otherwise.

	using Statement::reset;
		/// Don't hide base class method.

	void reset(const Statement& stmt);
		/// Resets the RecordSet and assigns a new statement.
		/// Should be called after the given statement has been executed again,
		/// also when it was assigned a new SQL statement in between.
		///
		/// Does not remove the associated RowFilter or RowFormatter.
		/// Throws NullPointerException if stmt was moved from; the RecordSet is then left unchanged.

	[[nodiscard]] Poco::Dynamic::Var value(const std::string& name);
		/// Returns the value in the named column of the current row.

	[[nodiscard]] Poco::Dynamic::Var value(std::size_t index);
		/// Returns the value in the given column of the current row.

	[[nodiscard]] Poco::Dynamic::Var operator [] (const std::string& name);
		/// Returns the value in the named column of the current row.

	[[nodiscard]] Poco::Dynamic::Var operator [] (std::size_t index);
		/// Returns the value in the named column of the current row.

	[[nodiscard]] MetaColumn::ColumnDataType columnType(std::size_t pos) const;
		/// Returns the type for the column at specified position.

	[[nodiscard]] MetaColumn::ColumnDataType columnType(const std::string& name) const;
		/// Returns the type for the column with specified name.

	[[nodiscard]] const std::string& columnName(std::size_t pos) const;
		/// Returns column name for the column at specified position.

	[[nodiscard]] std::size_t columnLength(std::size_t pos) const;
		/// Returns column maximum length for the column at specified position.

	[[nodiscard]] std::size_t columnLength(const std::string& name) const;
		/// Returns column maximum length for the column with specified name.

	[[nodiscard]] std::size_t columnPrecision(std::size_t pos) const;
		/// Returns column precision for the column at specified position.
		/// Valid for floating point fields only (zero for other data types).

	[[nodiscard]] std::size_t columnPrecision(const std::string& name) const;
		/// Returns column precision for the column with specified name.
		/// Valid for floating point fields only (zero for other data types).

	[[nodiscard]] bool isNull(const std::string& name) const;
		/// Returns true if column value of the current row is null.

	std::ostream& copyNames(std::ostream& os) const;
		/// Copies the column names to the target output stream.
		/// Copied string is formatted by the current RowFormatter.

	void formatNames() const;
		/// Formats names using the current RowFormatter.

	std::ostream& copyValues(std::ostream& os,
		std::size_t offset = 0,
		std::size_t length = RowIterator::POSITION_END) const;
		/// Copies the data values to the supplied output stream.
		/// The data set to be copied is starting at the specified offset
		/// from the recordset beginning. The number of rows to be copied
		/// is specified by length argument.
		/// Both count only the rows that the filter allows.
		/// An invalid combination of offset/length arguments shall
		/// cause RangeException to be thrown.
		/// Copied string is formatted by the current RowFormatter.

	void formatValues(std::size_t offset, std::size_t length) const;
		/// Formats values using the current RowFormatter.
		/// The data set to be formatted is starting at the specified offset
		/// from the recordset beginning. The number of rows to be copied
		/// is specified by length argument.
		/// Both count only the rows that the filter allows.
		/// An invalid combination of offset/length arguments shall
		/// cause RangeException to be thrown.

	std::ostream& copy(std::ostream& os,
		std::size_t offset = 0,
		std::size_t length = RowIterator::POSITION_END) const;
		/// Copies the column names and values to the target output stream.
		/// Copied strings are formatted by the current RowFormatter.
		/// If the result has columns but no rows, or the filter allows none
		/// of its rows, a table with the column names and without rows is written.
		/// Throws InvalidAccessException for a statement without a result.

	[[nodiscard]] bool isFiltered() const;
		/// Returns true if recordset is filtered.

private:
	template <class C, class E>
	[[nodiscard]] std::size_t columnPosition(const std::string& name) const
		/// Returns the position of the column with specified name.
	{
		using T = typename C::value_type;
		using ExtractionVecPtr = const E*;

		bool typeFound = false;

		const AbstractExtractionVec& rExtractions = extractions();
		for (const auto& pAbstractExtraction: rExtractions)
		{
			auto pExtraction = dynamic_cast<ExtractionVecPtr>(pAbstractExtraction.get());

			if (pExtraction != nullptr)
			{
				typeFound = true;
				const Column<C>& col = pExtraction->column();
				if (0 == Poco::icompare(name, col.name()))
					return col.position();
			}
		}

		if (typeFound)
			throw NotFoundException(Poco::format("Column name: %s", name));
		else
			throw NotFoundException(Poco::format("Column type: %s, name: %s", std::string(typeid(T).name()), name));
	}

	template <class C, class E>
	[[nodiscard]] const Column<C>& columnImpl(const std::string& name) const
		/// Returns the reference to the first Column with the specified name.
	{
		return columnImpl<C,E>(columnPosition<C,E>(name));
	}

	template <class C, class E>
	[[nodiscard]] const Column<C>& columnImpl(std::size_t pos) const
		/// Returns the reference to column at specified position.
	{
		const AbstractExtractionVec& rExtractions = extractions();

		std::size_t s = rExtractions.size();
		if (0 == s || pos >= s)
			throw RangeException(Poco::format("Invalid column index: %z", pos));

		auto pExtraction = rExtractions[pos].cast<E>();
		if (pExtraction == nullptr)
		{
			throw Poco::BadCastException(Poco::format("Type dynamic cast failed!\n"
				"Column: %z\nConversion:\n[%s]=>[%s]\n@%s",
				pos, Poco::demangle<typename E::ValType>(),
				rExtractions[pos]->getHeldType(),
				poco_src_loc));
		}
		return pExtraction->column();
	}

	[[nodiscard]] bool isAllowed(std::size_t row) const;
		/// Returns true if the specified row is allowed by the
		/// currently active filter.

	[[nodiscard]] std::size_t findAllowed(std::size_t row) const;
		/// Returns the first row allowed by the currently active filter,
		/// starting with the given one, or RowIterator::POSITION_END
		/// if there is none.

	[[nodiscard]] Poco::UInt64 filterRevision() const;
		/// Returns the revision of the filter, or 0 if there is none.

	[[nodiscard]] std::size_t currentRow() const;
		/// Returns the position of the current row. If the filter, which copies
		/// of a recordset share, has changed since it was set, that is the first
		/// row that the filter allows.

	void setCurrentRow(std::size_t row);
		/// Makes row, which the filter allows as it is, the current row.

	[[nodiscard]] bool hasNoRows() const;
		/// Returns true if the statement has a result with columns, but it has
		/// no rows or the currently active filter allows none of them.

	[[nodiscard]] RowFormatter::Ptr formatter() const;
		/// Returns the row formatter of the statement.

	[[nodiscard]] RowFormatter::NameVecPtr columnNames() const;
		/// Returns the names of all columns.

	void filter(const Poco::AutoPtr<RowFilter>& pFilter);
		/// Sets the filter for the RecordSet.
		/// The filter it replaces is no longer associated with the RecordSet.

	void assignStatement(const Statement& stmt, bool empty);
		/// Replaces the statement, rebuilds the iterators and clears the row map; the filter is kept.
		/// empty tells whether the statement extracted no rows.

	std::size_t  _currentRow = 0;
	Poco::UInt64 _filterRevision = 0;
		// That of the filter when _currentRow was set.
	RowIterator* _pBegin;
	RowIterator* _pEnd;
	mutable RowMap _rowMap;
		// A cache, which the iterators of a const recordset fill, too.
	Poco::AutoPtr<RowFilter> _pFilter;
	std::size_t  _totalRowCount = UNKNOWN_TOTAL_ROW_COUNT;

	friend class RowIterator;
	friend class RowFilter;
};


///
/// inlines
///


inline Data_API std::ostream& operator << (std::ostream &os, const RecordSet& rs)
{
	return rs.copy(os);
}


inline std::size_t RecordSet::getTotalRowCount() const
{
	if (UNKNOWN_TOTAL_ROW_COUNT == _totalRowCount)
		return subTotalRowCount();
	else
		return _totalRowCount;
}


inline void RecordSet::setTotalRowCount(std::size_t totalRowCount)
{
	_totalRowCount = totalRowCount;
}


inline std::size_t RecordSet::extractedRowCount() const
{
	return rowsExtracted();
}


inline std::size_t RecordSet::columnCount() const
{
	return static_cast<std::size_t>(extractions().size());
}


inline RecordSet& RecordSet::operator = (const Statement& stmt)
{
	reset(stmt);
	return *this;
}


inline RecordSet& RecordSet::operator = (const RecordSet& other)
{
	assignStatement(other, other.impl() == nullptr || 0 == other.rowsExtracted());
	return *this;
}


inline Poco::Dynamic::Var RecordSet::value(const std::string& name)
{
	return value(name, currentRow());
}


inline Poco::Dynamic::Var RecordSet::value(std::size_t index)
{
	return value(index, currentRow());
}


inline Poco::Dynamic::Var RecordSet::operator [] (const std::string& name)
{
	return value(name, currentRow());
}


inline Poco::Dynamic::Var RecordSet::operator [] (std::size_t index)
{
	return value(index, currentRow());
}


inline MetaColumn::ColumnDataType RecordSet::columnType(std::size_t pos)const
{
	return metaColumn(static_cast<UInt32>(pos)).type();
}


inline MetaColumn::ColumnDataType RecordSet::columnType(const std::string& name)const
{
	return metaColumn(name).type();
}


inline const std::string& RecordSet::columnName(std::size_t pos) const
{
	return metaColumn(static_cast<UInt32>(pos)).name();
}


inline std::size_t RecordSet::columnLength(std::size_t pos) const
{
	return metaColumn(static_cast<UInt32>(pos)).length();
}


inline std::size_t RecordSet::columnLength(const std::string& name)const
{
	return metaColumn(name).length();
}


inline std::size_t RecordSet::columnPrecision(std::size_t pos) const
{
	return metaColumn(static_cast<UInt32>(pos)).precision();
}


inline std::size_t RecordSet::columnPrecision(const std::string& name)const
{
	return metaColumn(name).precision();
}


inline bool RecordSet::isNull(const std::string& name) const
{
	return isNull(metaColumn(name).position(), currentRow());
}


inline RecordSet::ConstIterator RecordSet::end() const
{
	poco_check_ptr (_pEnd);
	return *_pEnd;
}


inline RecordSet::Iterator RecordSet::end()
{
	poco_check_ptr (_pEnd);
	return *_pEnd;
}


inline void swap(RecordSet& rs1, RecordSet& rs2) noexcept
	/// Swaps rs1 with rs2.
{
	rs1.swap(rs2);
}


} // namespace Poco::Data


#endif // Data_RecordSet_INCLUDED
