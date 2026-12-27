//
// Symbol.h
//
// Library: CppParser
// Package: SymbolTable
// Module:  Symbol
//
// Definition of the Symbol class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CppParser_Symbol_INCLUDED
#define CppParser_Symbol_INCLUDED


#include "Poco/CppParser/CppParser.h"
#include "Poco/CppParser/Attributes.h"
#include "Poco/Foundation.h"
#include <string_view>


namespace Poco::CppParser {


class NameSpace;


class CppParser_API Symbol
	/// This is the base class for all symbols in the symbol table.
	///
	/// Every symbol has a unique ID (int) and a namespace (which
	/// may be null).
{
public:
	enum class Kind
	{
		SYM_ENUM,       /// An enumeration
		SYM_ENUM_VALUE, /// An enumeration value
		SYM_FUNCTION,   /// A (member) function
		SYM_NAMESPACE,  /// A namespace
		SYM_PARAMETER,  /// A function parameter
		SYM_STRUCT,     /// A struct or class
		SYM_TYPEDEF,    /// A typedef
		SYM_TYPEALIAS,  /// A type alias (using)
		SYM_BUILTIN,    /// A built-in type
		SYM_VARIABLE,   /// A (member) variable
		SYM_CONCEPT     /// A concept
	};

	using enum Kind;

	enum class Access
	{
		ACC_PUBLIC,     /// public access
		ACC_PROTECTED,  /// protected access
		ACC_PRIVATE     /// private access
	};

	using enum Access;

	Symbol();
		/// Creates the Symbol and assigns the symbol
		/// a unique ID.

	explicit Symbol(const std::string& name, NameSpace* pNameSpace = nullptr);
		/// Creates the Symbol and assigns the symbol
		/// a unique ID.

	Symbol(const Symbol&) = delete;
	Symbol& operator = (const Symbol&) = delete;

	virtual ~Symbol();
		/// Destroys the Symbol.

	[[nodiscard]] int id() const;
		/// Returns the symbol's unique ID.

	[[nodiscard]] const std::string& name() const;
		/// Returns the symbol's (local) name.

	[[nodiscard]] NameSpace* nameSpace() const;
		/// Returns the symbol's namespace which
		/// may be null.

	void setAccess(Access v);
		/// Sets the symbol's access.

	[[nodiscard]] Access getAccess() const;
		/// Returns the symbol's access.

	void setAttributeList(const std::string& attrs);
		/// Sets the C++11 attribute list, e.g. "[[noreturn]]".

	[[nodiscard]] const std::string& getAttributeList() const;
		/// Returns the C++11 attribute list, or an empty string
		/// if the symbol does not have one.

	[[nodiscard]] bool isDeprecated() const;
		/// Returns true if the symbol has the C++ attribute deprecated
		/// or gnu::deprecated, or the documentation attribute deprecated.

	void setDocumentation(const std::string& text);
		/// Sets the symbol's documentation.

	void addDocumentation(const std::string& text);
		/// Adds text to the symbol's documentation.

	[[nodiscard]] const std::string& getDocumentation() const;
		/// Returns the symbol's documentation.

	void setFile(const std::string& path);
		/// Sets the file where the symbol is declared.

	[[nodiscard]] const std::string& getFile() const;
		/// Returns the file where the symbol is defined.

	void setLineNumber(int line);
		/// Sets the line number of the symbol's declaration.

	[[nodiscard]] int getLineNumber() const;
		/// Returns the line number of the symbol's declaration.

	void setPackage(const std::string& package);
		/// Sets the symbol's package.

	[[nodiscard]] const std::string& getPackage() const;
		/// Returns the symbol's package.

	void setLibrary(const std::string& library);
		/// Sets the symbol's library.

	[[nodiscard]] const std::string& getLibrary() const;
		/// Returns the symbol's library.

	void setOrder(std::size_t order);
		/// Sets the order of the symbol within its container.
		///
		/// Currently only used for struct/class members.

	[[nodiscard]] std::size_t getOrder() const;
		/// Returns the order of the symbol within its container.

	[[nodiscard]] const Attributes& attrs() const;
		/// Returns the symbol's attributes.

	[[nodiscard]] Attributes& attrs();
		/// Returns the symbol's attributes.

	[[nodiscard]] const Attributes& getAttributes() const;
		/// Returns the symbol's attributes.

	void setAttributes(const Attributes& attrs);
		/// Sets the symbol's attributes.

	[[nodiscard]] std::string fullName() const;
		/// Returns the symbol's fully qualified name.

	[[nodiscard]] static std::string extractName(const std::string& decl);
		/// Extracts the name from the declaration.

	[[nodiscard]] virtual Kind kind() const = 0;
		/// Returns the symbol's kind.

	[[nodiscard]] virtual std::string toString() const = 0;
		/// Returns a string representation of the symbol.

	[[nodiscard]] bool isPublic() const;
		/// Returns true iff the symbol is public.

	[[nodiscard]] bool isProtected() const;
		/// Returns true iff the symbol is public.

	[[nodiscard]] bool isPrivate() const;
		/// Returns true iff the symbol is public.

protected:
	[[nodiscard]] static bool isIdent(char c);
	[[nodiscard]] static bool hasAttr(const std::string& decl, const std::string& attr);
	[[nodiscard]] static std::size_t templateHeadEnd(std::string_view decl);
		/// Returns the position after the template parameter list at the beginning
		/// of decl and the requires clause that follows it, or 0 if decl does not
		/// begin with a template parameter list.

private:
	int         _id;
	std::string _name;
	NameSpace*  _pNameSpace;
	Access      _access = ACC_PUBLIC;
	std::string _documentation;
	std::string _file;
	int         _line = -1;
	std::string _package;
	std::string _library;
	std::size_t _order = 0;
	Attributes  _attrs;
	std::string _attributeList;

	static int  _nextId;
};


//
// inlines
//
inline int Symbol::id() const
{
	return _id;
}


inline const std::string& Symbol::name() const
{
	return _name;
}


inline const std::string& Symbol::getAttributeList() const
{
	return _attributeList;
}


inline const std::string& Symbol::getDocumentation() const
{
	return _documentation;
}


inline Symbol::Access Symbol::getAccess() const
{
	return _access;
}


inline NameSpace* Symbol::nameSpace() const
{
	return _pNameSpace;
}


inline const std::string& Symbol::getFile() const
{
	return _file;
}


inline int Symbol::getLineNumber() const
{
	return _line;
}


inline const std::string& Symbol::getPackage() const
{
	return _package;
}


inline const std::string& Symbol::getLibrary() const
{
	return _library;
}


inline std::size_t Symbol::getOrder() const
{
	return _order;
}


inline const Attributes& Symbol::attrs() const
{
	return _attrs;
}


inline Attributes& Symbol::attrs()
{
	return _attrs;
}


inline bool Symbol::isPublic() const
{
	return _access == ACC_PUBLIC;
}


inline bool Symbol::isProtected() const
{
	return _access == ACC_PROTECTED;
}


inline bool Symbol::isPrivate() const
{
	return _access == ACC_PRIVATE;
}


} // namespace Poco::CppParser


#endif // CppParser_Symbol_INCLUDED
