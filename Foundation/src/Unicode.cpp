//
// Unicode.cpp
//
// Library: Foundation
// Package: Text
// Module:  Unicode
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Unicode.h"
#include <cstdint>


extern "C"
{
#include <pcre2_config.h>
#include <pcre2_internal.h>
}


namespace
{
	[[nodiscard]] int caseVariant(int ch, Poco::Unicode::CharacterType type)
		/// Returns the case variant of ch that has the given type, or ch if there is none.
	{
		const auto hasType = [type](uint32_t variant)
		{
			return GET_UCD(variant)->chartype == static_cast<int>(type);
		};

		const uint32_t c = static_cast<uint32_t>(ch);
		if (const uint32_t otherCase = UCD_OTHERCASE(c); hasType(otherCase))
			return static_cast<int>(otherCase);

		// The other case of a letter with more than two variants can be of the same type.
		for (const uint32_t* pVariant = PRIV(ucd_caseless_sets) + UCD_CASESET(c); *pVariant != NOTACHAR; ++pVariant)
		{
			if (hasType(*pVariant)) return static_cast<int>(*pVariant);
		}
		return ch;
	}
}


namespace Poco {


void Unicode::properties(int ch, CharacterProperties& props)
{
	if (ch < 0 || ch > UCP_MAX_CODEPOINT) ch = 0;
	const ucd_record* ucd = GET_UCD(ch);
	props.category = static_cast<CharacterCategory>(PRIV(ucp_gentype)[ucd->chartype]);
	props.type     = static_cast<CharacterType>(ucd->chartype);
	props.script   = static_cast<Script>(ucd->script);
}


int Unicode::toLower(int ch)
{
	CharacterProperties props;
	properties(ch, props);
	if (props.type == UCP_UPPER_CASE_LETTER || props.type == UCP_TITLE_CASE_LETTER)
		return caseVariant(ch, UCP_LOWER_CASE_LETTER);
	else
		return ch;
}


int Unicode::toUpper(int ch)
{
	CharacterProperties props;
	properties(ch, props);
	if (props.type != UCP_LOWER_CASE_LETTER && props.type != UCP_TITLE_CASE_LETTER)
		return ch;
	const int upper = caseVariant(ch, UCP_UPPER_CASE_LETTER);
	return upper != ch ? upper : caseVariant(ch, UCP_TITLE_CASE_LETTER);
}


} // namespace Poco
