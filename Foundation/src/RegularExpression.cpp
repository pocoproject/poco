//
// RegularExpression.h
//
// Library: Foundation
// Package: RegExp
// Module:  RegularExpression
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RegularExpression.h"
#include "Poco/Exception.h"
#include <sstream>

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>


namespace
{
	class MatchData
	{
	public:
		MatchData(pcre2_code* code):
			_match(pcre2_match_data_create_from_pattern(reinterpret_cast<pcre2_code*>(code), nullptr))
		{
			if (!_match) throw Poco::RegularExpressionException("cannot create match data");
		}

		~MatchData()
		{
			if (_match) pcre2_match_data_free(_match);
		}

		std::uint32_t count() const
		{
			return pcre2_get_ovector_count(_match);
		}

		const PCRE2_SIZE* data() const
		{
			return pcre2_get_ovector_pointer(_match);
		}

		operator pcre2_match_data*()
		{
			return _match;
		}

	private:
		pcre2_match_data* _match;
	};

}


namespace Poco {


RegularExpression::RegularExpression(const std::string& pattern, int options, bool /*study*/): _pcre(nullptr)
{
	int errorCode;
	PCRE2_SIZE errorOffset;
	unsigned nameCount;
	unsigned nameEntrySize;
	unsigned char* nameTable;

	pcre2_compile_context* context = pcre2_compile_context_create(nullptr);
	if (!context) throw Poco::RegularExpressionException("cannot create compile context");

	constexpr unsigned RE_NEWLINE_MASK = 0x00f00000;
	if ((options & RE_NEWLINE_MASK) == RE_NEWLINE_LF)
		pcre2_set_newline(context, PCRE2_NEWLINE_LF);
	else if ((options & RE_NEWLINE_MASK) == RE_NEWLINE_CRLF)
		pcre2_set_newline(context, PCRE2_NEWLINE_CRLF);
	else if ((options & RE_NEWLINE_MASK) == RE_NEWLINE_ANY)
		pcre2_set_newline(context, PCRE2_NEWLINE_ANY);
	else if ((options & RE_NEWLINE_MASK) == RE_NEWLINE_ANYCRLF)
		pcre2_set_newline(context, PCRE2_NEWLINE_ANYCRLF);
	else // default RE_NEWLINE_CR
		pcre2_set_newline(context, PCRE2_NEWLINE_CR);

	_pcre = pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.c_str()), pattern.length(), compileOptions(options), &errorCode, &errorOffset, context);
	pcre2_compile_context_free(context);

	if (!_pcre)
	{
		PCRE2_UCHAR buffer[256];
		pcre2_get_error_message(errorCode, buffer, sizeof(buffer));
		std::ostringstream msg;
		msg << reinterpret_cast<char*>(buffer) << " (at offset " << errorOffset << ")";
		throw RegularExpressionException(msg.str());
	}

	pcre2_pattern_info(reinterpret_cast<pcre2_code*>(_pcre), PCRE2_INFO_NAMECOUNT, &nameCount);
	pcre2_pattern_info(reinterpret_cast<pcre2_code*>(_pcre), PCRE2_INFO_NAMEENTRYSIZE, &nameEntrySize);
	pcre2_pattern_info(reinterpret_cast<pcre2_code*>(_pcre), PCRE2_INFO_NAMETABLE, &nameTable);

	for (unsigned i = 0; i < nameCount; i++)
	{
		unsigned char* group = nameTable + 2 + (nameEntrySize * i);
		int n = pcre2_substring_number_from_name(reinterpret_cast<pcre2_code*>(_pcre), group);
		_groups[n] = std::string(reinterpret_cast<char*>(group));
	}
}


RegularExpression::~RegularExpression()
{
	if (_pcre) pcre2_code_free(reinterpret_cast<pcre2_code*>(_pcre));
}


int RegularExpression::match(const std::string& subject, std::string::size_type offset, Match& mtch, int options) const
{
	poco_assert (offset <= subject.length());

	MatchData matchData(reinterpret_cast<pcre2_code*>(_pcre));
	int rc = pcre2_match(reinterpret_cast<pcre2_code*>(_pcre), reinterpret_cast<PCRE2_SPTR>(subject.c_str()), subject.size(), offset, matchOptions(options), matchData, nullptr);
	if (rc == PCRE2_ERROR_NOMATCH)
	{
		mtch.offset = std::string::npos;
		mtch.length = 0;
		return 0;
	}
	else if (rc == PCRE2_ERROR_BADOPTION)
	{
		throw RegularExpressionException("bad option");
	}
	else if (rc == 0)
	{
		throw RegularExpressionException("too many captured substrings");
	}
	else if (rc < 0)
	{
		PCRE2_UCHAR buffer[256];
		pcre2_get_error_message(rc, buffer, sizeof(buffer));
		throw RegularExpressionException(std::string(reinterpret_cast<char*>(buffer)));
	}
	const PCRE2_SIZE* ovec = matchData.data();
	mtch.offset = (ovec[0] == PCRE2_UNSET) ? std::string::npos : ovec[0];
	mtch.length = ovec[1] - mtch.offset;
	return rc;
}


int RegularExpression::match(const std::string& subject, std::string::size_type offset, MatchVec& matches, int options) const
{
	poco_assert (offset <= subject.length());

	matches.clear();

	MatchData matchData(reinterpret_cast<pcre2_code*>(_pcre));
	int rc = pcre2_match(reinterpret_cast<pcre2_code*>(_pcre), reinterpret_cast<PCRE2_SPTR>(subject.c_str()), subject.size(), offset, matchOptions(options), matchData, nullptr);
	if (rc == PCRE2_ERROR_NOMATCH)
	{
		return 0;
	}
	else if (rc == PCRE2_ERROR_BADOPTION)
	{
		throw RegularExpressionException("bad option");
	}
	else if (rc == 0)
	{
		throw RegularExpressionException("too many captured substrings");
	}
	else if (rc < 0)
	{
		PCRE2_UCHAR buffer[256];
		pcre2_get_error_message(rc, buffer, sizeof(buffer));
		throw RegularExpressionException(std::string(reinterpret_cast<char*>(buffer)));
	}
	matches.reserve(rc);
	const PCRE2_SIZE* ovec = matchData.data();
	for (int i = 0; i < rc; ++i)
	{
		Match m;
		GroupMap::const_iterator it;

		m.offset = (ovec[i*2] == PCRE2_UNSET) ? std::string::npos : ovec[i*2];
		m.length = ovec[i*2 + 1] - m.offset;

		it = _groups.find(i);
		if (it != _groups.end())
		{
			m.name = (*it).second;
		}

		matches.push_back(m);
	}
	return rc;
}


bool RegularExpression::match(const std::string& subject, std::string::size_type offset) const
{
	Match mtch;
	match(subject, offset, mtch, RE_ANCHORED | RE_NOTEMPTY);
	return mtch.offset == offset && mtch.length == subject.length() - offset;
}


bool RegularExpression::match(const std::string& subject, std::string::size_type offset, int options) const
{
	Match mtch;
	match(subject, offset, mtch, options);
	return mtch.offset == offset && mtch.length == subject.length() - offset;
}


int RegularExpression::extract(const std::string& subject, std::string& str, int options) const
{
	Match mtch;
	int rc = match(subject, 0, mtch, options);
	if (mtch.offset != std::string::npos)
		str.assign(subject, mtch.offset, mtch.length);
	else
		str.clear();
	return rc;
}


int RegularExpression::extract(const std::string& subject, std::string::size_type offset, std::string& str, int options) const
{
	Match mtch;
	int rc = match(subject, offset, mtch, options);
	if (mtch.offset != std::string::npos)
		str.assign(subject, mtch.offset, mtch.length);
	else
		str.clear();
	return rc;
}


int RegularExpression::split(const std::string& subject, std::string::size_type offset, std::vector<std::string>& strings, int options) const
{
	MatchVec matches;
	strings.clear();
	int rc = match(subject, offset, matches, options);
	strings.reserve(matches.size());
	for (const auto& m: matches)
	{
		if (m.offset != std::string::npos)
			strings.push_back(subject.substr(m.offset, m.length));
		else
			strings.push_back(std::string());
	}
	return rc;
}


int RegularExpression::subst(std::string& subject, std::string::size_type offset, const std::string& replacement, int options) const
{
	std::string::size_type end = std::string::npos;
	return substitute(subject, offset, replacement, options, end);
}


std::string::size_type RegularExpression::substOne(std::string& subject, std::string::size_type offset, const std::string& replacement, int options) const
{
	std::string::size_type end = std::string::npos;
	substitute(subject, offset, replacement, options & ~RE_GLOBAL, end);
	return end;
}


int RegularExpression::substitute(std::string& subject, std::string::size_type offset, const std::string& replacement, int options, std::string::size_type& end) const
{
	const std::string::size_type length = subject.length();
	if (offset > length) return 0;

	pcre2_code* code = reinterpret_cast<pcre2_code*>(_pcre);
	std::uint32_t patternOptions = 0;
	std::uint32_t newline = 0;
	pcre2_pattern_info(code, PCRE2_INFO_ALLOPTIONS, &patternOptions);
	pcre2_pattern_info(code, PCRE2_INFO_NEWLINE, &newline);
	const bool utf8 = (patternOptions & PCRE2_UTF) != 0;
	const bool crlf = newline == PCRE2_NEWLINE_CRLF || newline == PCRE2_NEWLINE_ANY || newline == PCRE2_NEWLINE_ANYCRLF;
	const bool global = (options & RE_GLOBAL) != 0;
	const bool vars = (options & RE_NO_VARS) == 0;

	MatchData matchData(code);
	std::string result;
	std::string::size_type copied = 0; // the subject before this position is in result
	std::string::size_type start = offset;
	const std::uint32_t pcreOptions = matchOptions(options);
	std::uint32_t emptyMatchOptions = 0; // set for the attempt that follows a match of the empty string
	std::uint32_t checkedOptions = 0; // set when the subject is checked and the search starts at a character
	int count = 0;
	for (;;)
	{
		int rc = pcre2_match(code, reinterpret_cast<PCRE2_SPTR>(subject.c_str()), length, start, pcreOptions | emptyMatchOptions | checkedOptions, matchData, nullptr);
		if (rc == PCRE2_ERROR_NOMATCH)
		{
			if (emptyMatchOptions == 0 || start >= length) break;
			// Nothing but the empty string matches at start, and that match
			// has been replaced: the search goes on after the next character.
			emptyMatchOptions = 0;
			start = nextCharacter(subject, start, utf8, crlf);
			continue;
		}
		else if (rc == PCRE2_ERROR_BADOPTION)
		{
			throw RegularExpressionException("bad option");
		}
		else if (rc == 0)
		{
			throw RegularExpressionException("too many captured substrings");
		}
		else if (rc < 0)
		{
			PCRE2_UCHAR buffer[256];
			pcre2_get_error_message(rc, buffer, sizeof(buffer));
			throw RegularExpressionException(std::string(reinterpret_cast<char*>(buffer)));
		}
		const PCRE2_SIZE* ovec = matchData.data();
		// \K in a lookaround assertion can report such a match; the search could not go on from it
		if (ovec[0] < start || ovec[1] < ovec[0])
			throw RegularExpressionException("match outside of the searched part of the subject");

		if (count == 0) result.reserve(length);
		result.append(subject, copied, ovec[0] - copied);
		appendReplacement(result, subject, replacement, ovec, rc, vars);
		end = result.length();
		copied = ovec[1];
		++count;
		if (!global) break;

		start = ovec[1];
		// After a match of the empty string, a match at the same position must not be empty.
		emptyMatchOptions = (ovec[0] == ovec[1]) ? (PCRE2_NOTEMPTY_ATSTART | PCRE2_ANCHORED) : 0;
		// The first match has checked the subject from offset to its end. A match that
		// ends inside a UTF-8 character (\C) keeps the check, which refuses such an offset.
		const bool insideCharacter = utf8 && start < length && (static_cast<unsigned char>(subject[start]) & 0xC0) == 0x80;
		checkedOptions = insideCharacter ? 0 : PCRE2_NO_UTF_CHECK;
	}
	if (count > 0)
	{
		result.append(subject, copied, length - copied);
		subject.swap(result);
	}
	return count;
}


void RegularExpression::appendReplacement(std::string& result, const std::string& subject, const std::string& replacement, const std::size_t* ovector, int groups, bool vars)
{
	std::string::const_iterator it  = replacement.begin();
	std::string::const_iterator end = replacement.end();
	while (it != end)
	{
		if (*it == '$' && vars)
		{
			++it;
			if (it != end)
			{
				char d = *it;
				if (d >= '0' && d <= '9')
				{
					int c = d - '0';
					if (c < groups && ovector[c*2] != PCRE2_UNSET)
						result.append(subject, ovector[c*2], ovector[c*2 + 1] - ovector[c*2]);
				}
				else
				{
					result += '$';
					result += d;
				}
				++it;
			}
			else result += '$';
		}
		else result += *it++;
	}
}


std::string::size_type RegularExpression::nextCharacter(const std::string& subject, std::string::size_type pos, bool utf8, bool crlf)
{
	const std::string::size_type length = subject.length();
	if (crlf && pos + 1 < length && subject[pos] == '\r' && subject[pos + 1] == '\n')
		return pos + 2;
	++pos;
	if (utf8)
	{
		while (pos < length && (static_cast<unsigned char>(subject[pos]) & 0xC0) == 0x80) ++pos;
	}
	return pos;
}


bool RegularExpression::match(const std::string& subject, const std::string& pattern, int options)
{
	int ctorOptions = options & (RE_CASELESS | RE_MULTILINE | RE_DOTALL | RE_EXTENDED | RE_ANCHORED | RE_DOLLAR_ENDONLY | RE_EXTRA | RE_UNGREEDY | RE_UTF8 | RE_NO_AUTO_CAPTURE);
	int mtchOptions = options & (RE_ANCHORED | RE_NOTBOL | RE_NOTEOL | RE_NOTEMPTY | RE_NO_AUTO_CAPTURE | RE_NO_UTF8_CHECK);
	RegularExpression re(pattern, ctorOptions, false);
	return re.match(subject, 0, mtchOptions);
}


int RegularExpression::compileOptions(int options)
{
	int pcreOptions = 0;

	if (options & RE_CASELESS)
		pcreOptions |= PCRE2_CASELESS;
	if (options & RE_MULTILINE)
		pcreOptions |= PCRE2_MULTILINE;
	if (options & RE_DOTALL)
		pcreOptions |= PCRE2_DOTALL;
	if (options & RE_EXTENDED)
		pcreOptions |= PCRE2_EXTENDED;
	if (options & RE_ANCHORED)
		pcreOptions |= PCRE2_ANCHORED;
	if (options & RE_DOLLAR_ENDONLY)
		pcreOptions |= PCRE2_DOLLAR_ENDONLY;
	if (options & RE_UNGREEDY)
		pcreOptions |= PCRE2_UNGREEDY;
	if (options & RE_UTF8)
		pcreOptions |= PCRE2_UTF | PCRE2_UCP;
	if (options & RE_NO_AUTO_CAPTURE)
		pcreOptions |= PCRE2_NO_AUTO_CAPTURE;
	if (options & RE_FIRSTLINE)
		pcreOptions |= PCRE2_FIRSTLINE;
	if (options & RE_DUPNAMES)
		pcreOptions |= PCRE2_DUPNAMES;

	return pcreOptions;
}


int RegularExpression::matchOptions(int options)
{
	int pcreOptions = 0;

	if (options & RE_ANCHORED)
		pcreOptions |= PCRE2_ANCHORED;
	if (options & RE_NOTBOL)
		pcreOptions |= PCRE2_NOTBOL;
	if (options & RE_NOTEOL)
		pcreOptions |= PCRE2_NOTEOL;
	if (options & RE_NOTEMPTY)
		pcreOptions |= PCRE2_NOTEMPTY;
	if (options & RE_NO_AUTO_CAPTURE)
		pcreOptions |= PCRE2_NO_AUTO_CAPTURE;
	if (options & RE_NO_UTF8_CHECK)
		pcreOptions |= PCRE2_NO_UTF_CHECK;

	return pcreOptions;
}


} // namespace Poco
