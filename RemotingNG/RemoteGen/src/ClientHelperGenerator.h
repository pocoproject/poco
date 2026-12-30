//
// ClientHelperGenerator.h
//
// Definition of the ClientHelperGenerator class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemoteGen_ClientHelperGenerator_INCLUDED
#define RemoteGen_ClientHelperGenerator_INCLUDED


#include "AbstractGenerator.h"
#include "Poco/CodeGeneration/CppGenerator.h"


class ClientHelperGenerator: public AbstractGenerator
	/// ClientHelperGenerator generates a proxy for a given class definition. C++ specific. 
{
public:

	explicit ClientHelperGenerator(Poco::CodeGeneration::CppGenerator& cppGen);
		/// Creates the ClientHelperGenerator.

	~ClientHelperGenerator() override;
		/// Destroys the ClientHelperGenerator.

	[[nodiscard]] static std::string generateClassName(const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	[[nodiscard]] static std::string generateQualifiedClassName(const std::string& ns, const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	void structStart(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties) override;
		/// Must not write the namespace

	void methodStart(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties) override;
		/// Writes the method header. Properties contains the properties found in the functions docuementation and in the class documentation.

	void registerCallbacks(Poco::CodeGeneration::GeneratorEngine& e) override;

	[[nodiscard]] std::string newClassName(const Poco::CppParser::Struct* pStruct) override;
		/// generates the new class name based on the old one

	[[nodiscard]] std::vector<std::string> newBaseClasses(const Poco::CppParser::Struct* pStruct) override;

private:
	static void constructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void instanceCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void findCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void findImplCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void singletonHolder(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
};


//
// inlines
//
inline std::string ClientHelperGenerator::newClassName(const Poco::CppParser::Struct* pStruct)
{
	return ClientHelperGenerator::generateClassName(pStruct);
}


#endif // RemoteGen_ClientHelperGenerator_INCLUDED
