//
// DocumentFuzz.cpp
//
// Reads arbitrary bytes as a BSON document: validates it with the default and
// the strict options, parses it, counts and finds elements, walks it with the
// iterators, and extracts and converts every element of every level to every
// type. parse() and extract() must return the same values, the iterators must
// visit the elements that forEach() visits, and a document that validate()
// accepts must read without an error and give the same bytes when its elements
// are written again. Reads fixed names with the function extract() into
// optional targets of member() and of an optional group.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Extract.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Writer.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>


using Poco::BSON::ArrayView;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Binary;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::ValidateOptions;
using Poco::BSON::Writer;
using namespace Poco::BSON::Literals;


namespace
{
	constexpr std::size_t MAX_INPUT_SIZE = 65536;
	constexpr std::size_t UUID_SIZE = 16;
	constexpr ValidateOptions STRICT_OPTIONS{.allowEmptyNames = false, .allowDollarNames = false, .allowDotNames = false};
	constexpr std::array<std::string_view, 5> NAMES_TO_FIND = {"_id", "0", "", "$set", "a.b"};


	class Fingerprint
		/// Folds what a reading of a document returns into one number, so that two
		/// readings can be compared and no read is left out by the optimizer.
	{
	public:
		Fingerprint() = default;
		Fingerprint(const Fingerprint&) = default;
		Fingerprint(Fingerprint&&) noexcept = default;
		Fingerprint& operator = (const Fingerprint&) = default;
		Fingerprint& operator = (Fingerprint&&) noexcept = default;
		~Fingerprint() = default;

		void addNumber(Poco::UInt64 number);
		void addBytes(std::string_view bytes);
		void addBytes(std::span<const unsigned char> bytes);
		void addElement(std::string_view name, ElementType type);
		[[nodiscard]] Poco::UInt64 value() const;

	private:
		static constexpr Poco::UInt64 FNV_OFFSET_BASIS = 0xcbf29ce484222325;
		static constexpr Poco::UInt64 FNV_PRIME = 0x100000001b3;

		void addByte(unsigned char byte);

		Poco::UInt64 _value = FNV_OFFSET_BASIS;
	};


	void Fingerprint::addNumber(Poco::UInt64 number)
	{
		for (std::size_t i = 0; i < sizeof(number); ++i)
			addByte(static_cast<unsigned char>(number >> (i * std::numeric_limits<unsigned char>::digits)));
	}


	void Fingerprint::addBytes(std::string_view bytes)
	{
		addNumber(bytes.size());
		for (const char byte: bytes)
			addByte(static_cast<unsigned char>(byte));
	}


	void Fingerprint::addBytes(std::span<const unsigned char> bytes)
	{
		addNumber(bytes.size());
		for (const unsigned char byte: bytes)
			addByte(byte);
	}


	void Fingerprint::addElement(std::string_view name, ElementType type)
	{
		addBytes(name);
		addNumber(static_cast<Poco::UInt64>(type));
	}


	Poco::UInt64 Fingerprint::value() const
	{
		return _value;
	}


	void Fingerprint::addByte(unsigned char byte)
	{
		_value = (_value ^ byte) * FNV_PRIME;
	}


	[[noreturn]] void fail(const char* reason)
	{
		std::cerr << reason << '\n';
		std::abort();
	}


	template <typename F>
	bool attemptReading(const F& read)
		/// Runs read and returns true, or false for the exceptions with which
		/// DocumentView and validate() answer malformed bytes and unsupported
		/// element types. Anything else is a finding.
	{
		try
		{
			read();
			return true;
		}
		catch (const Poco::DataFormatException&)
		{
		}
		catch (const Poco::NotImplementedException&)
		{
		}
		return false;
	}


	template <typename F>
	void probe(bool ownType, const F& access)
		/// Runs access, which calls a part accessor of an element: it must succeed for an
		/// element of the accessor's type and throw a BadCastException for any other.
	{
		try
		{
			access();
		}
		catch (const Poco::BadCastException&)
		{
			if (ownType)
				fail("a part accessor of the element's type throws a BadCastException");
			return;
		}
		if (!ownType)
			fail("a part accessor of another type than the element's does not throw");
	}


	template <typename T, typename F>
	void probe(const ElementView& element, bool ownType, const F& use)
		/// Calls extract<T>() on the element: it must return a value, which is passed to use,
		/// for an element of a type that T accepts, and throw a BadCastException for any other.
		/// isType<T>() must agree.
	{
		if (element.isType<T>() != ownType)
			fail("isType() and the element's type disagree");
		try
		{
			use(element.extract<T>());
		}
		catch (const Poco::BadCastException&)
		{
			if (ownType)
				fail("extract() of a type that the element has throws a BadCastException");
			return;
		}
		if (!ownType)
			fail("extract() of a type that the element does not have does not throw");
	}


	template <typename T>
	void probeConvert(const ElementView& element, bool number)
		/// Calls convert<T>() on the element: for a number it must return a value or throw a
		/// RangeException, for any other type throw a BadCastException. A value converted from
		/// an integer must equal it, and only NaN converts to NaN.
	{
		try
		{
			const T value = element.convert<T>();
			if (!number)
				fail("convert() of an element that is not a number returns a value");
			const bool nanSource = element.type() == ElementType::DOUBLE && std::isnan(element.extract<double>());
			if (std::isnan(static_cast<double>(value)) != nanSource)
				fail("convert() returns NaN for a number other than NaN, or a number for NaN");
			if constexpr (std::is_integral_v<T>)
			{
				const bool changed = element.type() == ElementType::INT32
					? !std::cmp_equal(value, element.extract<Poco::Int32>())
					: element.type() == ElementType::INT64 && !std::cmp_equal(value, element.extract<Poco::Int64>());
				if (changed)
					fail("convert() changes the value of an integer");
			}
		}
		catch (const Poco::RangeException&)
		{
			if (!number)
				fail("convert() of an element that is not a number throws a RangeException");
		}
		catch (const Poco::BadCastException&)
		{
			if (number)
				fail("convert() of a number throws a BadCastException");
		}
	}


	void convertNumber(const ElementView& element)
		/// Converts the element to every arithmetic type.
	{
		const ElementType type = element.type();
		const bool number = type == ElementType::INT32 || type == ElementType::INT64 || type == ElementType::DOUBLE;
		probeConvert<Poco::Int8>(element, number);
		probeConvert<Poco::UInt8>(element, number);
		probeConvert<Poco::Int16>(element, number);
		probeConvert<Poco::UInt16>(element, number);
		probeConvert<Poco::Int32>(element, number);
		probeConvert<Poco::UInt32>(element, number);
		probeConvert<Poco::Int64>(element, number);
		probeConvert<Poco::UInt64>(element, number);
		probeConvert<float>(element, number);
		probeConvert<double>(element, number);
	}


	bool isUUID(const ElementView& element)
		/// Returns true if extract<Poco::UUID>() accepts the element.
	{
		return element.type() == ElementType::BINARY &&
			element.binarySubtype() == Binary::SUBTYPE_UUID &&
			element.extract<std::span<const unsigned char>>().size() == UUID_SIZE;
	}


	void readValue(const ElementView& element, Fingerprint& fingerprint)
		/// Extracts the element as every type; adds what those of its type return.
	{
		const ElementType type = element.type();
		fingerprint.addElement(element.name(), type);
		probe<DocumentView>(element, type == ElementType::DOCUMENT || type == ElementType::ARRAY,
			[&](const DocumentView& document) { fingerprint.addNumber(document.size()); });
		probe<ArrayView>(element, type == ElementType::ARRAY, [&](const ArrayView& array)
		{
			if (array.document().data() != element.value().data())
				fail("extract<ArrayView>() does not return the bytes of the element");
		});
		probe<double>(element, type == ElementType::DOUBLE, [&](double value) { fingerprint.addNumber(std::bit_cast<Poco::UInt64>(value)); });
		probe<std::string_view>(element, type == ElementType::STRING, [&](std::string_view value) { fingerprint.addBytes(value); });
		probe<std::string>(element, type == ElementType::STRING, [&](const std::string& value)
		{
			if (value != element.extract<std::string_view>())
				fail("extract<std::string>() and extract<std::string_view>() differ");
		});
		probe<std::span<const unsigned char>>(element, type == ElementType::BINARY,
			[&](std::span<const unsigned char> data) { fingerprint.addBytes(data); });
		probe(type == ElementType::BINARY, [&] { fingerprint.addNumber(element.binarySubtype()); });
		probe<Binary>(element, type == ElementType::BINARY, [&](const Binary& binary)
		{
			const std::span<const unsigned char> data = element.extract<std::span<const unsigned char>>();
			if (binary.subtype() != element.binarySubtype() ||
				!std::ranges::equal(std::span(binary.buffer().begin(), binary.buffer().size()), data))
				fail("extract<Binary>() and extract<std::span<const unsigned char>>() differ");
		});
		probe<Poco::UUID>(element, isUUID(element), [&](const Poco::UUID& uuid)
		{
			std::array<char, UUID_SIZE> bytes{};
			uuid.copyTo(bytes.data());
			fingerprint.addBytes(std::string_view(bytes.data(), bytes.size()));
		});
		probe<ObjectId>(element, type == ElementType::OBJECT_ID, [&](const ObjectId& id) { fingerprint.addBytes(id.bytes()); });
		probe<bool>(element, type == ElementType::BOOLEAN, [&](bool value) { fingerprint.addNumber(value ? 1 : 0); });
		probe<Poco::Timestamp>(element, type == ElementType::DATE_TIME, [&](const Poco::Timestamp& dateTime)
		{
			fingerprint.addNumber(static_cast<Poco::UInt64>(Poco::BSON::Impl::loadInt64(element.value().data())));
			fingerprint.addNumber(static_cast<Poco::UInt64>(dateTime.epochMicroseconds()));
			if (element.convert<Poco::DateTime>().timestamp() != dateTime)
				fail("convert<Poco::DateTime>() and extract<Poco::Timestamp>() differ");
		});
		probe(type == ElementType::REGEX, [&] { fingerprint.addBytes(element.regexPattern()); });
		probe(type == ElementType::REGEX, [&] { fingerprint.addBytes(element.regexOptions()); });
		probe<RegularExpression>(element, type == ElementType::REGEX, [&](const RegularExpression& regex)
		{
			if (regex.getPattern() != element.regexPattern() || regex.getOptions() != element.regexOptions())
				fail("extract<RegularExpression>() and the part accessors differ");
		});
		probe<JavaScriptCode>(element, type == ElementType::JAVASCRIPT, [&](const JavaScriptCode& code) { fingerprint.addBytes(code.getCode()); });
		probe<Poco::Int32>(element, type == ElementType::INT32, [&](Poco::Int32 value) { fingerprint.addNumber(static_cast<Poco::UInt64>(value)); });
		probe<BSONTimestamp>(element, type == ElementType::TIMESTAMP, [&](const BSONTimestamp& timestamp)
		{
			fingerprint.addNumber(static_cast<Poco::UInt64>(timestamp.ts.epochMicroseconds()));
			fingerprint.addNumber(static_cast<Poco::UInt64>(timestamp.inc));
		});
		probe<Poco::Int64>(element, type == ElementType::INT64, [&](Poco::Int64 value) { fingerprint.addNumber(static_cast<Poco::UInt64>(value)); });
		probe<Decimal128>(element, type == ElementType::DECIMAL128, [&](const Decimal128& decimal)
		{
			fingerprint.addNumber(decimal.low());
			fingerprint.addNumber(decimal.high());
		});
		probe<MinKey>(element, type == ElementType::MIN_KEY, [](MinKey) {});
		probe<MaxKey>(element, type == ElementType::MAX_KEY, [](MaxKey) {});
		convertNumber(element);
	}


	bool sameElement(const ElementView& first, const ElementView& second)
		/// Returns true if both are the same element of the same bytes.
	{
		return first.type() == second.type() &&
			first.name().data() == second.name().data() &&
			first.name().size() == second.name().size() &&
			first.value().data() == second.value().data() &&
			first.value().size() == second.value().size();
	}


	void walkWithIterators(const DocumentView& document)
		/// Checks that the iterators visit the elements that forEach() visits, and throw
		/// at the element where it throws.
	{
		std::vector<ElementView> visited;
		const bool all = attemptReading([&] { document.forEach([&visited](const ElementView& element) { visited.push_back(element); }); });
		std::size_t index = 0;
		const bool walked = attemptReading([&]
		{
			for (const ElementView element: document)
			{
				if (index >= visited.size() || !sameElement(element, visited[index]))
					fail("the iterators and forEach() visit different elements");
				++index;
			}
		});
		if (walked != all || index != visited.size())
			fail("the iterators and forEach() read a different number of elements");
	}


	std::size_t readElements(const DocumentView& document, int depth, Fingerprint& fingerprint)
		/// Calls readValue() for every element of the document and of the documents
		/// and arrays in it, down to MAX_DEPTH levels as parse() does; returns the
		/// number of elements of the document.
	{
		walkWithIterators(document);
		std::size_t count = 0;
		document.forEach([depth, &fingerprint, &count](const ElementView& element)
		{
			++count;
			readValue(element, fingerprint);
			const bool nested = element.type() == ElementType::DOCUMENT || element.type() == ElementType::ARRAY;
			if (nested && depth < Poco::BSON::MAX_DEPTH)
				readElements(element.extract<DocumentView>(), depth + 1, fingerprint);
		});
		return count;
	}


	class FingerprintHandler
		/// A DocumentView::parse() handler that adds what it receives to its
		/// fingerprint as readValue() adds what the accessors return. It is the
		/// handler of the nested documents and arrays as well.
	{
	public:
		FingerprintHandler() = default;
		FingerprintHandler(const FingerprintHandler&) = delete;
		FingerprintHandler(FingerprintHandler&&) = delete;
		FingerprintHandler& operator = (const FingerprintHandler&) = delete;
		FingerprintHandler& operator = (FingerprintHandler&&) = delete;
		~FingerprintHandler() = default;

		void onDouble(std::string_view name, double value);
		void onString(std::string_view name, std::string_view value);
		void onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype);
		void onBool(std::string_view name, bool value);
		void onDateTime(std::string_view name, Poco::Int64 milliseconds);
		void onNull(std::string_view name);
		void onInt32(std::string_view name, Poco::Int32 value);
		void onInt64(std::string_view name, Poco::Int64 value);
		void onOther(const ElementView& element);
		[[nodiscard]] FingerprintHandler& beginDocument(std::string_view name, const DocumentView& document);
		void endDocument(std::string_view, FingerprintHandler&);
		[[nodiscard]] FingerprintHandler& beginArray(std::string_view name, const ArrayView& array);
		void endArray(std::string_view, FingerprintHandler&);

		[[nodiscard]] const Fingerprint& fingerprint() const;

	private:
		Fingerprint _fingerprint;
	};


	void FingerprintHandler::onDouble(std::string_view name, double value)
	{
		_fingerprint.addElement(name, ElementType::DOUBLE);
		_fingerprint.addNumber(std::bit_cast<Poco::UInt64>(value));
	}


	void FingerprintHandler::onString(std::string_view name, std::string_view value)
	{
		_fingerprint.addElement(name, ElementType::STRING);
		_fingerprint.addBytes(value);
	}


	void FingerprintHandler::onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype)
	{
		_fingerprint.addElement(name, ElementType::BINARY);
		_fingerprint.addBytes(data);
		_fingerprint.addNumber(subtype);
		if (subtype == Binary::SUBTYPE_UUID && data.size() == UUID_SIZE)
			_fingerprint.addBytes(data);
	}


	void FingerprintHandler::onBool(std::string_view name, bool value)
	{
		_fingerprint.addElement(name, ElementType::BOOLEAN);
		_fingerprint.addNumber(value ? 1 : 0);
	}


	void FingerprintHandler::onDateTime(std::string_view name, Poco::Int64 milliseconds)
	{
		_fingerprint.addElement(name, ElementType::DATE_TIME);
		_fingerprint.addNumber(static_cast<Poco::UInt64>(milliseconds));
		_fingerprint.addNumber(static_cast<Poco::UInt64>(Poco::BSON::timestampFromMilliseconds(milliseconds).epochMicroseconds()));
	}


	void FingerprintHandler::onNull(std::string_view name)
	{
		_fingerprint.addElement(name, ElementType::NULL_VALUE);
	}


	void FingerprintHandler::onInt32(std::string_view name, Poco::Int32 value)
	{
		_fingerprint.addElement(name, ElementType::INT32);
		_fingerprint.addNumber(static_cast<Poco::UInt64>(value));
	}


	void FingerprintHandler::onInt64(std::string_view name, Poco::Int64 value)
	{
		_fingerprint.addElement(name, ElementType::INT64);
		_fingerprint.addNumber(static_cast<Poco::UInt64>(value));
	}


	void FingerprintHandler::onOther(const ElementView& element)
	{
		readValue(element, _fingerprint);
	}


	FingerprintHandler& FingerprintHandler::beginDocument(std::string_view name, const DocumentView& document)
	{
		_fingerprint.addElement(name, ElementType::DOCUMENT);
		_fingerprint.addNumber(document.size());
		return *this;
	}


	void FingerprintHandler::endDocument(std::string_view, FingerprintHandler&)
	{
	}


	FingerprintHandler& FingerprintHandler::beginArray(std::string_view name, const ArrayView& array)
	{
		_fingerprint.addElement(name, ElementType::ARRAY);
		_fingerprint.addNumber(array.document().size());
		return *this;
	}


	void FingerprintHandler::endArray(std::string_view, FingerprintHandler&)
	{
	}


	const Fingerprint& FingerprintHandler::fingerprint() const
	{
		return _fingerprint;
	}


	void findNames(const DocumentView& document)
		/// Checks that find() returns the first element of a name, for the names of
		/// NAMES_TO_FIND and the name of the last element, and no element for a name
		/// that no element has.
	{
		std::array<std::string_view, NAMES_TO_FIND.size() + 1> names{};
		std::ranges::copy(NAMES_TO_FIND, names.begin());
		document.forEach([&names](const ElementView& element) { names.back() = element.name(); });

		std::array<const char*, names.size()> firstMatches{};
		document.forEach([&names, &firstMatches](const ElementView& element)
		{
			for (std::size_t i = 0; i < names.size(); ++i)
			{
				if (firstMatches[i] == nullptr && element.name() == names[i])
					firstMatches[i] = element.name().data();
			}
		});

		for (std::size_t i = 0; i < names.size(); ++i)
		{
			const std::optional<ElementView> element = document.find(names[i]);
			if (element.has_value() != (firstMatches[i] != nullptr))
				fail("find() and forEach() disagree whether an element has the name");
			if (element.has_value() && element->name().data() != firstMatches[i])
				fail("find() does not return the first element of the name");
		}
	}


	void writeAgain(const DocumentView& document)
		/// Writes every element of the document into a new document, which must
		/// have the same bytes.
	{
		Writer writer;
		const std::size_t start = writer.beginDocument();
		document.forEach([&writer](const ElementView& element) { writer.appendElement(element.name(), element); });
		writer.endDocument(start);
		if (!std::ranges::equal(writer.bytes(), document.bytes()))
			fail("the elements of a document written again give other bytes");
	}


	template <typename F>
	void attemptExtract(const F& read)
		/// Runs read, which calls extract(): it must return or throw for malformed bytes, a member
		/// of another type, a number out of range or a missing member.
	{
		try
		{
			read();
		}
		catch (const Poco::DataFormatException&)
		{
		}
		catch (const Poco::NotImplementedException&)
		{
		}
		catch (const Poco::BadCastException&)
		{
		}
		catch (const Poco::RangeException&)
		{
		}
		catch (const Poco::NotFoundException&)
		{
		}
	}


	template <typename T>
	void extractOptional(const DocumentView& document, std::string_view name)
		/// Reads the member name with extract() into a std::optional<T> target.
	{
		std::optional<T> target;
		attemptExtract([&] { Poco::BSON::extract(document, R"({?})"_bson(Poco::BSON::member(name, target))); });
	}


	void extractNames(const DocumentView& document)
		/// Reads the names of NAMES_TO_FIND with extract() into optional ElementView targets,
		/// which must hold the elements that find() returns, except null ones, which reset them;
		/// then each into an optional target of another type, and members of the sub-document "a"
		/// through an optional group.
	{
		std::array<std::optional<ElementView>, NAMES_TO_FIND.size()> elements;
		const bool extracted = attemptReading([&]
		{
			[&]<std::size_t... I>(std::index_sequence<I...>)
			{
				Poco::BSON::extract(document, R"({?, ?, ?, ?, ?})"_bson(Poco::BSON::member(NAMES_TO_FIND[I], elements[I])...));
			}(std::make_index_sequence<NAMES_TO_FIND.size()>());
		});
		if (extracted)
		{
			for (std::size_t i = 0; i < NAMES_TO_FIND.size(); ++i)
			{
				std::optional<ElementView> found = document.find(NAMES_TO_FIND[i]);
				if (found.has_value() && found->type() == ElementType::NULL_VALUE)
					found.reset();
				if (found.has_value() != elements[i].has_value() || (found.has_value() && !sameElement(*found, *elements[i])))
					fail("extract() and find() return different elements");
			}
		}

		for (const std::string_view name: NAMES_TO_FIND)
		{
			extractOptional<std::string>(document, name);
			extractOptional<Poco::Int64>(document, name);
			extractOptional<double>(document, name);
			extractOptional<float>(document, name);
			extractOptional<bool>(document, name);
			extractOptional<std::vector<Poco::Int32>>(document, name);
			extractOptional<std::vector<unsigned char>>(document, name);
			extractOptional<std::chrono::sys_time<std::chrono::nanoseconds>>(document, name);
			extractOptional<DocumentView>(document, name);
		}

		std::optional<std::string_view> inner;
		std::optional<float> innerNumber;
		attemptExtract([&] { Poco::BSON::extract(document, R"({"a": {"a": ?}})"_bson(inner)); });
		attemptExtract([&] { Poco::BSON::extract(document, R"({"a": {?}})"_bson(Poco::BSON::member("0", innerNumber))); });
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	std::optional<DocumentView> document;
	try
	{
		document.emplace(reinterpret_cast<const char*>(data), size);
	}
	catch (const Poco::DataFormatException&)
	{
		return 0;
	}

	const bool valid = attemptReading([&] { Poco::BSON::validate(*document); });
	const bool strictlyValid = attemptReading([&] { Poco::BSON::validate(*document, STRICT_OPTIONS); });
	if (strictlyValid && !valid)
		fail("validate() accepts with the strict options a document that it rejects with the default options");

	FingerprintHandler handler;
	const bool parsed = attemptReading([&] { document->parse(handler); });

	Fingerprint accessed;
	std::size_t elements = 0;
	const bool read = attemptReading([&] { elements = readElements(*document, 0, accessed); });

	std::size_t counted = 0;
	const bool countedAll = attemptReading([&] { counted = document->count(); });
	const bool searched = attemptReading([&] { findNames(*document); });
	extractNames(*document);

	if (valid && !(parsed && read && countedAll && searched))
		fail("validate() accepts a document that parse(), count(), find() or the accessors reject");
	if (valid)
		writeAgain(*document);
	if (parsed && read && handler.fingerprint().value() != accessed.value())
		fail("parse() and the accessors return different values");
	if (read && countedAll && counted != elements)
		fail("count() and forEach() find a different number of elements");

	return 0;
}
