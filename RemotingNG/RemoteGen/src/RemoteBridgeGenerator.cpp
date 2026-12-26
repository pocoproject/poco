//
// RemoteBridgeGenerator.cpp
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RemoteBridgeGenerator.h"
#include "InterfaceGenerator.h"
#include "EventDispatcherGenerator.h"
#include "GenUtility.h"
#include "Poco/CodeGeneration/Utility.h"
#include "Poco/CodeGeneration/CppGenerator.h"
#include "Poco/CppParser/Function.h"
#include "Poco/CppParser/Utility.h"
#include "Poco/Exception.h"
#include "Poco/Path.h"
#include "Poco/String.h"
#include "Poco/Util/LayeredConfiguration.h"
#include "Poco/Util/Application.h"


using Poco::CodeGeneration::Utility;


RemoteBridgeGenerator::RemoteBridgeGenerator(Poco::CodeGeneration::CppGenerator& cppGen, bool forceSynchronized): 
	AbstractGenerator(cppGen), 
	_forceSynchronized(forceSynchronized)
{
}


RemoteBridgeGenerator::~RemoteBridgeGenerator() = default;


std::string RemoteBridgeGenerator::generateClassName(const Poco::CppParser::Struct* pStruct)
{
	poco_assert_dbg (pStruct != nullptr);
	std::string newClassName(pStruct->name());
	newClassName.append("RemoteBridge");
	return newClassName;
}


std::string RemoteBridgeGenerator::generateQualifiedClassName(const std::string& ns, const Poco::CppParser::Struct* pStruct)
{
	if (ns.empty())
		return RemoteBridgeGenerator::generateClassName(pStruct);

	return ns + "::" + RemoteBridgeGenerator::generateClassName(pStruct);
}


void RemoteBridgeGenerator::structStart(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties)
{
	AbstractGenerator::structStart(pStruct, properties);
	_codeInjectors.clear();
	// add constructor/destructor
	Poco::CppParser::Function* pConstr = new Poco::CppParser::Function(_pStruct->name(), _pStruct);
	//const Identifiable::ObjectId& oid
	Poco::CppParser::Parameter* pParam1 = new Poco::CppParser::Parameter("const Poco::RemotingNG::Identifiable::ObjectId& oid", pConstr);
	Poco::CppParser::Parameter* pParam2 = new Poco::CppParser::Parameter("Poco::AutoPtr<" + InterfaceGenerator::generateQualifiedClassName(nameSpace(), pStruct) + "> pInterface", pConstr);
	pConstr->addParameter(pParam1);
	pConstr->addParameter(pParam2);

	pConstr->addDocumentation(	" Creates a " + _pStruct->name() + ".");

	Poco::CppParser::Function* pDestr = new Poco::CppParser::Function(std::string("~")+_pStruct->name(), _pStruct);
	pDestr->makeOverride();
	pDestr->addDocumentation(	" Destroys the " + _pStruct->name() + ".");

	[[maybe_unused]] Poco::CppParser::TypeAlias* pTypeAlias = new Poco::CppParser::TypeAlias("using Ptr = Poco::AutoPtr<" + generateClassName(pStruct) + ">", _pStruct); // registers itself with _pStruct

	// adds the member var
	_cppGen.addIncludeFile("Poco/AutoPtr.h");
	_cppGen.addIncludeFile("Poco/RemotingNG/RemoteObject.h");
	_cppGen.addIncludeFile("Poco/RemotingNG/Identifiable.h");
	Poco::CppParser::Variable* pVar = new Poco::CppParser::Variable("Poco::AutoPtr<" + InterfaceGenerator::generateQualifiedClassName(nameSpace(), pStruct) + "> _pInterface", _pStruct);
	pVar->setAccess(Poco::CppParser::Symbol::ACC_PRIVATE);
	// add a method const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override
	Poco::CppParser::Function* pTypeId = new Poco::CppParser::Function("const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId", _pStruct);
	pTypeId->makeConst();
	pTypeId->makeOverride();
	pTypeId->makeInline();

	if (GenUtility::hasEvents(pStruct))
	{
		Poco::CppParser::Function* pEvents = new Poco::CppParser::Function("std::string remoting__enableEvents", _pStruct);
		pEvents->makeOverride();
		Poco::CppParser::Parameter* pParam = new Poco::CppParser::Parameter("Poco::RemotingNG::Listener::Ptr pListener", nullptr);
		pEvents->addParameter(pParam);
		pParam = new Poco::CppParser::Parameter("bool enable = true", nullptr);
		pEvents->addParameter(pParam);

		Poco::CppParser::Function* pHasEvents = new Poco::CppParser::Function("bool remoting__hasEvents", _pStruct);
		pHasEvents->makeConst();
		pHasEvents->makeOverride();

		Poco::CppParser::Function* pRemoteEvents = new Poco::CppParser::Function("void remoting__enableRemoteEvents", _pStruct);
		pRemoteEvents->makeOverride();
		pParam = new Poco::CppParser::Parameter("const std::string& protocol", nullptr);
		pRemoteEvents->addParameter(pParam);

		std::string inc = Utility::createInclude(_pStruct, _cppGen.usePocoIncludeStyle());
		Poco::replaceInPlace(inc, "RemoteBridge", "EventDispatcher");
		_cppGen.addSrcIncludeFile(inc);
	}

	handleParentFunctions(_pStructIn);
	checkForEventMembers(pStruct, properties);
}


void RemoteBridgeGenerator::registerCallbacks(Poco::CodeGeneration::GeneratorEngine& e)
{
	// for all other methods we want the simple fwd implementation
	e.registerDefaultCallback(&RemoteBridgeGenerator::fwdCodeGen);
	e.registerCallback(_pStruct->name(), &RemoteBridgeGenerator::constructorCodeGen);
	e.registerCallback("~"+_pStruct->name(), &RemoteBridgeGenerator::destructorCodeGen);
	e.registerCallback("remoting__typeId", &AbstractGenerator::typeIdCodeGen);
	if (eventsFound())
	{
		e.registerCallback("remoting__enableEvents", &RemoteBridgeGenerator::enableEventsCodeGen);
		e.registerCallback("remoting__hasEvents", &RemoteBridgeGenerator::hasEventsCodeGen);
		e.registerCallback("remoting__enableRemoteEvents", &RemoteBridgeGenerator::enableRemoteEventsCodeGen);
	}

	for (const auto& event: _events)
	{
		e.registerCallback(RemoteBridgeGenerator::generateEventFunctionName(event), &RemoteBridgeGenerator::eventCodeGen);
	}

	// now register others
	for (const auto& [name, generator]: _codeInjectors)
	{
		e.registerCallback(name, generator);
	}
	_codeInjectors.clear();
}


void RemoteBridgeGenerator::methodStart(const Poco::CppParser::Function* pFuncOld, const CodeGenerator::Properties& properties)
{
	if (_functions.contains(pFuncOld->name()))
		return;

	if (GenUtility::isRemoteMethod(pFuncOld, properties))
	{
		_functions.insert(pFuncOld->name());
		Poco::CppParser::Function* pFunc = methodClone(pFuncOld, properties);
		pFunc->makeOverride();
		pFunc->makeInline(); // impl is just one single line
		Poco::CodeGeneration::CodeGenerator::Properties::const_iterator itSync = properties.find(Poco::CodeGeneration::Utility::SYNCHRONIZED);
		if (_forceSynchronized || (itSync != properties.end() && (itSync->second == Utility::VAL_TRUE || itSync->second.empty() || itSync->second == "all" || itSync->second == "remote" || itSync->second == "bridge")))
		{
			_codeInjectors.insert(std::make_pair(pFunc->name(), &RemoteBridgeGenerator::syncFwdCodeGen));
		}
		else
		{
			_codeInjectors.insert(std::make_pair(pFunc->name(), &RemoteBridgeGenerator::fwdCodeGen));
		}
	}
}


std::vector<std::string> RemoteBridgeGenerator::newBaseClasses(const Poco::CppParser::Struct* pStruct)
{
	std::vector<std::string> bases;
	bases.push_back(InterfaceGenerator::generateQualifiedClassName(nameSpace(), pStruct));
	bases.push_back("Poco::RemotingNG::RemoteObject");
	return bases;
}


void RemoteBridgeGenerator::fwdCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* /*addParam*/)
{
	// we only write one line
	// either _pInterface->method (params) or return _pInterface->method (params)
	std::string codeLine;
	if (pFunc->getReturnParameter() != Poco::CodeGeneration::Utility::TYPE_VOID)
	{
		codeLine.append(Poco::CodeGeneration::Utility::RETURN+" ");
	}
	codeLine.append("_pInterface->");
	codeLine.append(pFunc->name());
	codeLine.append("(");
	Poco::CppParser::Function::Iterator it = pFunc->begin();
	Poco::CppParser::Function::Iterator itEnd = pFunc->end();

	for (; it != itEnd; ++it)
	{
		Poco::CppParser::Parameter* pParam = *it;
		Poco::CppParser::Function::Iterator itBeforeEnd = pFunc->end();
		--itBeforeEnd;
		codeLine.append(pParam->name());
		if (it != itBeforeEnd)
			codeLine.append(", ");
	}
	codeLine.append(");");
	gen.writeMethodImplementation(codeLine);
}


void RemoteBridgeGenerator::syncFwdCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* pStruct, CodeGenerator& gen, void* addParam)
{
	gen.writeMethodImplementation("Poco::FastMutex::ScopedLock lock(mutex());");
	RemoteBridgeGenerator::fwdCodeGen(pFunc, pStruct, gen, addParam);
}


void RemoteBridgeGenerator::checkForEventMembers(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties)
{
	checkForEventMembersImpl(pStruct, properties);

	Poco::CppParser::Struct::BaseIterator itB = pStruct->baseBegin();
	Poco::CppParser::Struct::BaseIterator itBEnd = pStruct->baseEnd();
	for (; itB != itBEnd; ++itB)
	{
		const Poco::CppParser::Struct* pParent = itB->pClass;
		if (pParent != nullptr && Utility::hasAnyRemoteProperty(pParent))
		{
			Poco::CodeGeneration::CodeGenerator::Properties parentProperties;
			Poco::CodeGeneration::GeneratorEngine::parseProperties(pParent, parentProperties);
			checkForEventMembers(pParent, parentProperties);
		}
	}
}


void RemoteBridgeGenerator::checkForEventMembersImpl(const Poco::CppParser::Struct* pStruct, const CodeGenerator::Properties& properties)
{
	Poco::CppParser::NameSpace::SymbolTable tbl;
	pStruct->variables(tbl);
	for (const auto& [name, pSymbol]: tbl)
	{
		Poco::CppParser::Variable* pVar = static_cast<Poco::CppParser::Variable*>(pSymbol);
		Poco::CodeGeneration::CodeGenerator::Properties eventProperties(properties);
		Poco::CodeGeneration::GeneratorEngine::parseProperties(pVar, eventProperties);
		if (GenUtility::isRemoteEvent(pVar, eventProperties))
		{
			_hasEvents = true;
			_events.push_back(pVar->name());
			_cppGen.addSrcIncludeFile("Poco/RemotingNG/ORB.h");
			_cppGen.addSrcIncludeFile("Poco/Delegate.h");
			// generate a serializer method for that member too
			// call methodStart(const Poco::CppParser::Function* pFuncOld, const CodeGenerator::Properties& methodProperties)
			// convert the basicevent to a private function
			std::string funcDecl("void ");
			std::string fctName = generateEventFunctionName(pVar->name());
			funcDecl.append(fctName);
			std::vector<std::string> templTypes = GenUtility::getResolvedInnerTemplateTypes(pStruct, pVar->declType());
			if (templTypes.size() != 1)
				throw Poco::InvalidArgumentException("Illegal remote event param: " + pVar->fullName());
			std::string paramDecl = templTypes[0];
			if (paramDecl != "void")
			{
				paramDecl.append("& data");
			}
			Poco::CppParser::Function* pFunc = new Poco::CppParser::Function(funcDecl, _pStruct);
			pFunc->setAccess(Poco::CppParser::Symbol::ACC_PROTECTED);
			if (paramDecl != "void")
			{
				Poco::CppParser::Parameter* pParam = new Poco::CppParser::Parameter(paramDecl, nullptr);
				pFunc->addParameter(pParam);
			}
		}
	}
}


std::string RemoteBridgeGenerator::generateEventFunctionName(const std::string& eventVarname)
{
	return "event__" + Poco::trim(eventVarname);
}


void RemoteBridgeGenerator::constructorCodeGen(const Poco::CppParser::Function* /*pFunc*/, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* addParam)
{
	poco_check_ptr (addParam);

	AbstractGenerator* pAGen = reinterpret_cast<AbstractGenerator*>(addParam);
	RemoteBridgeGenerator* pProxy = dynamic_cast<RemoteBridgeGenerator*>(pAGen);
	poco_check_ptr (pProxy);

	const Poco::CppParser::Struct* pDataType = pProxy->_pStructIn; // returns the data type for which pStruct was generated
	const std::vector<std::string>& events = pProxy->_events;
	for (const auto& event: events)
	{
		std::string line("_pInterface->");
		line.append(event);
		line.append(" += ");
		line.append("Poco::delegate(this, &");
		line.append(RemoteBridgeGenerator::generateClassName(pDataType));
		line.append("::");
		line.append(RemoteBridgeGenerator::generateEventFunctionName(event));
		line.append(");");
		gen.writeMethodImplementation(line);
	}
}


void RemoteBridgeGenerator::destructorCodeGen(const Poco::CppParser::Function* /*pFunc*/, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* addParam)
{
	poco_check_ptr (addParam);

	AbstractGenerator* pAGen = reinterpret_cast<AbstractGenerator*>(addParam);
	RemoteBridgeGenerator* pProxy = dynamic_cast<RemoteBridgeGenerator*>(pAGen);
	poco_check_ptr (pProxy);

	gen.writeMethodImplementation("try");
	gen.writeMethodImplementation("{");
	const Poco::CppParser::Struct* pDataType = pProxy->_pStructIn; // returns the data type for which pStruct was generated
	const std::vector<std::string>& events = pProxy->_events;
	for (const auto& event: events)
	{
		std::string line("\t_pInterface->");
		line.append(event);
		line.append(" -= ");
		line.append("Poco::delegate(this, &");
		line.append(RemoteBridgeGenerator::generateClassName(pDataType));
		line.append("::");
		line.append(RemoteBridgeGenerator::generateEventFunctionName(event));
		line.append(");");
		gen.writeMethodImplementation(line);
	}
	gen.writeMethodImplementation("}");
	gen.writeMethodImplementation("catch (...)");
	gen.writeMethodImplementation("{");
	gen.writeMethodImplementation("\tpoco_unexpected();");
	gen.writeMethodImplementation("}");
}


void RemoteBridgeGenerator::eventCodeGen(const Poco::CppParser::Function* pFunc, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* addParam)
{
	poco_check_ptr (addParam);

	AbstractGenerator* pAGen = reinterpret_cast<AbstractGenerator*>(addParam);
	RemoteBridgeGenerator* pProxy = dynamic_cast<RemoteBridgeGenerator*>(pAGen);
	poco_check_ptr (pProxy);

	const std::vector<std::string>& events = pProxy->_events;

	for (const auto& event: events)
	{
		std::string name = RemoteBridgeGenerator::generateEventFunctionName(event);
		if (name == pFunc->name())
		{
			// jep, we found the value
			if (pFunc->countParameters() == 0) // void event
				gen.writeMethodImplementation(event + "(this);");
			else
				gen.writeMethodImplementation(event + "(this, data);");
			return;
		}
	}
}


void RemoteBridgeGenerator::hasEventsCodeGen(const Poco::CppParser::Function* /*pFunc*/, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* /*addParam*/)
{
	gen.writeMethodImplementation("return true;");
}


void RemoteBridgeGenerator::enableEventsCodeGen(const Poco::CppParser::Function* /*pFunc*/, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* /*addParam*/)
{
	gen.writeMethodImplementation("return std::string();");
}


void RemoteBridgeGenerator::enableRemoteEventsCodeGen(const Poco::CppParser::Function* /*pFunc*/, const Poco::CppParser::Struct* /*pStruct*/, CodeGenerator& gen, void* addParam)
{
	poco_assert (addParam != nullptr);
	AbstractGenerator* pAGen = reinterpret_cast<AbstractGenerator*>(addParam);
	RemoteBridgeGenerator* pGen = dynamic_cast<RemoteBridgeGenerator*>(pAGen);
	poco_check_ptr (pGen);
	const Poco::CppParser::Struct* pStructIn = pGen->_pStructIn;

	gen.writeMethodImplementation("Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = new " + EventDispatcherGenerator::generateClassName(pStructIn) + "(this, remoting__objectId(), protocol);");
	gen.writeMethodImplementation("Poco::RemotingNG::ORB::instance().registerEventDispatcher(remoting__getURI().toString(), pEventDispatcher);");
}
