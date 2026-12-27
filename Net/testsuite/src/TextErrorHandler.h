//
// TextErrorHandler.h
//
// Definition of the TextErrorHandler class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TextErrorHandler_INCLUDED
#define TextErrorHandler_INCLUDED


#include "CountingErrorHandler.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include <string>


class TextErrorHandler: public CountingErrorHandler
	/// Also stores the first line of the display text of the last Poco::Exception reported to it;
	/// with ENABLE_TRACE, the stack trace follows on the next lines.
{
public:
	using CountingErrorHandler::exception;

	TextErrorHandler() = default;
	~TextErrorHandler() override = default;

	void exception(const Poco::Exception& exc) override;

	[[nodiscard]] std::string text() const;
		/// Returns the stored text, or an empty string if there is none.

private:
	mutable Poco::FastMutex _mutex;
	std::string _text;
};


//
// inlines
//
inline void TextErrorHandler::exception(const Poco::Exception& exc)
{
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const std::string text = exc.displayText();
		_text = text.substr(0, text.find('\n'));
	}
	CountingErrorHandler::exception(exc);
}


inline std::string TextErrorHandler::text() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _text;
}


#endif // TextErrorHandler_INCLUDED
