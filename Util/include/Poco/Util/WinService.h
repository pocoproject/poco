//
// WinService.h
//
// Library: Util
// Package: Windows
// Module:  WinService
//
// Definition of the WinService class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Util_WinService_INCLUDED
#define Util_WinService_INCLUDED


#include "Poco/Util/Util.h"
#include "Poco/UnWindows.h"
#include <vector>


#define POCO_LPQUERY_SERVICE_CONFIG LPQUERY_SERVICE_CONFIGW
#define POCO_LPSERVICE_FAILURE_ACTION LPSERVICE_FAILURE_ACTIONSW


namespace Poco::Util {


class Util_API WinService
	/// This class provides an object-oriented interface to
	/// the Windows Service Control Manager for registering,
	/// unregistering, configuring, starting and stopping
	/// services.
	///
	/// This class is only available on Windows platforms.
{
public:
	enum class Startup
	{
		SVC_AUTO_START,
		SVC_MANUAL_START,
		SVC_DISABLED
	};

	using enum Startup;

	enum class FailureActionType
	{
		SVC_NONE,
		SVC_REBOOT,
		SVC_RESTART,
		SVC_RUN_COMMAND
	};

	using enum FailureActionType;

	struct FailureAction
	{
		FailureActionType type;
		int delay;
	};

	using FailureActionVector = std::vector<FailureAction>;
	using FailureActionTypeVector = std::vector<FailureActionType>;

	explicit WinService(const std::string& name);
		/// Creates the WinService, using the given service name.

	WinService(SC_HANDLE scmHandle, const std::string& name);
		/// Creates the WinService, using the given connection to
		/// a Windows Service Manager and the given service name.
		///
		/// The class will close the given scmHandle on destruction

	WinService(const WinService&) = delete;
	WinService& operator = (const WinService&) = delete;

	~WinService();
		/// Destroys the WinService.

	[[nodiscard]] const std::string& name() const;
		/// Returns the service name.

	[[nodiscard]] std::string displayName() const;
		/// Returns the service's display name.

	[[nodiscard]] std::string path() const;
		/// Returns the path to the service executable.
		///
		/// Throws a NotFoundException if the service has not been registered.

	void registerService(const std::string& path, const std::string& displayName);
		/// Creates a Windows service with the executable specified by path
		/// and the given displayName.
		///
		/// Throws a ExistsException if the service has already been registered.

	void registerService(const std::string& path);
		/// Creates a Windows service with the executable specified by path
		/// and the given displayName. The service name is used as display name.
		///
		/// Throws a ExistsException if the service has already been registered.

	void unregisterService();
		/// Deletes the Windows service.
		///
		/// Throws a NotFoundException if the service has not been registered.

	[[nodiscard]] bool isRegistered() const;
		/// Returns true if the service has been registered with the Service Control Manager.

	[[nodiscard]] bool isRunning() const;
		/// Returns true if the service is currently running.

	[[nodiscard]] bool isStopped() const;
		/// Returns true if the service is currently stopped.

	void start();
		/// Starts the service.
		/// Does nothing if the service is already running.
		///
		/// Throws a NotFoundException if the service has not been registered.

	void stop();
		/// Stops the service.
		/// Does nothing if the service is not running.
		///
		/// Throws a NotFoundException if the service has not been registered.

	void setStartup(Startup startup);
		/// Sets the startup mode for the service.

	[[nodiscard]] Startup getStartup() const;
		/// Returns the startup mode for the service.

	void setFailureActions(FailureActionVector failureActions, const std::string& command = "", const std::string& rebootMessage = "");
		/// Sets the Failure Actions for the service.
		/// If one of the Actions is SVC_RUN_COMMAND the command Parameter is added.
		/// If one of the Actions is SVC_REBOOT the Reboot Message is set.

	[[nodiscard]] FailureActionTypeVector getFailureActions() const;
		/// Returns the Failure Actions for the service.

	void setDescription(const std::string& description);
		/// Sets the service description in the registry.

	[[nodiscard]] std::string getDescription() const;
		/// Returns the service description from the registry.

	static constexpr int STARTUP_TIMEOUT = 30000;

protected:
	static const std::string REGISTRY_KEY;
	static const std::string REGISTRY_DESCRIPTION;

private:
	void open() const;
	[[nodiscard]] bool tryOpen() const;
	void close() const;
	[[nodiscard]] POCO_LPQUERY_SERVICE_CONFIG config() const;

	std::string       _name;
	SC_HANDLE         _scmHandle;
	mutable SC_HANDLE _svcHandle = nullptr;
};


} // namespace Poco::Util


#endif // Util_WinService_INCLUDED
