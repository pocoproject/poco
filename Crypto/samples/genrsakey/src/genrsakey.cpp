//
// genrsakey.cpp
//
// This sample demonstrates the RSAKey class: it generates an RSA key pair
// and writes the public and the private key to files in PEM format.
//
// The passphrase is read from the environment, because every user of the computer
// can see the command line arguments of a program in the process list.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/Crypto.h"
#include "Poco/Crypto/RSAKey.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/OptionException.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#if defined(POCO_OS_FAMILY_UNIX)
#include <sys/stat.h>
#endif
#include <iostream>
#include <string>
#include <vector>


using Poco::Crypto::RSAKey;
using Poco::Util::Application;
using Poco::Util::HelpFormatter;
using Poco::Util::Option;
using Poco::Util::OptionCallback;
using Poco::Util::OptionSet;
using Poco::Environment;
using Poco::File;


class RSAApp: public Application
	/// Generates an RSA key pair.
	///
	/// Try genrsakey --help (on Unix platforms) or genrsakey /help (elsewhere) for
	/// more information.
{
public:
	RSAApp();
	~RSAApp() override;

protected:
	void defineOptions(OptionSet& options) override;
	int main(const std::vector<std::string>& args) override;

private:
	void handleHelp(const std::string& name, const std::string& value);
	void handleKeyLength(const std::string& name, const std::string& value);
	void handleFile(const std::string& name, const std::string& value);
	void handleUnencrypted(const std::string& name, const std::string& value);

	void displayHelp() const;

	[[nodiscard]] std::string getPassphrase() const;
		/// Returns the passphrase for the private key file, which is
		/// empty if the user wants a file without encryption.
		///
		/// Throws a MissingOptionException or an IncompatibleOptionsException
		/// if there is not exactly one of the passphrase and the option.

	static void createNewFile(const std::string& path);
		/// Creates an empty file. Throws a FileExistsException if the file exists.

	static void saveKey(
		const RSAKey& key,
		const std::string& publicKeyFile,
		const std::string& privateKeyFile,
		const std::string& passphrase);
		/// Writes both files, or none if there is an error. Existing files are not changed.

	static constexpr const char* PASSPHRASE_VARIABLE = "GENRSAKEY_PASSPHRASE";

	bool _helpRequested = false;
	bool _unencrypted = false;
	RSAKey::KeyLength _keyLength = RSAKey::KL_4096;
	std::string _file;
};


RSAApp::RSAApp()
{
	Poco::Crypto::initializeCrypto();
}


RSAApp::~RSAApp()
{
	Poco::Crypto::uninitializeCrypto();
}


void RSAApp::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<RSAApp>(this, &RSAApp::handleHelp)));

	options.addOption(
		Option("key", "k", "define the key length in bits (default 4096)")
			.required(false)
			.repeatable(false)
			.argument("2048|4096")
			.callback(OptionCallback<RSAApp>(this, &RSAApp::handleKeyLength)));

	options.addOption(
		Option("file", "f", "define the base name of the files: the public key is written to <name>.pub, "
			"the private key to <name>.priv")
			.required(true)
			.repeatable(false)
			.argument("name")
			.callback(OptionCallback<RSAApp>(this, &RSAApp::handleFile)));

	options.addOption(
		Option("unencrypted", "", "write the private key without encryption")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<RSAApp>(this, &RSAApp::handleUnencrypted)));
}


int RSAApp::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
		return Application::EXIT_OK;
	}
	if (!args.empty()) throw Poco::Util::UnexpectedArgumentException(args.front());

	const std::string passphrase = getPassphrase();
	const std::string publicKeyFile = _file + ".pub";
	const std::string privateKeyFile = _file + ".priv";

	logger().information("Generating an RSA key with %d bits", static_cast<int>(_keyLength));
	const RSAKey key(_keyLength, RSAKey::EXP_LARGE);
	saveKey(key, publicKeyFile, privateKeyFile, passphrase);
	logger().information("Key saved to %s and %s", publicKeyFile, privateKeyFile);
	return Application::EXIT_OK;
}


void RSAApp::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	stopOptionsProcessing();
}


void RSAApp::handleKeyLength(const std::string& name, const std::string& value)
{
	if (value == "2048")
		_keyLength = RSAKey::KL_2048;
	else if (value == "4096")
		_keyLength = RSAKey::KL_4096;
	else
		throw Poco::Util::InvalidArgumentException("The key length must be 2048 or 4096", value);
}


void RSAApp::handleFile(const std::string& name, const std::string& value)
{
	if (value.empty()) throw Poco::Util::InvalidArgumentException("The file name must not be empty");
	_file = value;
}


void RSAApp::handleUnencrypted(const std::string& name, const std::string& value)
{
	_unencrypted = true;
}


void RSAApp::displayHelp() const
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("Application for generating RSA public/private key pairs.");
	helpFormatter.setFooter(std::string("The environment variable ") + PASSPHRASE_VARIABLE +
		" holds the passphrase that encrypts the private key file. Existing files are not overwritten.");
	helpFormatter.format(std::cout);
}


std::string RSAApp::getPassphrase() const
{
	std::string passphrase = Environment::get(PASSPHRASE_VARIABLE, "");
	if (passphrase.empty() && !_unencrypted)
	{
		throw Poco::Util::MissingOptionException(std::string("Set the environment variable ") +
			PASSPHRASE_VARIABLE + " or use the option --unencrypted");
	}
	if (!passphrase.empty() && _unencrypted)
	{
		throw Poco::Util::IncompatibleOptionsException(std::string("The environment variable ") +
			PASSPHRASE_VARIABLE + " is set and the option --unencrypted is given");
	}
	return passphrase;
}


void RSAApp::createNewFile(const std::string& path)
{
	if (!File(path).createFile()) throw Poco::FileExistsException(path);
}


void RSAApp::saveKey(
	const RSAKey& key,
	const std::string& publicKeyFile,
	const std::string& privateKeyFile,
	const std::string& passphrase)
{
	// The files are created before the keys are written, so that they always belong to this user.
	std::vector<std::string> created;
	try
	{
		createNewFile(publicKeyFile);
		created.push_back(publicKeyFile);
		key.save(publicKeyFile);
#if defined(POCO_OS_FAMILY_UNIX)
		// Only the owner gets access to the private key file. The mask applies to the whole process.
		// On Windows, the file inherits the permissions of the directory.
		::umask(S_IRWXG | S_IRWXO);
#endif
		createNewFile(privateKeyFile);
		created.push_back(privateKeyFile);
		key.save("", privateKeyFile, passphrase);
	}
	catch (...)
	{
		for (const auto& path: created) File(path).remove();
		throw;
	}
}


POCO_APP_MAIN(RSAApp)
