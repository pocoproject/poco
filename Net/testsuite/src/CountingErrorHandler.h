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
	/// Counts the exceptions reported to it.
{
public:
	CountingErrorHandler() = default;
	~CountingErrorHandler() override = default;

	void exception(const Poco::Exception&) override;
	void exception(const std::exception&) override;
	void exception() override;

	[[nodiscard]] int reports() const;
		/// Returns the number of exceptions reported so far.

protected:
	virtual void reported();
		/// Called for every reported exception; counts it.

private:
	std::atomic<int> _reports{0};
};


//
// inlines
//
inline void CountingErrorHandler::exception(const Poco::Exception&)
{
	reported();
}


inline void CountingErrorHandler::exception(const std::exception&)
{
	reported();
}


inline void CountingErrorHandler::exception()
{
	reported();
}


inline int CountingErrorHandler::reports() const
{
	return _reports;
}


inline void CountingErrorHandler::reported()
{
	++_reports;
}


#endif // CountingErrorHandler_INCLUDED
