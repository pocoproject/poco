//
// Namespace.cpp
//
// Library: CppParser
// Package: SymbolTable
// Module:  Namespace
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/CppParser/NameSpace.h"
#include "Poco/CppParser/Enum.h"
#include "Poco/CppParser/EnumValue.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <sstream>
#include <cstddef>


using Poco::ExistsException;
using Poco::NotFoundException;


namespace Poco::CppParser {


NameSpace::NameSpace() = default;


NameSpace::NameSpace(const std::string& name, NameSpace* pNameSpace, bool isInline):
	Symbol(name, pNameSpace),
	_isInline(isInline)
{
}


NameSpace::~NameSpace()
{
	for (const auto& [name, pSym] : _symbols)
	{
		delete pSym;
	}
}


void NameSpace::setInline(bool isInline)
{
	_isInline = isInline;
}


void NameSpace::addSymbol(Symbol* pSymbol)
{
	poco_check_ptr (pSymbol);
	
	pSymbol->setOrder(_symbols.size());
	_symbols.insert(SymbolTable::value_type(pSymbol->name(), pSymbol));
}


void NameSpace::importSymbol(const std::string& fullName)
{
	const auto pos = fullName.find_last_of(':');
	if (pos != std::string::npos && pos < fullName.size() - 1)
	{
		std::string localName;
		localName.assign(fullName, pos + 1, fullName.size() - pos - 1);
		_importedSymbols[localName] = fullName;
	}
}

	
void NameSpace::importNameSpace(const std::string& nameSpace)
{
	_importedNameSpaces.push_back(nameSpace);
}


void NameSpace::importEnum(const std::string& name)
{
	poco_assert (!name.empty());

	_importedEnums.push_back(name);
}


NameSpace::Iterator NameSpace::begin() const
{
	return _symbols.begin();
}


NameSpace::Iterator NameSpace::end() const
{
	return _symbols.end();
}


Symbol* NameSpace::lookup(const std::string& name) const
{
	std::set<const NameSpace*> alreadyVisited;
	return lookup(name, alreadyVisited);
}


Symbol* NameSpace::lookupMember(const std::string& name) const
{
	const auto it = _symbols.lower_bound(name);
	return (it != _symbols.end() && it->first == name) ? it->second : nullptr;
}


Symbol* NameSpace::lookup(const std::string& name, std::set<const NameSpace*>& alreadyVisited, bool qualified) const
{
	Symbol* pSymbol = nullptr;
	
	if (name.empty())
		return pSymbol;

	if (alreadyVisited.contains(this))
		return pSymbol;
	
	std::string head;
	std::string tail;
	splitName(name, head, tail);
	if (head == this->name() && kind() == Symbol::SYM_STRUCT)
	{
		if (!tail.empty()) return lookup(tail, alreadyVisited, true);
		return qualified ? lookupMember(head) : const_cast<NameSpace*>(this);
	}
	
	alreadyVisited.insert(this);
	bool currentNSInserted = true;

	if (head.empty()) 
	{
		alreadyVisited.insert(this);
		return root()->lookup(tail, alreadyVisited);
	}
	// find() may return any of several symbols with the same name
	const auto [it, itEnd] = _symbols.equal_range(head);
	if (it != itEnd)
	{
		if (tail.empty()) return it->second;

		const auto itScope = std::ranges::find_if(it, itEnd, [](const auto& entry)
		{
			const auto kind = entry.second->kind();
			return kind == Symbol::SYM_NAMESPACE || kind == Symbol::SYM_STRUCT;
		});
		if (itScope != itEnd)
			return static_cast<NameSpace*>(itScope->second)->lookup(tail, alreadyVisited, true);

		const auto itEnum = std::ranges::find_if(it, itEnd, [](const auto& entry)
		{
			return entry.second->kind() == Symbol::SYM_ENUM;
		});
		if (itEnum != itEnd)
			return static_cast<const Enum*>(itEnum->second)->findValue(tail);
	}
	else if (tail.empty())
	{
		const auto itAlias = _importedSymbols.find(head);
		if (itAlias != _importedSymbols.end())
			pSymbol = lookup(itAlias->second, alreadyVisited);
		else
		{
			pSymbol = lookupImportedEnumerator(head);
			for (const auto& ns : _importedNameSpaces)
			{
				if (pSymbol != nullptr) break;
				auto* pNS = lookup(ns, alreadyVisited);
				if (pNS != nullptr && pNS->kind() == Symbol::SYM_NAMESPACE)
				{
					pSymbol = static_cast<NameSpace*>(pNS)->lookup(name, alreadyVisited);
				}
			}
		}
	}
	auto* pNS = nameSpace();
	if (!qualified && pSymbol == nullptr && pNS != nullptr && !alreadyVisited.contains(pNS))
	{
		// if we have to go up, never push the NS!
		if (currentNSInserted)
			alreadyVisited.erase(this);
		pSymbol = nameSpace()->lookup(name, alreadyVisited);
	}
	return pSymbol;
}


Symbol* NameSpace::lookupImportedEnumerator(const std::string& name) const
{
	for (const auto& enumName: _importedEnums)
	{
		// lookup() would search the imported enumerations again, without end for a name that is not found
		const NameSpace* pScope = this;
		const Enum* pEnum = findEnum(enumName);
		while (pEnum == nullptr && pScope->nameSpace() != nullptr)
		{
			pScope = pScope->nameSpace();
			pEnum = pScope->findEnum(enumName);
		}
		if (pEnum == nullptr) continue;
		if (auto* pValue = pEnum->findValue(name); pValue != nullptr) return pValue;
	}
	return nullptr;
}


const Enum* NameSpace::findEnum(const std::string& name) const
{
	std::string head;
	std::string tail;
	splitName(name, head, tail);
	if (head.empty()) return root()->findEnum(tail);

	for (auto [it, itEnd] = _symbols.equal_range(head); it != itEnd; ++it)
	{
		const auto kind = it->second->kind();
		if (tail.empty() && kind == Symbol::SYM_ENUM)
			return static_cast<const Enum*>(it->second);
		if (!tail.empty() && (kind == Symbol::SYM_NAMESPACE || kind == Symbol::SYM_STRUCT))
			return static_cast<const NameSpace*>(it->second)->findEnum(tail);
	}
	return nullptr;
}


void NameSpace::nameSpaces(SymbolTable& table) const
{
	extract(Symbol::SYM_NAMESPACE, table);
}

	
void NameSpace::typeDefs(SymbolTable& table) const
{
	extract(Symbol::SYM_TYPEDEF, table);
}

	
void NameSpace::typeAliases(SymbolTable& table) const
{
	extract(Symbol::SYM_TYPEALIAS, table);
}


void NameSpace::concepts(SymbolTable& table) const
{
	extract(Symbol::SYM_CONCEPT, table);
}


void NameSpace::enums(SymbolTable& table) const
{
	extract(Symbol::SYM_ENUM, table);
}

	
void NameSpace::classes(SymbolTable& table) const
{
	extract(Symbol::SYM_STRUCT, table);
}

	
void NameSpace::functions(SymbolTable& table) const
{
	extract(Symbol::SYM_FUNCTION, table);
}

	
void NameSpace::variables(SymbolTable& table) const
{
	extract(Symbol::SYM_VARIABLE, table);
}


Symbol::Kind NameSpace::kind() const
{
	return Symbol::SYM_NAMESPACE;
}


std::string NameSpace::toString() const
{
	std::ostringstream ostr;
	if (_isInline)
		ostr << "inline ";
	ostr << "namespace " << name() << "\n{\n";
	for (const auto& [symName, pSym] : *this)
	{
		ostr << pSym->fullName() << "\n";
		ostr << pSym->toString() << "\n";
	}
	ostr << "}\n";
	return ostr.str();
}


void NameSpace::splitName(const std::string& name, std::string& head, std::string& tail)
{
	const auto pos = name.find(':');
	if (pos != std::string::npos)
	{
		head.assign(name, 0, pos);
		const auto tailPos = pos + 2;
		poco_assert (tailPos < name.length());
		tail.assign(name, tailPos, name.length() - tailPos);
	}
	else head = name;
}


NameSpace* NameSpace::root()
{
	static NameSpace root;
	return &root;
}


void NameSpace::extract(Symbol::Kind kind, SymbolTable& table) const
{
	for (const auto& entry : _symbols)
	{
		if (entry.second->kind() == kind)
			table.insert(entry);
	}
}


} // namespace Poco::CppParser
