//
// EmbeddingsReader.cpp
//
// Library: AI
// Package: Providers
// Module:  EmbeddingsReader
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EmbeddingsReader.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/SharedPtr.h"
#include <utility>


namespace Poco::AI {


EmbeddingsReader::EmbeddingsReader(std::size_t count, const Cancellation& cancellation):
	_count(count),
	_cancellation(cancellation),
	_vectors(count)
{
}


void EmbeddingsReader::reset()
{
	_place = Place::BODY;
	_skipped = 0;
	_key.clear();
	_hasData = false;
	_vectors.assign(_count, std::vector<float>());
	_entries = 0;
	_index = 0;
	_length = 0;
	_vector.clear();
}


void EmbeddingsReader::startObject()
{
	if (_skipped == 0 && _place == Place::BODY) _place = Place::RESPONSE;
	else if (_skipped == 0 && _place == Place::DATA) beginEntry();
	else skip();
}


void EmbeddingsReader::endObject()
{
	if (_skipped > 0) --_skipped;
	else if (_place == Place::ENTRY) endEntry();
	else _place = Place::BODY;
}


void EmbeddingsReader::startArray()
{
	if (_skipped == 0 && _place == Place::RESPONSE && _key == "data") _place = Place::DATA;
	else if (_skipped == 0 && _place == Place::ENTRY && _key == "embedding")
	{
		_place = Place::VECTOR;
		_vector.clear();
		_vector.reserve(_length);
	}
	else skip();
}


void EmbeddingsReader::endArray()
{
	if (_skipped > 0) --_skipped;
	else _place = _place == Place::VECTOR ? Place::ENTRY : Place::RESPONSE;
}


void EmbeddingsReader::key(const std::string& k)
{
	if (_skipped > 0) return;
	_key = k;
	const bool isRepeated = (_place == Place::RESPONSE && k == "data" && std::exchange(_hasData, true))
		|| (_place == Place::ENTRY && k == "index" && std::exchange(_hasIndex, true))
		|| (_place == Place::ENTRY && k == "embedding" && std::exchange(_hasVector, true));
	if (isRepeated) throw Poco::DataFormatException("embeddings response repeats the member " + k);
}


void EmbeddingsReader::null()
{
	take(Poco::Dynamic::Var());
}


void EmbeddingsReader::value(int v)
{
	take(v);
}


void EmbeddingsReader::value(unsigned v)
{
	take(v);
}


#if defined(POCO_HAVE_INT64)
void EmbeddingsReader::value(Poco::Int64 v)
{
	take(v);
}


void EmbeddingsReader::value(Poco::UInt64 v)
{
	take(v);
}
#endif


void EmbeddingsReader::value(const std::string& v)
{
	take(v);
}


void EmbeddingsReader::value(double v)
{
	take(v);
}


void EmbeddingsReader::value(bool v)
{
	take(v);
}


std::vector<std::vector<float>> EmbeddingsReader::vectors()
{
	checkCancelled();
	if (_entries != _count) throw Poco::DataFormatException(Poco::format("embeddings response has %z vectors for %z inputs", _entries, _count));
	return std::exchange(_vectors, std::vector<std::vector<float>>());
}


void EmbeddingsReader::take(const Poco::Dynamic::Var& v)
{
	checkCancelled();
	if (_skipped > 0) return;
	if (_place == Place::VECTOR)
	{
		// Converts through Dynamic::Var, which refuses a value outside the float range.
		_vector.push_back(v.convert<float>());
	}
	else if (_place == Place::ENTRY && _key == "index")
	{
		try
		{
			_index = v.convert<std::size_t>();
		}
		catch (const Poco::Exception&)
		{
			// Null or no count: the entry has the index of its place.
		}
	}
	else if (_place == Place::DATA) throw Poco::DataFormatException("embeddings response entry is not an object");
}


void EmbeddingsReader::skip()
{
	checkCancelled();
	if (_skipped == 0 && _place != Place::RESPONSE && _place != Place::ENTRY)
	{
		throw Poco::DataFormatException("embeddings response has an object or array in the wrong place");
	}
	++_skipped;
}


void EmbeddingsReader::beginEntry()
{
	if (_entries == _count) throw Poco::DataFormatException(Poco::format("embeddings response has more vectors than %z inputs", _count));
	_place = Place::ENTRY;
	_index = _entries;
	_hasIndex = false;
	_hasVector = false;
	_vector.clear();
	++_entries;
}


void EmbeddingsReader::endEntry()
{
	// The API is free to reorder entries; index restores input order.
	if (_index >= _count) throw Poco::DataFormatException("embeddings response index out of range");
	if (_vector.empty()) throw Poco::DataFormatException("embeddings response entry has no embedding");
	if (!_vectors[_index].empty()) throw Poco::DataFormatException(Poco::format("embeddings response repeats index %z", _index));
	if (_length != 0 && _vector.size() != _length) throw Poco::DataFormatException("embeddings response has vectors of different lengths");
	_length = _vector.size();
	_vectors[_index] = std::move(_vector);
	_place = Place::DATA;
}


void EmbeddingsReader::checkCancelled() const
{
	if (_cancellation.cancelled()) throw Poco::IOException("The call was cancelled");
}


std::vector<std::vector<float>> readEmbeddings(const std::string& json, std::size_t count, const Cancellation& cancellation)
{
	try
	{
		Poco::SharedPtr<EmbeddingsReader> pReader = new EmbeddingsReader(count, cancellation);
		Poco::JSON::Parser parser(pReader);
		static_cast<void>(parser.parse(json));
		return pReader->vectors();
	}
	catch (const Poco::DataFormatException&)
	{
		throw;
	}
	catch (const Poco::IOException&)
	{
		throw;
	}
	catch (const Poco::Exception& exc)
	{
		throw Poco::DataFormatException("malformed embeddings response: " + exc.displayText());
	}
}


} // namespace Poco::AI
