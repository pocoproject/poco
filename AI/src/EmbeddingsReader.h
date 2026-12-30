//
// EmbeddingsReader.h
//
// Library: AI
// Package: Providers
// Module:  EmbeddingsReader
//
// Reading of the vectors in the answer of an embeddings endpoint.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_EmbeddingsReader_INCLUDED
#define AI_EmbeddingsReader_INCLUDED


#include "Poco/Dynamic/Var.h"
#include "Poco/JSON/Handler.h"
#include <cstddef>
#include <string>
#include <vector>


namespace Poco::AI {


class Cancellation;


class EmbeddingsReader: public Poco::JSON::Handler
	/// Takes the vectors from the JSON of an embeddings response as it is
	/// parsed: {"data": [{"index": 0, "embedding": [0.1, ...]}, ...]}. Only
	/// the numbers of the vectors take memory. Other members are passed over,
	/// and an entry without a valid index has that of its place.
	///
	/// The parsing ends with a Poco::Exception at the first entry that is not
	/// valid: one that has no vector, or one of another length than the
	/// vector before, an index that is out of range or repeated, or a value
	/// that is no float. So it does at a second data, index or embedding of
	/// the same object, and once the call is cancelled.
{
public:
	EmbeddingsReader() = delete;

	EmbeddingsReader(std::size_t count, const Cancellation& cancellation);
		/// Creates a reader of a response with count vectors to a call with
		/// this cancellation, which must outlive it.

	void reset() override;
	void startObject() override;
	void endObject() override;
	void startArray() override;
	void endArray() override;
	void key(const std::string& k) override;
	void null() override;
	void value(int v) override;
	void value(unsigned v) override;
#if defined(POCO_HAVE_INT64)
	void value(Poco::Int64 v) override;
	void value(Poco::UInt64 v) override;
#endif
	void value(const std::string& v) override;
	void value(double v) override;
	void value(bool v) override;

	[[nodiscard]] std::vector<std::vector<float>> vectors();
		/// Returns the vectors, in the order of their indexes, and leaves the
		/// reader without them.
		///
		/// Throws Poco::DataFormatException when the response had fewer, and
		/// Poco::IOException when the call is cancelled.

private:
	enum class Place
		/// Where the parser is, unless it passes over a member.
	{
		BODY,     /// Before or after the response.
		RESPONSE, /// In the object that is the response.
		DATA,     /// In the array of its entries.
		ENTRY,    /// In one of the entries.
		VECTOR    /// In the vector of the entry.
	};

	void take(const Poco::Dynamic::Var& v);
		/// Keeps a value of a vector, or the index of an entry.

	void skip();
		/// Passes over an object or array until it ends.

	void beginEntry();
	void endEntry();

	void checkCancelled() const;
		/// Throws Poco::IOException when the call is cancelled.

	const std::size_t _count;
	const Cancellation& _cancellation;
	Place _place = Place::BODY;
	int _skipped = 0;
		/// The depth in an object or array that is passed over.
	std::string _key;
	bool _hasData = false;
	bool _hasIndex = false;
	bool _hasVector = false;
		/// Whether the response has had its data, and the entry its index and
		/// its vector.
	std::vector<std::vector<float>> _vectors;
	std::size_t _entries = 0;
	std::size_t _index = 0;
	std::size_t _length = 0;
		/// The length of the vectors, once there is one.
	std::vector<float> _vector;
		/// The vector of the entry.
};


[[nodiscard]] std::vector<std::vector<float>> readEmbeddings(const std::string& json, std::size_t count, const Cancellation& cancellation);
	/// The vectors in an embeddings response, in the order of their indexes.
	///
	/// Throws Poco::DataFormatException when the text is no such response with
	/// count vectors, and Poco::IOException when the call is cancelled before
	/// they are read.


} // namespace Poco::AI


#endif // AI_EmbeddingsReader_INCLUDED
