//
// SkeletonGenerator.h
//
// Definition of the SkeletonGenerator class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemoteGen_SkeletonGenerator_INCLUDED
#define RemoteGen_SkeletonGenerator_INCLUDED


#include "AbstractGenerator.h"
#include "ProxyGenerator.h"
#include "Poco/CodeGeneration/CppGenerator.h"


class SkeletonGenerator: public AbstractGenerator
	/// SkeletonGenerator generates a proxy for a given class definition. C++ specific. 
{
public:
	SkeletonGenerator(Poco::CodeGeneration::CppGenerator& cppGen);
		/// Creates the SkeletonGenerator.

	~SkeletonGenerator() override;
		/// Destroys the SkeletonGenerator.

	[[nodiscard]] static std::string generateClassName(const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	[[nodiscard]] static std::string generateQualifiedClassName(const std::string& ns, const Poco::CppParser::Struct* pStruct);
		/// Generates for a given class, its interface class name.

	void structStart(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties) override;
		/// Must not write the namespace

	void structEnd() override;

	void methodStart(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties) override;
		/// Writes the method header. Properties contains the properties found in the functions docuementation and in the class documentation.

	void registerCallbacks(Poco::CodeGeneration::GeneratorEngine& e) override;

	[[nodiscard]] std::string newClassName(const Poco::CppParser::Struct* pStruct) override;
		/// generates the new class name based on the old one

	[[nodiscard]] std::vector<std::string> newBaseClasses(const Poco::CppParser::Struct* pStruct) override;

private:
	void checkForEventMembers(const Poco::CppParser::Struct* pStruct);
		/// checks if the class or any parent contains public BasicEvents

	void processRemoteMethods(const Poco::CppParser::Struct* pStruct);

	[[nodiscard]] const Poco::CppParser::Function* getCurrentFct() const;
	[[nodiscard]] bool currentFctHasOneWayProperty() const;

	[[nodiscard]] static bool isOneWayMethod(const Poco::CppParser::Function* pFunc, bool hasOneWayProperty);
		/// Returns true if the method handler for pFunc sends no reply.

	[[nodiscard]] static std::string requiredPermission(const CodeGenerator::Properties& structProps, const CodeGenerator::Properties& funcProps);
		/// Returns the permission that the method requires, or an empty string.

	[[nodiscard]] static bool requiresAuthentication(const CodeGenerator::Properties& structProps, const CodeGenerator::Properties& funcProps);
		/// Returns true if the method requires an authenticated caller.
		/// A required permission implies authentication.

	static void constructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void invokeCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void staticMembersInitializer(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
	static void writePrepareAttribute(SkeletonGenerator* pGen, const ProxyGenerator::OrderedParameters& attrs, const std::string& indentation, CodeGenerator& gen);
	static void writeTypeSerializer(const Poco::CppParser::Function* pFunc, 
		const ProxyGenerator::OrderedParameters& params, 
		const std::map<std::string, const Poco::CppParser::Parameter*>& outParams, 
		const std::string& indentation, 
		bool isAttr, 
		int funcNsIdx, 
		CodeGenerator& gen);

	static void writePushAttributes(SkeletonGenerator* pGen,
		const Poco::CppParser::Function* pFunc, 
		const ProxyGenerator::OrderedParameters& attrs, 
		const std::map<std::string, const Poco::CppParser::Parameter*>& outParams, 
		const std::string& indentation,
		CodeGenerator& gen);

	static void writeTypeDeserializers(const Poco::CppParser::Function* pFunc, 
		const ProxyGenerator::OrderedParameters& params, 
		const std::string& indentation,
		CodeGenerator& gen);

	using MethodHandlers = std::map<std::string, Poco::CppParser::Struct*>;

	const Poco::CppParser::Function* _pCurrent = nullptr;
	bool                       _currentFctOneWayProperty = false;
	bool                       _isEvent = false;
	MethodHandlers             _methodHandlers;
	std::set<std::string>      _functions;
};


//
// inlines
//
inline std::string SkeletonGenerator::newClassName(const Poco::CppParser::Struct* pStruct)
{
	return SkeletonGenerator::generateClassName(pStruct);
}


inline const Poco::CppParser::Function* SkeletonGenerator::getCurrentFct() const
{
	poco_assert (_pCurrent);
	return _pCurrent;
}


inline bool SkeletonGenerator::currentFctHasOneWayProperty() const
{
	return _currentFctOneWayProperty;
}


#endif // RemoteGen_SkeletonGenerator_INCLUDED
