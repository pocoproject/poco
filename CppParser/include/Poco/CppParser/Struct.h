//
// Struct.h
//
// Library: CppParser
// Package: SymbolTable
// Module:  Struct
//
// Definition of the Struct class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CppParser_Struct_INCLUDED
#define CppParser_Struct_INCLUDED


#include "Poco/CppParser/CppParser.h"
#include "Poco/CppParser/NameSpace.h"
#include <vector>
#include <set>


namespace Poco::CppParser {


class Function;


class CppParser_API Struct: public NameSpace
	/// This class represents a struct or class declaration.
{
public:
	enum Flags
	{
		FN_TEMPLATE = 1,
		FN_INLINE   = 2, // when the whole class is inlined in a c++ file
		FN_TEMPLATE_SPECIALIZATION = 4,
		FN_FINAL = 8
	};

	struct Base
	{
		Symbol::Access access;
		bool           isVirtual;
		std::string    name;
		Struct*        pClass;
	};

	using BaseClasses = std::vector<Base>;
	using BaseIterator = BaseClasses::const_iterator;
	using StructVec = std::vector<Struct*>;
	using DerivedIterator = StructVec::const_iterator;
	using Functions = std::vector<Function*>;
	using FunctionSet = std::set<Function*>;
	using StructSet = std::set<Struct*>;

	Struct(const std::string& decl, bool isClass, NameSpace* pNameSpace);
		/// Creates the Struct.

	~Struct() override;
		/// Destroys the Struct.

	void addBase(const std::string&, Symbol::Access access, bool isVirtual);
		/// Adds a base class.

	[[nodiscard]] BaseIterator baseBegin() const;
		/// Returns an iterator for iterating over all base classes.

	[[nodiscard]] BaseIterator baseEnd() const;
		/// Returns an iterator for iterating over all base classes.

	void fixupBases();
		/// Adds pointers for all base classes.

	void addDerived(Struct* pClass);
		/// Adds a derived class.

	[[nodiscard]] DerivedIterator derivedBegin() const;
		/// Returns an iterator for iterating over all derived classes.

	[[nodiscard]] DerivedIterator derivedEnd() const;
		/// Returns an iterator for iterating over all derived classes.

	[[nodiscard]] const std::string& declaration() const;
		/// Returns the declaration.

	[[nodiscard]] int flags() const;
		/// Returns the struct's flags.

	void makeInline();
		/// Changes the class to a inline class, i.e. definition and implementation are hidden in a cpp file.

	void makeFinal();
		/// Makes the class final.

	[[nodiscard]] bool isInline() const;
		/// Returns true if the complete class is inlined in a cpp file.

	[[nodiscard]] bool isFinal() const;
		/// Returns true if the class is final.

	void constructors(Functions& functions) const;
		/// Returns all constructors, sorted by their parameter count.

	[[nodiscard]] Function* destructor() const;
		/// Returns the destructor, or NULL if no
		/// destructor is defined.

	void methods(Symbol::Access access, Functions& functions) const;
		/// Returns all functions with the given access.

	void inheritedMethods(Functions& functions) const;
		/// Appends the public and protected methods of all base classes to functions, nearest base classes first.
		/// A base class that is reached through several paths contributes its methods once.

	void bases(std::set<std::string>& bases) const;
		/// Returns all base classes.

	void derived(StructSet& derived) const;
		/// Returns all derived classes.

	[[nodiscard]] Function* findFunction(const std::string& signature) const;
		/// Finds a function with the given signature.

	[[nodiscard]] bool hasVirtualDestructor() const;
		/// Returns true if the class CppParser_API or one if its base classes
		/// has a virtual destructor.

	[[nodiscard]] bool isClass() const;
		/// Returns true iff the struct was declared as class.

	[[nodiscard]] bool isDerived() const;
		/// Returns true iff the struct or class is derived from another struct or class.

	[[nodiscard]] Symbol::Kind kind() const override;
	[[nodiscard]] std::string toString() const override;

	// Namespace
	[[nodiscard]] Symbol* lookup(const std::string& name) const override;
	
private:
	std::string _decl;
	BaseClasses _bases;
	StructVec   _derived;
	int         _flags = 0;
	bool        _isClass;
};


//
// inlines
//
inline const std::string& Struct::declaration() const
{
	return _decl;
}


inline int Struct::flags() const
{
	return _flags;
}


inline bool Struct::isClass() const
{
	return _isClass;
}


inline void Struct::makeInline()
{
	_flags |= FN_INLINE;
}


inline void Struct::makeFinal()
{
	_flags |= FN_FINAL;
}


inline bool Struct::isInline() const
{
	return (_flags & FN_INLINE) != 0;
}


inline bool Struct::isFinal() const
{
	return (_flags & FN_FINAL) != 0;
}


inline bool Struct::isDerived() const
{
	return !_bases.empty();
}


} // namespace Poco::CppParser


#endif // CppParser_Struct_INCLUDED
