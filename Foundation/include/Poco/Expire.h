//
// Expire.h
//
// Library: Foundation
// Package: Events
// Module:  Expire
//
// Implementation of the Expire template.
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Expire_INCLUDED
#define Foundation_Expire_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/AbstractDelegate.h"
#include "Poco/Timestamp.h"


namespace Poco {


template <class TArgs>
class Expire: public AbstractDelegate<TArgs>
	/// Decorator for AbstractDelegate adding automatic
	/// expiration of registrations to AbstractDelegate's.
{
public:
	Expire(const AbstractDelegate<TArgs>& p, Timestamp::TimeDiff expireMillisecs):
		_pDelegate(p.clone()),
		_expire(expireMillisecs*1000)
	{
	}

	Expire(const Expire& expire):
		AbstractDelegate<TArgs>(expire),
		_pDelegate(expire._pDelegate->clone()),
		_expire(expire._expire),
		_creationTime(expire._creationTime)
	{
	}

	~Expire() override
	{
		delete _pDelegate;
	}

	Expire() = delete;

	Expire& operator = (const Expire& expire)
	{
		if (&expire != this)
		{
			delete this->_pDelegate;
			this->_pDelegate    = expire._pDelegate->clone();
			this->_expire       = expire._expire;
			this->_creationTime = expire._creationTime;
			this->_pTarget = expire._pTarget;
		}
		return *this;
	}

	bool notify(const void* sender, TArgs& arguments) override
	{
		if (!expired())
			return this->_pDelegate->notify(sender, arguments);
		else
			return false;
	}

	[[nodiscard]] bool equals(const AbstractDelegate<TArgs>& other) const override
	{
		return other.equals(*_pDelegate);
	}

	[[nodiscard]] AbstractDelegate<TArgs>* clone() const override
	{
		return new Expire(*this);
	}

	void disable() override
	{
		_pDelegate->disable();
	}

	[[nodiscard]] const AbstractDelegate<TArgs>* unwrap() const override
	{
		return this->_pDelegate;
	}

protected:
	[[nodiscard]] bool expired() const
	{
		return _creationTime.isElapsed(_expire);
	}

	AbstractDelegate<TArgs>* _pDelegate;
	Timestamp::TimeDiff _expire;
	Timestamp _creationTime;
};


template <>
class Expire<void>: public AbstractDelegate<void>
	/// Decorator for AbstractDelegate adding automatic
	/// expiration of registrations to AbstractDelegate's.
{
public:
	Expire(const AbstractDelegate<void>& p, Timestamp::TimeDiff expireMillisecs):
		_pDelegate(p.clone()),
		_expire(expireMillisecs*1000)
	{
	}

	Expire(const Expire& expire):
		AbstractDelegate<void>(expire),
		_pDelegate(expire._pDelegate->clone()),
		_expire(expire._expire),
		_creationTime(expire._creationTime)
	{
	}

	~Expire() override
	{
		delete _pDelegate;
	}

	Expire() = delete;

	Expire& operator = (const Expire& expire)
	{
		if (&expire != this)
		{
			delete this->_pDelegate;
			this->_pDelegate    = expire._pDelegate->clone();
			this->_expire       = expire._expire;
			this->_creationTime = expire._creationTime;
			//this->_pTarget = expire._pTarget;
		}
		return *this;
	}

	bool notify(const void* sender) override
	{
		if (!expired())
			return this->_pDelegate->notify(sender);
		else
			return false;
	}

	[[nodiscard]] bool equals(const AbstractDelegate<void>& other) const override
	{
		return other.equals(*_pDelegate);
	}

	[[nodiscard]] AbstractDelegate<void>* clone() const override
	{
		return new Expire(*this);
	}

	void disable() override
	{
		_pDelegate->disable();
	}

	[[nodiscard]] const AbstractDelegate<void>* unwrap() const override
	{
		return this->_pDelegate;
	}

protected:
	[[nodiscard]] bool expired() const
	{
		return _creationTime.isElapsed(_expire);
	}

	AbstractDelegate<void>* _pDelegate;
	Timestamp::TimeDiff _expire;
	Timestamp _creationTime;
};


} // namespace Poco


#endif // Foundation_Expire_INCLUDED
