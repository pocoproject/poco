//
// Fields.h
//
// Library: BSON
// Package: BSON
// Module:  Fields
//
// Definition of the Field and Fields templates, the field tables of application types.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Fields_INCLUDED
#define BSON_Fields_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ElementName.h"
#include <tuple>
#include <type_traits>


namespace Poco::BSON {


template <typename C, typename M>
struct Field
	/// A data member of an application type C and its name in BSON, as field() returns it.
{
	ElementName name;
	M C::* member;
};


template <typename T>
struct Fields
	/// The field table of an application type:
	///     static constexpr auto value = fields(field("name", &T::member), ...);
	/// T is then written as a document of its fields, in table order. An empty std::optional
	/// member is omitted. extract() reads T from a document by the same names. The primary
	/// template has no table.
{
};


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public interface.


template <typename T>
inline constexpr bool IS_FIELD = false;

template <typename C, typename M>
inline constexpr bool IS_FIELD<Field<C, M>> = true;

template <typename T>
inline constexpr bool HAS_FIELDS = requires { Fields<T>::value; };


} // namespace Impl


template <typename F>
concept IsField = Impl::IS_FIELD<std::remove_cv_t<F>>;
	/// A Field, as field() returns it.


template <typename C, typename M>
[[nodiscard]] consteval Field<C, M> field(ElementName name, M C::* member);
	/// Returns the field of the data member member, named name in BSON.

template <typename... F>
[[nodiscard]] consteval std::tuple<F...> fields(F... table);
	/// Returns the field table of Fields<T>::value; at least one Field.


//
// inlines
//
template <typename C, typename M>
consteval Field<C, M> field(ElementName name, M C::* member)
{
	return Field<C, M>{name, member};
}


template <typename... F>
consteval std::tuple<F...> fields(F... table)
{
	static_assert(sizeof...(F) > 0 && (IsField<F> && ...), "fields() requires at least one field(), and fields only");
	return std::tuple<F...>(table...);
}


} // namespace Poco::BSON


#endif // BSON_Fields_INCLUDED
