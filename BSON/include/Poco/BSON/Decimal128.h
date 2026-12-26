//
// Decimal128.h
//
// Library: BSON
// Package: BSON
// Module:  Decimal128
//
// Definition of the Decimal128 BSON value type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Decimal128_INCLUDED
#define BSON_Decimal128_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/SharedPtr.h"
#include <string>


namespace Poco::BSON {


// BSON Decimal128 specification:
//   https://github.com/mongodb/specifications/blob/master/source/bson-decimal128/decimal128.md
//
// Encoding (IEEE 754-2008 BID format):
//   bit 127        : sign
//   bits 126..0    : combination field + biased exponent + coefficient
//
//   If bits 126..125 are not both 1:
//     biased exponent = bits 126..113 (14 bits)
//     coefficient     = bits 112..0   (113-bit unsigned integer)
//   If bits 126..125 are both 1 and bits 124..123 are not both 1:
//     biased exponent = bits 124..111 (14 bits)
//     coefficient     = 0b100 || bits 110..0 (114 bits, but limited to <= 10^34 - 1)
//   If bits 126..123 are all 1:
//     bit 122 = 1 -> NaN; bit 122 = 0 -> Infinity
//
// Exponent bias = 6176. Maximum 34 significant decimal digits.


class PocoBSON_API Decimal128
	/// Represents an IEEE 754-2008 decimal128 floating-point value (BSON
	/// TypeId 0x13, available since MongoDB 3.4). Used wherever exact decimal
	/// representation matters -- currency, ledger entries, scientific data --
	/// since binary double cannot represent 0.1 exactly.
	///
	/// Storage is two Poco::UInt64 halves matching the BSON wire format
	/// (16 bytes, little-endian, low half first then high half). The class
	/// supports BSON serialization, canonical string conversion per
	/// IEEE 754-2008 Section 5.12.4, parsing simple decimal literals, and
	/// equality comparison. It does not implement decimal arithmetic; users
	/// who need to operate on values are expected to round-trip through
	/// std::string or use an external decimal-arithmetic library.
{
public:
	using Ptr = Poco::SharedPtr<Decimal128>;

	Decimal128();
		/// Creates a Decimal128 representing positive zero (0E0).

	Decimal128(Poco::UInt64 low, Poco::UInt64 high);
		/// Creates a Decimal128 from the raw 128 bits, expressed as low and
		/// high 64-bit halves matching the on-wire layout.

	~Decimal128() = default;

	[[nodiscard]] Poco::UInt64 low() const noexcept;
	[[nodiscard]] Poco::UInt64 high() const noexcept;

	[[nodiscard]] bool isNaN() const noexcept;
	[[nodiscard]] bool isInfinite() const noexcept;
	[[nodiscard]] bool isNegative() const noexcept;
		/// Includes -0, -Inf and -NaN.

	[[nodiscard]] std::string toString() const;
		/// Returns the canonical decimal string per IEEE 754-2008 Section
		/// 5.12.4: special values render as "NaN", "Infinity", "-Infinity";
		/// finite values render in scientific or non-scientific notation
		/// depending on the adjusted exponent.

	bool operator == (const Decimal128& other) const noexcept;
	bool operator != (const Decimal128& other) const noexcept;

	static Decimal128 fromString(const std::string& s);
		/// Parses a decimal string into a Decimal128, as the BSON Decimal128
		/// specification requires. Accepts the forms produced by toString():
		/// "NaN", "Infinity" and "Inf" in any case and with an optional sign,
		/// and finite decimal literals with optional sign, optional fractional
		/// part, and optional exponent ("E"/"e" prefix).
		///
		/// An exponent outside the decimal128 range is clamped where the value
		/// stays exact: zeros are appended to the coefficient or trailing zeros
		/// removed from it, and a zero takes the nearest exponent in range.
		/// Trailing zeros beyond 34 significant digits are removed as well.
		///
		/// Throws Poco::SyntaxException on malformed input, and
		/// Poco::RangeException when the value cannot be stored without
		/// rounding or is too large.

	static Decimal128 positiveZero();
	static Decimal128 negativeZero();
	static Decimal128 positiveInfinity();
	static Decimal128 negativeInfinity();
	static Decimal128 nan();

	static constexpr int EXPONENT_BIAS        = 6176;
	static constexpr int EXPONENT_MIN         = -EXPONENT_BIAS;
	static constexpr int EXPONENT_MAX         = 6111;
	static constexpr int MAX_DIGITS           = 34;
	static constexpr int EXPONENT_SHIFT       = 49; /// The position of the biased exponent in the high half.
	static constexpr int LARGE_EXPONENT_SHIFT = 47; /// The same in the large-coefficient form.

	static constexpr Poco::UInt64 EXPONENT_MASK          = 0x3FFF; /// The biased exponent after the shift.
	static constexpr Poco::UInt64 COEFFICIENT_HIGH_MASK  = (static_cast<Poco::UInt64>(1) << EXPONENT_SHIFT) - 1;
	static constexpr Poco::UInt64 LARGE_COEFFICIENT_MASK = 0x6000000000000000; /// Both bits set: the large-coefficient form.
	static constexpr Poco::UInt64 SPECIAL_MASK           = 0x7C00000000000000; /// The bits that tell Infinity and NaN.
	static constexpr Poco::UInt64 SIGN_MASK              = 0x8000000000000000;
	static constexpr Poco::UInt64 ZERO_HIGH              = static_cast<Poco::UInt64>(EXPONENT_BIAS) << EXPONENT_SHIFT;
		/// The high half of 0E0.
	static constexpr Poco::UInt64 INFINITY_HIGH          = 0x7800000000000000;
	static constexpr Poco::UInt64 NAN_HIGH               = 0x7C00000000000000;

private:
	Poco::UInt64 _low;
	Poco::UInt64 _high;
};


//
// inlines
//
inline Poco::UInt64 Decimal128::low() const noexcept
{
	return _low;
}


inline Poco::UInt64 Decimal128::high() const noexcept
{
	return _high;
}


inline bool Decimal128::operator == (const Decimal128& other) const noexcept
{
	return _low == other._low && _high == other._high;
}


inline bool Decimal128::operator != (const Decimal128& other) const noexcept
{
	return !(*this == other);
}


} // namespace Poco::BSON


//
// VarHolderImpl<Decimal128>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::Decimal128>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a Decimal128
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<Decimal128>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_Decimal128_INCLUDED
