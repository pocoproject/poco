//
// VarIterator.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIterator
//
// Definition of the VarIterator class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarIterator_INCLUDED
#define Foundation_VarIterator_INCLUDED


#include "Poco/Dynamic/VarHolder.h"
#include <compare>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>


POCO_CHECK_MINMAX_MACROS


namespace Poco::Dynamic {


class Var;


namespace Impl {


class Foundation_API VarPosition
	/// The position of a BasicVarIterator in a Var.
{
public:
	VarPosition() = default;
		/// Creates a position that refers to no Var.

	VarPosition(const Var* pVar, bool positionEnd);
		/// Creates the position at the first element of pVar, or at
		/// its end if positionEnd is true or pVar has no elements.
		///
		/// Throws InvalidAccessException if pVar is null or empty, or if
		/// positionEnd is false and pVar is a string.

	VarPosition(const VarPosition& other) = default;
	VarPosition(VarPosition&& other) noexcept = default;
	~VarPosition() = default;
	VarPosition& operator = (const VarPosition& other) = default;
	VarPosition& operator = (VarPosition&& other) noexcept = default;

	[[nodiscard]] const Var& element() const;
		/// Returns the element at the position. A Var that is not a
		/// container has one element, the Var itself.
		///
		/// Throws InvalidAccessException at the end, RangeException if
		/// the element does not exist.

	[[nodiscard]] Var& mutableElement() const;
		/// Returns the element at the position like element(), for writing
		/// (see VarHolder::element()). The position must have been created
		/// from a non-const Var.

	void advance(std::ptrdiff_t n);
		/// Moves the position by n elements.
		///
		/// Throws RangeException if the position would be before the first
		/// element or after the end.

	[[nodiscard]] std::ptrdiff_t distance(const VarPosition& other) const;
		/// Returns the number of elements from other to this position.

	[[nodiscard]] bool operator == (const VarPosition& other) const;
		/// Returns true if both positions refer to the same element of the same Var.

	[[nodiscard]] std::strong_ordering operator <=> (const VarPosition& other) const;
		/// Compares the positions in the same Var.

private:
	static constexpr std::size_t POSITION_END = std::numeric_limits<std::size_t>::max();

	[[nodiscard]] VarHolder& holder() const;

	[[nodiscard]] const std::vector<Var>* vectorElements() const;
		/// Returns the std::vector<Var> that the Var holds, or nullptr if it holds no such vector.

	[[nodiscard]] const Var& holderElement() const;
		/// Returns the element at the position like element(), through the VarHolder.

	[[nodiscard]] Var& mutableHolderElement() const;
		/// Returns the element at the position like mutableElement(), through the VarHolder.

	void advanceInHolder(std::ptrdiff_t n);
		/// Moves the position like advance(), through the VarHolder.

	[[nodiscard]] std::size_t target(std::ptrdiff_t n, std::size_t size) const;
		/// Returns the position n elements after this one among size elements,
		/// POSITION_END at the end.
		///
		/// Throws RangeException if the position would be before the first
		/// element or after the end.

	[[noreturn]] static void throwOutOfRange(std::ptrdiff_t n);
		/// Throws the RangeException of a move by n past the end (n > 0) or before the first element.

	const Var* _pVar = nullptr;
	std::size_t _position = 0;
	ElementCursor _cursor;
};


template <typename W, typename V>
concept MutableOf = std::is_const_v<V> && std::same_as<W, std::remove_const_t<V>>;
	/// Satisfied if V is a const type and W is the same type without const.


} // namespace Impl


template <typename V>
class BasicVarIterator
	/// A random-access iterator over the elements of a Var: the elements of an array,
	/// the member values of a struct in key order (insertion order for an ordered
	/// struct). A Var that is not a container is a sequence of one element, the Var
	/// itself; a string has no elements, and its begin() throws.
	///
	/// V is Var for VarIterator and const Var for ConstVarIterator, which yields const
	/// references. A VarIterator converts to a ConstVarIterator.
	///
	/// Moving an iterator before the first element or after the end throws a
	/// RangeException. A change of the Var or of the number of elements of its
	/// container invalidates the iterators. Iterators over different Vars are not
	/// equal; comparing them with operator <=> or subtracting them is undefined.
{
public:
	static_assert(std::same_as<std::remove_const_t<V>, Var>, "BasicVarIterator iterates over a Var or a const Var");

	using iterator_concept = std::random_access_iterator_tag;
	using iterator_category = std::random_access_iterator_tag;
	using value_type = Var;
	using difference_type = std::ptrdiff_t;
	using pointer = V*;
	using reference = V&;

	BasicVarIterator() = default;
		/// Creates an iterator that refers to no Var.

	BasicVarIterator(V* pVar, bool positionEnd);
		/// Creates the iterator at the first element of pVar, or at its
		/// end if positionEnd is true.
		///
		/// Throws InvalidAccessException if pVar is null or empty, or if
		/// positionEnd is false and pVar is a string.

	template <Impl::MutableOf<V> W>
	BasicVarIterator(const BasicVarIterator<W>& other);
		/// Creates a ConstVarIterator at the position of the VarIterator other.

	BasicVarIterator(const BasicVarIterator& other) = default;
	BasicVarIterator(BasicVarIterator&& other) noexcept = default;
	~BasicVarIterator() = default;
	BasicVarIterator& operator = (const BasicVarIterator& other) = default;
	BasicVarIterator& operator = (BasicVarIterator&& other) noexcept = default;

	[[nodiscard]] bool operator == (const BasicVarIterator& other) const;
		/// Returns true if both iterators refer to the same element of the same Var.

	[[nodiscard]] std::strong_ordering operator <=> (const BasicVarIterator& other) const;
		/// Compares the positions of two iterators over the same Var.

	[[nodiscard]] reference operator * () const;
		/// Returns the element at the current position.
		/// Throws InvalidAccessException at the end.

	[[nodiscard]] pointer operator -> () const;
		/// Returns a pointer to the element at the current position.
		/// Throws InvalidAccessException at the end.

	[[nodiscard]] reference operator [] (difference_type n) const;
		/// Returns the element n positions after the current one.

	BasicVarIterator& operator ++ ();
		/// Moves to the next position.

	BasicVarIterator operator ++ (int);
		/// Moves to the next position and returns a copy of the iterator at the previous one.

	BasicVarIterator& operator -- ();
		/// Moves to the previous position.

	BasicVarIterator operator -- (int);
		/// Moves to the previous position and returns a copy of the iterator at the previous one.

	BasicVarIterator& operator += (difference_type n);
		/// Moves by n positions.

	BasicVarIterator& operator -= (difference_type n);
		/// Moves back by n positions.

	[[nodiscard]] BasicVarIterator operator + (difference_type n) const;
		/// Returns a copy of the iterator moved by n positions.

	[[nodiscard]] BasicVarIterator operator - (difference_type n) const;
		/// Returns a copy of the iterator moved back by n positions.

	[[nodiscard]] difference_type operator - (const BasicVarIterator& other) const;
		/// Returns the number of positions from other to this iterator.

	void swap(BasicVarIterator& other) noexcept;
		/// Swaps the iterator with another one.

private:
	Impl::VarPosition _position;

	template <typename>
	friend class BasicVarIterator;
};


using VarIterator = BasicVarIterator<Var>;
	/// The iterator over the elements of a Var.

using ConstVarIterator = BasicVarIterator<const Var>;
	/// The iterator over the elements of a const Var, which yields const references.


//
// inlines
//


// VarPosition::element(), mutableElement(), advance() and vectorElements() are
// defined in VarInstantiations.h, where Var is complete.


inline bool Impl::VarPosition::operator == (const VarPosition& other) const
{
	return _pVar == other._pVar && _position == other._position;
}


inline std::strong_ordering Impl::VarPosition::operator <=> (const VarPosition& other) const
{
	return _position <=> other._position;
}


inline std::size_t Impl::VarPosition::target(std::ptrdiff_t n, std::size_t size) const
{
	const auto signedSize = static_cast<std::ptrdiff_t>(size);
	const std::ptrdiff_t current = (_position == POSITION_END) ? signedSize : static_cast<std::ptrdiff_t>(_position);
	if (n > signedSize - current || n < -current) throwOutOfRange(n);

	const std::ptrdiff_t position = current + n;
	return (position == signedSize) ? POSITION_END : static_cast<std::size_t>(position);
}


template <typename V>
inline BasicVarIterator<V>::BasicVarIterator(V* pVar, bool positionEnd):
	_position(pVar, positionEnd)
{
}


template <typename V>
template <Impl::MutableOf<V> W>
inline BasicVarIterator<V>::BasicVarIterator(const BasicVarIterator<W>& other):
	_position(other._position)
{
}


template <typename V>
inline bool BasicVarIterator<V>::operator == (const BasicVarIterator& other) const
{
	return _position == other._position;
}


template <typename V>
inline std::strong_ordering BasicVarIterator<V>::operator <=> (const BasicVarIterator& other) const
{
	return _position <=> other._position;
}


template <typename V>
inline typename BasicVarIterator<V>::reference BasicVarIterator<V>::operator * () const
{
	if constexpr (std::is_const_v<V>)
		return _position.element();
	else
		return _position.mutableElement();
}


template <typename V>
inline typename BasicVarIterator<V>::pointer BasicVarIterator<V>::operator -> () const
{
	return &**this;
}


template <typename V>
inline typename BasicVarIterator<V>::reference BasicVarIterator<V>::operator [] (difference_type n) const
{
	return *(*this + n);
}


template <typename V>
inline BasicVarIterator<V>& BasicVarIterator<V>::operator ++ ()
{
	_position.advance(1);
	return *this;
}


template <typename V>
inline BasicVarIterator<V> BasicVarIterator<V>::operator ++ (int)
{
	BasicVarIterator previous(*this);
	_position.advance(1);
	return previous;
}


template <typename V>
inline BasicVarIterator<V>& BasicVarIterator<V>::operator -- ()
{
	_position.advance(-1);
	return *this;
}


template <typename V>
inline BasicVarIterator<V> BasicVarIterator<V>::operator -- (int)
{
	BasicVarIterator previous(*this);
	_position.advance(-1);
	return previous;
}


template <typename V>
inline BasicVarIterator<V>& BasicVarIterator<V>::operator += (difference_type n)
{
	_position.advance(n);
	return *this;
}


template <typename V>
inline BasicVarIterator<V>& BasicVarIterator<V>::operator -= (difference_type n)
{
	// -n is undefined for the lowest value, a move past the end of every Var.
	if (n == std::numeric_limits<difference_type>::min()) throw RangeException("End of iterator reached.");
	_position.advance(-n);
	return *this;
}


template <typename V>
inline BasicVarIterator<V> BasicVarIterator<V>::operator + (difference_type n) const
{
	BasicVarIterator result(*this);
	result += n;
	return result;
}


template <typename V>
inline BasicVarIterator<V> BasicVarIterator<V>::operator - (difference_type n) const
{
	BasicVarIterator result(*this);
	result -= n;
	return result;
}


template <typename V>
inline typename BasicVarIterator<V>::difference_type BasicVarIterator<V>::operator - (const BasicVarIterator& other) const
{
	return _position.distance(other._position);
}


template <typename V>
inline void BasicVarIterator<V>::swap(BasicVarIterator& other) noexcept
{
	std::swap(_position, other._position);
}


template <typename V, std::integral N>
[[nodiscard]] inline BasicVarIterator<V> operator + (N n, const BasicVarIterator<V>& it)
	/// Returns a copy of it moved by n positions.
{
	// A template for every integer type: otherwise "1 + it" is ambiguous with the
	// operators of Var, to which the iterator converts implicitly.
	return it + static_cast<typename BasicVarIterator<V>::difference_type>(n);
}


template <typename V>
inline void swap(BasicVarIterator<V>& it1, BasicVarIterator<V>& it2) noexcept
	/// Swaps it1 with it2.
{
	it1.swap(it2);
}


} // namespace Poco::Dynamic


#include "Poco/Dynamic/VarIteratorInstantiations.h"
#include "Poco/Dynamic/Var.h"


#endif // Foundation_VarIterator_INCLUDED
