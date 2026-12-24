//
// MailStream.h
//
// Library: Net
// Package: Mail
// Module:  MailStream
//
// Definition of the MailStream class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_MailStream_INCLUDED
#define Net_MailStream_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/UnbufferedStreamBuf.h"
#include <istream>
#include <ostream>


namespace Poco::Net {


class Net_API MailStreamBuf: public Poco::UnbufferedStreamBuf
	/// The sole purpose of this stream buffer is to replace
	/// a "\r\n.\r\n" character sequence with a "\r\n..\r\n" sequence for
	/// output streams and vice-versa for input streams.
	///
	/// This is used when sending mail messages to SMTP servers, or
	/// receiving mail messages from POP servers.
	///
	/// See RFC 2181 (Simple Mail Transfer Protocol) and RFC 1939
	/// (Post Office Protocol - Version 3) for more information.
{
public:
	explicit MailStreamBuf(std::istream& istr);
		/// Creates the MailStreamBuf and connects it
		/// to the given input stream.

	explicit MailStreamBuf(std::ostream& ostr);
		/// Creates the MailStreamBuf and connects it
		/// to the given output stream.

	~MailStreamBuf() override;
		/// Destroys the MailStreamBuf.

	void close();
		/// Writes the terminating period, followed by
		/// CR-LF.

protected:
	int readFromDevice() override final;
	[[nodiscard]] std::streamsize readBlockFromDevice(char* buffer, std::streamsize length) override final;
	int writeToDevice(char c) override final;
	[[nodiscard]] std::streamsize xsputn(const char* buffer, std::streamsize length) override final;
	[[nodiscard]] int readOne();

private:
	enum class State
	{
		ST_DATA,
		ST_CR,
		ST_LF,
		ST_CR_LF,
		ST_CR_LF_DOT,
		ST_CR_LF_DOT_DOT,
		ST_CR_LF_DOT_CR,
		ST_CR_LF_DOT_CR_LF
	};

	using enum State;

	std::istream* _pIstr;
	std::ostream* _pOstr;
	std::string   _buffer;
	State         _state = ST_CR_LF;
};


class Net_API MailIOS: public virtual std::ios
	/// The base class for MailInputStream and MailOutputStream.
	///
	/// This class provides common methods and is also needed to ensure
	/// the correct initialization order of the stream buffer and base classes.
{
public:
	explicit MailIOS(std::istream& istr);
		/// Creates the MailIOS and connects it
		/// to the given input stream.

	explicit MailIOS(std::ostream& ostr);
		/// Creates the MailIOS and connects it
		/// to the given output stream.

	~MailIOS() override;
		/// Destroys the stream.

	void close();
		/// Writes the terminating period, followed by
		/// CR-LF.

	[[nodiscard]] MailStreamBuf* rdbuf();
		/// Returns a pointer to the underlying streambuf.

protected:
	MailStreamBuf _buf;
};


class Net_API MailInputStream: public MailIOS, public std::istream
	/// This class is used for reading E-Mail messages from a
	/// POP3 server. All occurrences of "\r\n..\r\n" are replaced with
	/// "\r\n.\r\n". The first occurrence of "\r\n.\r\n" denotes the end
	/// of the stream.
{
public:
	explicit MailInputStream(std::istream& istr);
		/// Creates the MailInputStream and connects it
		/// to the given input stream.

	~MailInputStream() override;
		/// Destroys the MailInputStream.
};


class Net_API MailOutputStream: public MailIOS, public std::ostream
	/// This class is used for writing E-Mail messages to a
	/// SMTP server. All occurrences of "\r\n.\r\n" are replaced with
	/// "\r\n..\r\n".
{
public:
	explicit MailOutputStream(std::ostream& ostr);
		/// Creates the MailOutputStream and connects it
		/// to the given input stream.

	~MailOutputStream() override;
		/// Destroys the MailOutputStream.
};


} // namespace Poco::Net


#endif // Net_MailStream_INCLUDED
