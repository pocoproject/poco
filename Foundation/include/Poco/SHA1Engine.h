//
// SHA1Engine.h
//
// Library: Foundation
// Package: Crypt
// Module:  SHA1Engine
//
// Definition of class SHA1Engine.
//
// Secure Hash Standard SHA-1 algorithm
// (FIPS 180-1, see http://www.itl.nist.gov/fipspubs/fip180-1.htm)
//
// Based on the public domain implementation by Peter C. Gutmann
// on 2 Sep 1992, modified by Carl Ellison to be SHA-1.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_SHA1Engine_INCLUDED
#define Foundation_SHA1Engine_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/DigestEngine.h"


namespace Poco {


class Foundation_API SHA1Engine: public DigestEngine
	/// This class implements the SHA-1 message digest algorithm.
	/// (FIPS 180-1, see http://www.itl.nist.gov/fipspubs/fip180-1.htm)
{
public:
	static constexpr int BLOCK_SIZE  = 64;
	static constexpr int DIGEST_SIZE = 20;

	SHA1Engine();
	SHA1Engine(const SHA1Engine&) = delete;
	SHA1Engine& operator = (const SHA1Engine&) = delete;
	~SHA1Engine() override;

	[[nodiscard]] std::size_t digestLength() const override;
	void reset() override;
	[[nodiscard]] const DigestEngine::Digest& digest() override;

protected:
	void updateImpl(const void *data, std::size_t length) override;

private:
	void transform();
	static void byteReverse(UInt32* buffer, int byteCount);

	using BYTE = UInt8;

	struct Context
	{
		UInt32 digest[5]; // Message digest
		UInt32 countLo;   // 64-bit bit count
		UInt32 countHi;
		UInt32 data[16];  // SHA data buffer
		UInt32 slop;      // # of bytes saved in data[]
	};

	Context _context;
	DigestEngine::Digest _digest;
};


} // namespace Poco


#endif // Foundation_SHA1Engine_INCLUDED
