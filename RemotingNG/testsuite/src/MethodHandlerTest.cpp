//
// MethodHandlerTest.cpp
//
// Library: RemotingNG
// Package: ORB
// Module:  MethodHandlerTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MethodHandlerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/BinarySerializer.h"
#include "Poco/RemotingNG/SerializerBase.h"
#include "Poco/Exception.h"
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <vector>


using Poco::RemotingNG::SerializerBase;


namespace
{
	struct FaultRecord
	{
		std::vector<std::string> calls;
		std::string reportedMethod;
		std::string reportedClassName;
		SerializerBase::MessageType replyType = SerializerBase::MESSAGE_REPLY;
		std::string faultName;
		std::string faultClassName;
		std::string faultMessage;
	};

	class RecordingSerializer: public Poco::RemotingNG::BinarySerializer
	{
	public:
		explicit RecordingSerializer(FaultRecord& record):
			_record(record)
		{
		}

		void serializeFaultMessage(const std::string& name, const Poco::Exception& exc) override
		{
			_record.calls.emplace_back("serializeFaultMessage");
			_record.faultName = name;
			_record.faultClassName = exc.className();
			_record.faultMessage = exc.message();
		}

	private:
		FaultRecord& _record;
	};

	class RecordingServerTransport: public Poco::RemotingNG::ServerTransport
	{
	public:
		explicit RecordingServerTransport(FaultRecord& record):
			_record(record),
			_serializer(record)
		{
		}

		Poco::RemotingNG::Deserializer& beginRequest() override
		{
			throw Poco::NotImplementedException("beginRequest");
		}

		Poco::RemotingNG::Serializer& sendReply(SerializerBase::MessageType messageType) override
		{
			_record.calls.emplace_back("sendReply");
			_record.replyType = messageType;
			return _serializer;
		}

		void endRequest() override
		{
		}

		void reportException(const std::string& method, const Poco::Exception& exc) override
		{
			_record.calls.emplace_back("reportException");
			_record.reportedMethod = method;
			_record.reportedClassName = exc.className();
		}

	private:
		FaultRecord& _record;
		RecordingSerializer _serializer;
	};

	class TestMethodHandler: public Poco::RemotingNG::MethodHandler
	{
	public:
		using MethodHandler::replyFault;
		using MethodHandler::reportAndReplyFault;

		void invoke(Poco::RemotingNG::ServerTransport& /*transport*/, Poco::RemotingNG::Deserializer& /*deserializer*/, Poco::RemotingNG::RemoteObject::Ptr /*pRemoteObject*/) override
		{
		}
	};

	template <typename E>
	FaultRecord replyFaultFor(const E& exc)
	{
		FaultRecord record;
		RecordingServerTransport transport(record);
		try
		{
			throw exc;
		}
		catch (...)
		{
			TestMethodHandler::replyFault(transport, "find");
		}
		return record;
	}

	template <typename E>
	FaultRecord reportAndReplyFaultFor(const E& exc)
	{
		FaultRecord record;
		RecordingServerTransport transport(record);
		try
		{
			throw exc;
		}
		catch (...)
		{
			TestMethodHandler::reportAndReplyFault(transport, "Tester::find", "find");
		}
		return record;
	}
}


MethodHandlerTest::MethodHandlerTest(const std::string& name): CppUnit::TestCase(name)
{
}


MethodHandlerTest::~MethodHandlerTest() = default;


void MethodHandlerTest::testReplyFaultKeepsPocoExceptionClass()
{
	const FaultRecord record = replyFaultFor(Poco::NotFoundException("missing"));
	assertTrue (record.calls == std::vector<std::string>({"sendReply", "serializeFaultMessage"}));
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::NotFoundException).name(), record.faultClassName);
	assertMessageEqual ("missing", record.faultMessage);
}


void MethodHandlerTest::testReplyFaultConvertsStdException()
{
	const FaultRecord record = replyFaultFor(std::runtime_error("boom"));
	assertTrue (record.calls == std::vector<std::string>({"sendReply", "serializeFaultMessage"}));
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::Exception).name(), record.faultClassName);
	assertMessageEqual ("boom", record.faultMessage);
}


void MethodHandlerTest::testReplyFaultConvertsUnknownException()
{
	const FaultRecord record = replyFaultFor(42);
	assertTrue (record.calls == std::vector<std::string>({"sendReply", "serializeFaultMessage"}));
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::Exception).name(), record.faultClassName);
	assertMessageEqual ("Unknown Exception", record.faultMessage);
}


void MethodHandlerTest::testReportAndReplyFaultKeepsPocoExceptionClass()
{
	const FaultRecord record = reportAndReplyFaultFor(Poco::NotFoundException("missing"));
	assertTrue (record.calls == std::vector<std::string>({"reportException", "sendReply", "serializeFaultMessage"}));
	assertEqual ("Tester::find", record.reportedMethod);
	assertEqual (typeid(Poco::NotFoundException).name(), record.reportedClassName);
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::NotFoundException).name(), record.faultClassName);
	assertMessageEqual ("missing", record.faultMessage);
}


void MethodHandlerTest::testReportAndReplyFaultConvertsStdException()
{
	const FaultRecord record = reportAndReplyFaultFor(std::runtime_error("boom"));
	assertTrue (record.calls == std::vector<std::string>({"reportException", "sendReply", "serializeFaultMessage"}));
	assertEqual ("Tester::find", record.reportedMethod);
	assertEqual (typeid(Poco::Exception).name(), record.reportedClassName);
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::Exception).name(), record.faultClassName);
	assertMessageEqual ("boom", record.faultMessage);
}


void MethodHandlerTest::testReportAndReplyFaultConvertsUnknownException()
{
	const FaultRecord record = reportAndReplyFaultFor(42);
	assertTrue (record.calls == std::vector<std::string>({"reportException", "sendReply", "serializeFaultMessage"}));
	assertEqual ("Tester::find", record.reportedMethod);
	assertEqual (typeid(Poco::Exception).name(), record.reportedClassName);
	assertTrue (record.replyType == SerializerBase::MESSAGE_FAULT);
	assertEqual ("find", record.faultName);
	assertEqual (typeid(Poco::Exception).name(), record.faultClassName);
	assertMessageEqual ("Unknown Exception", record.faultMessage);
}


void MethodHandlerTest::setUp()
{
}


void MethodHandlerTest::tearDown()
{
}


CppUnit::Test* MethodHandlerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MethodHandlerTest");

	CppUnit_addTest(pSuite, MethodHandlerTest, testReplyFaultKeepsPocoExceptionClass);
	CppUnit_addTest(pSuite, MethodHandlerTest, testReplyFaultConvertsStdException);
	CppUnit_addTest(pSuite, MethodHandlerTest, testReplyFaultConvertsUnknownException);
	CppUnit_addTest(pSuite, MethodHandlerTest, testReportAndReplyFaultKeepsPocoExceptionClass);
	CppUnit_addTest(pSuite, MethodHandlerTest, testReportAndReplyFaultConvertsStdException);
	CppUnit_addTest(pSuite, MethodHandlerTest, testReportAndReplyFaultConvertsUnknownException);

	return pSuite;
}
