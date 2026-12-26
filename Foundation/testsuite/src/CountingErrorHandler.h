//
// CountingErrorHandler.h
//
// Definition of the CountingErrorHandler class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CountingErrorHandler_INCLUDED
#define CountingErrorHandler_INCLUDED


#include "Poco/ErrorHandler.h"
#include "Poco/Exception.h"
#include <atomic>
#include <exception>


class CountingErrorHandler: public Poco::ErrorHandler
	/// Counts the exceptions reported to it, in total and by kind.
{
public:
	CountingErrorHandler() = default;
	~CountingErrorHandler() override = default;

	void exception(const Poco::Exception&) override;
	void exception(const std::exception&) override;
	void exception() override;

	[[nodiscard]] int reports() const;
		/// Returns the number of exceptions reported so far.

	[[nodiscard]] int pocoExceptions() const;
		/// Returns the number of Poco::Exception objects reported so far.

	[[nodiscard]] int stdExceptions() const;
		/// Returns the number of other std::exception objects reported so far.

	[[nodiscard]] int otherExceptions() const;
		/// Returns the number of exceptions of other types reported so far.

protected:
	virtual void reported();
		/// Called after a reported exception has been counted. Does nothing.

private:
	std::atomic<int> _pocoExceptions{0};
	std::atomic<int> _stdExceptions{0};
	std::atomic<int> _otherExceptions{0};
};


//
// inlines
//
inline void CountingErrorHandler::exception(const Poco::Exception&)
{
	++_pocoExceptions;
	reported();
}


inline void CountingErrorHandler::exception(const std::exception&)
{
	++_stdExceptions;
	reported();
}


inline void CountingErrorHandler::exception()
{
	++_otherExceptions;
	reported();
}


inline int CountingErrorHandler::reports() const
{
	return _pocoExceptions + _stdExceptions + _otherExceptions;
}


inline int CountingErrorHandler::pocoExceptions() const
{
	return _pocoExceptions;
}


inline int CountingErrorHandler::stdExceptions() const
{
	return _stdExceptions;
}


inline int CountingErrorHandler::otherExceptions() const
{
	return _otherExceptions;
}


inline void CountingErrorHandler::reported()
{
}


#endif // CountingErrorHandler_INCLUDED
