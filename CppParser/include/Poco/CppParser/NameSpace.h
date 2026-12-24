//
// NameSpace.h
//
// Library: CppParser
// Package: SymbolTable
// Module:  NameSpace
//
// Definition of the NameSpace class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CppParser_NameSpace_INCLUDED
#define CppParser_NameSpace_INCLUDED


#include "Poco/CppParser/CppParser.h"
#include "Poco/CppParser/Symbol.h"
#include <map>
#include <vector>
#include <set>


namespace Poco::CppParser {


class Enum;


class CppParser_API NameSpace: public Symbol
	/// This class represents a namespace.
{
public:
	using SymbolTable = std::multimap<std::string, Symbol*>;
	using Iterator = SymbolTable::const_iterator;
	using AliasMap = std::map<std::string, std::string>;
	using NameSpaceVec = std::vector<std::string>;

	NameSpace();
		/// Creates the NameSpace.

	explicit NameSpace(const std::string& name, NameSpace* pNameSpace = nullptr, bool isInline = false);
		/// Creates the NameSpace.

	~NameSpace() override;
		/// Destroys the NameSpace.

	void addSymbol(Symbol* pSymbol);
		/// Adds a symbol to the namespace.

	void importSymbol(const std::string& fullName);
		/// Imports a symbol from another namespace (using <symbol>).

	void importNameSpace(const std::string& nameSpace);
		/// Imports a namespace (using namespace <namespace>).

	void importEnum(const std::string& name);
		/// Imports the enumerators of an enumeration (using enum <name>).
		///
		/// The enumeration does not have to be known yet: lookup() searches
		/// for it when it looks for an enumerator. The search covers this
		/// namespace and the enclosing ones, not type aliases, base classes
		/// or namespaces that are imported or inline.

	[[nodiscard]] Iterator begin() const;
		/// Returns an iterator for iterating over the NameSpace's Symbol's.

	[[nodiscard]] Iterator end() const;
		/// Returns an iterator for iterating over the NameSpace's Symbol's.

	[[nodiscard]] virtual Symbol* lookup(const std::string& name) const;
		/// Looks up the given name in the symbol table
		/// and returns the corresponding symbol, or null
		/// if no symbol can be found. The name can include
		/// a namespace.
		///
		/// Before ::, only classes, namespaces and enumerations are considered.
		/// The name following :: is looked up only in the selected scope.
		/// Within a class, its unqualified name denotes the class itself.
		/// Otherwise, if several declarations match (including constructors
		/// for a qualified name such as Node::Node), the one declared first
		/// is returned.

	[[nodiscard]] Symbol* lookupMember(const std::string& name) const;
		/// Returns the symbol with the given unqualified name that is
		/// declared directly in this namespace, or null. Unlike lookup(),
		/// it does not search enclosing or imported namespaces.

	[[nodiscard]] static NameSpace* root();
		/// Returns the root namespace. Never delete this one!

	void nameSpaces(SymbolTable& table) const;
		/// Fills the symbol table with all namespaces.

	void typeDefs(SymbolTable& table) const;
		/// Fills the symbol table with all type definitions.

	void typeAliases(SymbolTable& table) const;
		/// Fills the symbol table with all type alias (using) definitions.

	void concepts(SymbolTable& table) const;
		/// Fills the symbol table with all concepts.

	void enums(SymbolTable& table) const;
		/// Fills the symbol table with all enums.

	void classes(SymbolTable& table) const;
		/// Fills the symbol table with all classes and structs.

	void functions(SymbolTable& table) const;
		/// Fills the symbol table with all functions.

	void variables(SymbolTable& table) const;
		/// Fills the symbol table with all variables.

	[[nodiscard]] const AliasMap& importedSymbols() const;
		/// Returns a const reference to a SymbolTable containing all
		/// imported symbols.

	[[nodiscard]] const NameSpaceVec& importedNameSpaces() const;
		/// Returns a vector containing all imported namespaces.

	[[nodiscard]]
	bool isInline() const;
		/// Returns true if this is an inline namespace.

	void setInline(bool isInline);
		/// Sets the inline flag for this namespace.

	[[nodiscard]] Symbol::Kind kind() const override;
	[[nodiscard]] std::string toString() const override;

private:
	[[nodiscard]] Symbol* lookup(const std::string& name, std::set<const NameSpace*>& alreadyVisited, bool qualified = false) const;
		/// If qualified, look for a member of the scope selected by ::.

	[[nodiscard]] Symbol* lookupImportedEnumerator(const std::string& name) const;
		/// Returns the enumerator with the given unqualified name of an
		/// enumeration imported into this namespace, or null.

	[[nodiscard]] const Enum* findEnum(const std::string& name) const;
		/// Returns the enumeration with the given name, or null. The name
		/// can include a namespace or class declared in this namespace.
		/// Enclosing and imported namespaces are not searched.

protected:
	void extract(Symbol::Kind kind, SymbolTable& table) const;
	static void splitName(const std::string& name, std::string& head, std::string& tail);

private:
	SymbolTable _symbols;
	AliasMap _importedSymbols;
	NameSpaceVec _importedNameSpaces;
	std::vector<std::string> _importedEnums;
	bool _isInline = false;
};


//
// inlines
//
inline const NameSpace::AliasMap& NameSpace::importedSymbols() const
{
	return _importedSymbols;
}


inline const NameSpace::NameSpaceVec& NameSpace::importedNameSpaces() const
{
	return _importedNameSpaces;
}


inline bool NameSpace::isInline() const
{
	return _isInline;
}


} // namespace Poco::CppParser


#endif // CppParser_NameSpace_INCLUDED
