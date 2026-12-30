//
// AbstractObserver.h
//
// Library: Foundation
// Package: Notifications
// Module:  NotificationCenter
//
// Definition of the AbstractObserver class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AbstractObserver_INCLUDED
#define Foundation_AbstractObserver_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Notification.h"
#include <string>


namespace Poco {


class Foundation_API AbstractObserver
	/// The base class for all instantiations of the NObserver and AsyncObserver template classes.
{
public:

	AbstractObserver();
	AbstractObserver(const AbstractObserver& observer);
	AbstractObserver(AbstractObserver&& observer) noexcept;
	virtual ~AbstractObserver();

	AbstractObserver& operator = (const AbstractObserver& observer);
	AbstractObserver& operator = (AbstractObserver&& observer) noexcept;

	virtual void notify(Notification* pNf) const = 0;

	virtual NotificationResult notifySync(Notification* pNf) const;
		/// Synchronous notification processing. Blocks and returns a result.
		/// Default implementation throws NotImplementedException.

	[[nodiscard]] virtual bool equals(const AbstractObserver& observer) const = 0;

	[[nodiscard]] virtual bool accepts(const Notification::Ptr& pNf) const = 0;

	[[nodiscard]] virtual bool acceptsSync() const;
		/// Returns true if this observer supports synchronous notification processing.

	[[nodiscard]] virtual AbstractObserver* clone() const = 0;

	virtual void start();
		/// No-op.
		/// This method can be implemented by inheriting classes which require
		/// explicit start in order to begin processing notifications.

	virtual void disable() = 0;

	[[nodiscard]] virtual int backlog() const;
		/// Returns number of queued messages that this Observer has.
		/// For non-active (synchronous) observers, always returns zero.

	void setName(const std::string& name);
		/// Sets the name of the observer in reports of a notification center.
		/// An empty name restores the default. Must be called before the observer
		/// is added, because the center registers a copy.

	[[nodiscard]] std::string getName() const;
		/// Returns the name, by default the type name of the observer.

private:
	std::string _name;
};

//
// inlines
//

inline void AbstractObserver::start()
{
}


inline int AbstractObserver::backlog() const
{
	return 0;
}


} // namespace Poco


#endif // Foundation_AbstractObserver_INCLUDED
