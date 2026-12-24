//
// Document.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Document
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/BSON/Format.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <ostream>
#include <span>
#include <sstream>
#include <string_view>
#include <utility>


namespace Poco::MongoDB {


namespace {


constexpr int BSON_MAX_DEPTH = Poco::BSON::MAX_DEPTH;


// Below this size a linear scan for a name is faster than the index, whose nodes
// cost an allocation each; above it addElement() keeps the index current, so that
// building large arrays is not quadratic.
constexpr std::size_t MAX_LINEAR_SCAN_ELEMENTS = 64;


[[nodiscard]] Int32 readDocumentSize(BinaryReader& reader, Int32 maxSize)
{
	Int32 size = 0;
	reader >> size;
	if (!reader.good())
		throw DataFormatException("Truncated BSON document");
	if (size < BSON_MIN_DOCUMENT_SIZE)
		throw DataFormatException("Invalid BSON document size: " + std::to_string(size));
	if (size > maxSize)
	{
		throw DataFormatException("BSON document size " + std::to_string(size) +
			" exceeds the " + std::to_string(maxSize) + " bytes available");
	}
	return size;
}


[[noreturn]] void throwReadTooDeep()
{
	throw DataFormatException("BSON document nesting exceeds " + std::to_string(BSON_MAX_DEPTH) + " levels");
}


[[nodiscard]] Int64 int64FromDouble(std::string_view name, double value)
	/// Returns value, truncated; throws RangeException for NaN and values outside the range of Int64.
{
	// -2^63 is exact in a double; the negated comparison rejects NaN.
	constexpr double LOWER = static_cast<double>(std::numeric_limits<Int64>::min());
	if (!(value >= LOWER && value < -LOWER))
		throw Poco::RangeException("BSON element " + std::string(name) + " value " + Poco::NumberFormatter::format(value) + " is outside the range of Int64");
	return static_cast<Int64>(value);
}


[[nodiscard]] Document::Ptr nestedDocument(const Element& element)
	/// Returns the document or array that element holds, or null if it holds none.
{
	if (element.type() == ElementTraits<Document::Ptr>::TypeId)
		return static_cast<const ConcreteElement<Document::Ptr>&>(element).value();
	if (element.type() == ElementTraits<Array::Ptr>::TypeId)
		return static_cast<const ConcreteElement<Array::Ptr>&>(element).value();
	return nullptr;
}


constexpr UInt64 BYTE_ONES = 0x0101010101010101ULL;
constexpr UInt64 BYTE_HIGH_BITS = 0x8080808080808080ULL;
constexpr unsigned char CONTROL_CHARACTERS_END = 0x20;


[[nodiscard]] constexpr bool hasByteBelow(UInt64 word, UInt64 limit)
	/// Returns true if one of the eight bytes of word is below limit, which is at most 0x80.
{
	return ((word - BYTE_ONES*limit) & ~word & BYTE_HIGH_BITS) != 0;
}


[[nodiscard]] constexpr bool hasByte(UInt64 word, unsigned char value)
	/// Returns true if one of the eight bytes of word is value.
{
	return hasByteBelow(word ^ (BYTE_ONES*value), 1);
}


[[nodiscard]] bool needsEscape(std::string_view text)
	/// Returns true if text has a character that ElementTraits<std::string>::toString()
	/// escapes: '"', '\' or a control character.
{
	// Eight bytes at a time: toString() calls this for the name of every element.
	while (text.size() >= sizeof(UInt64))
	{
		UInt64 word = 0;
		std::memcpy(&word, text.data(), sizeof(word));
		if (hasByteBelow(word, CONTROL_CHARACTERS_END) || hasByte(word, '"') || hasByte(word, '\\'))
			return true;
		text.remove_prefix(sizeof(word));
	}
	return std::ranges::any_of(text, [](unsigned char c) { return c < CONTROL_CHARACTERS_END || c == '"' || c == '\\'; });
}


void writeName(std::ostream& ostr, const std::string& name)
	/// Writes the name of an element as a JSON string.
{
	if (needsEscape(name))
	{
		ostr << ElementTraits<std::string>::toString(name);
		return;
	}
	// Unformatted output, without a copy of the name.
	ostr.put('"');
	ostr.write(name.data(), static_cast<std::streamsize>(name.size()));
	ostr.put('"');
}


} // namespace


Document::Document() = default;


Document::Document(const Document& other):
	_elements(other._elements),
	_elementSet(other._elementSet),
	_elementSetValid(other._elementSetValid)
{
	// The bytes that other keeps after its level is made are kept for its own views only.
	if (other.isEncoded())
	{
		_buffer = other._buffer;
		_offset = other._offset;
		_size = other._size;
		_count = other._count;
		_depthBound = other._depthBound;
		_handedOut = other._handedOut;
	}
}


Document::Document(Document&& other) noexcept:
	_elements(std::move(other._elements)),
	_elementSet(std::move(other._elementSet)),
	_elementSetValid(other._elementSetValid),
	_buffer(std::move(other._buffer)),
	_levelBuilt(other._levelBuilt),
	_offset(other._offset),
	_size(other._size),
	_count(other._count),
	_depthBound(other._depthBound),
	_index(std::move(other._index)),
	_handedOut(std::move(other._handedOut))
{
	// A moved-from set is not guaranteed to be empty.
	other.clear();
}


Document::Document(std::shared_ptr<const Poco::Buffer<char>> buffer, Poco::UInt32 offset, int depthBound):
	_buffer(std::move(buffer)),
	_offset(offset),
	_depthBound(depthBound)
{
	if (_depthBound < 0)
		throwReadTooDeep();
	const BSON::DocumentView view(_buffer->begin() + _offset, _buffer->size() - _offset);
	_size = static_cast<Poco::UInt32>(view.size());
	// count() checks every element.
	_count = static_cast<Poco::UInt32>(view.count());
}


Document::~Document() = default;


Document& Document::operator = (const Document& other)
{
	Document copy(other);
	swap(copy);
	return *this;
}


Document& Document::operator = (Document&& other) noexcept
{
	Document moved(std::move(other));
	swap(moved);
	return *this;
}


void Document::swap(Document& other) noexcept
{
	_elements.swap(other._elements);
	_elementSet.swap(other._elementSet);
	std::swap(_elementSetValid, other._elementSetValid);
	_buffer.swap(other._buffer);
	std::swap(_levelBuilt, other._levelBuilt);
	std::swap(_offset, other._offset);
	std::swap(_size, other._size);
	std::swap(_count, other._count);
	std::swap(_depthBound, other._depthBound);
	_index.swap(other._index);
	_handedOut.swap(other._handedOut);
}


void Document::clear() noexcept
{
	_elements.clear();
	_elementSet.clear();
	_elementSetValid = false;
	std::vector<HandedOut>().swap(_handedOut);
	releaseBytes();
	_depthBound = BSON_MAX_DEPTH;
}


void Document::elementNames(std::vector<std::string>& keys) const
{
	keys.reserve(keys.size() + size());
	if (isEncoded())
	{
		for (const BSON::ElementView element: encodedView())
			keys.emplace_back(element.name());
		return;
	}
	for (const auto& elem : _elements)
	{
		keys.push_back(elem->name());
	}
}


bool Document::exists(const std::string& name) const noexcept
{
	if (isEncoded())
	{
		// Without allocating: the index is used only if it is there.
		if (_index != nullptr && !_index->byName.empty())
			return findIndexed(name).has_value();
		return encodedView().find(name).has_value();
	}
	return std::ranges::any_of(_elements, ElementFindByName(name));
}


const Document::LinearContainer& Document::elements() const
{
	if (isEncoded())
		buildLevel();
	return _elements;
}


Array& Document::addNewArray(const std::string& name)
{
	Array::Ptr newArray = new Array();
	add(name, newArray);
	return *newArray;
}


void Document::rebuildElementSet() const
{
	_elementSet.clear();
	for (const auto& elem : _elements)
	{
		_elementSet.insert(elem);
	}
	_elementSetValid = true;
}


Element::Ptr Document::get(const std::string& name) const
{
	if (isEncoded())
		buildLevel();
	if (_elements.size() < MAX_LINEAR_SCAN_ELEMENTS)
	{
		const auto it = std::find_if(_elements.begin(), _elements.end(), ElementFindByName(name));
		return it != _elements.end() ? *it : nullptr;
	}
	if (!_elementSetValid)
	{
		rebuildElementSet();
	}
	auto it = _elementSet.find(name);
	if (it == _elementSet.end())
		return nullptr;
	return *it;
}


Int64 Document::getInteger(const std::string& name) const
{
	if (isEncoded())
		return integerValue(encodedElement(name), name);

	Element::Ptr element = get(name);
	if (element.isNull()) throw Poco::NotFoundException(name);

	if (ElementTraits<double>::TypeId == element->type())
	{
		// Type is already verified, static_cast is safe and ~10x faster than dynamic_cast
		auto* concrete = static_cast<ConcreteElement<double>*>(element.get());
		return int64FromDouble(name, concrete->value());
	}
	else if (ElementTraits<Int32>::TypeId == element->type())
	{
		auto* concrete = static_cast<ConcreteElement<Int32>*>(element.get());
		return concrete->value();
	}
	else if (ElementTraits<Int64>::TypeId == element->type())
	{
		auto* concrete = static_cast<ConcreteElement<Int64>*>(element.get());
		return concrete->value();
	}
	throw Poco::BadCastException("Invalid type mismatch!");
}


void Document::read(BinaryReader& reader)
{
	(void) read(reader, MAX_MESSAGE_SIZE_BYTES);
}


Int32 Document::read(BinaryReader& reader, Int32 maxSize)
{
	// BSON is little-endian; the reader's byte order is not used, as in write().
	BinaryReader le(reader.stream(), BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	const Int32 size = readDocumentSize(le, maxSize);
	auto bytes = std::make_shared<Poco::Buffer<char>>(static_cast<std::size_t>(size));
	char* pElements = BSON::Impl::storeLittleEndian(bytes->begin(), size);
	le.readRaw(pElements, static_cast<std::streamsize>(size - BSON::Impl::INT32_SIZE));
	if (!le.good())
		throw DataFormatException("Truncated BSON document");

	Document document(std::move(bytes), 0, BSON_MAX_DEPTH);
	if (empty())
	{
		*this = std::move(document);
		return size;
	}

	LinearContainer elements = document.readElements();
	detachBytes();
	_elements.reserve(_elements.size() + elements.size());
	_elements.insert(_elements.end(), elements.begin(), elements.end());
	_elementSetValid = false;
	return size;
}


Int64 Document::integerValue(const std::optional<BSON::ElementView>& element, const std::string& name)
{
	if (!element.has_value())
		throw Poco::NotFoundException(name);
	switch (element->type())
	{
	case BSON::ElementType::DOUBLE:
		return int64FromDouble(name, element->extract<double>());
	case BSON::ElementType::INT32:
		return element->extract<Int32>();
	case BSON::ElementType::INT64:
		return element->extract<Int64>();
	default:
		throw Poco::BadCastException("Invalid type mismatch!");
	}
}


BSON::DocumentView Document::encodedView() const
{
	return BSON::DocumentView(_buffer->begin() + _offset, _size);
}


const Document::LinearContainer& Document::readableElements(LinearContainer& scratch) const
{
	if (!isEncoded())
		return _elements;
	scratch = readElements();
	return scratch;
}


// T is not constrained: compilers differ in whether an exported symbol name contains the constraint.
template<typename T>
std::optional<T> Document::decode(const BSON::ElementView& element)
{
	if constexpr (std::same_as<T, NullValue>)
	{
		if (element.type() != BSON::ElementType::NULL_VALUE)
			return std::nullopt;
		// The value that the Element of a null holds.
		return NullValue(0);
	}
	else
	{
		if (!element.isType<T>())
			return std::nullopt;
		return element.extract<T>();
	}
}


template MongoDB_API std::optional<double> Document::decode<double>(const BSON::ElementView& element);
template MongoDB_API std::optional<std::string> Document::decode<std::string>(const BSON::ElementView& element);
template MongoDB_API std::optional<std::string_view> Document::decode<std::string_view>(const BSON::ElementView& element);
template MongoDB_API std::optional<bool> Document::decode<bool>(const BSON::ElementView& element);
template MongoDB_API std::optional<Int32> Document::decode<Int32>(const BSON::ElementView& element);
template MongoDB_API std::optional<Int64> Document::decode<Int64>(const BSON::ElementView& element);
template MongoDB_API std::optional<Poco::Timestamp> Document::decode<Poco::Timestamp>(const BSON::ElementView& element);
template MongoDB_API std::optional<BSONTimestamp> Document::decode<BSONTimestamp>(const BSON::ElementView& element);
template MongoDB_API std::optional<NullValue> Document::decode<NullValue>(const BSON::ElementView& element);
template MongoDB_API std::optional<BSON::MinKey> Document::decode<BSON::MinKey>(const BSON::ElementView& element);
template MongoDB_API std::optional<BSON::MaxKey> Document::decode<BSON::MaxKey>(const BSON::ElementView& element);


void Document::releaseBytes() noexcept
{
	poco_assert_dbg (_handedOut.empty());
	_buffer.reset();
	_levelBuilt = false;
	_offset = 0;
	_size = 0;
	_count = 0;
	_index.reset();
}


void Document::detachBytes()
{
	if (isEncoded())
		buildLevel();
	releaseBytes();
}


void Document::ownBytes()
{
	if (isEncoded())
	{
		// A document handed out may hold other bytes.
		if (_handedOut.empty() && _offset == 0 && _size == _buffer->size() && _buffer.use_count() == 1)
			return;
		auto bytes = std::make_shared<Poco::Buffer<char>>(_size);
		std::copy_n(_buffer->begin() + _offset, _size, bytes->begin());
		moveToBytes(bytes, _offset);
		return;
	}
	releaseBytes();
	for (const auto& element: _elements)
	{
		if (Document::Ptr document = nestedDocument(*element); document != nullptr)
			document->ownBytes();
	}
}


void Document::moveToBytes(const std::shared_ptr<const Poco::Buffer<char>>& bytes, Poco::UInt32 start)
{
	const std::shared_ptr<const Poco::Buffer<char>> previous = std::exchange(_buffer, bytes);
	_offset -= start;
	// Its views refer to the previous bytes.
	_index.reset();
	for (HandedOut& handed: _handedOut)
	{
		Document* pDocument = handed.document.get();
		// Documents that share the objects they handed out reach the same one more than once.
		if (pDocument == nullptr || pDocument->_buffer == bytes)
			continue;
		// A caller may have changed it, given it its own bytes or assigned another document to it.
		if (pDocument->isEncoded() && pDocument->_buffer == previous && pDocument->_offset >= start &&
			pDocument->_offset - start + pDocument->_size <= bytes->size())
			pDocument->moveToBytes(bytes, start);
		else
			pDocument->ownBytes();
	}
}


std::string Document::toString(int indent) const
{
	LinearContainer scratch;
	const LinearContainer& elements = readableElements(scratch);

	std::ostringstream oss;
	oss << '{';

	if (indent > 0) oss << std::endl;

	for (auto it = elements.begin(); it != elements.end(); ++it)
	{
		if (it != elements.begin())
		{
			oss << ',';
			if (indent > 0) oss << std::endl;
		}

		if (indent > 0)
		{
			const std::string indentStr(indent, ' ');
			oss << indentStr;
		}

		const auto& element = *it;
		writeName(oss, element->name());
		oss << (indent > 0  ? " : " : ":");

		oss << element->toString(indent > 0 ? indent + 2 : 0);
	}

	if (indent > 0)
	{
		oss << std::endl;
		if (indent >= 2) indent -= 2;

		const std::string indentStr(indent, ' ');
		oss << indentStr;
	}

	oss << '}';

	return oss.str();
}


void Document::write(BinaryWriter& writer) const
{
	BSON::Writer bsonWriter;
	write(bsonWriter);
	const std::span<const char> bytes = bsonWriter.bytes();
	writer.writeRaw(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}


void Document::reserve(std::size_t size)
{
	if (isEncoded())
		buildLevel();
	_elements.reserve(size);
	// Note: std::set doesn't support reserve()
}


Document& Document::addElement(Element::Ptr element)
{
	detachBytes();
	const std::string& name = element->name();

	if (_elements.size() < MAX_LINEAR_SCAN_ELEMENTS)
	{
		auto it = std::find_if(_elements.begin(), _elements.end(), ElementFindByName(name));
		if (it != _elements.end())
			*it = element;
		else
			_elements.push_back(element);

		// Invalidate set - will be rebuilt lazily on first get()
		_elementSetValid = false;
		return *this;
	}

	if (!_elementSetValid)
		rebuildElementSet();
	auto it = _elementSet.find(name);
	// Stays invalid if an allocation below throws, so that get() rebuilds the set.
	_elementSetValid = false;
	if (it != _elementSet.end())
	{
		auto pos = std::find(_elements.begin(), _elements.end(), *it);
		if (pos != _elements.end())
			*pos = element;
		else
			_elements.push_back(element);
		_elementSet.erase(it);
	}
	else
	{
		_elements.push_back(element);
	}
	_elementSet.insert(element);
	_elementSetValid = true;
	return *this;
}


bool Document::remove(const std::string& name)
{
	if (isEncoded())
		buildLevel();
	// Linear scan to find element
	auto it = std::find_if(_elements.begin(), _elements.end(), ElementFindByName(name));
	if (it == _elements.end())
		return false;
	releaseBytes();

	if (_elementSetValid)
	{
		// Keeping the index current is cheaper than rebuilding it for every removal.
		// A document read from a stream may hold a name twice; the index then
		// has to point at the remaining occurrence.
		const auto indexed = _elementSet.find(name);
		if (indexed != _elementSet.end())
			_elementSet.erase(indexed);
		const auto next = std::find_if(it + 1, _elements.end(), ElementFindByName(name));
		if (next != _elements.end())
			_elementSet.insert(*next);
	}

	_elements.erase(it);
	return true;
}


} // namespace Poco::MongoDB
