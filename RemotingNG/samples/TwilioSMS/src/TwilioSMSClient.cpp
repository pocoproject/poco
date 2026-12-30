//
// TwilioSMSClient.cpp
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Twilio/TwilioSMSEndpointClientHelper.h"
#include "Poco/RemotingNG/REST/TransportFactory.h"
#include "Poco/RemotingNG/REST/Transport.h"
#include "Poco/RemotingNG/REST/RESTServerException.h"
#include "Poco/RemotingNG/Proxy.h"
#include "Poco/RemotingNG/Credentials.h"
#include "Poco/Net/HTTPSSessionInstantiator.h"
#include "Poco/Environment.h"
#include <iostream>


template <class I>
Poco::RemotingNG::REST::Transport& transportFromInterface(Poco::AutoPtr<I> pInterface)
{
    Poco::RemotingNG::Proxy::Ptr pProxy = pInterface.template cast<Poco::RemotingNG::Proxy>();
    if (pProxy != nullptr)
    {
        return static_cast<Poco::RemotingNG::REST::Transport&>(pProxy->remoting__transport());
    }
    else throw Poco::BadCastException();
}


int main(int argc, char** argv)
{
	try
	{
		// parameters from the environment, to keep the token out of the source code
		const std::string accountSID = Poco::Environment::get("TWILIO_ACCOUNT_SID", "");
		const std::string authToken = Poco::Environment::get("TWILIO_AUTH_TOKEN", "");
		const std::string from = Poco::Environment::get("TWILIO_FROM", "");
		const std::string to = Poco::Environment::get("TWILIO_TO", "");
		const std::string body = "Hello, world!";
		if (accountSID.empty() || authToken.empty() || from.empty() || to.empty())
		{
			std::cerr
				<< "Set these environment variables:\n"
				<< "  TWILIO_ACCOUNT_SID  the SID of the Twilio account\n"
				<< "  TWILIO_AUTH_TOKEN   the authentication token of the account\n"
				<< "  TWILIO_FROM         the sender\n"
				<< "  TWILIO_TO           the telephone number of the receiver" << std::endl;
			return 1;
		}

		// register transport
		Poco::RemotingNG::REST::TransportFactory::registerFactory();

		// enable HTTPS
		Poco::RemotingNG::REST::Transport::httpSessionFactory().registerProtocol(
			"https",
			new Poco::Net::HTTPSSessionInstantiator
		);

		// get proxy for Twilio SMS web service
		Twilio::ITwilioSMSEndpoint::Ptr pSMSEndpoint = Twilio::TwilioSMSEndpointClientHelper::find("https://api.twilio.com/2010-04-01/Accounts/{accountSID}/Messages.json", "rest");

		// authenticate
		Poco::RemotingNG::REST::Transport& trans = transportFromInterface(pSMSEndpoint);
		trans.setAuthentication(Poco::RemotingNG::REST::Transport::AUTH_BASIC);
		Poco::RemotingNG::Credentials creds;
		creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, accountSID);
		creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, authToken);
		trans.setCredentials(creds);

		// invoke web service
		Twilio::TwilioSMSResponse response = pSMSEndpoint->post(accountSID, from, to, body);

		std::cout << "status: " << response.status << std::endl;
		std::cout << "uri: " << response.uri << std::endl;
	}
	catch (Poco::RemotingNG::REST::RESTServerException& exc)
	{
		std::cerr
			<< exc.displayText() << "\n"
			<< "  Status: " << exc.status() << "\n"
			<< "  Reason: " << exc.reason() << "\n"
			<< "  Error:  " << exc.error() << "\n"
			<< "  Detail: " << exc.detail() << std::endl;
		return 1;
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
