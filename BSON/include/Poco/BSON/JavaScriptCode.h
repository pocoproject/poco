//
// JavaScriptCode.h
//
// Library: BSON
// Package: BSON
// Module:  JavaScriptCode
//
// Definition of the JavaScriptCode class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_JavaScriptCode_INCLUDED
#define BSON_JavaScriptCode_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/SharedPtr.h"
#include <string>


namespace Poco::BSON {


class PocoBSON_API JavaScriptCode
	/// Represents JavaScript type in BSON.
{
public:
	using Ptr = SharedPtr<JavaScriptCode>;

	JavaScriptCode();
		/// Creates an empty JavaScriptCode object.

	virtual ~JavaScriptCode();
		/// Destroys the JavaScriptCode.

	void setCode(const std::string& code);
		/// Sets the JavaScript code.

	[[nodiscard]] const std::string& getCode() const noexcept;
		/// Returns the JavaScript code.

private:
	std::string _code;
};


//
// inlines
//
inline void JavaScriptCode::setCode(const std::string& code)
{
	_code = code;
}


inline const std::string& JavaScriptCode::getCode() const noexcept
{
	return _code;
}


} // namespace Poco::BSON


//
// VarHolderImpl<JavaScriptCode>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::JavaScriptCode>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a JavaScriptCode
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<JavaScriptCode>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_JavaScriptCode_INCLUDED
