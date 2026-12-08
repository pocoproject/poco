//
// Preparator.h
//
// Definition of the Preparator class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Test_Preparator_INCLUDED
#define Data_Test_Preparator_INCLUDED


#include "Poco/Data/AbstractPreparator.h"
#include "Poco/Any.h"


namespace Poco::Data::Test {


class Preparator: public Poco::Data::AbstractPreparator
	/// A no-op implementation of AbstractPreparator for testing.
{
public:
	Preparator();
		/// Creates the Preparator.

	~Preparator() override;
		/// Destroys the Preparator.

	void prepare(std::size_t pos, const Poco::Int8&) override;
		/// Prepares an Int8.

	void prepare(std::size_t pos, const Poco::UInt8&) override;
		/// Prepares an UInt8.

	void prepare(std::size_t pos, const Poco::Int16&) override;
		/// Prepares an Int16.

	void prepare(std::size_t pos, const Poco::UInt16&) override;
		/// Prepares an UInt16.

	void prepare(std::size_t pos, const Poco::Int32&) override;
		/// Prepares an Int32.

	void prepare(std::size_t pos, const Poco::UInt32&) override;
		/// Prepares an UInt32.

	void prepare(std::size_t pos, const Poco::Int64&) override;
		/// Prepares an Int64.

	void prepare(std::size_t pos, const Poco::UInt64&) override;
		/// Prepares an UInt64.

#ifndef POCO_INT64_IS_LONG
	void prepare(std::size_t pos, const long&) override;
		/// Prepares a long.

	void prepare(std::size_t pos, const unsigned long&) override;
		/// Prepares an unsigned long.
#endif

	void prepare(std::size_t pos, const bool&) override;
		/// Prepares a boolean.

	void prepare(std::size_t pos, const float&) override;
		/// Prepares a float.

	void prepare(std::size_t pos, const double&) override;
		/// Prepares a double.

	void prepare(std::size_t pos, const char&) override;
		/// Prepares a single character.

	void prepare(std::size_t pos, const std::string&) override;
		/// Prepares a string.

	void prepare(std::size_t pos, const Poco::UTF16String&) override;
		/// Prepares a UTF16String.

	void prepare(std::size_t pos, const Poco::Data::BLOB&) override;
		/// Prepares a BLOB.

	void prepare(std::size_t pos, const Poco::Data::CLOB&) override;
		/// Prepares a CLOB.

	void prepare(std::size_t pos, const Poco::Data::Date&) override;
		/// Prepares a Date.

	void prepare(std::size_t pos, const Poco::Data::Time&) override;
		/// Prepares a Time.

	void prepare(std::size_t pos, const Poco::DateTime&) override;
		/// Prepares a DateTime.

	void prepare(std::size_t pos, const Poco::UUID&) override;
		/// Prepares a UUID.

	void prepare(std::size_t pos, const Poco::Any&) override;
		/// Prepares an Any.

	void prepare(std::size_t pos, const Poco::Dynamic::Var&) override;
		/// Prepares a Var.
};


} // namespace Poco::Data::Test


#endif // Data_Test_Preparator_INCLUDED
