//
// Mail.cpp
//
// This sample demonstrates the MailMessage and SecureSMTPClientSession classes.
//
// The password is read from the environment, because every user of the computer
// can see the command line arguments of a program in the process list.
//
// Copyright (c) 2005-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/MailMessage.h"
#include "Poco/Net/MailRecipient.h"
#include "Poco/Net/SecureSMTPClientSession.h"
#include "Poco/Net/StringPartSource.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/ConsoleCertificateHandler.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Environment.h"
#include "Poco/SharedPtr.h"
#include "Poco/Path.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::Net::MailMessage;
using Poco::Net::MailRecipient;
using Poco::Net::SMTPClientSession;
using Poco::Net::SecureSMTPClientSession;
using Poco::Net::StringPartSource;
using Poco::Net::SSLManager;
using Poco::Net::Context;
using Poco::Net::InvalidCertificateHandler;
using Poco::Net::ConsoleCertificateHandler;
using Poco::SharedPtr;
using Poco::Path;
using Poco::Exception;


class SSLInitializer
{
public:
	SSLInitializer();
	~SSLInitializer();
};


SSLInitializer::SSLInitializer()
{
	Poco::Net::initializeSSL();
}


SSLInitializer::~SSLInitializer()
{
	Poco::Net::uninitializeSSL();
}


const unsigned char PocoLogo[] =
{
	#include "PocoLogo.hpp"
};


constexpr Poco::UInt16 SUBMISSION_PORT = 587;
constexpr const char* PASSWORD_VARIABLE = "MAIL_PASSWORD";


int main(int argc, char** argv)
{
	SSLInitializer sslInitializer;

	if (argc != 4 && argc != 5)
	{
		Path p(argv[0]);
		std::cerr << "usage: " << p.getBaseName() << " <mailhost> <sender> <recipient> [<username>]" << std::endl;
		std::cerr << "       Send an email greeting from <sender> to <recipient>," << std::endl;
		std::cerr << "       using a secure connection to the SMTP server at <mailhost>." << std::endl;
		std::cerr << "       The port is 587 with a user name, otherwise 25." << std::endl;
		std::cerr << "       The environment variable " << PASSWORD_VARIABLE << " holds the password." << std::endl;
		return 1;
	}

	std::string mailhost(argv[1]);
	std::string sender(argv[2]);
	std::string recipient(argv[3]);
	std::string username(argc == 5 ? argv[4] : "");
	std::string password(Poco::Environment::get(PASSWORD_VARIABLE, ""));
	if (!username.empty() && password.empty())
	{
		std::cerr << "The environment variable " << PASSWORD_VARIABLE << " must hold the password." << std::endl;
		return 1;
	}

	try
	{
		// ask the user via console
		SharedPtr<InvalidCertificateHandler> pCertificateHandler = new ConsoleCertificateHandler(false);
		Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", "", "", Context::VERIFY_RELAXED, 9, true);
		SSLManager::instance().initializeClient(nullptr, pCertificateHandler, pContext);

		MailMessage message;
		message.setSender(sender);
		message.addRecipient(MailRecipient(MailRecipient::PRIMARY_RECIPIENT, recipient));
		message.setSubject("Hello from the POCO C++ Libraries");
		std::string content;
		content += "Hello ";
		content += recipient;
		content += ",\r\n\r\n";
		content += "This is a greeting from the POCO C++ Libraries.\r\n\r\n";
		std::string logo(reinterpret_cast<const char*>(PocoLogo), sizeof(PocoLogo));
		message.addContent(new StringPartSource(content));
		message.addAttachment("logo", new StringPartSource(logo, "image/gif"));

		SecureSMTPClientSession session(mailhost, username.empty() ? SMTPClientSession::SMTP_PORT : SUBMISSION_PORT);
		session.login();
		if (!session.startTLS(pContext)) throw Poco::Net::SMTPException("The server does not support STARTTLS");
		if (!username.empty())
		{
			session.login(SMTPClientSession::AUTH_LOGIN, username, password);
		}
		session.sendMessage(message);
		session.close();
	}
	catch (Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
