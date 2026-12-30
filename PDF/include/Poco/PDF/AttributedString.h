//
// DocumentTemplate.h
//


#ifndef PDF_AttributedString_INCLUDED
#define PDF_AttributedString_INCLUDED


#include "Poco/PDF/PDF.h"
#include "Poco/Dynamic/Var.h"


namespace Poco::PDF {


class PDF_API AttributedString
{
public:
	enum Alignment
	{
		ALIGN_LEFT = -1,
		ALIGN_CENTER = 0,
		ALIGN_RIGHT = 1
	};

	enum Style
	{
		STYLE_PLAIN = 0,
		STYLE_BOLD = 1,
		STYLE_ITALIC = 2
	};

	enum Attributes
	{
		ATTR_FONT = 1, // font name (std::string)
		ATTR_SIZE = 2, // font size (int)
		ATTR_STYLE = 3, // style bitmask (int)
		ATTR_ALIGN = 4, // alignment (-1 = left, 0 = center, 1 = right)
	};

	AttributedString();
	~AttributedString();
	AttributedString(const char* str);
		/// Creates the AttributedString with the text str.
		/// The conversion is implicit.

	AttributedString(const std::string& str, Alignment align = ALIGN_LEFT, int style = static_cast<int>(STYLE_PLAIN));
		/// Creates the AttributedString with the text str and the given
		/// attributes. The conversion is implicit.

	AttributedString& operator=(const std::string&);
	AttributedString& operator=(const char*);
	[[nodiscard]] const std::string& toString() const;
		/// Returns the text without the attributes.

	void setAttribute(int attr, const Poco::Dynamic::Var& value);
	[[nodiscard]] Poco::Dynamic::Var getAttribute(int attr);
	void clearAttribute(int attr);

private:
	std::string _content;
	Alignment   _align;
	int         _style;
	std::string _fontName;
	int         _fontSize = 10;
};


} // namespace Poco::PDF


#endif // PDF_AttributedString_INCLUDED
