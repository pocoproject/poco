//
// RemoteBridgeGenerator.h
//
// Definition of the RemoteBridgeGenerator class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemoteGen_RemoteBridgeGenerator_INCLUDED
#define RemoteGen_RemoteBridgeGenerator_INCLUDED


#include "AbstractGenerator.h"
#include "Poco/CodeGeneration/GeneratorEngine.h"
#include <map>


class RemoteBridgeGenerator: public AbstractGenerator
	/// RemoteBridgeGenerator generates a wrapper extending RemoteObject for a given interface class definition. 
{
public:
	explicit RemoteBridgeGenerator(Poco::CodeGeneration::CppGenerator& cppGen, bool forceSynchronized = true);
		/// Creates the RemoteBridgeGenerator.

	~RemoteBridgeGenerator() override;
		/// Destroys the RemoteBridgeGenerator.

	[[nodiscard]] static std::string generateClassName(const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	[[nodiscard]] static std::string generateQualifiedClassName(const std::string& ns, const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	[[nodiscard]] static std::string generateEventFunctionName(const std::string& eventVarname);

	void structStart(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties) override;
		/// Must not write the namespace

	void methodStart(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties) override;
		/// Writes the method header. Properties contains the properties found in the functions docuementation and in the class documentation.

	void registerCallbacks(Poco::CodeGeneration::GeneratorEngine& e) override;

	[[nodiscard]] std::string newClassName(const Poco::CppParser::Struct* pStruct) override;
		/// generates the new class name based on the old one

	[[nodiscard]] std::vector<std::string> newBaseClasses(const Poco::CppParser::Struct* pStruct) override;

	[[nodiscard]] bool eventsFound() const;
		/// Returns true if events were found

private:
	static void fwdCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void syncFwdCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void eventCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void hasEventsCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void enableEventsCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void enableRemoteEventsCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);

	static void constructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
		/// Code generator for constructor

	static void destructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
		/// Code generator for destructor

	void checkForEventMembers(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties);
		/// checks if the class contains public BasicEvents

	void checkForEventMembersImpl(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties);

	bool _forceSynchronized;
	std::map<std::string, Poco::CodeGeneration::GeneratorEngine::MethodGenerator> _codeInjectors;
	std::set<std::string> _functions;
	std::vector<std::string> _events;
	bool _hasEvents = false;
};


//
// inlines
//
inline std::string RemoteBridgeGenerator::newClassName(const Poco::CppParser::Struct* pStruct)
{
	return RemoteBridgeGenerator::generateClassName(pStruct);
}


inline bool RemoteBridgeGenerator::eventsFound() const
{
	return _hasEvents;
}


#endif // RemoteGen_RemoteBridgeGenerator_INCLUDED
