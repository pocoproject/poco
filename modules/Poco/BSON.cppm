//
// BSON.cppm
//
// C++ module file
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

module;

#ifdef ENABLE_BSON
#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/BSON/Decode.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Encode.h"
#include "Poco/BSON/Extract.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/Writer.h"
#endif

export module Poco:BSON;

export namespace Poco::BSON {
	#ifdef ENABLE_BSON
	using Poco::BSON::ArrayIndex;
	using Poco::BSON::ArrayView;
	using Poco::BSON::BSONTimestamp;
	using Poco::BSON::Binary;
	using Poco::BSON::BoundLiteral;
	using Poco::BSON::Converter;
	using Poco::BSON::Decimal128;
	using Poco::BSON::DocumentView;
	using Poco::BSON::ElementIterator;
	using Poco::BSON::ElementName;
	using Poco::BSON::ElementType;
	using Poco::BSON::ElementView;
	using Poco::BSON::Field;
	using Poco::BSON::Fields;
	using Poco::BSON::IsArrayElement;
	using Poco::BSON::IsArrayLiteral;
	using Poco::BSON::IsDocumentHandler;
	using Poco::BSON::IsDocumentLiteral;
	using Poco::BSON::IsDocumentSource;
	using Poco::BSON::IsExtractTarget;
	using Poco::BSON::IsField;
	using Poco::BSON::IsLazyValue;
	using Poco::BSON::IsProjection;
	using Poco::BSON::IsValue;
	using Poco::BSON::JavaScriptCode;
	using Poco::BSON::Literal;
	using Poco::BSON::MAX_DEPTH;
	using Poco::BSON::MAX_SIZE;
	using Poco::BSON::MIN_DOCUMENT_SIZE;
	using Poco::BSON::MIN_STRING_SIZE;
	using Poco::BSON::MaxKey;
	using Poco::BSON::MinKey;
	using Poco::BSON::NameFilter;
	using Poco::BSON::ObjectId;
	using Poco::BSON::RegularExpression;
	using Poco::BSON::SubArray;
	using Poco::BSON::SubDocument;
	using Poco::BSON::ValidateOptions;
	using Poco::BSON::ValueWriter;
	using Poco::BSON::Writer;
	using Poco::BSON::writeDocument;
	using Poco::BSON::arrayOf;
	using Poco::BSON::decode;
	using Poco::BSON::decodeTimestamp;
	using Poco::BSON::encodeTimestamp;
	using Poco::BSON::except;
	using Poco::BSON::extract;
	using Poco::BSON::field;
	using Poco::BSON::fields;
	using Poco::BSON::filtered;
	using Poco::BSON::member;
	using Poco::BSON::millisecondsFromTimestamp;
	using Poco::BSON::only;
	using Poco::BSON::timestampFromMilliseconds;
	using Poco::BSON::validate;
	using Poco::BSON::when;
	#endif
}

#ifdef ENABLE_BSON
export namespace Poco::BSON::inline Literals {
	using Poco::BSON::Literals::operator""_bson;
}
#endif
