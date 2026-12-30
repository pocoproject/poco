//
// Process_WIN32U.h
//
// Library: Foundation
// Package: Processes
// Module:  Process
//
// Definition of the ProcessImpl class for WIN32.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Process_WIN32U_INCLUDED
#define Foundation_Process_WIN32U_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/RefCountedObject.h"
#include <vector>
#include <map>
#include "Poco/UnWindows.h"


namespace Poco {


class Pipe;


class Foundation_API ProcessHandleImpl: public RefCountedObject
{
public:
	ProcessHandleImpl(HANDLE _hProcess, UInt32 pid);
	ProcessHandleImpl(const ProcessHandleImpl&) = delete;
	ProcessHandleImpl& operator = (const ProcessHandleImpl&) = delete;
	~ProcessHandleImpl() override;

	[[nodiscard]] UInt32 id() const;
	[[nodiscard]] HANDLE process() const;
	int wait() const;
	int tryWait() const;
	void closeHandle();

private:
	HANDLE _hProcess;
	UInt32 _pid;
};


class Foundation_API ProcessImpl
{
public:
	using PIDImpl = UInt32;
	using ArgsImpl = std::vector<std::string>;
	using EnvImpl = std::map<std::string, std::string>;

	[[nodiscard]] static PIDImpl idImpl();
	static void timesImpl(long& userTime, long& kernelTime);
	static void timesMicrosecondsImpl(Poco::Int64& userTime, Poco::Int64& kernelTime);
	static ProcessHandleImpl* launchImpl(
		const std::string& command,
		const ArgsImpl& args,
		const std::string& initialDirectory,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		const EnvImpl& env,
		int options = 0,
		HANDLE job = nullptr);
	static void killImpl(ProcessHandleImpl& handle);
	static void killImpl(PIDImpl pid);
	[[nodiscard]] static bool isRunningImpl(const ProcessHandleImpl& handle);
	[[nodiscard]] static bool isRunningImpl(PIDImpl pid);
	static void requestTerminationImpl(PIDImpl pid, int options);
	[[nodiscard]] static std::string terminationEventName(PIDImpl pid);
	[[nodiscard]] static bool mustEscapeArg(const std::string& arg);
	[[nodiscard]] static std::string escapeArg(const std::string& arg);
};


} // namespace Poco


#endif // Foundation_Process_WIN32U_INCLUDED
