//
// BSONCoreBench.cpp
//
// Benchmarks for BSON encoding, parsing and field access with Poco::BSON::Writer and Poco::BSON::DocumentView
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <benchmark/benchmark.h>
#include "BSONBenchData.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Writer.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>


using BSONBench::ALL_SHAPES;
using BSONBench::ReadTotal;
using BSONBench::Shape;
using BSONBench::accumulate;
using BSONBench::setBytesProcessed;
using BSONBench::valueOf;
using Poco::BSON::ArrayView;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::Writer;
using Poco::MongoDB::Array;
using Poco::MongoDB::Binary;
using Poco::MongoDB::Document;
using Poco::MongoDB::Element;
using Poco::MongoDB::ElementTraits;
using Poco::MongoDB::NullValue;


namespace {


constexpr Shape READ_SHAPES[] = {Shape::RECORD, Shape::ARRAY};
	// The shapes that the schema readers read.


class DocumentElements: public Document
	// Document keeps its elements protected. A pointer to the protected member function,
	// formed in a derived class, may be applied to any Document.
{
public:
	DocumentElements() = delete;
	~DocumentElements() override = default;

	[[nodiscard]] static const LinearContainer& of(const Document& document);
		// Returns the elements of document in their order.
};


const DocumentElements::LinearContainer& DocumentElements::of(const Document& document)
{
	return (document.*&DocumentElements::elements)();
}


void appendElements(Writer& writer, const Document& document, int depth)
	// Appends the elements of document, which is at nesting level depth.
{
	for (const auto& pElement: DocumentElements::of(document))
	{
		const Element& element = *pElement;
		const std::string& name = element.name();
		switch (element.type())
		{
		case ElementTraits<double>::TypeId:
			writer.appendDouble(name, valueOf<double>(element));
			break;
		case ElementTraits<std::string>::TypeId:
			writer.appendString(name, valueOf<std::string>(element));
			break;
		case ElementTraits<Document::Ptr>::TypeId:
		case ElementTraits<Array::Ptr>::TypeId:
			{
				if (depth >= Poco::BSON::MAX_DEPTH)
					throw Poco::InvalidArgumentException("BSON document nesting exceeds " + std::to_string(Poco::BSON::MAX_DEPTH) + " levels");
				const bool isArray = element.type() == ElementTraits<Array::Ptr>::TypeId;
				const std::size_t start = isArray ? writer.beginArray(name) : writer.beginDocument(name);
				const Document& nested = isArray ?
					static_cast<const Document&>(*valueOf<Array::Ptr>(element)) :
					*valueOf<Document::Ptr>(element);
				appendElements(writer, nested, depth + 1);
				writer.endDocument(start);
			}
			break;
		case ElementTraits<Binary::Ptr>::TypeId:
			{
				const Binary& binary = *valueOf<Binary::Ptr>(element);
				writer.appendBinary(name, std::span<const unsigned char>(binary.buffer().begin(), binary.buffer().size()), binary.subtype());
			}
			break;
		case ElementTraits<bool>::TypeId:
			writer.appendBool(name, valueOf<bool>(element));
			break;
		case ElementTraits<Poco::Timestamp>::TypeId:
			writer.appendDateTime(name, valueOf<Poco::Timestamp>(element));
			break;
		case ElementTraits<NullValue>::TypeId:
			writer.appendNull(name);
			break;
		case ElementTraits<Poco::Int32>::TypeId:
			writer.appendInt32(name, valueOf<Poco::Int32>(element));
			break;
		case ElementTraits<Poco::Int64>::TypeId:
			writer.appendInt64(name, valueOf<Poco::Int64>(element));
			break;
		default:
			throw Poco::NotImplementedException("Element " + name + " has the BSON type 0x" +
				Poco::NumberFormatter::formatHex(element.type()) + ", which the benchmark does not write");
		}
	}
}


void appendDocument(Writer& writer, const Document& document)
	// Appends document as a document that is not an element.
{
	const std::size_t start = writer.beginDocument();
	appendElements(writer, document, 0);
	writer.endDocument(start);
}


class DiscardHandler
	// A DocumentView::parse() handler that discards every value, so that parsing only checks the document.
{
public:
	DiscardHandler() = default;
	~DiscardHandler() = default;

	void onDouble(std::string_view, double);
	void onString(std::string_view, std::string_view);
	void onBinary(std::string_view, std::span<const unsigned char>, unsigned char);
	void onBool(std::string_view, bool);
	void onDateTime(std::string_view, Poco::Int64);
	void onNull(std::string_view);
	void onInt32(std::string_view, Poco::Int32);
	void onInt64(std::string_view, Poco::Int64);
	void onOther(const ElementView&);
	[[nodiscard]] DiscardHandler beginDocument(std::string_view, const DocumentView&);
	void endDocument(std::string_view, DiscardHandler&);
	[[nodiscard]] DiscardHandler beginArray(std::string_view, const ArrayView&);
	void endArray(std::string_view, DiscardHandler&);
};


void DiscardHandler::onDouble(std::string_view, double)
{
}


void DiscardHandler::onString(std::string_view, std::string_view)
{
}


void DiscardHandler::onBinary(std::string_view, std::span<const unsigned char>, unsigned char)
{
}


void DiscardHandler::onBool(std::string_view, bool)
{
}


void DiscardHandler::onDateTime(std::string_view, Poco::Int64)
{
}


void DiscardHandler::onNull(std::string_view)
{
}


void DiscardHandler::onInt32(std::string_view, Poco::Int32)
{
}


void DiscardHandler::onInt64(std::string_view, Poco::Int64)
{
}


void DiscardHandler::onOther(const ElementView&)
{
}


DiscardHandler DiscardHandler::beginDocument(std::string_view, const DocumentView&)
{
	return {};
}


void DiscardHandler::endDocument(std::string_view, DiscardHandler&)
{
}


DiscardHandler DiscardHandler::beginArray(std::string_view, const ArrayView&)
{
	return {};
}


void DiscardHandler::endArray(std::string_view, DiscardHandler&)
{
}


void readRecord(const DocumentView& record, ReadTotal& total)
	// Reads every field of the RECORD shape by name, in the order and with the accumulation of BSONBench::readAll().
{
	accumulate(total, record.get<Poco::Int64>("_id"));
	accumulate(total, record.get<std::string_view>("name").size());
	accumulate(total, record.get<std::string_view>("email").size());
	accumulate(total, record.get<Poco::Int32>("age"));
	accumulate(total, record.get<double>("score"));
	accumulate(total, record.get<bool>("active"));
	accumulate(total, record.get<Poco::Timestamp>("created").epochMicroseconds());
	accumulate(total, record.get<Poco::Timestamp>("updated").epochMicroseconds());
	accumulate(total, record.get<Poco::UUID>("uuid").version());
	accumulate(total, record.get<double>("rating"));
	accumulate(total, record.get<Poco::Int32>("level"));
	accumulate(total, record.get<Poco::Int64>("balance"));
	accumulate(total, record.get<std::string_view>("country").size());
	accumulate(total, record.get<std::string_view>("city").size());
	accumulate(total, record.get<std::string_view>("notes").size());
	accumulate(total, record.get<bool>("verified"));
	accumulate(total, record.get<Poco::Int32>("visits"));
	accumulate(total, record.get<Poco::Timestamp>("lastLogin").epochMicroseconds());

	const DocumentView address = record.get<DocumentView>("address");
	accumulate(total, address.get<std::string_view>("street").size());
	accumulate(total, address.get<std::string_view>("city").size());
	accumulate(total, address.get<std::string_view>("zip").size());
	accumulate(total, address.get<std::string_view>("country").size());
	accumulate(total, address.get<double>("lat"));
	accumulate(total, address.get<double>("lon"));

	record.get<ArrayView>("items").forEach([&total](const ElementView& element)
	{
		const DocumentView item = element.extract<DocumentView>();
		accumulate(total, item.get<std::string_view>("sku").size());
		accumulate(total, item.get<Poco::Int32>("qty"));
		accumulate(total, item.get<double>("price"));
		accumulate(total, item.get<std::string_view>("description").size());
	});
}


void readArray(const DocumentView& document, ReadTotal& total)
	// Reads every field of the ARRAY shape by name, in the order and with the accumulation of BSONBench::readAll().
{
	document.get<ArrayView>("items").forEach([&total](const ElementView& element)
	{
		const DocumentView item = element.extract<DocumentView>();
		accumulate(total, item.get<Poco::Int64>("_id"));
		accumulate(total, item.get<std::string_view>("name").size());
		accumulate(total, item.get<double>("value"));
		accumulate(total, item.get<Poco::Int32>("count"));
		accumulate(total, item.get<bool>("active"));
	});
}


void readShape(const DocumentView& document, Shape shape, ReadTotal& total)
{
	switch (shape)
	{
	case Shape::RECORD:
		readRecord(document, total);
		break;
	case Shape::ARRAY:
		readArray(document, total);
		break;
	default:
		throw Poco::InvalidArgumentException("The schema readers read the Record and Array10k shapes only");
	}
}


void documentEncode(benchmark::State& state, Shape shape)
{
	const Document& document = BSONBench::documentInput(shape);
	const std::string& bytes = BSONBench::bytesInput(shape);
	Writer writer;
	appendDocument(writer, document);
	if (!std::ranges::equal(writer.bytes(), bytes))
	{
		state.SkipWithError("the document does not encode to its input bytes");
		return;
	}
	for (auto _ : state)
	{
		writer.clear();
		appendDocument(writer, document);
		benchmark::DoNotOptimize(writer);
	}
	setBytesProcessed(state, bytes.size());
}


void documentParse(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	if (DocumentView(bytes.data(), bytes.size()).count() != BSONBench::documentInput(shape).size())
	{
		state.SkipWithError("the number of elements differs from the input document");
		return;
	}
	for (auto _ : state)
	{
		DocumentView document(bytes.data(), bytes.size());
		DiscardHandler handler;
		document.parse(handler);
		benchmark::DoNotOptimize(document);
	}
	setBytesProcessed(state, bytes.size());
}


void documentValidate(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	try
	{
		Poco::BSON::validate(DocumentView(bytes.data(), bytes.size()));
	}
	catch (const Poco::Exception& exc)
	{
		state.SkipWithError(exc.displayText().c_str());
		return;
	}
	for (auto _ : state)
	{
		DocumentView document(bytes.data(), bytes.size());
		Poco::BSON::validate(document);
		benchmark::DoNotOptimize(document);
	}
	setBytesProcessed(state, bytes.size());
}


void documentAccessReadAll(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	ReadTotal expected;
	BSONBench::readAll(BSONBench::documentInput(shape), shape, expected);
	ReadTotal check;
	readShape(DocumentView(bytes.data(), bytes.size()), shape, check);
	if (check != expected)
	{
		state.SkipWithError("the values read differ from those of the baseline reader");
		return;
	}
	for (auto _ : state)
	{
		ReadTotal total;
		readShape(DocumentView(bytes.data(), bytes.size()), shape, total);
		benchmark::DoNotOptimize(total);
	}
	setBytesProcessed(state, bytes.size());
}


void appendViewsRangeFor(const ArrayView& array, std::vector<DocumentView>& views)
	// Appends the documents of array to views with the range-for over its ElementIterator.
{
	for (const ElementView element: array)
	{
		if (element.type() == ElementType::DOCUMENT)
			views.push_back(element.extract<DocumentView>());
	}
}


void appendViewsForEach(const ArrayView& array, std::vector<DocumentView>& views)
	// Appends the documents of array to views with forEach().
{
	array.forEach([&views](const ElementView& element)
	{
		if (element.type() == ElementType::DOCUMENT)
			views.push_back(element.extract<DocumentView>());
	});
}


template <typename Append>
void documentAccessViews(benchmark::State& state, Append&& append)
	// Times collecting the views of the documents of the ARRAY shape, as a MongoDB reply batch is read.
{
	const std::string& bytes = BSONBench::bytesInput(Shape::ARRAY);
	const ArrayView items = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("items");
	const std::size_t count = BSONBench::documentInput(Shape::ARRAY).get<Array::Ptr>("items")->size();
	std::vector<DocumentView> views;
	views.reserve(count);
	append(items, views);
	if (views.size() != count)
	{
		state.SkipWithError("the number of views differs from the number of items");
		return;
	}
	for (auto _ : state)
	{
		views.clear();
		append(items, views);
		benchmark::DoNotOptimize(views.data());
	}
	setBytesProcessed(state, bytes.size());
}


bool registerCoreBenchmarks()
{
	for (Shape shape: ALL_SHAPES)
	{
		const std::string name = BSONBench::shapeName(shape);
		benchmark::RegisterBenchmark(("BSONDocumentEncode_Core_" + name).c_str(), [shape](benchmark::State& state) { documentEncode(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentDecode_CoreParse_" + name).c_str(), [shape](benchmark::State& state) { documentParse(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentDecode_CoreValidate_" + name).c_str(), [shape](benchmark::State& state) { documentValidate(state, shape); })
			->Unit(benchmark::kMicrosecond);
	}
	for (Shape shape: READ_SHAPES)
	{
		const std::string name = BSONBench::shapeName(shape);
		benchmark::RegisterBenchmark(("BSONDocumentAccess_CoreView_" + name + "ReadAll").c_str(), [shape](benchmark::State& state) { documentAccessReadAll(state, shape); })
			->Unit(benchmark::kMicrosecond);
	}
	const std::string arrayName = BSONBench::shapeName(Shape::ARRAY);
	benchmark::RegisterBenchmark(("BSONDocumentAccess_CoreView_" + arrayName + "ViewsRangeFor").c_str(), [](benchmark::State& state) { documentAccessViews(state, appendViewsRangeFor); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark(("BSONDocumentAccess_CoreView_" + arrayName + "ViewsForEach").c_str(), [](benchmark::State& state) { documentAccessViews(state, appendViewsForEach); })
		->Unit(benchmark::kMicrosecond);
	return true;
}


[[maybe_unused]] const bool BSON_CORE_BENCHMARKS_REGISTERED = registerCoreBenchmarks();


} // namespace
