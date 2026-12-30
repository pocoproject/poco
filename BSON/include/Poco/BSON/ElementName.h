//
// ElementName.h
//
// Library: BSON
// Package: BSON
// Module:  ElementName
//
// Definition of the ElementName class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_ElementName_INCLUDED
#define BSON_ElementName_INCLUDED


#include "Poco/BSON/BSON.h"
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>


namespace Poco::BSON {


class ElementName;


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public
	// interface.


struct Unchecked
	/// Selects the constructor of ElementName that does not check the name.
{
};


[[nodiscard]] constexpr ElementName uncheckedName(std::string_view name) noexcept;
	/// Returns name as an ElementName without a check, for names that contain no null
	/// character by construction: array index digits and the names of parsed elements.

[[noreturn]] PocoBSON_API void throwNullCharacterInName();
	/// Throws the Poco::InvalidArgumentException of a name that contains a null character.

[[noreturn]] PocoBSON_API void throwNullNamePointer();
	/// Throws the Poco::InvalidArgumentException of a name that is a null pointer.


} // namespace Impl


class ElementName
	/// The name of a BSON element, checked for null characters where it is made.
	/// Converts implicitly from the types of names, so that every name argument of the
	/// writers takes them.
	///
	/// A constant char array, such as a string literal, is checked at compile time: it must
	/// end with its only null character, or the call does not compile. A string, a string view
	/// or a char pointer is checked at run time. A char array that is not a constant expression,
	/// such as a literal forwarded through a template, does not compile as a name; it is passed
	/// as std::string_view, as is a type that only converts to std::string_view.
	///
	/// The name refers to the characters it was made from; it does not copy them.
{
public:
	ElementName() = delete;

	template <std::size_t N>
	consteval ElementName(const char (&name)[N]);
		/// The name name[0, N - 1). Does not compile unless name[N - 1] is the only null character.

	ElementName(std::string_view name);
	ElementName(const std::string& name);
		/// Throws Poco::InvalidArgumentException if name contains a null character.

	template <typename P>
		requires std::same_as<P, const char*> || std::same_as<P, char*>
	ElementName(const P& name);
		/// The null-terminated string at name. Throws Poco::InvalidArgumentException for a
		/// null pointer. A template, so that string literals take the consteval constructor.

	ElementName(const ElementName&) = default;
	ElementName(ElementName&&) noexcept = default;
	ElementName& operator = (const ElementName&) = default;
	ElementName& operator = (ElementName&&) noexcept = default;

	~ElementName() = default;

	[[nodiscard]] std::string_view view() const noexcept;
		/// Returns the characters of the name, without a terminator.

private:
	constexpr ElementName(std::string_view name, Impl::Unchecked) noexcept;

	std::string_view _name;

	friend constexpr ElementName Impl::uncheckedName(std::string_view name) noexcept;
};


//
// inlines
//
template <std::size_t N>
consteval ElementName::ElementName(const char (&name)[N]):
	_name(name, N - 1)
{
	// A call of a function that is not constexpr ends the constant evaluation: the name does not compile.
	if (name[N - 1] != '\0' || _name.find('\0') != std::string_view::npos)
		Impl::throwNullCharacterInName();
}


inline ElementName::ElementName(std::string_view name):
	_name(name)
{
	if (_name.find('\0') != std::string_view::npos)
		Impl::throwNullCharacterInName();
}


inline ElementName::ElementName(const std::string& name):
	ElementName(std::string_view(name))
{
}


template <typename P>
	requires std::same_as<P, const char*> || std::same_as<P, char*>
inline ElementName::ElementName(const P& name)
{
	if (name == nullptr)
		Impl::throwNullNamePointer();
	// Ends at the first null character, so the name contains none.
	_name = name;
}


constexpr ElementName::ElementName(std::string_view name, Impl::Unchecked) noexcept:
	_name(name)
{
}


inline std::string_view ElementName::view() const noexcept
{
	return _name;
}


constexpr ElementName Impl::uncheckedName(std::string_view name) noexcept
{
	return ElementName(name, Unchecked{});
}


} // namespace Poco::BSON


#endif // BSON_ElementName_INCLUDED
