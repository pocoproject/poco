//
// VarHolder.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarHolder
//
// Definition of the VarHolder class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarHolder_INCLUDED
#define Foundation_VarHolder_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NumberParser.h"
#include "Poco/DateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/LocalDateTime.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeParser.h"
#include "Poco/String.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/UTFString.h"
#include "Poco/UTF8String.h"
#include "Poco/UUID.h"
#include "Poco/Placeholder.h"
#include "Poco/ValueTypeId.h"
#include "Poco/Dynamic/VarTypeIds.h"
#include "Poco/Format.h"
#include "Poco/Debugger.h"
#include "Poco/Exception.h"
#include <vector>
#include <list>
#include <deque>
#include <map>
#include <set>
#include <typeinfo>
#include <type_traits>
#include <string_view>
#include <limits>
#include <cstdint>
#include <utility>


POCO_CHECK_MINMAX_MACROS


// Throws RangeException with diagnostic info about the failed conversion.
// Uses rangeExcCastStr() to safely show the cast value without undefined behavior.
#define POCO_VAR_RANGE_EXCEPTION(str, from) \
	throw RangeException(Poco::format("%v ((%s/%d) %s > (%s/%d) %s) @ %s.", \
		std::string_view(#str), Poco::demangle<F>(), numValDigits(from), std::to_string(from), \
		Poco::demangle<T>(), numTypeDigits<T>(), rangeExcCastStr<F, T>(from), \
		poco_src_loc))


namespace Poco::Dynamic {


class Var;

template <typename T>
class VarHolderImpl;

template <typename K, typename M, typename S>
class Struct;

template <typename K>
class Pair;


namespace Impl {

[[nodiscard]] bool Foundation_API isJSONString(const Var& any);
	/// Returns true for values that should be JSON-formatted as string.


void Foundation_API appendJSONKey(std::string& val, const Var& any);
	/// Converts the any to a JSON key (i.e. wraps it into double quotes
	/// regardless of the underlying type) and appends it to val.


void Foundation_API appendJSONString(std::string& val, const Var& any);
	/// Converts the any to a JSON string (i.e. wraps it into double quotes)
	/// regardless of the underlying type) and appends it to val.


void Foundation_API appendJSONValue(std::string& val, const Var& any, bool wrap = true);
	/// Converts the any to a JSON value (if underlying type qualifies
	/// as string - see isJSONString() - it is wrapped into double quotes)
	/// and appends it to val.
	/// Wrapping can be prevented (useful for appending JSON fragments) by setting
	/// the wrap argument to false.


template <typename C>
void containerToJSON(C& cont, std::string& val)
{
	// Serialize in JSON format. Note: although this is a vector<T>, the code only
	// supports vector<Var>. Total specialization is not possible
	// because of the cyclic dependency between Var and VarHolder

	// JSON format definition: [ n times: elem ',' ], no ',' for last elem
	val.append("[ ");
	typename C::const_iterator it = cont.begin();
	typename C::const_iterator itEnd = cont.end();
	if (!cont.empty())
	{
		appendJSONValue(val, *it);
		++it;
	}
	for (; it != itEnd; ++it)
	{
		val.append(", ");
		appendJSONValue(val, *it);
	}
	val.append(" ]");
}


template <typename S>
void assignSequence(S& target, const S& source)
	/// Replaces the elements of target with copies of the elements of source.
	/// A vector keeps its capacity. Requires that source is not part of target.
	/// If copying an element throws, target holds the elements copied so far.
{
	target.clear();
	target.insert(target.end(), source.begin(), source.end());
}


} // namespace Impl


class Foundation_API VarHolder
	/// Interface for a data holder used by the Var class.
	/// Provides methods to convert between data types.
	///
	/// POCO provides the holders, specializations of VarHolderImpl, for the C++
	/// arithmetic types, std::string, UTF16String, DateTime, LocalDateTime, Timestamp,
	/// UUID, the sequences of Var, Struct and Pair; the JSON and Data libraries
	/// provide the holders of their value types. A holder written outside POCO,
	/// usually a specialization VarHolderImpl<V> for a value type V, follows this contract:
	///   - It implements type(), which returns typeid(V), clone(), which creates a copy
	///     in the given Placeholder, which is empty (see cloneHolder()), and
	///     "const V& value() const", which Var::extract() returns.
	///   - A holder derived from another holder overrides clone(), otherwise a copy
	///     of the Var is a holder of the base class, and moveTo(), otherwise it is
	///     stored on the heap.
	///   - moveTo() moves the value into the given Placeholder, which is empty
	///     (see moveHolder()), and is noexcept if moving the value cannot throw.
	///   - A holder is stored in the local buffer of the Placeholder if it fits and
	///     either declares moveTo() itself as noexcept, or keeps the default moveTo()
	///     and its constructor from the value is noexcept; a private or overloaded
	///     moveTo() puts it on the heap. "using ConstructsOnlyValue = VarHolderImpl;"
	///     states that the constructors do nothing but construct the value, instead
	///     of noexcept constructors; "using DestroysOnlyValue = VarHolderImpl;" states
	///     that the destructor does nothing but destroy the value, so that Var reuses
	///     the storage of a trivially destructible value without calling it, and
	///     treats a holder of a trivially copyable value or a string as holding no Var.
	///   - The protected functions moveTo(), assignFrom(), holdsAddress() and
	///     assignContainerFrom() are called only by Var; a holder may override them.
	///   - Type ids (Impl::VAR_TYPE_ID) are internal to POCO and fixed: Var recognizes
	///     every other holder, also one derived from a POCO holder, by type().
	///
	/// The convert() functions of this class throw BadCastException; a holder
	/// overrides those of the conversions it supports.
{
public:
	using ArrayValueType = Var;

	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char holderTypeId() noexcept
		/// Returns the type id of the holder T for a value of type V (see
		/// Placeholder::holderTypeId()): Impl::VAR_TYPE_ID<V> if T is
		/// VarHolderImpl<V>, otherwise Poco::Impl::TYPE_ID_OTHER.
	{
		if constexpr (std::is_same_v<T, VarHolderImpl<V>> && Impl::VAR_TYPE_ID<V> != Poco::Impl::TYPE_ID_OTHER)
		{
			static_assert(std::is_same_v<typename Impl::VarTypeOfId<Impl::VAR_TYPE_ID<V>>::Type, V>,
				"a type id belongs to one value type, and only POCO assigns type ids (see POCO_VAR_TYPE_ID)");
			return Impl::VAR_TYPE_ID<V>;
		}
		else return Poco::Impl::TYPE_ID_OTHER;
	}

	virtual ~VarHolder() = default;
		/// Destroys the VarHolder.

	[[nodiscard]] virtual VarHolder* clone(Placeholder<VarHolder>* pHolder = nullptr) const = 0;
		/// Implementation must implement this function to
		/// deep-copy the VarHolder.
		/// If small object optimization is enabled (i.e. if
		/// POCO_NO_SOO is not defined), VarHolder will be
		/// instantiated in-place if the Placeholder can
		/// store it in its local buffer (see Placeholder).
		/// The Placeholder must be empty.

	[[nodiscard]] virtual const std::type_info& type() const = 0;
		/// Implementation must return the type information
		/// (typeid) for the stored content.

	virtual void convert(Int8& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int16& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int32& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int64& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt8& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt16& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt32& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt64& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(DateTime& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(LocalDateTime& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Timestamp& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UUID& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

#ifndef POCO_INT64_IS_LONG

	void convert(long& val) const;
		/// Calls convert(Int32).

	void convert(unsigned long& val) const;
		/// Calls convert(UInt32).

#else

	virtual void convert(long long& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(unsigned long long & val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

#endif

	virtual void convert(bool& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(float& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(double& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(char& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(std::string& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Poco::UTF16String& val) const;
	/// Throws BadCastException. Must be overridden in a type
	/// specialization in order to support the conversion.

	[[nodiscard]] virtual bool isArray() const;
		/// Returns true.

	[[nodiscard]] virtual bool isVector() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isList() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDeque() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isStruct() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isOrdered() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isInteger() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isSigned() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isNumeric() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isBoolean() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isString() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDate() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isTime() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDateTime() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isUUID() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual std::size_t size() const;
		/// Returns 1 iff Var is not empty or this function overridden.

protected:
	VarHolder() = default;
		/// Creates the VarHolder.

	// GCC 12 rejects a dependent noexcept on an override unless the base states noexcept(false).
	virtual VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(false);
		/// Moves the held value into a new VarHolder in pVarHolder,
		/// which must be empty, and returns it. The value of this VarHolder is valid but
		/// unspecified afterwards. The default implementation copies the value with clone().

	[[nodiscard]] virtual bool assignFrom(const VarHolder& source);
		/// Replaces the held value with a copy of the value of source and
		/// returns true, if this VarHolder can do so in place and the
		/// assignment has no effect if it throws. Returns false without a
		/// change otherwise. The default implementation returns false.
		/// Requires that source holds the same value type as this VarHolder.

	[[nodiscard]] virtual bool holdsAddress(const void* pAddress) const;
		/// Returns true if pAddress is the address of the value held, of one
		/// of its Var elements, or of anything those elements hold. The default
		/// implementation returns true, so that a holder that does not know its
		/// elements is treated as possibly containing any address.

	[[nodiscard]] virtual bool assignContainerFrom(const VarHolder& source);
		/// Replaces the held value with a copy of the value of source in place,
		/// reusing the nodes of a Struct backed by std::map or the buffer of a vector, and returns
		/// true, if this VarHolder supports it. Returns false without a change
		/// otherwise; the default implementation returns false.
		/// Requires that source holds the same value type as this VarHolder and that
		/// neither value is part of the other (see holdsAddress()). If copying an
		/// element throws, the held value is valid but may be partly assigned.

	template <typename T>
	[[nodiscard]] VarHolder* cloneHolder(Placeholder<VarHolder>* pVarHolder, const T& val) const
		/// Instantiates value holder wrapper.
		///
		/// Called from clone() member function of the implementation.
		///
		/// When the small object optimization is enabled (POCO_NO_SOO not
		/// defined), if the Placeholder cannot store the wrapper in
		/// its local buffer (see Placeholder), holder is instantiated on
		/// the heap, otherwise it is instantiated in-place (in the
		/// pre-allocated buffer inside the holder).
	{
		poco_check_ptr (pVarHolder);
		return pVarHolder->create<VarHolderImpl<T>, T>(val);
	}

	template <typename T>
	[[nodiscard]] VarHolder* moveHolder(Placeholder<VarHolder>* pVarHolder, T& val)
		/// Instantiates value holder wrapper from val, which is moved.
		///
		/// Called from moveTo() member function of the implementation.
	{
		poco_assert_dbg (pVarHolder != nullptr);
		return pVarHolder->create<VarHolderImpl<T>, T>(std::move(val));
	}

	[[nodiscard]] static bool varHoldsAddress(const Var& var, const void* pAddress);
		/// Returns true if pAddress is the address of var or of anything it holds
		/// (see holdsAddress()).

	template <typename C>
	[[nodiscard]] static bool containerHoldsAddress(const C& container, const void* pAddress);
		/// Returns true if an element of container, a Struct or a sequence of Var,
		/// holds pAddress (see varHoldsAddress()).

	template <typename S>
	[[nodiscard]] bool sequenceHoldsAddress(const S& sequence, const void* pAddress) const
		/// Implements holdsAddress() for a holder of sequence, a std::vector,
		/// std::list or std::deque, which knows its elements only if they are Var.
	{
		if constexpr (std::is_same_v<typename S::value_type, Var>)
			return &sequence == pAddress || containerHoldsAddress(sequence, pAddress);
		else
			return VarHolder::holdsAddress(pAddress);
	}

	template <typename S>
	[[nodiscard]] bool assignSequenceFrom(S& sequence, const VarHolder& source)
		/// Implements assignContainerFrom() for a holder of sequence, a std::vector,
		/// std::list or std::deque, which is assigned in place only if its elements are Var.
	{
		if constexpr (std::is_same_v<typename S::value_type, Var>)
		{
			poco_assert_dbg (source.type() == type());
			Impl::assignSequence(sequence, static_cast<const VarHolderImpl<S>&>(source).value());
			return true;
		}
		else
			return VarHolder::assignContainerFrom(source);
	}

	template <typename F, typename T>
	static void convertToSmaller(const F& from, T& to)
		/// Converts signed integral or floating-point values from larger to smaller type.
		/// Checks bounds and precision loss where applicable.
	{
		if constexpr (std::is_same_v<F, bool>)
		{
			// Boolean to floating-point: direct cast
			to = static_cast<T>(from);
		}
		else if constexpr (std::is_integral_v<F> && std::is_floating_point_v<T>)
		{
			// Integral to floating-point: check precision loss
			if (isPrecisionLost<F, T>(from))
				POCO_VAR_RANGE_EXCEPTION("Lost precision", from);
			to = static_cast<T>(from);
		}
		else
		{
			// Signed integral/floating-point to smaller type: check bounds
			checkLimits<F, T>(from);
			to = static_cast<T>(from);
		}
	}

	template <typename F, typename T>
	static void convertToSmallerUnsigned(const F& from, T& to)
		/// Converts unsigned integral data types from larger to smaller, as well as to floating-point, types.
	{
		checkLimits<F, T>(from);
		to = static_cast<T>(from);
	}

	template <typename F, typename T>
	static void convertSignedToUnsigned(const F& from, T& to)
		/// Converts signed integral data types to unsigned data types.
		/// Negative values can not be converted and if one is encountered, RangeException is thrown.
	{
		checkLimits<F, T>(from);
		to = static_cast<T>(from);
	}

	template <typename F, typename T>
	static void convertSignedFloatToUnsigned(const F& from, T& to)
		/// Converts floating point data types to unsigned integral data types.
		/// Negative values can not be converted and if one is encountered, RangeException is thrown.
	{
		checkLimits<F, T>(from);
		to = static_cast<T>(from);
	}

	template <typename F, typename T>
	static void convertUnsignedToSigned(const F& from, T& to)
		/// Converts unsigned integral data types to signed integral data types.
		/// If upper limit is within the target data type limits, the conversion is performed.
	{
		checkLimits<F, T>(from);
		to = static_cast<T>(from);
	}

	template <typename F, typename T>
	void convertToSigned(const F& from, T& to) const
		/// Converts value to signed integer type T.
	{
		if constexpr (!std::is_signed_v<F>)
			convertUnsignedToSigned(from, to);
		else if constexpr (sizeof(F) <= sizeof(T))
			to = static_cast<T>(from);
		else
			convertToSmaller(from, to);
	}

	template <typename F, typename T>
	void convertToUnsigned(const F& from, T& to) const
		/// Converts value to unsigned integer type T.
	{
		if constexpr (std::is_signed_v<F>)
			convertSignedToUnsigned(from, to);
		else if constexpr (sizeof(F) <= sizeof(T))
			to = static_cast<T>(from);
		else
			convertToSmallerUnsigned(from, to);
	}

	template <typename F, typename T>
	static void convertToFP(const F& from, T& to)
		/// Converts integral data types to floating-point data types.
		/// If the number of significant digits used for the integer value exceeds the number
		/// of available digits in the floating-point destination (i.e. if precision would be lost
		/// by casting the value), RangeException is thrown.
	{
		static_assert(std::is_integral_v<F> && std::is_floating_point_v<T>,
			"convertToFP requires integral source and floating-point target");
		if (isPrecisionLost<F, T>(from))
			POCO_VAR_RANGE_EXCEPTION("Lost precision", from);
		to = static_cast<T>(from);
	}

private:
	friend class Var;
	friend union Placeholder<VarHolder>;

	template <typename F, typename T>
	[[nodiscard]] static std::string rangeExcCastStr(const F& from)
		/// Returns a string representation of 'from' cast to the largest
		/// integer type matching T's signedness. Used in range exception messages.
		///
		/// For integral F: safely casts to intmax_t/uintmax_t (always fits).
		/// For floating-point F: returns "?" since the value might overflow
		/// even 64-bit integers (e.g., 1e20 > UINT64_MAX).
	{
		if constexpr (std::is_integral_v<F>)
		{
			// Integral source always fits in std::intmax_t/std::uintmax_t
			using LargestInt = std::conditional_t<std::is_signed_v<T>, std::intmax_t, std::uintmax_t>;
			return std::to_string(static_cast<LargestInt>(from));
		}
		else
		{
			// Floating point might overflow even 64-bit integers
			return "float ?"s;
		}
	}

	template <typename T, std::enable_if_t<std::is_same_v<T, bool>, bool> = true>
	[[nodiscard]] static constexpr int numValDigits(const T& value)
	{
		return 1;
	}

	template <typename T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>, bool> = true>
	[[nodiscard]] static constexpr int numValDigits(const T& value)
		/// Returns the number of binary digits (bits) needed to represent
		/// the magnitude of the given integer value.
		///
		/// For signed types, computes the absolute value using unsigned
		/// arithmetic to avoid undefined behavior when value equals the
		/// minimum signed value (e.g., INT_MIN). The conversion to unsigned
		/// is well-defined, and unsigned subtraction wraps safely:
		///   U(0) - static_cast<U>(INT_MIN) == |INT_MIN|
	{
		using U = std::make_unsigned_t<T>;
		if (value == 0) return 0;

		// Get magnitude using unsigned arithmetic (avoids UB for INT_MIN).
		// For negative values: U(0) - static_cast<U>(v) computes |v| safely.
		U magnitude = (value < 0) ? U(0) - static_cast<U>(value) : static_cast<U>(value);

		// Count bits by right-shifting until zero.
		// Example: magnitude=5 (binary 101) -> shifts: 10, 1, 0 -> count=2
		// The result is floor(log2(magnitude)), i.e., position of highest set bit.
		int digitCount = 0;
		while (magnitude >>= 1) ++digitCount;
		return digitCount;
	}

	template <typename T, std::enable_if_t<std::is_floating_point_v<T>, bool> = true>
	[[nodiscard]] static int numValDigits(T value)
		/// Returns approximate number of binary digits for a floating point value.
		/// Uses ilogb() to get the exponent, which represents the bit position
		/// of the most significant bit. This avoids undefined behavior when
		/// the value exceeds the range of any integer type.
	{
		if (value == 0) return 0;
		// ilogb returns the exponent of the floating point value,
		// which corresponds to the position of the highest bit.
		return std::ilogb(std::fabs(value));
	}

	template <typename T, std::enable_if_t<std::is_floating_point_v<T>, bool> = true>
	[[nodiscard]] static constexpr int numTypeDigits()
	{
		return std::numeric_limits<T>::digits;
	}

	template <typename T, std::enable_if_t<std::is_integral_v<T>, bool> = true>
	[[nodiscard]] static constexpr int numTypeDigits()
	{
		return numValDigits(std::numeric_limits<T>::max());
	}

	template <typename F, typename T,
		std::enable_if_t<std::is_integral_v<F>, bool> = true,
		std::enable_if_t<std::is_floating_point_v<T>, bool> = true>
	[[nodiscard]] static bool isPrecisionLost(const F& from)
		// Checks for loss of precision in integral -> floating point conversion.
	{
		return numValDigits(from) > numTypeDigits<T>();
	}

	template <typename F, typename T>
	static void checkLimits(const F& from)
		/// Throws RangeException if 'from' is outside the range of type T.
		/// A floating-point 'from' is in the range of an integral T
		/// if lowest() <= from < max() + 1; NaN is not.
	{
		if constexpr (std::is_integral_v<F> && std::is_integral_v<T>)
		{
			// Unary plus promotes bool and character types, which std::cmp_less() does not accept.
			if (std::cmp_less(+from, +std::numeric_limits<T>::lowest()))
				POCO_VAR_RANGE_EXCEPTION("Value too small", from);
			if (std::cmp_greater(+from, +std::numeric_limits<T>::max()))
				POCO_VAR_RANGE_EXCEPTION("Value too big", from);
		}
		else if constexpr (std::is_integral_v<T>)
		{
			// lowest() and max() + 1 = 2^digits are exact in F, while max() may round up to 2^digits.
			// The negated comparisons reject NaN.
			constexpr F lower = static_cast<F>(std::numeric_limits<T>::lowest());
			constexpr F upper = static_cast<F>(std::uintmax_t{1} << (std::numeric_limits<T>::digits - 1)) * 2;
			if (!(from >= lower))
				POCO_VAR_RANGE_EXCEPTION("Value too small", from);
			if (!(from < upper))
				POCO_VAR_RANGE_EXCEPTION("Value too big", from);
		}
		else
		{
			if (from < std::numeric_limits<T>::lowest())
				POCO_VAR_RANGE_EXCEPTION("Value too small", from);
			if (from > std::numeric_limits<T>::max())
				POCO_VAR_RANGE_EXCEPTION("Value too big", from);
		}
	}
};


//
// inlines
//


inline VarHolder* VarHolder::moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(false)
{
	return clone(pVarHolder);
}


inline bool VarHolder::assignFrom(const VarHolder& /*source*/)
{
	return false;
}


inline bool VarHolder::holdsAddress(const void* /*pAddress*/) const
{
	return true;
}


inline bool VarHolder::assignContainerFrom(const VarHolder& /*source*/)
{
	return false;
}


inline void VarHolder::convert(Int8& /*val*/) const
{
	throw BadCastException("Can not convert to Int8");
}


inline void VarHolder::convert(Int16& /*val*/) const
{
	throw BadCastException("Can not convert to Int16");
}


inline void VarHolder::convert(Int32& /*val*/) const
{
	throw BadCastException("Can not convert to Int32");
}


inline void VarHolder::convert(Int64& /*val*/) const
{
	throw BadCastException("Can not convert to Int64");
}


inline void VarHolder::convert(UInt8& /*val*/) const
{
	throw BadCastException("Can not convert to UInt8");
}


inline void VarHolder::convert(UInt16& /*val*/) const
{
	throw BadCastException("Can not convert to UInt16");
}


inline void VarHolder::convert(UInt32& /*val*/) const
{
	throw BadCastException("Can not convert to UInt32");
}


inline void VarHolder::convert(UInt64& /*val*/) const
{
	throw BadCastException("Can not convert to UInt64");
}


inline void VarHolder::convert(DateTime& /*val*/) const
{
	throw BadCastException("Can not convert to DateTime");
}


inline void VarHolder::convert(LocalDateTime& /*val*/) const
{
	throw BadCastException("Can not convert to LocalDateTime");
}


inline void VarHolder::convert(Timestamp& /*val*/) const
{
	throw BadCastException("Can not convert to Timestamp");
}


inline void VarHolder::convert(UUID& /*val*/) const
{
	throw BadCastException("Can not convert to UUID");
}


#ifndef POCO_INT64_IS_LONG


inline void VarHolder::convert(long& val) const
{
	Int32 tmp;
	convert(tmp);
	val = tmp;
}


inline void VarHolder::convert(unsigned long& val) const
{
	UInt32 tmp;
	convert(tmp);
	val = tmp;
}


#else


inline void VarHolder::convert(long long& /*val*/) const
{
	throw BadCastException("Can not convert to long long");
}


inline void VarHolder::convert(unsigned long long& /*val*/) const
{
	throw BadCastException("Can not convert to unsigned long long");
}


#endif


inline void VarHolder::convert(bool& /*val*/) const
{
	throw BadCastException("Can not convert to bool");
}


inline void VarHolder::convert(float& /*val*/) const
{
	throw BadCastException("Can not convert to float");
}


inline void VarHolder::convert(double& /*val*/) const
{
	throw BadCastException("Can not convert to double");
}


inline void VarHolder::convert(char& /*val*/) const
{
	throw BadCastException("Can not convert to char");
}


inline void VarHolder::convert(std::string& /*val*/) const
{
	throw BadCastException("Can not convert to std::string");
}


inline void VarHolder::convert(Poco::UTF16String& /*val*/) const
{
	throw BadCastException("Can not convert to Poco::UTF16String");
}


inline bool VarHolder::isArray() const
{
	return true;
}


inline bool VarHolder::isVector() const
{
	return false;
}


inline bool VarHolder::isList() const
{
	return false;
}


inline bool VarHolder::isDeque() const
{
	return false;
}


inline bool VarHolder::isStruct() const
{
	return false;
}


inline bool VarHolder::isOrdered() const
{
	return false;
}


inline bool VarHolder::isInteger() const
{
	return false;
}


inline bool VarHolder::isSigned() const
{
	return false;
}


inline bool VarHolder::isNumeric() const
{
	return false;
}


inline bool VarHolder::isBoolean() const
{
	return false;
}


inline bool VarHolder::isString() const
{
	return false;
}


inline bool VarHolder::isDate() const
{
	return false;
}


inline bool VarHolder::isTime() const
{
	return false;
}


inline bool VarHolder::isDateTime() const
{
	return false;
}


inline bool VarHolder::isUUID() const
{
	return false;
}


inline std::size_t VarHolder::size() const
{
	return 1u;
}


template <typename T>
class VarHolderImpl: public VarHolder
	/// Template based implementation of a VarHolder.
	/// This class provides type storage for user-defined types
	/// that do not have VarHolderImpl specialization.
	///
	/// The actual conversion work happens in the template specializations
	/// of this class.
	///
	/// VarHolderImpl throws following exceptions:
	///		BadCastException (if the requested conversion is not implemented)
	///		RangeException (if an attempt is made to assign a numeric value outside of the target min/max limits
	///		SyntaxException (if an attempt is made to convert a string containing non-numeric characters to number)
	///
	/// In order to support efficient direct extraction of the held value,
	/// all specializations must additionally implement a public member function:
	///
	///     const T& value() const
	///
	/// returning a const reference to the actual stored value.
{
public:
	VarHolderImpl(const T& val) noexcept(std::is_nothrow_copy_constructible_v<T>): _val(val)
	{
	}

	explicit VarHolderImpl(T&& val) noexcept(std::is_nothrow_move_constructible_v<T>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(T);
	}

	void convert(Int8& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToSigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(Int16& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToSigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(Int32& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToSigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(Int64& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToSigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(UInt8& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToUnsigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(UInt16& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToUnsigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(UInt32& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToUnsigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(UInt64& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToUnsigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToSigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(unsigned long long& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			convertToUnsigned(std::underlying_type_t<T>(_val), val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

#endif

	void convert(bool& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			val = (std::underlying_type_t<T>(_val) != 0);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(float& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			val = static_cast<float>(_val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(double& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			val = static_cast<double>(_val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(char& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			val = static_cast<char>(_val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(std::string& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			val = NumberFormatter::format(std::underlying_type_t<T>(_val));
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	void convert(Poco::UTF16String& val) const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			std::string str = NumberFormatter::format(std::underlying_type_t<T>(_val));
			Poco::UnicodeConverter::convert(str, val);
		}
		else
		{
			VarHolder::convert(val);
		}
	}

	bool isArray() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return false;
		}
		else
		{
			return VarHolder::isArray();
		}
	}

	bool isStruct() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return false;
		}
		else
		{
			return VarHolder::isStruct();
		}
	}

	bool isInteger() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return std::numeric_limits<std::underlying_type_t<T>>::is_integer;
		}
		else
		{
			return VarHolder::isInteger();
		}
	}

	bool isSigned() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return std::numeric_limits<std::underlying_type_t<T>>::is_signed;
		}
		else
		{
			return VarHolder::isSigned();
		}
	}

	bool isNumeric() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return std::numeric_limits<std::underlying_type_t<T>>::is_specialized;
		}
		else
		{
			return VarHolder::isNumeric();
		}
	}

	bool isBoolean() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return false;
		}
		else
		{
			return VarHolder::isBoolean();
		}
	}

	bool isString() const override
	{
		if constexpr (std::is_enum_v<T>)
		{
			return false;
		}
		else
		{
			return VarHolder::isString();
		}
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const T& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<T> || std::is_nothrow_copy_constructible_v<T>) override
	{
		// A throwing move is used only if the copy can throw as well;
		// such a holder is stored on the heap, where moveTo() is not called.
		if constexpr (std::is_nothrow_move_constructible_v<T> ||
			(std::is_move_constructible_v<T> && !std::is_nothrow_copy_constructible_v<T>))
			return moveHolder(pVarHolder, _val);
		else
			return clone(pVarHolder);
	}

private:
	T _val;
};


template <>
class VarHolderImpl<Int8>: public VarHolder
{
public:
	VarHolderImpl(Int8 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Int8);
	}

	void convert(Int8& val) const override
	{
		val = _val;
	}

	void convert(Int16& val) const override
	{
		val = _val;
	}

	void convert(Int32& val) const override
	{
		val = _val;
	}

	void convert(Int64& val) const override
	{
		val = _val;
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val;
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		val = static_cast<char>(_val);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	void convert(Poco::UTF16String& val) const override
	{
		const std::string str = NumberFormatter::format(_val);
		Poco::UnicodeConverter::convert(str, val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Int8& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<Int8>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<Int8>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<Int8>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Int8 _val;
};


template <>
class VarHolderImpl<Int16>: public VarHolder
{
public:
	VarHolderImpl(Int16 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Int16);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		val = _val;
	}

	void convert(Int32& val) const override
	{
		val = _val;
	}

	void convert(Int64& val) const override
	{
		val = _val;
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val;
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	void convert(Poco::UTF16String& val) const override
	{
		const std::string str = NumberFormatter::format(_val);
		Poco::UnicodeConverter::convert(str, val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Int16& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<Int16>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<Int16>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<Int16>::is_specialized;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Int16 _val;
};


template <>
class VarHolderImpl<Int32>: public VarHolder
{
public:
	VarHolderImpl(Int32 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Int32);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		val = _val;
	}

	void convert(Int64& val) const override
	{
		val = _val;
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val;
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Int32& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<Int32>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<Int32>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<Int32>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Int32 _val;
};


template <>
class VarHolderImpl<Int64>: public VarHolder
{
public:
	VarHolderImpl(Int64 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Int64);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int64& val) const override
	{
		val = _val;
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val;
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	void convert(DateTime& dt) const override
	{
		dt = Timestamp(_val);
	}

	void convert(LocalDateTime& ldt) const override
	{
		ldt = Timestamp(_val);
	}

	void convert(Timestamp& val) const override
	{
		val = Timestamp(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Int64& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<Int64>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<Int64>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<Int64>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Int64 _val;
};


template <>
class VarHolderImpl<UInt8>: public VarHolder
{
public:
	VarHolderImpl(UInt8 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(UInt8);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		val = static_cast<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = _val;
	}

	void convert(UInt16& val) const override
	{
		val = _val;
	}

	void convert(UInt32& val) const override
	{
		val = _val;
	}

	void convert(UInt64& val) const override
	{
		val = _val;
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = static_cast<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = _val;
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UInt8& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<UInt8>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<UInt8>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<UInt8>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	UInt8 _val;
};


template <>
class VarHolderImpl<UInt16>: public VarHolder
{
public:
	VarHolderImpl(UInt16 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(UInt16);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		val = _val;
	}

	void convert(UInt32& val) const override
	{
		val = _val;
	}

	void convert(UInt64& val) const override
	{
		val = _val;
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = static_cast<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = _val;
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UInt16& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<UInt16>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<UInt16>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<UInt16>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	UInt16 _val;
};


template <>
class VarHolderImpl<UInt32>: public VarHolder
{
public:
	VarHolderImpl(UInt32 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(UInt32);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		val = _val;
	}

	void convert(UInt64& val) const override
	{
		val = _val;
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(unsigned long long& val) const override
	{
		val = _val;
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UInt32& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<UInt32>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<UInt32>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<UInt32>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	UInt32 _val;
};


template <>
class VarHolderImpl<UInt64>: public VarHolder
{
public:
	VarHolderImpl(UInt64 val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(UInt64);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		val = _val;
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(unsigned long long& val) const override
	{
		val = _val;
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(double& val) const override
	{
		convertToFP(_val, val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	void convert(DateTime& dt) const override
	{
		Int64 val;
		convertUnsignedToSigned(_val, val);
		dt = Timestamp(val);
	}

	void convert(LocalDateTime& ldt) const override
	{
		Int64 val;
		convertUnsignedToSigned(_val, val);
		ldt = Timestamp(val);
	}

	void convert(Timestamp& val) const override
	{
		Int64 tmp;
		convertUnsignedToSigned(_val, tmp);
		val = Timestamp(tmp);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UInt64& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<UInt64>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<UInt64>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<UInt64>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	UInt64 _val;
};


template <>
class VarHolderImpl<bool>: public VarHolder
{
public:
	VarHolderImpl(bool val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.
	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(bool);
	}

	void convert(Int8& val) const override
	{
		val = static_cast<Int8>(_val ? 1 : 0);
	}

	void convert(Int16& val) const override
	{
		val = static_cast<Int16>(_val ? 1 : 0);
	}

	void convert(Int32& val) const override
	{
		val = static_cast<Int32>(_val ? 1 : 0);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<Int64>(_val ? 1 : 0);
	}

	void convert(UInt8& val) const override
	{
		val = static_cast<UInt8>(_val ? 1 : 0);
	}

	void convert(UInt16& val) const override
	{
		val = static_cast<UInt16>(_val ? 1 : 0);
	}

	void convert(UInt32& val) const override
	{
		val = static_cast<UInt32>(_val ? 1 : 0);
	}

	void convert(UInt64& val) const override
	{
		val = static_cast<UInt64>(_val ? 1 : 0);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = static_cast<long long>(_val ? 1 : 0);
	}

	void convert(unsigned long long& val) const override
	{
		val = static_cast<unsigned long long>(_val ? 1 : 0);
	}

#endif

	void convert(bool& val) const override
	{
		val = _val;
	}

	void convert(float& val) const override
	{
		val = (_val ? 1.0f : 0.0f);
	}

	void convert(double& val) const override
	{
		val = (_val ? 1.0 : 0.0);
	}

	void convert(char& val) const override
	{
		val = static_cast<char>(_val ? 1 : 0);
	}

	void convert(std::string& val) const override
	{
		val = (_val ? "true" : "false");
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const bool& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<bool>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<bool>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<bool>::is_specialized;
	}

	bool isBoolean() const override
	{
		return true;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	bool _val;
};


template <>
class VarHolderImpl<float>: public VarHolder
{
public:
	VarHolderImpl(float val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(float);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = _val > std::numeric_limits<float>::min() ||
			_val < -1 * std::numeric_limits<float>::min();
	}

	void convert(float& val) const override
	{
		val = _val;
	}

	void convert(double& val) const override
	{
		val = _val;
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const float& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<float>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<float>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<float>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	float _val;
};


template <>
class VarHolderImpl<double>: public VarHolder
{
public:
	VarHolderImpl(double val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(double);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedFloatToUnsigned(_val, val);
	}

#endif

	void convert(bool& val) const override
	{
		val = _val > std::numeric_limits<double>::min() ||
			_val < -1 * std::numeric_limits<double>::min();
	}

	void convert(float& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(double& val) const override
	{
		val = _val;
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const double& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<double>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<double>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<double>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	double _val;
};


template <>
class VarHolderImpl<char>: public VarHolder
{
public:
	VarHolderImpl(char val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(char);
	}

	void convert(Int8& val) const override
	{
		val = static_cast<Int8>(_val);
	}

	void convert(Int16& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(Int32& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(UInt16& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(UInt32& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

	void convert(UInt64& val) const override
	{
		val = static_cast<UInt8>(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = static_cast<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = static_cast<unsigned long long>(_val);
	}

#endif

	void convert(bool& val) const override
	{
		val = (_val != '\0');
	}

	void convert(float& val) const override
	{
		val = static_cast<float>(_val);
	}

	void convert(double& val) const override
	{
		val = static_cast<double>(_val);
	}

	void convert(char& val) const override
	{
		val = _val;
	}

	void convert(std::string& val) const override
	{
		val = std::string(1, _val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const char& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<char>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<char>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<char>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	char _val;
};


template <>
class VarHolderImpl<std::string>: public VarHolder
{
public:
	VarHolderImpl(const char* pVal): _val(pVal)
	{
	}

	VarHolderImpl(const std::string& val) : _val(val)
	{
	}

	explicit VarHolderImpl(std::string&& val) noexcept: _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(std::string);
	}

	void convert(Int8& val) const override
	{
		const int v = NumberParser::parse(_val);
		convertToSmaller(v, val);
	}

	void convert(Int16& val) const override
	{
		const int v = NumberParser::parse(_val);
		convertToSmaller(v, val);
	}

	void convert(Int32& val) const override
	{
		val = NumberParser::parse(_val);
	}

	void convert(Int64& val) const override
	{
		val = NumberParser::parse64(_val);
	}

	void convert(UInt8& val) const override
	{
		const unsigned int v = NumberParser::parseUnsigned(_val);
		convertToSmallerUnsigned(v, val);
	}

	void convert(UInt16& val) const override
	{
		const unsigned int v = NumberParser::parseUnsigned(_val);
		convertToSmallerUnsigned(v, val);
	}

	void convert(UInt32& val) const override
	{
		val = NumberParser::parseUnsigned(_val);
	}

	void convert(UInt64& val) const override
	{
		val = NumberParser::parseUnsigned64(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = NumberParser::parse64(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = NumberParser::parseUnsigned64(_val);
	}

#endif

	void convert(bool& val) const override
	{
		if (_val.empty())
		{
			val = false;
			return;
		}

		static const std::string VAL_FALSE("false");
		static const std::string VAL_INT_FALSE("0");
		val = (_val != VAL_INT_FALSE &&
			(icompare(_val, VAL_FALSE) != 0));
	}

	void convert(float& val) const override
	{
		const double v = NumberParser::parseFloat(_val);
		convertToSmaller(v, val);
	}

	void convert(double& val) const override
	{
		val = NumberParser::parseFloat(_val);
	}

	void convert(char& val) const override
	{
		if (_val.empty())
			val = '\0';
		else
			val = _val[0];
	}

	void convert(std::string& val) const override
	{
		val = _val;
	}

	void convert(Poco::UTF16String& val) const override
	{
		Poco::UnicodeConverter::convert(_val, val);
	}

	void convert(DateTime& val) const override
	{
		int tzd = 0;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, _val, val, tzd))
			throw BadCastException("string -> DateTime");
	}

	void convert(LocalDateTime& ldt) const override
	{
		int tzd = 0;
		DateTime tmp;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, _val, tmp, tzd))
			throw BadCastException("string -> LocalDateTime");

		ldt = LocalDateTime(tzd, tmp, false);
	}

	void convert(Timestamp& ts) const override
	{
		int tzd = 0;
		DateTime tmp;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, _val, tmp, tzd))
			throw BadCastException("string -> Timestamp");

		ts = tmp.timestamp();
	}

	void convert(UUID& uuid) const override
	{
		uuid.parse(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const std:: string& value() const
	{
		return _val;
	}

	bool isString() const override
	{
		return true;
	}

	std::size_t size() const override
	{
		return _val.length();
	}

	char& operator[](std::string::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

	const char& operator[](std::string::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool assignFrom(const VarHolder& source) override
	{
		// A member function of basic_string that throws has no effect on the string.
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	std::string _val;
};


template <>
class VarHolderImpl<UTF16String>: public VarHolder
{
public:
	VarHolderImpl(const char* pVal) : _val(Poco::UnicodeConverter::to<UTF16String>(pVal))
	{
	}

	VarHolderImpl(const Poco::UTF16String& val) : _val(val)
	{
	}

	explicit VarHolderImpl(Poco::UTF16String&& val) noexcept: _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Poco::UTF16String);
	}

	void convert(Int8& val) const override
	{
		const int v = NumberParser::parse(toStdString());
		convertToSmaller(v, val);
	}

	void convert(Int16& val) const override
	{
		const int v = NumberParser::parse(toStdString());
		convertToSmaller(v, val);
	}

	void convert(Int32& val) const override
	{
		val = NumberParser::parse(toStdString());
	}

	void convert(Int64& val) const override
	{
		val = NumberParser::parse64(toStdString());
	}

	void convert(UInt8& val) const override
	{
		const unsigned int v = NumberParser::parseUnsigned(toStdString());
		convertToSmallerUnsigned(v, val);
	}

	void convert(UInt16& val) const override
	{
		const unsigned int v = NumberParser::parseUnsigned(toStdString());
		convertToSmallerUnsigned(v, val);
	}

	void convert(UInt32& val) const override
	{
		val = NumberParser::parseUnsigned(toStdString());
	}

	void convert(UInt64& val) const override
	{
		val = NumberParser::parseUnsigned64(toStdString());
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = NumberParser::parse64(toStdString());
	}

	void convert(unsigned long long& val) const override
	{
		val = NumberParser::parseUnsigned64(toStdString());
	}

#endif

	void convert(bool& val) const override
	{
		static const std::string VAL_FALSE("false");
		static const std::string VAL_INT_FALSE("0");

		if (_val.empty()) val = false;

		std::string str;
		UnicodeConverter::convert(_val, str);
		val = (str != VAL_INT_FALSE &&
			(icompare(str, VAL_FALSE) != 0));
	}

	void convert(float& val) const override
	{
		const double v = NumberParser::parseFloat(toStdString());
		convertToSmaller(v, val);
	}

	void convert(double& val) const override
	{
		val = NumberParser::parseFloat(toStdString());
	}

	void convert(char& val) const override
	{
		if (_val.empty())
			val = '\0';
		else
		{
			std::string s;
			UnicodeConverter::convert(_val, s);
			val = s[0];
		}
	}

	void convert(Poco::UTF16String& val) const override
	{
		val = _val;
	}

	void convert(std::string& val) const override
	{
		UnicodeConverter::convert(_val, val);
	}

	void convert(DateTime& val) const override
	{
		int tzd = 0;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, toStdString(), val, tzd))
			throw BadCastException("string -> DateTime");
	}

	void convert(LocalDateTime& ldt) const override
	{
		int tzd = 0;
		DateTime tmp;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, toStdString(), tmp, tzd))
			throw BadCastException("string -> LocalDateTime");

		ldt = LocalDateTime(tzd, tmp, false);
	}

	void convert(Timestamp& ts) const override
	{
		int tzd = 0;
		DateTime tmp;
		if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FORMAT, toStdString(), tmp, tzd))
			throw BadCastException("string -> Timestamp");

		ts = tmp.timestamp();
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Poco::UTF16String& value() const
	{
		return _val;
	}

	bool isString() const override
	{
		return true;
	}

	std::size_t size() const override
	{
		return _val.length();
	}

	UTF16Char& operator[](Poco::UTF16String::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

	const UTF16Char& operator[](Poco::UTF16String::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool assignFrom(const VarHolder& source) override
	{
		// A member function of basic_string that throws has no effect on the string.
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	std::string toStdString() const
	{
		std::string str;
		UnicodeConverter::convert(_val, str);
		return str;
	}

	Poco::UTF16String _val;
};


#ifndef POCO_INT64_IS_LONG


template <>
class VarHolderImpl<long>: public VarHolder
{
public:
	VarHolderImpl(long val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator = (const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(long);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		val = static_cast<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		val = static_cast<float>(_val);
	}

	void convert(double& val) const override
	{
		val = static_cast<double>(_val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const long& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<long>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<long>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<long>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	long _val;
};


template <>
class VarHolderImpl<unsigned long>: public VarHolder
{
public:
	VarHolderImpl(unsigned long val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator = (const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(unsigned long);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		val = static_cast<UInt64>(_val);
	}

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		val = static_cast<float>(_val);
	}

	void convert(double& val) const override
	{
		val = static_cast<double>(_val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const unsigned long& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<unsigned long>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<unsigned long>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<unsigned long>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	unsigned long _val;
};


#else // if defined (POCO_INT64_IS_LONG)


template <>
class VarHolderImpl<long long>: public VarHolder
{
public:
	VarHolderImpl(long long val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(long long);
	}

	void convert(Int8& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertToSmaller(_val, val);
	}

	void convert(Int64& val) const override
	{
		val = static_cast<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(long long& val) const override
	{
		val = _val;
	}

	void convert(unsigned long long& val) const override
	{
		convertSignedToUnsigned(_val, val);
	}

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		val = static_cast<float>(_val);
	}

	void convert(double& val) const override
	{
		val = static_cast<double>(_val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const long long& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<long long>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<long long>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<long long>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	long long _val;
};


template <>
class VarHolderImpl<unsigned long long>: public VarHolder
{
public:
	VarHolderImpl(unsigned long long val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(unsigned long long);
	}

	void convert(Int8& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int16& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int32& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(Int64& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(UInt8& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt16& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt32& val) const override
	{
		convertToSmallerUnsigned(_val, val);
	}

	void convert(UInt64& val) const override
	{
		val = static_cast<UInt64>(_val);
	}

	void convert(long long& val) const override
	{
		convertUnsignedToSigned(_val, val);
	}

	void convert(unsigned long long& val) const override
	{
		val = _val;
	}

	void convert(bool& val) const override
	{
		val = (_val != 0);
	}

	void convert(float& val) const override
	{
		val = static_cast<float>(_val);
	}

	void convert(double& val) const override
	{
		val = static_cast<double>(_val);
	}

	void convert(char& val) const override
	{
		UInt8 tmp;
		convert(tmp);
		val = static_cast<char>(tmp);
	}

	void convert(std::string& val) const override
	{
		val = NumberFormatter::format(_val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const unsigned long long& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return std::numeric_limits<unsigned long long>::is_integer;
	}

	bool isSigned() const override
	{
		return std::numeric_limits<unsigned long long>::is_signed;
	}

	bool isNumeric() const override
	{
		return std::numeric_limits<unsigned long long>::is_specialized;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	unsigned long long _val;
};


#endif // POCO_INT64_IS_LONG


template <typename T>
class VarHolderImpl<std::vector<T>>: public VarHolder
{
public:
	VarHolderImpl(const std::vector<T>& val): _val(val)
	{
	}

	explicit VarHolderImpl(std::vector<T>&& val) noexcept(std::is_nothrow_move_constructible_v<std::vector<T>>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(std::vector<T>);
	}

	void convert(std::string& val) const override
	{
		Impl::containerToJSON(_val, val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const std::vector<T>& value() const
	{
		return _val;
	}

	bool isVector() const override
	{
		return true;
	}

	std::size_t size() const override
	{
		return _val.size();
	}

	T& operator[](typename std::vector<T>::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("List index out of range");
	}

	const T& operator[](typename std::vector<T>::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("List index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<std::vector<T>>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return sequenceHoldsAddress(_val, pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		return assignSequenceFrom(_val, source);
	}

private:
	std::vector<T> _val;
};


template <typename T>
class VarHolderImpl<std::list<T>>: public VarHolder
{
public:
	VarHolderImpl(const std::list<T>& val): _val(val)
	{
	}

	explicit VarHolderImpl(std::list<T>&& val) noexcept(std::is_nothrow_move_constructible_v<std::list<T>>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(std::list<T>);
	}

	void convert(std::string& val) const override
	{
		Impl::containerToJSON(_val, val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const std::list<T>& value() const
	{
		return _val;
	}

	bool isList() const override
	{
		return true;
	}

	std::size_t size() const override
	{
		return _val.size();
	}

	T& operator[](typename std::list<T>::size_type n)
	{
		if (n >= size())
			throw RangeException("List index out of range");

		typename std::list<T>::size_type counter = 0;
		typename std::list<T>::iterator it = _val.begin();
		for (; counter < n; ++counter) ++it;

		return *it;
	}

	const T& operator[](typename std::list<T>::size_type n) const
	{
		if (n >= size())
			throw RangeException("List index out of range");

		typename std::list<T>::size_type counter = 0;
		typename std::list<T>::const_iterator it = _val.begin();
		for (; counter < n; ++counter) ++it;

		return *it;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<std::list<T>>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return sequenceHoldsAddress(_val, pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		return assignSequenceFrom(_val, source);
	}

private:
	std::list<T> _val;
};


template <typename T>
class VarHolderImpl<std::deque<T>>: public VarHolder
{
public:
	VarHolderImpl(const std::deque<T>& val): _val(val)
	{
	}

	explicit VarHolderImpl(std::deque<T>&& val) noexcept(std::is_nothrow_move_constructible_v<std::deque<T>>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(std::deque<T>);
	}

	void convert(std::string& val) const override
	{
		Impl::containerToJSON(_val, val);
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const std::deque<T>& value() const
	{
		return _val;
	}

	bool isDeque() const override
	{
		return true;
	}

	std::size_t size() const override
	{
		return _val.size();
	}

	T& operator[](typename std::deque<T>::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("List index out of range");
	}

	const T& operator[](typename std::deque<T>::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("List index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<std::deque<T>>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return sequenceHoldsAddress(_val, pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		return assignSequenceFrom(_val, source);
	}

private:
	std::deque<T> _val;
};


template <>
class VarHolderImpl<DateTime>: public VarHolder
{
public:
	VarHolderImpl(const DateTime& val) noexcept(std::is_nothrow_copy_constructible_v<DateTime>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(DateTime);
	}

	void convert(Int8 & /*val*/) const override
	{
		throw BadCastException();
	}

	void convert(Int16 & /*val*/) const override
	{
		throw BadCastException();
	}

	void convert(Int32 & /*val*/) const override
	{
		throw BadCastException();
	}

	void convert(Int64& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

	void convert(UInt64& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

	void convert(unsigned long long& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

#endif

	void convert(std::string& val) const override
	{
		val = DateTimeFormatter::format(_val, Poco::DateTimeFormat::ISO8601_FORMAT);
	}

	void convert(DateTime& val) const override
	{
		val = _val;
	}

	void convert(LocalDateTime &ldt) const override
	{
		ldt = _val.timestamp();
	}

	void convert(Timestamp &ts) const override
	{
		ts = _val.timestamp();
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const DateTime& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return false;
	}

	bool isSigned() const override
	{
		return false;
	}

	bool isNumeric() const override
	{
		return false;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

	bool isDate() const override
	{
		return true;
	}

	bool isTime() const override
	{
		return true;
	}

	bool isDateTime() const override
	{
		return true;
	}

	bool isUUID() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	DateTime _val;
};


template <>
class VarHolderImpl<LocalDateTime>: public VarHolder
{
public:
	VarHolderImpl(const LocalDateTime& val) noexcept(std::is_nothrow_copy_constructible_v<LocalDateTime>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(LocalDateTime);
	}

	void convert(Int64& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

	void convert(UInt64& val) const override {
		val = _val.timestamp().epochMicroseconds();
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

	void convert(unsigned long long& val) const override
	{
		val = _val.timestamp().epochMicroseconds();
	}

#endif

	void convert(std::string& val) const override
	{
		val = DateTimeFormatter::format(_val, Poco::DateTimeFormat::ISO8601_FORMAT);
	}

	void convert(DateTime& val) const override
	{
		val = _val.timestamp();
	}

	void convert(LocalDateTime &ldt) const override
	{
		ldt = _val;
	}

	void convert(Timestamp &ts) const override
	{
		ts = _val.timestamp();
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const LocalDateTime& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return false;
	}

	bool isSigned() const override
	{
		return false;
	}

	bool isNumeric() const override
	{
		return false;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

	bool isDate() const override
	{
		return true;
	}

	bool isTime() const override
	{
		return true;
	}

	bool isDateTime() const override
	{
		return true;
	}

	bool isUUID() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	LocalDateTime _val;
};


template <>
class VarHolderImpl<Timestamp>: public VarHolder
{
public:
	VarHolderImpl(const Timestamp& val) noexcept(std::is_nothrow_copy_constructible_v<Timestamp>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(Timestamp);
	}

	void convert(Int64& val) const override
	{
		val = _val.epochMicroseconds();
	}

	void convert(UInt64& val) const override
	{
		val = _val.epochMicroseconds();
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = _val.epochMicroseconds();
	}

	void convert(unsigned long long& val) const override
	{
		val = _val.epochMicroseconds();
	}

#endif

	void convert(std::string& val) const override
	{
		val = DateTimeFormatter::format(_val, Poco::DateTimeFormat::ISO8601_FORMAT);
	}

	void convert(DateTime& val) const override
	{
		val = _val;
	}

	void convert(LocalDateTime &ldt) const override
	{
		ldt = _val;
	}

	void convert(Timestamp &ts) const override
	{
		ts = _val;
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const Timestamp& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return false;
	}

	bool isSigned() const override
	{
		return false;
	}

	bool isNumeric() const override
	{
		return false;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

	bool isDate() const override
	{
		return true;
	}

	bool isTime() const override
	{
		return true;
	}

	bool isDateTime() const override
	{
		return true;
	}

	bool isUUID() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Timestamp _val;
};


template <>
class VarHolderImpl<UUID>: public VarHolder
{
public:
	VarHolderImpl(const UUID& val) noexcept(std::is_nothrow_copy_constructible_v<UUID>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(UUID);
	}

	void convert(std::string& val) const override
	{
		val = _val.toString();
	}

	VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UUID& value() const
	{
		return _val;
	}

	bool isArray() const override
	{
		return false;
	}

	bool isStruct() const override
	{
		return false;
	}

	bool isInteger() const override
	{
		return false;
	}

	bool isSigned() const override
	{
		return false;
	}

	bool isNumeric() const override
	{
		return false;
	}

	bool isBoolean() const override
	{
		return false;
	}

	bool isString() const override
	{
		return false;
	}

	bool isDate() const override
	{
		return false;
	}

	bool isTime() const override
	{
		return false;
	}

	bool isDateTime() const override
	{
		return false;
	}

	bool isUUID() const override
	{
		return true;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::UUID _val;
};


using Vector = std::vector<Var>;
using Deque = std::deque<Var>;
using List = std::list<Var>;
using Array = Vector;


} // namespace Poco::Dynamic


#endif // Foundation_VarHolder_INCLUDED
