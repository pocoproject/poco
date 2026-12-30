//
// HeaderDeserializer.h
//
// Library: RemotingNG/REST
// Package: REST
// Module:  HeaderDeserializer
//
// Definition of the HeaderDeserializer class.
//
// Copyright (c) 2010-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_REST_HeaderDeserializer_INCLUDED
#define RemotingNG_REST_HeaderDeserializer_INCLUDED


#include "Poco/RemotingNG/REST/REST.h"
#include "Poco/RemotingNG/REST/ScalarDeserializer.h"
#include "Poco/Net/HTTPMessage.h"


namespace Poco::RemotingNG::REST {


class RemotingNGREST_API HeaderDeserializer: public ScalarDeserializer
	/// The Header Deserializer implementation for the REST Transport.
	///
	/// For more information, please see the Deserializer documentation.
{
public:
	explicit HeaderDeserializer(const Poco::Net::HTTPMessage& message);
		/// Creates the HeaderDeserializer.

	~HeaderDeserializer() override;
		/// Destroys the HeaderDeserializer.

	// Poco::RemotingNG::Deserializer
	bool deserializeNullableBegin(const std::string& name, bool isMandatory, bool& isNull) override;

protected:
	// ScalarDeserializer
	[[nodiscard]] const std::string& deserializeData(const std::string& name, bool isMandatory, bool& found) override;

private:
	const Poco::Net::HTTPMessage& _message;

	static const std::string EMPTY;
};


} // namespace Poco::RemotingNG::REST


#endif // RemotingNG_REST_HeaderDeserializer_INCLUDED
