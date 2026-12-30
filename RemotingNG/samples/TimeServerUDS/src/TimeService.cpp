//
// TimeService.cpp
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TimeService.h"
#include "Poco/Util/TimerTask.h"
#include "Poco/Exception.h"
#include <cstddef>


namespace Services {


class WakeUpTask: public Poco::Util::TimerTask
{
public:
	static constexpr std::size_t MAX_PENDING_TASKS = 100;
		/// The largest number of tasks that wait for their time.

	WakeUpTask(TimeService& owner, const std::string& message);
	void run() override;

private:
	TimeService& _owner;
	std::string _message;
};


WakeUpTask::WakeUpTask(TimeService& owner, const std::string& message):
	_owner(owner),
	_message(message)
{
}


void WakeUpTask::run()
{
	WakeUpEvent wakeUp;
	wakeUp.message = _message;
	_owner.wakeUp(this, wakeUp);
}


TimeService::TimeService() = default;


TimeService::~TimeService() = default;


Poco::DateTime TimeService::currentTime() const
{
	Poco::DateTime now;
	return now;
}


void TimeService::wakeMeUp(const Poco::DateTime& time, const std::string& message)
{
	if (_timer.taskCount() >= WakeUpTask::MAX_PENDING_TASKS)
		throw Poco::ResourceLimitException("Too many pending wake-up calls");

	_timer.schedule(new WakeUpTask(*this, message), time.timestamp());
}


} // namespace Services
