//
// ProxyGenerator.h
//
// Definition of the ProxyGenerator class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemoteGen_ProxyGenerator_INCLUDED
#define RemoteGen_ProxyGenerator_INCLUDED


#include "AbstractGenerator.h"
#include "Poco/CodeGeneration/CppGenerator.h"
#include <set>


class ProxyGenerator: public AbstractGenerator
	/// ProxyGenerator generates a proxy for a given class definition. C++ specific. 
{
public:
	struct ExtParam
	{
		std::string varName;
		/// The original name
		std::string name;
		/// The name after renaming.
		int namePos = -1;
		std::string nameSpace;
		int nameSpacePos = -1;
		const Poco::CppParser::Parameter* pParam;
		bool mandatory;
		std::string direction;
		ExtParam(const std::string& origName, const std::string& aName, const std::string& aNS, const Poco::CppParser::Parameter* aParam, bool isMandatory, const std::string& aDirection):
			varName(origName),
			name(aName),
			nameSpace(aNS),
			pParam(aParam),
			mandatory(isMandatory),
			direction(aDirection)
		{
			poco_check_ptr (pParam);
		}
	};

	using OrderedParameters = std::map<Poco::UInt32, ExtParam>;
		/// maps orderid to a a pair of name and parameter

	ProxyGenerator(Poco::CodeGeneration::CppGenerator& cppGen);
		/// Creates the ProxyGenerator.

	~ProxyGenerator() override;
		/// Destroys the ProxyGenerator.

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

	[[nodiscard]] static std::string generateStaticIdString(const Poco::CppParser::Function* pFunc, const std::set<std::string>& nameSpaces, OrderedParameters& attrs, OrderedParameters& elems, std::map<std::string, int>& nsIndex);
	/// Generates a static ids vector containing as first element the fucntion name, followed by parameter names sorted by order. Set namespacePos and namePos in attrs and elems and converts the namespaces set to a map of namespaces ->stringIdx

	static void doElemAttrSplit(const Poco::CppParser::Function* pFunc, OrderedParameters& attrs, OrderedParameters& elems, std::set<std::string>& nameSpaces);

	static void writePrepareAttribute(const OrderedParameters& attrs, const std::map<std::string, const Poco::CppParser::Parameter*>& outParams, const std::string& indentation, CodeGenerator& gen);

	static void detectOutParams(const Poco::CppParser::Function* pFunc, std::map<std::string, const Poco::CppParser::Parameter*>& outParams);

	static void writeTypeDeserializers(const Poco::CppParser::Function* pFunc, 
		const OrderedParameters& params, 
		const std::map<std::string, const Poco::CppParser::Parameter*>& outParams, 
		bool useCache, 
		const std::string& indentation,
		CodeGenerator& gen);

	[[nodiscard]] static bool hasAnyOutParams(const Poco::CppParser::Function* pFunc);

	[[nodiscard]] static std::string generateEventFunctionName(const std::string& eventVarname);
		/// generates a fct name for an event member

private:
	static void serializeCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);

	static void eventCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);

	static void remotingEventsCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);

	static void constructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
		/// Code generator for constructor

	static void destructorCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);
		/// Code generator for destructor

	static void staticMembersInitializer(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam);

	[[nodiscard]] static std::string generateOutParamName(const Poco::CppParser::Parameter* pParam, const std::string& functionName);

	[[nodiscard]] static std::string generateRetParamName(const Poco::CppParser::Function* pFunc);

	[[nodiscard]] static bool returnsLocalValue(const Poco::CppParser::Function* pFunc, bool useCache);
		/// Returns true if the generated method deserializes its return value into a local
		/// variable instead of a member variable: the method returns by value and does not
		/// cache its result.

	[[nodiscard]] static std::string generateFunctResultName(const Poco::CppParser::Function* pFunc);

	static void writeCachingBlock(const Poco::CppParser::Function* pFunc, CodeGenerator& gen, bool cacheCanExpire);
	static void writeSerializingBlock(const Poco::CppParser::Function* pFunc, const OrderedParameters& attrs, const OrderedParameters& elems, const std::map<std::string, int>& nsIdx, CodeGenerator& gen, bool isOneWay, bool isEvent);
	static void writeTypeSerializer(const Poco::CppParser::Function* pFunc, const OrderedParameters& params, bool isAttr, int funcNsIdx, CodeGenerator& gen);
	static void writeDeserializingBlock(const Poco::CppParser::Function* pFunc, const OrderedParameters& attrs, const OrderedParameters& elems, const std::map<std::string, int>& nsIdx, CodeGenerator& gen, bool isOneWay, bool useCache, bool cacheCanExpire, Poco::UInt64 expireTime, bool isEvent);
		/// expireTime is in microsec

	static void writeDeserializeReturnParam(const Poco::CppParser::Function* pFunc, bool useCache, CodeGenerator& gen);

	void checkForEventMembers(const Poco::CppParser::Struct* pStruct);
		/// checks if the class or any parent contains public BasicEvents

	void checkForParentEventMembers(const Poco::CppParser::Struct* pStruct);
	void checkForParentEventMembersImpl(const Poco::CppParser::Struct* pStruct);

	void methodStartImpl(Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& methodProperties);
	
	bool _cacheVariableSet = false;
	std::vector<std::string> _boolsToInit;
	std::vector<std::string> _events;
	std::vector<std::string> _outerEventFunctions;
	std::set<std::string> _functions;
	bool _hasEvents = false;
};


//
// inlines
//
inline std::string ProxyGenerator::newClassName(const Poco::CppParser::Struct* pStruct)
{
	return ProxyGenerator::generateClassName(pStruct);
}


#endif // RemoteGen_ProxyGenerator_INCLUDED
