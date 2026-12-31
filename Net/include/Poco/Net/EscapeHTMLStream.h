//
// EscapeHTMLStream.h
//
// Library: Net
// Package: HTTP
// Module:  EscapeHTMLStream
//
// Definition of the EscapeHTMLStream class.
//
// Copyright (c) 1029, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_EscapeHTMLStream_INCLUDED
#define Net_EscapeHTMLStream_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/UnbufferedStreamBuf.h"
#include <ostream>


namespace Poco::Net {


class Net_API EscapeHTMLStreamBuf: public Poco::UnbufferedStreamBuf
	/// This stream buffer replaces all occurrences of special HTML
	/// characters < > " ' & with their respective character
	/// entities &lt; &gt; &quot; &#39; &amp;, so that a value
	/// is safe in element content and in an attribute value
	/// enclosed in either kind of quote.
{
public:
	explicit EscapeHTMLStreamBuf(std::ostream& ostr);
		/// Creates the EscapeHTMLStreamBuf and connects it
		/// to the given output stream.

	~EscapeHTMLStreamBuf() override;
		/// Destroys the EscapeHTMLStreamBuf.

protected:
	int readFromDevice() override final;
	int writeToDevice(char c) override final;
	[[nodiscard]] std::streamsize xsputn(const char* buffer, std::streamsize length) override final;

private:
	std::ostream* _pOstr;
};


class Net_API EscapeHTMLIOS: public virtual std::ios
	/// The base class for EscapeHTMLOutputStream.
{
public:
	explicit EscapeHTMLIOS(std::ostream& ostr);
		/// Creates the MailIOS and connects it
		/// to the given output stream.

	~EscapeHTMLIOS() override;
		/// Destroys the stream.

	[[nodiscard]] EscapeHTMLStreamBuf* rdbuf();
		/// Returns a pointer to the underlying streambuf.

protected:
	EscapeHTMLStreamBuf _buf;
};


class Net_API EscapeHTMLOutputStream: public EscapeHTMLIOS, public std::ostream
	/// This stream replaces all occurrences of special HTML
	/// characters < > " ' & with their respective character
	/// entities &lt; &gt; &quot; &#39; &amp;, so that a value
	/// is safe in element content and in an attribute value
	/// enclosed in either kind of quote.
{
public:
	explicit EscapeHTMLOutputStream(std::ostream& ostr);
		/// Creates the MailOutputStream and connects it
		/// to the given input stream.

	~EscapeHTMLOutputStream() override;
		/// Destroys the MailOutputStream.
};


} // namespace Poco::Net


#endif // Net_EscapeHTMLStream_INCLUDED
