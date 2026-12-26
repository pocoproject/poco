//
// RegularExpression.h
//
// Library: BSON
// Package: BSON
// Module:  RegularExpression
//
// Definition of the RegularExpression class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_RegularExpression_INCLUDED
#define BSON_RegularExpression_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/RegularExpression.h"
#include "Poco/SharedPtr.h"
#include <string>


namespace Poco::BSON {


class PocoBSON_API RegularExpression
	/// Represents a regular expression in BSON format.
{
public:
	using Ptr = SharedPtr<RegularExpression>;

	RegularExpression();
		/// Creates an empty RegularExpression.

	RegularExpression(const std::string& pattern, const std::string& options);
		/// Creates a RegularExpression using the given pattern and options.

	RegularExpression(std::string&& pattern, std::string&& options);
		/// Creates a RegularExpression using the given pattern and options (move semantics).

	RegularExpression(const RegularExpression& copy);
		/// Creates a RegularExpression by copying another one.

	RegularExpression(RegularExpression&& other) noexcept;
		/// Creates a RegularExpression by moving another one.

	RegularExpression& operator=(const RegularExpression& copy);
		/// Assigns another RegularExpression.

	RegularExpression& operator=(RegularExpression&& other) noexcept;
		/// Move-assigns another RegularExpression.

	virtual ~RegularExpression();
		/// Destroys the RegularExpression.

	[[nodiscard]] SharedPtr<Poco::RegularExpression> createRE() const;
		/// Tries to create a Poco::RegularExpression from the MongoDB regular expression.

	[[nodiscard]] const std::string& getOptions() const noexcept;
		/// Returns the options string.

	void setOptions(const std::string& options);
		/// Sets the options string.

	void setOptions(std::string&& options) noexcept;
		/// Sets the options string (move semantics).

	[[nodiscard]] const std::string& getPattern() const noexcept;
		/// Returns the pattern.

	void setPattern(const std::string& pattern);
		/// Sets the pattern.

	void setPattern(std::string&& pattern) noexcept;
		/// Sets the pattern (move semantics).

private:
	std::string _pattern;
	std::string _options;
};


///
/// inlines
///
inline const std::string& RegularExpression::getPattern() const noexcept
{
	return _pattern;
}


inline void RegularExpression::setPattern(const std::string& pattern)
{
	_pattern = pattern;
}


inline void RegularExpression::setPattern(std::string&& pattern) noexcept
{
	_pattern = std::move(pattern);
}


inline const std::string& RegularExpression::getOptions() const noexcept
{
	return _options;
}


inline void RegularExpression::setOptions(const std::string& options)
{
	_options = options;
}


inline void RegularExpression::setOptions(std::string&& options) noexcept
{
	_options = std::move(options);
}


} // namespace Poco::BSON


//
// VarHolderImpl<RegularExpression>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::RegularExpression>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a RegularExpression
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<RegularExpression>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_RegularExpression_INCLUDED
