//
// BinaryReaderWriterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BinaryReaderWriterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BinaryWriter.h"
#include "Poco/BinaryReader.h"
#include "Poco/Buffer.h"
#include "Poco/Latin1Encoding.h"
#include <sstream>


using Poco::BasicMemoryBinaryReader;
using Poco::BasicMemoryBinaryWriter;
using Poco::BinaryWriter;
using Poco::MemoryBinaryWriter;
using Poco::BinaryReader;
using Poco::MemoryBinaryReader;
using Poco::Buffer;
using Poco::Int32;
using Poco::UInt32;
using Poco::Int64;
using Poco::UInt64;


namespace
{
	template <typename T>
	concept IsReadFromMemory = requires { typename BasicMemoryBinaryReader<T>; };

	static_assert(IsReadFromMemory<char>);
	static_assert(!IsReadFromMemory<int>);

	template <typename T>
	concept IsWrittenToMemory = requires { typename BasicMemoryBinaryWriter<T>; };

	static_assert(IsWrittenToMemory<char>);
	static_assert(!IsWrittenToMemory<int>);
}


BinaryReaderWriterTest::BinaryReaderWriterTest(const std::string& name): CppUnit::TestCase(name)
{
}


BinaryReaderWriterTest::~BinaryReaderWriterTest() = default;


void BinaryReaderWriterTest::testNative()
{
	std::stringstream sstream;
	BinaryWriter writer(sstream);
	BinaryReader reader(sstream);
	write(writer);
	read(reader);
}


void BinaryReaderWriterTest::testBigEndian()
{
	std::stringstream sstream;
	BinaryWriter writer(sstream, BinaryWriter::BIG_ENDIAN_BYTE_ORDER);
	BinaryReader reader(sstream, BinaryReader::UNSPECIFIED_BYTE_ORDER);
	assertTrue (writer.byteOrder() == BinaryWriter::BIG_ENDIAN_BYTE_ORDER);
	writer.writeBOM();
	write(writer);
	reader.readBOM();
	assertTrue (reader.byteOrder() == BinaryReader::BIG_ENDIAN_BYTE_ORDER);
	read(reader);
}


void BinaryReaderWriterTest::testLittleEndian()
{
	std::stringstream sstream;
	BinaryWriter writer(sstream, BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	BinaryReader reader(sstream, BinaryReader::UNSPECIFIED_BYTE_ORDER);
	assertTrue (writer.byteOrder() == BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeBOM();
	write(writer);
	reader.readBOM();
	assertTrue (reader.byteOrder() == BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	read(reader);
}


void BinaryReaderWriterTest::write(BinaryWriter& writer)
{
	writer << true;
	writer << false;
	writer << 'a';
	writer << static_cast<short>(-100);
	writer << static_cast<unsigned short>(50000);
	writer << -123456;
	writer << static_cast<unsigned>(123456);
	writer << static_cast<long>(-1234567890);
	writer << static_cast<unsigned long>(1234567890);

#if defined(POCO_HAVE_INT64)
	writer << static_cast<Int64>(-1234567890);
	writer << static_cast<UInt64>(1234567890);
#endif

	writer << static_cast<float>(1.5);
	writer << static_cast<double>(-1.5);

	writer << "foo";
	writer << "";

	writer << std::string("bar");
	writer << std::string();

	writer.write7BitEncoded(static_cast<UInt32>(100));
	writer.write7BitEncoded(static_cast<UInt32>(1000));
	writer.write7BitEncoded(static_cast<UInt32>(10000));
	writer.write7BitEncoded(static_cast<UInt32>(100000));
	writer.write7BitEncoded(static_cast<UInt32>(1000000));

#if defined(POCO_HAVE_INT64)
	writer.write7BitEncoded(static_cast<UInt64>(100));
	writer.write7BitEncoded(static_cast<UInt64>(1000));
	writer.write7BitEncoded(static_cast<UInt64>(10000));
	writer.write7BitEncoded(static_cast<UInt64>(100000));
	writer.write7BitEncoded(static_cast<UInt64>(1000000));
#endif

	std::vector<int> vec;
	vec.push_back(1);
	vec.push_back(2);
	vec.push_back(3);
	writer << vec;

	writer.writeRaw("RAW");
}


void BinaryReaderWriterTest::read(BinaryReader& reader)
{
	bool b;
	reader >> b;
	assertTrue (b);
	reader >> b;
	assertTrue (!b);

	char c;
	reader >> c;
	assertTrue (c == 'a');

	short shortv;
	reader >> shortv;
	assertTrue (shortv == -100);

	unsigned short ushortv;
	reader >> ushortv;
	assertTrue (ushortv == 50000);

	int intv;
	reader >> intv;
	assertTrue (intv == -123456);

	unsigned uintv;
	reader >> uintv;
	assertTrue (uintv == 123456);

	long longv;
	reader >> longv;
	assertTrue (longv == -1234567890);

	unsigned long ulongv;
	reader >> ulongv;
	assertTrue (ulongv == 1234567890);

#if defined(POCO_HAVE_INT64)
	Int64 int64v;
	reader >> int64v;
	assertTrue (int64v == -1234567890);

	UInt64 uint64v;
	reader >> uint64v;
	assertTrue (uint64v == 1234567890);
#endif

	float floatv;
	reader >> floatv;
	assertTrue (floatv == 1.5);

	double doublev;
	reader >> doublev;
	assertTrue (doublev == -1.5);

	std::string str;
	reader >> str;
	assertTrue (str == "foo");
	reader >> str;
	assertTrue (str == "");
	reader >> str;
	assertTrue (str == "bar");
	reader >> str;
	assertTrue (str == "");

	UInt32 uint32v;
	reader.read7BitEncoded(uint32v);
	assertTrue (uint32v == 100);
	reader.read7BitEncoded(uint32v);
	assertTrue (uint32v == 1000);
	reader.read7BitEncoded(uint32v);
	assertTrue (uint32v == 10000);
	reader.read7BitEncoded(uint32v);
	assertTrue (uint32v == 100000);
	reader.read7BitEncoded(uint32v);
	assertTrue (uint32v == 1000000);

#if defined(POCO_HAVE_INT64)
	reader.read7BitEncoded(uint64v);
	assertTrue (uint64v == 100);
	reader.read7BitEncoded(uint64v);
	assertTrue (uint64v == 1000);
	reader.read7BitEncoded(uint64v);
	assertTrue (uint64v == 10000);
	reader.read7BitEncoded(uint64v);
	assertTrue (uint64v == 100000);
	reader.read7BitEncoded(uint64v);
	assertTrue (uint64v == 1000000);
#endif

	std::vector<int> vec;
	reader >> vec;
	assertTrue (vec.size() == 3);
	assertTrue (vec[0] == 1);
	assertTrue (vec[1] == 2);
	assertTrue (vec[2] == 3);

	reader.readRaw(3, str);
	assertTrue (str == "RAW");
}


void BinaryReaderWriterTest::testWrappers()
{
	bool b = false; char c = '0'; int i = 0;
	Buffer<char> buf(2 * sizeof(bool) + sizeof(char) + 2 * sizeof(int));

	MemoryBinaryWriter writer(buf);
	writer << true;
	writer << false;
	writer << 'a';
	writer << 1;
	writer << -1;

	MemoryBinaryReader reader(writer.data());
	reader >> b; assertTrue (b);
	reader >> b; assertTrue (!b);
	reader >> c; assertTrue ('a' == c);
	assertTrue (reader.available() == sizeof(i) * 2);
	reader >> i; assertTrue (1 == i);
	assertTrue (reader.available() == sizeof(i));
	reader >> i; assertTrue (-1 == i);
	assertTrue (reader.available() == 0);

	reader.setExceptions(std::istream::eofbit);
	try
	{
		reader >> i;
		fail ("must throw on EOF");
	} catch(std::exception&) { }
}


void BinaryReaderWriterTest::testCopyWithTextEncoding()
{
	// A copy shares the TextConverter: the original still converts strings after
	// the copy is destroyed, and neither deletes the converter a second time.
	Poco::Latin1Encoding latin1;
	const std::string text("\xC3\xA4pfel");
	std::stringstream stream;

	BinaryWriter writer(stream, latin1);
	{
		BinaryWriter copy(writer);
		copy << text;
	}
	writer << text;
	writer.flush();
	assertTrue (stream.str() == "\x05\xE4pfel\x05\xE4pfel");

	BinaryReader reader(stream, latin1);
	std::string value;
	{
		BinaryReader copy(reader);
		copy >> value;
	}
	assertTrue (value == text);
	reader >> value;
	assertTrue (value == text);
}


void BinaryReaderWriterTest::testReadRawString()
{
	std::string data(200000, ' ');
	for (std::string::size_type i = 0; i < data.size(); ++i)
		data[i] = static_cast<char>('a' + i % 26);
	std::istringstream istr(data);
	BinaryReader reader(istr);

	// More than one read chunk, then a stream that ends before the requested length
	std::string value;
	reader.readRaw(150000, value);
	assertTrue (value == data.substr(0, 150000));
	reader.readRaw(100000, value);
	assertTrue (value == data.substr(150000));
	assertTrue (reader.eof());

	reader.readRaw(0, value);
	assertTrue (value.empty());
}


void BinaryReaderWriterTest::testReadRawStringWithExceptions()
{
	// With exceptions enabled on the stream the read throws; the string must hold
	// only the bytes that actually arrived.
	const std::string data("12345");
	std::istringstream istr(data);
	BinaryReader reader(istr);
	reader.setExceptions(std::istream::failbit | std::istream::eofbit);

	std::string value;
	try
	{
		reader.readRaw(10, value);
		fail("readRaw past the end of the stream did not throw");
	}
	catch (std::ios_base::failure&)
	{
	}
	assertTrue (value == data);
}


void BinaryReaderWriterTest::testReadCString()
{
	std::istringstream istr(std::string("0123456789\0" "0123456789A\0", 23));
	BinaryReader reader(istr);

	std::string value;
	reader.readCString(value, 10);
	assertTrue (value == "0123456789");
	assertTrue (reader.good());

	reader.readCString(value, 10);
	assertTrue (value == "0123456789");
	assertTrue (reader.fail());
}


void BinaryReaderWriterTest::testReadCStringWithExceptions()
{
	std::istringstream istr(std::string("0123456789A", 12));
	BinaryReader reader(istr);
	reader.setExceptions(std::ios::failbit);

	std::string value;
	try
	{
		reader.readCString(value, 10);
		fail("readCString of a string longer than maxLength did not throw");
	}
	catch (std::ios_base::failure&)
	{
	}
	assertTrue (value == "0123456789");
}


void BinaryReaderWriterTest::testReadCStringUnterminated()
{
	std::istringstream istr(std::string("abc"));
	BinaryReader reader(istr);

	std::string value;
	reader.readCString(value);
	assertTrue (value == "abc");
	assertTrue (reader.eof());
	assertTrue (!reader.good());
}


void BinaryReaderWriterTest::testReadCStringDefaultLimit()
{
	const std::string longest(static_cast<std::string::size_type>(BinaryWriter::DEFAULT_MAX_CSTR_LENGTH), 'a');
	const std::string tooLong(longest + "b");
	std::stringstream stream;
	BinaryWriter writer(stream);
	writer.writeCString(longest.c_str());
	writer.writeCString(tooLong.c_str(), BinaryWriter::DEFAULT_MAX_CSTR_LENGTH + 1);
	writer.flush();

	BinaryReader reader(stream);
	std::string value;
	reader.readCString(value);
	assertTrue (value == longest);
	assertTrue (reader.good());

	reader.readCString(value);
	assertTrue (value == longest);
	assertTrue (reader.fail());
}


void BinaryReaderWriterTest::setUp()
{
}


void BinaryReaderWriterTest::tearDown()
{
}


CppUnit::Test* BinaryReaderWriterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BinaryReaderWriterTest");

	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testNative);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testBigEndian);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testLittleEndian);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testWrappers);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testCopyWithTextEncoding);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadRawString);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadRawStringWithExceptions);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadCString);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadCStringWithExceptions);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadCStringUnterminated);
	CppUnit_addTest(pSuite, BinaryReaderWriterTest, testReadCStringDefaultLimit);

	return pSuite;
}
