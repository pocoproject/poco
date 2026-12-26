//
// RowFormatter.h
//
// Library: Data
// Package: DataCore
// Module:  SimpleRowFormatter
//
// Definition of the RowFormatter class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_SimpleRowFormatter_INCLUDED
#define Data_SimpleRowFormatter_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/RowFormatter.h"


namespace Poco::Data {


class Data_API SimpleRowFormatter: public RowFormatter
	/// A simple row formatting class.
{
public:
	//using NameVec = RowFormatter::NameVec;
	//using NameVecPtr = RowFormatter::NameVecPtr;
	//using ValueVec = RowFormatter::ValueVec;

	static constexpr int DEFAULT_COLUMN_WIDTH = 16;
	static constexpr int DEFAULT_SPACING = 1;

	explicit SimpleRowFormatter(std::streamsize columnWidth = DEFAULT_COLUMN_WIDTH, std::streamsize spacing = DEFAULT_SPACING);
		/// Creates the SimpleRowFormatter and sets the column width to specified value.

	SimpleRowFormatter(const SimpleRowFormatter& other);
		/// Creates the copy of the supplied SimpleRowFormatter.

	SimpleRowFormatter& operator = (const SimpleRowFormatter& row);
		/// Assignment operator.

	~SimpleRowFormatter() override;
		/// Destroys the SimpleRowFormatter.

	void swap(SimpleRowFormatter& other) noexcept;
		/// Swaps the row formatter with another one.

	std::string& formatNames(const NameVecPtr pNames, std::string& formattedNames) override;
		/// Formats the row field names.

	std::string& formatValues(const ValueVec& vals, std::string& formattedValues) override;
		/// Formats the row values.

	[[nodiscard]] int rowCount() const override;
		/// Returns row count.

	void setColumnWidth(std::streamsize width);
		/// Sets the column width.

	[[nodiscard]] std::streamsize getColumnWidth() const;
		/// Returns the column width.

	[[nodiscard]] std::streamsize getSpacing() const;
		/// Returns the spacing.

private:
	std::streamsize _colWidth;
	std::streamsize _spacing;
	int             _rowCount = 0;
};


///
/// inlines
///
inline int SimpleRowFormatter::rowCount() const
{
	return _rowCount;
}


inline void SimpleRowFormatter::setColumnWidth(std::streamsize columnWidth)
{
	_colWidth = columnWidth;
}


inline std::streamsize SimpleRowFormatter::getColumnWidth() const
{
	return _colWidth;
}


inline std::streamsize SimpleRowFormatter::getSpacing() const
{
	return _spacing;
}


inline void swap(SimpleRowFormatter& s1, SimpleRowFormatter& s2) noexcept
	/// Swaps s1 with s2.
{
	s1.swap(s2);
}


} // namespace Poco::Data


#endif // Data_SimpleRowFormatter_INCLUDED
