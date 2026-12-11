//
// CppGenerator.h
//
// Library: CodeGeneration
// Package: CodeGeneration
// Module:  CppGenerator
//
// Definition of the CppGenerator class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CodeGeneration_CppGenerator_INCLUDED
#define CodeGeneration_CppGenerator_INCLUDED


#include "Poco/CodeGeneration/CodeGeneration.h"
#include "Poco/CodeGeneration/CodeGenerator.h"
#include "Poco/CppParser/Parameter.h"
#include <ostream>
#include <set>


namespace Poco::CodeGeneration {


class CodeGeneration_API CppGenerator: public CodeGenerator
	/// Cpp implementation of the code generator
{
public:
	CppGenerator(const std::string& nameSpace, const std::string& libraryName, bool usePocoIncludeStyle, const std::string& copyright, std::ostream& hOut, std::ostream& cppOut);
		/// Creates the CppGenerator.

	~CppGenerator() override;
		/// Destroys the CppGenerator.

	void enableAttributes(bool enable = true);
		/// Enable or disable (default) writing of attributes.

	void enableTimestamps(bool enable = true);
		/// Enable (default) or disable timestamps in file headers.

	void registerConstructorHint(const Poco::CppParser::Variable* pVar, const Poco::CppParser::Parameter* pParam);
		/// Register a hint which tells us which parameter of the constructor should be used to init
		/// a given member variable

	void registerConstructorHint(const Poco::CppParser::Variable* pVar, const std::string& val);
		/// Register a hint which tells us which constant value should be used to init
		/// a given member variable.

	void omitParameterName(const Poco::CppParser::Parameter* pParam);
		/// Makes the generator write pParam without its name, in the declaration and in
		/// the definition, for a parameter that the generated function does not use.
		/// pParam must stay valid while the generator is used.

	void writeDefaultHeader(const Poco::CppParser::Struct* pStruct, const std::string& className, const std::string& libraryName, const std::string& package) override;
		/// Writes the default header, plus include guard

	void endFile() override;
		/// Closes the include guard

	void writeInclude(const std::string& include, bool toHeader) override;

	void writeSrcInclude(const std::string& include);

	void writeSystemInclude(const std::string& include) override;

	void writeNameSpaceBegin(const std::string& fullNameSpace) override;

	void writeFwdDecls(const CodeGenerator::FwdDecls& decl) override;

	void writeNameSpaceEnd(const std::string& fullNameSpace) override;

	void structStart(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties) override;

	void structEnd() override;

	void methodStart(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties) override;

	void writeMethodImplementation(const std::string& code) override;

	void writeImplementation(const std::string& code) override;

	void methodEnd(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties) override;

	void variablesStart() override;

	void variable(const Poco::CppParser::Variable* pVar) override;

	void variablesEnd() override;

	void writeTypeDef(const Poco::CppParser::TypeDef* pType) override;

	void writeUsing(const Poco::CppParser::TypeAlias* pType) override;

	void writeToHeader(const std::string& jsCode);

private:
	void writeNameSpaceBegin(const std::string& fullNameSpace, bool toHeaderOnly);

	void writeNameSpaceEnd(const std::string& fullNameSpace, bool toHeaderOnly);

	void writeParameter(const Poco::CppParser::Parameter* pParam);
		///Writes parameters to h and cpp file

	void writeParameter(const Poco::CppParser::Parameter* pParam, bool inHFile, std::ostream& out);
		///Writes a single parameter to h and cpp file

	[[nodiscard]] std::string parameterDeclaration(const Poco::CppParser::Parameter* pParam) const;
		/// Returns the declaration of the parameter, without its name if omitParameterName()
		/// was called for it.

	[[nodiscard]] std::string defaultValueDeclaration(const Poco::CppParser::Parameter* pParam) const;
		/// Returns the default value of the parameter: a plain value as declared,
		/// otherwise a construction of the resolved parameter type.

	void handleAccessChange(Poco::CppParser::Symbol::Access newAcc);
		/// Handles access change in h file.

	void handleMemberInitInConstructor(const Poco::CppParser::Function* pFunc, const std::string& indent, std::ostream& out);
		/// Magically initializes the member variables with the correct constructor parameter.
		/// Each initializer is written on its own line, after indent.

	void writeMethodStartCpp(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties, std::ostream& out);
		/// Writes method implementation header to the defined output stream.

	void writeMethodStartH(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties);
		/// Writes method implementation header to the h file.

	void writeFunctionHeader(const Poco::CppParser::Function* pFunc, bool inHFile, std::ostream& out, const std::string& className=std::string());
		/// Writes the function header. If a className is specified, the function is written qualified.

	void writeMethodStartTemplate(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties);
		/// Writes method templates.

	void writeMethodImplementationImpl(const std::string& code, std::ostream& out);
		/// Implementation of writeMethodImplementation.

	void methodEndImpl(const Poco::CppParser::Function* pFunc, const CodeGenerator::Properties& properties, std::ostream& out);
		/// Cloes the method.

	[[nodiscard]] const Poco::CppParser::Parameter* findParameter(const Poco::CppParser::Function* pFunc, const std::string& paramName);
		/// Finds the parameter in the function or returns 0.

	[[nodiscard]] bool findMatchingDecl(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Parameter* pParam);
		/// Matches fucntion declaration to a parameter declaration. Returns true on success,

private:
	using ConstructorMapping = std::map<const Poco::CppParser::Variable*, const Poco::CppParser::Parameter*>;
	using SimpleConstructorMapping = std::map<const Poco::CppParser::Variable*, std::string>;

	struct InlineFunctionInfo
	{
		const Poco::CppParser::Function* pFunc;
		CodeGenerator::Properties  props;
		std::vector<std::string> codeLines;
	};

		///Defines if include paths are formatted poco style.
	std::ostream&             _hOut;
	std::ostream&             _cppOut;
	std::string               _className;
	bool                      _inInlineFct = false;
	bool                      _isTemplate = false;
	bool                      _inPureVirtualFct = false;
	bool                      _inDefaultedFct = false;
	Poco::CppParser::Symbol::Access _lastAcc = Poco::CppParser::Symbol::ACC_PUBLIC;
	const Poco::CppParser::Struct*  _pStruct = nullptr;
	const Poco::CppParser::Function* _pFunc = nullptr;
	std::vector<InlineFunctionInfo> _inlineFunctions;
	ConstructorMapping        _constrMapping;
	SimpleConstructorMapping  _simpleConstrMapping;
	std::set<const Poco::CppParser::Parameter*> _unnamedParams;
	std::string               _includeGuard;
	bool                      _attributesEnabled = false;
	bool                      _timestampsEnabled = true;
};


inline void CppGenerator::registerConstructorHint(const Poco::CppParser::Variable* pVar, const Poco::CppParser::Parameter* pParam)
{
	_constrMapping.insert(std::make_pair (pVar, pParam));
}


inline void CppGenerator::registerConstructorHint(const Poco::CppParser::Variable* pVar, const std::string& val)
{
	_simpleConstrMapping.insert(std::make_pair (pVar, val));
}


inline void CppGenerator::omitParameterName(const Poco::CppParser::Parameter* pParam)
{
	_unnamedParams.insert(pParam);
}


inline void CppGenerator::writeToHeader(const std::string& jsCode)
{
	_hOut << jsCode << std::endl;
}


} // namespace Poco::CodeGeneration


#endif // CodeGeneration_CppGenerator_INCLUDED
