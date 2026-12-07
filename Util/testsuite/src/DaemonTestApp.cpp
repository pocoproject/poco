//
// DaemonTestApp.cpp
//
// Helper program for ServerApplicationTest: writes to stdout, registers an
// atexit handler and runs a ServerApplication that returns at once or raises SIGSYS.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/ServerApplication.h"
#include "Poco/Exception.h"
#include "Poco/Process.h"
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>


using Poco::Util::Application;
using Poco::Util::ServerApplication;


namespace
{
	[[nodiscard]] std::string& markerPath()
		/// Returns the path of the file that writeMarker() appends to.
	{
		static std::string path;
		return path;
	}


	void writeMarker()
		/// Appends the ID of the process that runs the atexit handlers to the marker file.
	{
		std::ofstream ostr(markerPath(), std::ios::app);
		ostr << Poco::Process::id() << '\n';
	}


	class DaemonTestApp: public ServerApplication
		/// A ServerApplication whose main() returns at once or raises SIGSYS.
	{
	public:
		DaemonTestApp() = delete;
			/// Not supported; the behavior of main() must be given.

		explicit DaemonTestApp(bool raiseSignal);
			/// Creates the DaemonTestApp. If raiseSignal is true, main() raises SIGSYS.

		~DaemonTestApp() override = default;
			/// Destroys the DaemonTestApp.

	protected:
		int main(const ArgVec&) override;
			/// Raises SIGSYS if requested, otherwise returns EXIT_OK.

	private:
		bool _raiseSignal;
	};


	DaemonTestApp::DaemonTestApp(bool raiseSignal):
		_raiseSignal(raiseSignal)
	{
	}


	int DaemonTestApp::main(const ArgVec&)
	{
		if (_raiseSignal) std::raise(SIGSYS);
		return Application::EXIT_OK;
	}
}


int main(int argc, char** argv)
	/// Usage: DaemonTestApp [--wide-output] [--raise-sigsys] [--daemon] <marker file>
	/// The marker file is given by an absolute path, because the daemon
	/// changes its working directory to the root directory.
{
	static constexpr std::size_t MIN_ARGC = 2;

	Application::ArgVec args(argv, argv + argc);
	// ServerApplication does not know this option.
	const bool wideOutput = args.size() > 1 && args[1] == "--wide-output";
	if (wideOutput) args.erase(args.begin() + 1);
	const bool raiseSignal = args.size() > 1 && args[1] == "--raise-sigsys";
	if (raiseSignal) args.erase(args.begin() + 1);
	if (args.size() < MIN_ARGC) return Application::EXIT_USAGE;
	// Without synchronization, libstdc++ buffers std::wcout apart from stdout.
	if (wideOutput) std::ios::sync_with_stdio(false);
	markerPath() = args.back();
	if (std::atexit(writeMarker) != 0) return Application::EXIT_SOFTWARE;
	std::printf("before daemon\n");
	if (wideOutput) std::wcout << L"wide before daemon\n";
	try
	{
		DaemonTestApp app(raiseSignal);
		return app.run(args);
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << '\n';
		return Application::EXIT_SOFTWARE;
	}
	catch (std::exception& exc)
	{
		std::cerr << exc.what() << '\n';
		return Application::EXIT_SOFTWARE;
	}
}
