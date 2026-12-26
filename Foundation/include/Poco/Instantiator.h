//
// Instantiator.h
//
// Library: Foundation
// Package: Core
// Module:  Instantiator
//
// Definition of the Instantiator class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Instantiator_INCLUDED
#define Foundation_Instantiator_INCLUDED


#include "Poco/Foundation.h"
#include <concepts>


namespace Poco {


template <class Base>
class AbstractInstantiator
	/// The common base class for all Instantiator instantiations.
	/// Used by DynamicFactory.
{
public:
	AbstractInstantiator()
		/// Creates the AbstractInstantiator.
		= default;

	virtual ~AbstractInstantiator()
		/// Destroys the AbstractInstantiator.
		= default;

	[[nodiscard]] virtual Base* createInstance() const = 0;
		/// Creates an instance of a concrete subclass of Base.

	AbstractInstantiator(const AbstractInstantiator&) = delete;
	AbstractInstantiator& operator=(const AbstractInstantiator&) = delete;
};


template <class C, class Base>
class Instantiator: public AbstractInstantiator<Base>
	/// A template class for the easy instantiation of
	/// instantiators.
	///
	/// For the Instantiator to work, the class of which
	/// instances are to be instantiated must have a no-argument
	/// constructor.
{
public:
	Instantiator() = default;
		/// Creates the Instantiator.

	~Instantiator() override = default;
		/// Destroys the Instantiator.

	[[nodiscard]] Base* createInstance() const override
	{
		static_assert(std::derived_from<C, Base>, "Instantiator requires a class that derives publicly from Base");
		return new C;
	}
};


} // namespace Poco


#endif // Foundation_Instantiator_INCLUDED
