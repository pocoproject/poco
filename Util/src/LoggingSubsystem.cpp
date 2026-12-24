//
// LoggingSubsystem.cpp
//
// Library: Util
// Package: Application
// Module:  LoggingSubsystem
//
// Copyright (c) 2004-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/LoggingSubsystem.h"
#include "Poco/Util/LoggingConfigurator.h"
#include "Poco/Util/Application.h"
#include "Poco/Logger.h"
#include "Poco/LoggingRegistry.h"


using Poco::Logger;
using namespace std::string_literals;


namespace Poco::Util {


LoggingSubsystem::LoggingSubsystem() = default;


LoggingSubsystem::~LoggingSubsystem() = default;


const char* LoggingSubsystem::name() const
{
	return "Logging Subsystem";
}


void LoggingSubsystem::initialize(Application& app)
{
	LoggingConfigurator configurator;
	configurator.configure(app.configPtr());
	std::string logger = app.config().getString("application.logger"s, "Application"s);
	app.setLogger(Logger::get(logger));
}


void LoggingSubsystem::uninitialize()
{
	// In this order: an AsyncChannel delivers its queue when the last reference
	// to it is gone, and the registry has one. If the target is a logger, that
	// logger still needs its own channel then.
	LoggingRegistry::defaultRegistry().clear();
	Logger::shutdown();
}


} // namespace Poco::Util
