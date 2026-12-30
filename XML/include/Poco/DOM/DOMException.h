//
// DOMException.h
//
// Library: XML
// Package: DOM
// Module:  DOM
//
// Definition of the DOM DOMException class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DOM_DOMException_INCLUDED
#define DOM_DOMException_INCLUDED


#include "Poco/XML/XML.h"
#include "Poco/XML/XMLException.h"


namespace Poco::XML {


class XML_API DOMException: public XMLException
	/// DOM operations only raise exceptions in "exceptional" circumstances, i.e.,
	/// when an operation is impossible to perform (either for logical reasons,
	/// because data is lost, or because the implementation has become unstable).
	/// In general, DOM methods return specific error values in ordinary processing
	/// situations, such as out-of-bound errors when using NodeList.
	///
	/// Implementations should raise other exceptions under other circumstances.
	/// For example, implementations should raise an implementation-dependent exception
	/// if a null argument is passed when null was not expected.
{
public:
	static constexpr int INDEX_SIZE_ERR              = 1;  /// index or size is negative or greater than allowed value
	static constexpr int DOMSTRING_SIZE_ERR          = 2;  /// the specified range of text does not fit into a DOMString (not used)
	static constexpr int HIERARCHY_REQUEST_ERR       = 3;  /// a node is inserted somewhere it doesn't belong
	static constexpr int WRONG_DOCUMENT_ERR          = 4;  /// a node is used in a different document than the one that created it
	static constexpr int INVALID_CHARACTER_ERR       = 5;  /// an invalid character is specified (not used)
	static constexpr int NO_DATA_ALLOWED_ERR         = 6;  /// data is specified for a node which does not support data
	static constexpr int NO_MODIFICATION_ALLOWED_ERR = 7;  /// an attempt is made to modify an object where modifications are not allowed
	static constexpr int NOT_FOUND_ERR               = 8;  /// an attempt was made to reference a node in a context where it does not exist
	static constexpr int NOT_SUPPORTED_ERR           = 9;  /// the implementation does not support the type of object requested
	static constexpr int INUSE_ATTRIBUTE_ERR         = 10; /// an attempt is made to add an attribute that is already in use elsewhere
	static constexpr int INVALID_STATE_ERR           = 11; /// a parameter or an operation is not supported by the underlying object
	static constexpr int SYNTAX_ERR                  = 12; /// an invalid or illegal string is specified
	static constexpr int INVALID_MODIFICATION_ERR    = 13; /// an attempt is made to modify the type of the underlying object
	static constexpr int NAMESPACE_ERR               = 14; /// an attempt is made to create or change an object in a way which is incorrect with regard to namespaces
	static constexpr int INVALID_ACCESS_ERR          = 15; /// an attempt is made to use an object that is not, or is no longer, usable

	static constexpr int _NUMBER_OF_MESSAGES         = 16;

	explicit DOMException(unsigned short code);
		/// Creates a DOMException with the given error code.

	DOMException(const DOMException& exc);
		/// Creates a DOMException by copying another one.

	~DOMException() noexcept override;
		/// Destroys the DOMException.

	DOMException& operator = (const DOMException& exc);

	[[nodiscard]] const char* name() const noexcept override;
		/// Returns a static string describing the exception.

	[[nodiscard]] const char* className() const noexcept override;
		/// Returns the name of the exception class.

	[[nodiscard]] Poco::Exception* clone() const override;
		/// Creates an exact copy of the exception.

	[[noreturn]] void rethrow() const override;
		/// (Re)Throws the exception.

	[[nodiscard]] unsigned short code() const;
		/// Returns the DOM exception code.

protected:
	static const std::string& message(unsigned short code);

private:
	unsigned short _code;

	static const std::string MESSAGES[_NUMBER_OF_MESSAGES];
};


//
// inlines
//
inline unsigned short DOMException::code() const
{
	return _code;
}


} // namespace Poco::XML


#endif // DOM_DOMException_INCLUDED
