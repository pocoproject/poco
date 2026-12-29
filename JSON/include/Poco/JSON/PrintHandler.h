//
// PrintHandler.h
//
// Library: JSON
// Package: JSON
// Module:  PrintHandler
//
// Definition of the PrintHandler class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSON_PrintHandler_INCLUDED
#define JSON_PrintHandler_INCLUDED


#include "Poco/JSON/JSON.h"
#include "Poco/JSON/Handler.h"
#include "Poco/JSONString.h"


namespace Poco::JSON {


class JSON_API PrintHandler: public Handler
	/// PrintHandler formats and prints the JSON object
	/// to either user-provided std::ostream or standard output.
	/// If indent is zero, the output is a condensed JSON string,
	/// otherwise, the proper indentation is applied to elements.
{
public:
	using Ptr = SharedPtr<PrintHandler>;

	static constexpr unsigned JSON_PRINT_FLAT = 0;

	explicit PrintHandler(unsigned indent = 0, int options = Poco::JSON_WRAP_STRINGS);
		/// Creates the PrintHandler.

	explicit PrintHandler(std::ostream& out, unsigned indent = 0, int options = Poco::JSON_WRAP_STRINGS);
		/// Creates the PrintHandler.

	~PrintHandler() override;
		/// Destroys the PrintHandler.

	void reset() override;
		/// Resets the handler state.

	void startObject() override;
		/// The parser has read a '{'; a new object is started.
		/// If indent is greater than zero, a newline will be appended.

	void endObject() override;
		/// The parser has read a '}'; the object is closed.

	void startArray() override;
		/// The parser has read a [; a new array will be started.
		/// If indent is greater than zero, a newline will be appended.

	void endArray() override;
		/// The parser has read a ]; the array is closed.

	void key(const std::string& k) override;
		/// A key of an object is read; it will be written to the output,
		/// followed by a ':'. If indent is greater than zero, the colon
		/// is padded by a space before and after.

	void null() override;
		/// A null value is read; "null" will be written to the output.

	using Handler::value;

	void value(int v) override;
		/// An integer value is read; it will be written to the output in decimal digits.
		/// The locale and the format flags of the output stream have no effect on integers.

	void value(unsigned v) override;
		/// An unsigned value is read. This will only be triggered if the
		/// value cannot fit into a signed int.

#if defined(POCO_HAVE_INT64)
	void value(Int64 v) override;
		/// A 64-bit integer value is read; it will be written to the output.

	void value(UInt64 v) override;
		/// An unsigned 64-bit integer value is read; it will be written to the output.
#endif

	void value(const std::string& value) override;
		/// A string value is read; it will be formatted and written to the output.

	void value(double d) override;
		/// A double value is read; it will be written to the output as Stringifier writes it:
		/// with the fewest digits that give the same double when they are read again, NaN and
		/// infinity as null. The precision of the output stream has no effect.

	void value(float f);
		/// Writes a float value as Stringifier writes it, with the fewest digits that give the
		/// same float when they are read again. The parser does not call this function; it reads
		/// such numbers as double.

	void value(bool b) override;
		/// A boolean value is read; it will be written to the output.

	void comma();
		/// Writes a comma to the output, followed by a newline if indent is greater than zero.

	void setIndent(unsigned indent);
		/// Sets indentation.

private:
	[[nodiscard]] const char* endLine() const;
	[[nodiscard]] unsigned int indent();
	[[nodiscard]] bool printFlat() const;
	void arrayValue();
	[[nodiscard]] bool array() const;

	std::ostream& _out;
	unsigned      _indent;
	std::string   _tab;
	int           _array = 0;
	bool          _objStart = true;
	int           _options;
};


//
// inlines
//
inline void PrintHandler::setIndent(unsigned indent)
{
	_indent = indent;
}


inline bool PrintHandler::array() const
{
	return _array > 0;
}


} // namespace Poco::JSON


#endif // JSON_PrintHandler_INCLUDED
