//
// Encoder.h
//
// Library: PDF
// Package: PDFCore
// Module:  Encoder
//
// Definition of the Encoder class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PDF_Encoder_INCLUDED
#define PDF_Encoder_INCLUDED


#include "Poco/PDF/PDF.h"
#include "Poco/PDF/Resource.h"


namespace Poco::PDF {


class PDF_API Encoder: public Resource<HPDF_Encoder>
	/// Encoder class represents encoder resource.
{
public:
	enum class Type
	{
		ENCODER_TYPE_SINGLE_BYTE = 0,
			/// This encoder is an encoder for single byte characters.
		ENCODER_TYPE_DOUBLE_BYTE,
			/// This encoder is an encoder for multi byte characters.
		ENCODER_TYPE_UNINITIALIZED,
			/// This encoder is uninitialized. (May be it is an encoder for multi byte characters.)
		ENCODER_TYPE_UNKNOWN
			/// Invalid encoder.
	};	

	using enum Type;

	enum class ByteType
	{
		ENCODER_BYTE_TYPE_SINGLE,
			/// Single byte character.
		ENCODER_BYTE_TYPE_LEAD,
			/// Lead byte of a double-byte character.
		ENCODER_BYTE_TYPE_TRIAL,
			/// Trailing byte of a double-byte character.
		ENCODER_BYTE_TYPE_UNKNOWN
			/// Invalid encoder or cannot judge the byte type.
	};

	using enum ByteType;

	enum class WriteMode
	{
		WRITE_MODE_HORIZONTAL = 0,
			/// Horizontal writing mode.
		WRITE_MODE_VERTICAL
			/// Vertical writing mode;
	};

	using enum WriteMode;

	Encoder(HPDF_Doc* pPDF, const HPDF_Encoder& resource, const std::string& name = "");
		/// Creates the encoder.

	~Encoder() override;
		/// Destroys the encoder.

	[[nodiscard]] Type getType() const;
		/// Returns the type of an encoding object.

	[[nodiscard]] ByteType getByteType(const std::string& text, int index = 0) const;
		/// Returns the type of byte in the text at position index

	[[nodiscard]] WriteMode writeMode();
		/// Returns the writing mode for the encoding object.
};


} // namespace Poco::PDF


#endif // PDF_Encoder_INCLUDED
