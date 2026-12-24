//
// Any.h
//
// Library: Foundation
// Package: Core
// Module:	Any
//
// Copyright Kevlin Henney, 2000, 2001, 2002. All rights reserved.
// Extracted from Boost 1.33.1 lib and adapted for poco: Peter Schojer/AppliedInformatics 2006-02-02
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Any_INCLUDED
#define Foundation_Any_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Bugcheck.h"
#include "Poco/Placeholder.h"
#include "Poco/ValueTypeId.h"
#include "Poco/AnyTypeIds.h"
#include <concepts>
#include <cstddef>
#include <typeinfo>
#include <string>
#include <type_traits>
#include <utility>


namespace Poco {

class Any;

namespace Dynamic {

class Var;
class VarHolder;
template <class T> class VarHolderImpl;

}


namespace Impl {


template <typename C>
concept IsCharacter = std::same_as<C, char> || std::same_as<C, wchar_t> ||
#ifdef __cpp_char8_t
	std::same_as<C, char8_t> ||
#endif
	std::same_as<C, char16_t> || std::same_as<C, char32_t>;
	/// A character type of std::basic_string.


template <typename T>
concept IsCharacterArray = std::is_bounded_array_v<std::remove_cvref_t<T>> &&
	IsCharacter<std::remove_const_t<std::remove_extent_t<std::remove_cvref_t<T>>>>;
	/// An array of characters, const or not.


template <typename T>
concept IsAnyValue = !std::same_as<std::decay_t<T>, Any> && !std::is_function_v<std::remove_reference_t<T>> &&
	(!std::is_array_v<std::remove_reference_t<T>> || IsCharacterArray<T>);
	/// The type of a value that Any stores: not an Any, a function or an array other than a character array.
	/// A character array is stored as the std::basic_string of its characters up to the first NUL, or of all
	/// of them if it has none; a character pointer stays a pointer.


template <typename C, std::size_t N>
[[nodiscard]] std::basic_string<C> stringOfArray(const C (&characters)[N])
	/// Returns the characters up to the first NUL, or all N if there is none.
{
	const C* pEnd = std::char_traits<C>::find(characters, N, C());
	return std::basic_string<C>(characters, (pEnd != nullptr) ? pEnd : characters + N);
}


[[noreturn]] void Foundation_API throwAnyCastError(const char* function, const std::type_info* pHeld, const std::type_info& requested);
	/// Throws the BadCastException of the cast function for an Any that holds a value of
	/// type *pHeld, or is empty if pHeld is null, instead of the requested type.


template <typename T>
concept IsForwardedIntoAny = IsAnyValue<T> &&
	(!std::is_lvalue_reference_v<T> || std::is_array_v<std::remove_reference_t<T>>);
	/// The type that Any(T&&) and operator = (T&&) deduce for an rvalue or a string literal;
	/// other lvalues are copied through a const reference.


template <typename T>
concept IsPointerValue = std::is_pointer_v<T> || std::is_member_pointer_v<T> || std::is_null_pointer_v<T>;
	/// A pointer, a pointer to a member or std::nullptr_t, which AnyHoldsNullPtr() compares with nullptr.


} // namespace Impl


class Any
	/// Any class represents a general type and is capable of storing any type, supporting type-safe extraction
	/// of the internally stored data.
	///
	/// Code taken from the Boost 1.33.1 library. Original copyright by Kevlin Henney. Modified for Poco
	/// by Applied Informatics.
	///
	/// Modified for small object optimization support (optionally supported through conditional compilation)
	/// by Alex Fabijanic.
{
public:

	Any() = default;
		/// Creates an empty any type.

	template <Impl::IsForwardedIntoAny ValueType>
	Any(ValueType&& value)
		/// Creates an any which stores the init parameter, an rvalue or a string literal, inside.
		/// An rvalue is moved into the Any.
		/// The conversion is implicit.
		///
		/// Example:
		///   Any a(13);
		///   Any a(string("12345"));
	{
		construct(std::forward<ValueType>(value));
	}

	template <Impl::IsAnyValue ValueType>
	Any(const ValueType& value)
		/// Creates an any which stores a copy of the lvalue value.
		/// Unlike a forwarding reference, the parameter also binds to a bit-field.
		/// The conversion is implicit.
	{
		construct(value);
	}

	Any(const Any& other)
		/// Copy constructor, works with both empty and initialized Any values.
	{
		if ((this != &other) && !other.empty())
			construct(other);
	}

	Any(Any&& other) noexcept
		/// Move constructor, works with both empty and initialized Any values.
		/// Leaves other empty.
	{
		_valueHolder.take(other._valueHolder);
	}

	~Any() = default;
		/// Destroys the held value.

	Any& swap(Any& other) noexcept
		/// Swaps the content of the two Anys.
		/// Neither Any may contain the other, as a value that holds an Any does.
	{
		_valueHolder.swap(other._valueHolder);
		return *this;
	}

	template <Impl::IsForwardedIntoAny ValueType>
	Any& operator = (ValueType&& rhs)
		/// Assignment operator for all types != Any, for an rvalue or a string literal.
		/// An rvalue is moved into the Any.
		///
		/// Example:
		///   Any a = 13;
		///   Any a = string("12345");
	{
		return assignValue(std::forward<ValueType>(rhs));
	}

	template <Impl::IsAnyValue ValueType>
	Any& operator = (const ValueType& rhs)
		/// Assignment operator for all types != Any, which assigns a copy of the lvalue rhs.
		/// Unlike a forwarding reference, the parameter also binds to a bit-field.
	{
		return assignValue(rhs);
	}

	Any& operator = (const Any& rhs)
		/// Assignment operator for Any.
	{
		if (this != &rhs)
		{
			// An empty rhs is left to assignCopy(), so that this function stays small enough to be inlined.
			if (!rhs.empty() && _valueHolder.canTakeCloneOf(rhs._valueHolder))
			{
				// rhs cannot live inside a leaf, and its clone cannot throw
				construct(rhs);
			}
			else assignCopy(rhs);
		}
		return *this;
	}

	Any& operator = (Any&& rhs) noexcept
		/// Move operator for Any. Unless rhs is this Any, it is left empty.
	{
		if (this != &rhs)
		{
			if (_valueHolder.holdsLeaf())
			{
				// rhs cannot live inside a leaf
				_valueHolder.moveFrom(rhs._valueHolder);
			}
			else
			{
				Any tmp(std::move(rhs));
				_valueHolder.moveFrom(tmp._valueHolder);
			}
		}
		return *this;
	}

	[[nodiscard]] bool empty() const
		/// Returns true if the Any is empty.
	{
		return _valueHolder.isEmpty();
	}

	[[nodiscard]] const std::type_info& type() const
		/// Returns the type information of the stored content.
		/// If the Any is empty typeid(void) is returned.
		/// It is recommended to always query an Any for its type info before
		/// trying to extract data via an AnyCast/RefAnyCast.
	{
		return empty() ? typeid(void) : content()->type();
	}

	[[nodiscard]] bool local() const
		/// Returns true if the content is stored locally. Always false with POCO_NO_SOO.
	{
		return _valueHolder.isLocal();
	}

private:
	class ValueHolder
	{
	public:
		template <typename T, typename V>
		[[nodiscard]] static constexpr unsigned char holderTypeId() noexcept
			/// Returns the type id of the holder T for a value of type V (see
			/// Placeholder::holderTypeId()): the id of V in Impl::AnyTypeIds if T is
			/// Holder<V>, otherwise Impl::TYPE_ID_OTHER.
		{
			if constexpr (std::is_same_v<T, Holder<V>>)
				return Impl::AnyTypeIds::List::idOf<V>();
			else
				return Impl::TYPE_ID_OTHER;
		}

		virtual ~ValueHolder() = default;

		[[nodiscard]] virtual const std::type_info & type() const = 0;
		virtual void clone(Placeholder<ValueHolder>*) const = 0;
		// GCC 12 rejects a dependent noexcept on an override unless the base states noexcept(false).
		virtual void moveTo(Placeholder<ValueHolder>* pPlaceholder) noexcept(false) = 0;

		[[nodiscard]] virtual bool assignFrom(const ValueHolder& /*source*/)
			/// Replaces the held value with a copy of the value of source and
			/// returns true, if this can be done in place without losing the
			/// strong exception guarantee. Returns false without a change otherwise.
			/// Requires that source holds the same value type.
		{
			return false;
		}
	};

	template<typename ValueType>
	class Holder : public ValueHolder
	{
	public:
		using DestroysOnlyValue = Holder;
		using ConstructsOnlyValue = Holder; /// The constructors do nothing but copy or move the value.

		explicit Holder(const ValueType & value) : _held(value)
		{
		}

		explicit Holder(ValueType&& value): _held(std::move(value))
		{
		}

		Holder & operator = (const Holder &) = delete;

		[[nodiscard]] const std::type_info& type() const override
		{
			return typeid(ValueType);
		}

		void clone(Placeholder<ValueHolder>* pPlaceholder) const override
		{
			pPlaceholder->assign<Holder<ValueType>, ValueType>(_held);
		}

		void moveTo(Placeholder<ValueHolder>* pPlaceholder) noexcept(std::is_nothrow_move_constructible_v<ValueType> || std::is_nothrow_copy_constructible_v<ValueType>) override
		{
			// A throwing move is used only if the copy can throw as well;
			// such a holder is stored on the heap, where moveTo() is not called.
			if constexpr (std::is_nothrow_move_constructible_v<ValueType> ||
				(std::is_move_constructible_v<ValueType> && !std::is_nothrow_copy_constructible_v<ValueType>))
				pPlaceholder->create<Holder<ValueType>, ValueType>(std::move(_held));
			else
				clone(pPlaceholder);
		}

		[[nodiscard]] bool assignFrom(const ValueHolder& source) override
		{
			// A member function of basic_string that throws has no effect on the string.
			if constexpr (Impl::IS_STRING<ValueType>)
			{
				poco_assert_dbg (source.type() == type());
				_held = static_cast<const Holder&>(source)._held;
				return true;
			}
			else
			{
				return false;
			}
		}

		ValueType _held;
	};

	[[nodiscard]] ValueHolder* content() const
	{
		return _valueHolder.content();
	}

	template <typename ValueType>
	[[nodiscard]] Holder<ValueType>* holderOf() const
		/// Returns the content if it holds a ValueType, otherwise nullptr.
		/// A holder with a type id is recognized by the id in the
		/// placeholder, any other holder by its type().
	{
		constexpr unsigned char expected = Placeholder<ValueHolder>::holderTypeId<Holder<ValueType>, ValueType>();
		if constexpr (expected != Impl::TYPE_ID_OTHER)
			return (_valueHolder.typeId() == expected) ? static_cast<Holder<ValueType>*>(content()) : nullptr;
		else
			return (type() == typeid(ValueType)) ? static_cast<Holder<ValueType>*>(content()) : nullptr;
	}

	void assignCopy(const Any& rhs)
		/// Assigns a copy of rhs in place if both hold the same type with a type id
		/// and its holder supports it (see ValueHolder::assignFrom()), otherwise through
		/// a temporary, so that a failed copy leaves this Any unchanged.
	{
		if (!_valueHolder.holdsSameTypeAs(rhs._valueHolder) || !_valueHolder.nonEmptyContent().assignFrom(rhs._valueHolder.nonEmptyContent()))
		{
			Any tmp(rhs);
			_valueHolder.moveFrom(tmp._valueHolder);
		}
	}

	template <Impl::IsCharacterArray ValueType>
	Any& assignValue(ValueType&& rhs)
		/// Assigns the string of the character array rhs.
	{
		return assignValue(Impl::stringOfArray(rhs));
	}

	template <typename ValueType>
	Any& assignValue(ValueType&& rhs)
		/// Assigns rhs, which is not an Any; if it throws, this Any is unchanged.
	{
		using HeldType = std::decay_t<ValueType>;
		// Nothing can throw after the old content is destroyed: the value is already taken out,
		// and a locally stored holder is built from it without an exception.
		if constexpr (std::is_nothrow_constructible_v<HeldType, ValueType&&> && std::is_nothrow_move_constructible_v<HeldType> &&
			Placeholder<ValueHolder>::storesLocally<Holder<HeldType>, HeldType>())
		{
			// rhs may refer to the current content
			HeldType value(std::forward<ValueType>(rhs));
			construct(std::move(value));
		}
		else
		{
			Any tmp(std::forward<ValueType>(rhs));
			_valueHolder.moveFrom(tmp._valueHolder);
		}
		return *this;
	}

	template <Impl::IsCharacterArray ValueType>
	void construct(ValueType&& value)
		/// Stores the string of the character array value.
	{
		construct(Impl::stringOfArray(value));
	}

	template <typename ValueType>
	void construct(ValueType&& value)
	{
		using HeldType = std::decay_t<ValueType>;
		if constexpr (std::is_volatile_v<std::remove_reference_t<ValueType>>)
			_valueHolder.emplace<Holder<HeldType>, HeldType>(static_cast<HeldType>(value));
		else if constexpr (std::is_move_constructible_v<HeldType>)
			_valueHolder.emplace<Holder<HeldType>, HeldType>(std::forward<ValueType>(value));
		else
			_valueHolder.emplace<Holder<HeldType>, HeldType>(std::as_const(value));
	}

	void construct(const Any& other)
		/// Replaces the content with a copy of the content of other, which must not be empty.
	{
		poco_assert_dbg (!other.empty());
		other.content()->clone(&_valueHolder);
	}

	Placeholder<ValueHolder> _valueHolder;

	template <typename ValueType>
	friend ValueType* AnyCast(Any*);

	template <typename ValueType>
	friend const ValueType* AnyCast(const Any*);

	template <typename ValueType>
	friend const ValueType& RefAnyCast(const Any&);

	template <typename ValueType>
	friend ValueType& RefAnyCast(Any&);

	template <typename ValueType>
	friend ValueType AnyCast(Any&);
};


static_assert(std::is_nothrow_move_constructible_v<Any>, "the move constructor of Any must not throw");
static_assert(std::is_nothrow_move_assignable_v<Any>, "the move assignment of Any must not throw");


template <typename ValueType>
[[nodiscard]] ValueType* AnyCast(Any* operand)
	/// AnyCast operator used to extract the ValueType from an Any*. Will return a pointer
	/// to the stored value.
	///
	/// Example Usage:
	///	 MyType* pTmp = AnyCast<MyType>(pAny).
	/// Returns nullptr if the types don't match.
{
	Any::Holder<ValueType>* pHolder = (operand != nullptr) ? operand->holderOf<ValueType>() : nullptr;
	return (pHolder != nullptr) ? &pHolder->_held : nullptr;
}


template <typename ValueType>
[[nodiscard]] const ValueType* AnyCast(const Any* operand)
	/// AnyCast operator used to extract a const ValueType pointer from an const Any*. Will return a const pointer
	/// to the stored value.
	///
	/// Example Usage:
	///	 const MyType* pTmp = AnyCast<MyType>(pAny).
	/// Returns nullptr if the types don't match.
{
	const Any::Holder<ValueType>* pHolder = (operand != nullptr) ? operand->holderOf<ValueType>() : nullptr;
	return (pHolder != nullptr) ? &pHolder->_held : nullptr;
}


template <typename ValueType>
[[nodiscard]] ValueType AnyCast(Any& operand)
	/// AnyCast operator used to extract a copy of the ValueType from an Any&.
	///
	/// Example Usage:
	///	 MyType tmp = AnyCast<MyType>(anAny).
	/// Will throw a BadCastException if the cast fails.
	/// Do not use an AnyCast in combination with references, i.e. MyType& tmp = ... or const MyType& tmp = ...
	/// Some compilers will accept this code although a copy is returned. Use the RefAnyCast in
	/// these cases.
{
	using NonRef = std::remove_cvref_t<ValueType>;

	NonRef* result = AnyCast<NonRef>(&operand);
	if (result == nullptr)
		Impl::throwAnyCastError(__func__, operand.empty() ? nullptr : &operand.type(), typeid(ValueType));
	return *result;
}


template <typename ValueType>
[[nodiscard]] ValueType AnyCast(const Any& operand)
	/// AnyCast operator used to extract a copy of the ValueType from an const Any&.
	///
	/// Example Usage:
	///	 MyType tmp = AnyCast<MyType>(anAny).
	/// Will throw a BadCastException if the cast fails.
	/// Do not use an AnyCast in combination with references, i.e. MyType& tmp = ... or const MyType& = ...
	/// Some compilers will accept this code although a copy is returned. Use the RefAnyCast in
	/// these cases.
{
	using NonRef = std::remove_cvref_t<ValueType>;

	return AnyCast<NonRef&>(const_cast<Any&>(operand));
}


template <typename ValueType>
[[nodiscard]] const ValueType& RefAnyCast(const Any & operand)
	/// AnyCast operator used to return a const reference to the internal data.
	///
	/// Example Usage:
	///	 const MyType& tmp = RefAnyCast<MyType>(anAny);
{
	ValueType* result = AnyCast<ValueType>(const_cast<Any*>(&operand));
	if (result == nullptr)
		Impl::throwAnyCastError(__func__, operand.empty() ? nullptr : &operand.type(), typeid(ValueType));
	return *result;
}


template <typename ValueType>
[[nodiscard]] ValueType& RefAnyCast(Any& operand)
	/// AnyCast operator used to return a reference to the internal data.
	///
	/// Example Usage:
	///	 MyType& tmp = RefAnyCast<MyType>(anAny);
{
	ValueType* result = AnyCast<ValueType>(&operand);
	if (result == nullptr)
		Impl::throwAnyCastError(__func__, operand.empty() ? nullptr : &operand.type(), typeid(ValueType));
	return *result;
}


template <Impl::IsPointerValue ValueType>
[[nodiscard]] bool AnyHoldsNullPtr(const Any& any)
	/// Returns true if any holds a null pointer.
	/// Fails to compile if `ValueType` is not a pointer.
{
	return (AnyCast<ValueType>(any) == nullptr);
}


template <Impl::IsPointerValue ValueType>
[[nodiscard]] bool AnyHoldsNullPtr(const Any* pAny)
	/// Returns true if the Any pointed to holds a null pointer.
	/// Returns false if `pAny` is a null pointer.
{
	if (pAny == nullptr) return false;
	return (AnyHoldsNullPtr<ValueType>(*pAny));
}


} // namespace Poco


#include "Poco/AnyInstantiations.h"


#endif
