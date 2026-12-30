//
// BSONBenchData.h
//
// Inputs, reference converters and a loopback server for the BSON benchmarks
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSONBenchData_INCLUDED
#define BSONBenchData_INCLUDED


#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <benchmark/benchmark.h>
#include <atomic>
#include <cstddef>
#include <ostream>
#include <span>
#include <streambuf>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>


namespace BSONBench {


enum class Shape
	/// The documents that the encode and decode benchmarks process.
{
	FLAT,         /// 40 members of eight scalar types
	DEEP,         /// eight nested levels of four members each
	RECORD,       /// an application record with a nested document and an array of ten documents
	LONG_STRINGS, /// eight strings of 4096 characters
	ARRAY         /// one array of ITEM_COUNT small documents
};


inline constexpr Shape ALL_SHAPES[] = {Shape::FLAT, Shape::DEEP, Shape::RECORD, Shape::LONG_STRINGS, Shape::ARRAY};
	/// All shapes, in the order of their values.

inline constexpr std::size_t RECORD_COUNT = 1000;
	/// The number of records that an insert request carries.

inline constexpr int RECORD_ITEM_COUNT = 10;
	/// The number of documents in the items array of a record.

inline constexpr std::size_t ITEM_COUNT = 10000;
	/// The number of documents in the ARRAY shape and in a find response.

inline constexpr char DATABASE_NAME[] = "benchmark";
	/// The database that requests name.

inline constexpr char COLLECTION_NAME[] = "records";
	/// The collection that requests name.

inline constexpr int LARGE_SOCKET_BUFFER_SIZE = 1024 * 1024;
	/// The send and receive buffer size of both sides in the Buf1M loopback benchmarks.


struct ReadTotal
	/// What a schema-driven read accumulates, so that no read can be optimized away.
{
	Poco::Int64 integers = 0;
	double reals = 0;
	std::size_t count = 0;

	[[nodiscard]] bool operator == (const ReadTotal& other) const = default;
};


[[nodiscard]] const char* shapeName(Shape shape);
	/// Returns the name of the shape as it appears in benchmark names.

[[nodiscard]] Poco::Timestamp timestampAt(int i);
	/// Returns a timestamp of whole milliseconds that depends on i.

[[nodiscard]] Poco::UUID uuidAt(int i);
	/// Returns a UUID whose bytes depend on i.

[[nodiscard]] std::string stringAt(int i, std::size_t length);
	/// Returns a string of lowercase letters that depends on i.

template <typename S>
[[nodiscard]] const S& structInput(Shape shape);
	/// Returns the shape as a Poco::DynamicStruct or a Poco::OrderedDynamicStruct.
	/// Both contain the same members, inserted in the same order.

template <typename S>
[[nodiscard]] std::string structBytes(Shape shape);
	/// Returns the BSON bytes of structInput<S>(shape), with the members in the order of S.

[[nodiscard]] const Poco::MongoDB::Document& documentInput(Shape shape);
	/// Returns the shape as a document, converted from the ordered struct.

[[nodiscard]] const std::string& bytesInput(Shape shape);
	/// Returns the BSON bytes of documentInput().

template <typename S>
[[nodiscard]] const std::vector<S>& insertStructs();
	/// Returns the RECORD_COUNT records of an insert request.

[[nodiscard]] const Poco::MongoDB::Document::Vector& insertDocuments();
	/// Returns the records of an insert request as documents, converted from the ordered structs.

[[nodiscard]] const std::string& insertResponseMessage();
	/// Returns the complete OP_MSG reply to an insert request of RECORD_COUNT records.

[[nodiscard]] const std::string& findResponseMessage();
	/// Returns the complete OP_MSG reply to a find request, with ITEM_COUNT documents
	/// in cursor.firstBatch.

[[nodiscard]] std::string encode(const Poco::MongoDB::Document& document);
	/// Returns the BSON bytes of the document.

[[nodiscard]] std::string messageBytes(Poco::MongoDB::OpMsgMessage& message);
	/// Returns the complete OP_MSG bytes of the message.

template <typename S>
[[nodiscard]] Poco::MongoDB::Document::Ptr toDocument(const S& value);
	/// Converts a struct into a document, as an application does with the public API.
	/// Converts Int32, Int64, double, bool, std::string, Poco::Timestamp, Poco::UUID,
	/// both struct types, std::vector<Var> and empty values.
	/// Throws a Poco::BadCastException for a member of another type.

template <typename S>
void fromDocument(const Poco::MongoDB::Document& document, S& value);
	/// Converts a document into a struct, as an application does with the public API.
	/// Throws a Poco::BadCastException for an element whose type toDocument() does not create.

template <typename T>
[[nodiscard]] const T& valueOf(const Poco::MongoDB::Element& element);
	/// Returns the value of element, whose type id the caller has checked, as Document::get<T>() does.

template <typename T>
void accumulate(ReadTotal& total, T value);
	/// Adds value to the reals of total if it is a floating-point number, to its integers otherwise, and counts it.

void readAll(const Poco::MongoDB::Document& document, Shape shape, ReadTotal& total);
	/// Reads every value of the shape with Document::get(), as an application reads a known schema.
	/// Defined in BSONBench.cpp with the readers of the shapes.

void setBytesProcessed(benchmark::State& state, std::size_t size);
	/// Reports size bytes processed per iteration.

[[nodiscard]] Poco::Net::StreamSocket connectSocket(const Poco::Net::SocketAddress& address, int bufferSize, bool noDelay);
	/// Connects a socket to address. A bufferSize above 0 sets its send and receive buffer sizes
	/// before it connects; noDelay sets TCP_NODELAY.

void reportSocketBuffers(benchmark::State& state, const Poco::Net::StreamSocket& socket);
	/// Reports the effective send and receive buffer sizes of socket as the counters sndbuf and rcvbuf.

void sendAll(Poco::Net::StreamSocket& socket, std::span<const char> bytes);
	/// Sends all bytes.

[[nodiscard]] bool receiveAll(Poco::Net::StreamSocket& socket, std::span<char> buffer);
	/// Fills buffer. Returns false if the peer closes the connection first.

[[nodiscard]] bool receiveMessage(Poco::Net::StreamSocket& socket, std::string& message);
	/// Receives one complete OP_MSG message, header included, into message, whose storage is reused.
	/// Returns false if the peer closes the connection first or the header states a length shorter than itself.


class DiscardOutputStream: public std::ostream
	/// An output stream that discards what it receives in one call per write:
	/// Poco::NullOutputStream makes a virtual call per character.
{
public:
	DiscardOutputStream();
	~DiscardOutputStream() override = default;

private:
	class Buffer: public std::streambuf
	{
	public:
		Buffer() = default;
		~Buffer() override = default;

	protected:
		std::streamsize xsputn(const char_type* data, std::streamsize count) override;
		int_type overflow(int_type ch) override;
	};

	Buffer _buffer;
};


class LoopbackServer
	/// A server on the loopback interface that accepts one connection and
	/// answers every OP_MSG request on it with the same response bytes.
	///
	/// The client closes its connection before the server is destroyed.
{
public:
	explicit LoopbackServer(std::string response, int bufferSize = 0);
		/// Starts the server, which answers every request with response.
		/// A bufferSize above 0 sets the send and receive buffer sizes of the
		/// listening socket, which the accepted connection inherits.

	LoopbackServer() = delete;
	LoopbackServer(const LoopbackServer&) = delete;
	LoopbackServer& operator = (const LoopbackServer&) = delete;

	~LoopbackServer();
		/// Stops the server.

	[[nodiscard]] Poco::Net::SocketAddress address() const;
		/// Returns the address the server listens on.

private:
	static Poco::Net::ServerSocket listenOnLoopback(int bufferSize);
	void run();
	void serve(Poco::Net::StreamSocket& connection) const;

	const std::string _response;
	Poco::Net::ServerSocket _socket;
	std::atomic<bool> _stop{false};
	std::thread _thread;
};


//
// inlines
//
template <typename T>
const T& valueOf(const Poco::MongoDB::Element& element)
{
	return static_cast<const Poco::MongoDB::ConcreteElement<T>&>(element).value();
}


template <typename T>
void accumulate(ReadTotal& total, T value)
{
	if constexpr (std::is_floating_point_v<T>)
		total.reals += value;
	else
		total.integers += static_cast<Poco::Int64>(value);
	++total.count;
}


} // namespace BSONBench


#endif // BSONBenchData_INCLUDED
