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
#include <cstddef>
#include <cstdint>
#include <span>
#include <sstream>
#include <string_view>

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>


namespace
{
	class MatchData
	{
	public:
		explicit MatchData(pcre2_code* code):
			_match(pcre2_match_data_create_from_pattern(reinterpret_cast<pcre2_code*>(code), nullptr))
		{
			if (_match == nullptr) throw Poco::RegularExpressionException("cannot create match data");
		}

		~MatchData()
		{
			if (_match != nullptr) pcre2_match_data_free(_match);
		}

		[[nodiscard]] std::uint32_t count() const
		{
			return pcre2_get_ovector_count(_match);
		}

		[[nodiscard]] const PCRE2_SIZE* data() const
		{
			return pcre2_get_ovector_pointer(_match);
		}

		[[nodiscard]] pcre2_match_data* get() const
		{
			return _match;
		}

	private:
		pcre2_match_data* _match;
	};

	[[noreturn]] void throwMatchError(int rc)
		/// Throws a RegularExpressionException for the result rc of pcre2_match(),
		/// which is 0 or an error other than PCRE2_ERROR_NOMATCH.
	{
		if (rc == PCRE2_ERROR_BADOPTION)
			throw Poco::RegularExpressionException("bad option");
		if (rc == 0)
			throw Poco::RegularExpressionException("too many captured substrings");
		PCRE2_UCHAR buffer[256];
		pcre2_get_error_message(rc, buffer, sizeof(buffer));
		throw Poco::RegularExpressionException(std::string(reinterpret_cast<char*>(buffer)));
	}

	[[nodiscard]] bool isContinuationByte(char c)
		/// Returns true if c is a continuation byte of a UTF-8 sequence.
	{
		constexpr unsigned char CONTINUATION_MASK = 0xC0;
		constexpr unsigned char CONTINUATION_BITS = 0x80;
		return (static_cast<unsigned char>(c) & CONTINUATION_MASK) == CONTINUATION_BITS;
	}

	[[nodiscard]] bool isUTF(const pcre2_code* code)
		/// Returns true if the pattern is compiled in UTF mode, by an option or by (*UTF).
	{
		std::uint32_t options = 0;
		pcre2_pattern_info(code, PCRE2_INFO_ALLOPTIONS, &options);
		return (options & PCRE2_UTF) != 0;
	}

	void appendReplacement(std::string& result, std::string_view subject, std::string_view replacement, std::span<const PCRE2_SIZE> ovector, bool vars)
		/// Appends the replacement for a match in subject to result.
		///
		/// ovector has the positions of the match and of its captured substrings,
		/// as PCRE2 reports them. If vars is true, $<n> in replacement stands for
		/// the captured substring n, which is empty for a subpattern that took no
		/// part in the match.
	{
		std::string_view::const_iterator it  = replacement.begin();
		std::string_view::const_iterator end = replacement.end();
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
						const std::size_t c = static_cast<std::size_t>(d - '0');
						if (c*2 + 1 < ovector.size() && ovector[c*2] != PCRE2_UNSET)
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
}


namespace Poco {


RegularExpression::RegularExpression(const std::string& pattern, int options, bool /*study*/)
{
	int errorCode;
	PCRE2_SIZE errorOffset;
	unsigned nameCount;
	unsigned nameEntrySize;
	unsigned char* nameTable;

	pcre2_compile_context* context = pcre2_compile_context_create(nullptr);
	if (context == nullptr) throw Poco::RegularExpressionException("cannot create compile context");

	constexpr unsigned RE_NEWLINE_MASK = 0x00f00000;
	switch (options & RE_NEWLINE_MASK)
	{
	case RE_NEWLINE_CR:
		pcre2_set_newline(context, PCRE2_NEWLINE_CR);
		break;
	case RE_NEWLINE_CRLF:
		pcre2_set_newline(context, PCRE2_NEWLINE_CRLF);
		break;
	case RE_NEWLINE_ANY:
		pcre2_set_newline(context, PCRE2_NEWLINE_ANY);
		break;
	case RE_NEWLINE_ANYCRLF:
		pcre2_set_newline(context, PCRE2_NEWLINE_ANYCRLF);
		break;
	case RE_NEWLINE_LF:
	default:
		pcre2_set_newline(context, PCRE2_NEWLINE_LF);
		break;
	}

	_pcre = pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.c_str()), pattern.length(), compileOptions(options), &errorCode, &errorOffset, context);
	pcre2_compile_context_free(context);

	if (_pcre == nullptr)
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
	if (_pcre != nullptr) pcre2_code_free(reinterpret_cast<pcre2_code*>(_pcre));
}


int RegularExpression::match(const std::string& subject, std::string::size_type offset, Match& mtch, int options) const
{
	poco_assert (offset <= subject.length());

	MatchData matchData(reinterpret_cast<pcre2_code*>(_pcre));
	int rc = pcre2_match(reinterpret_cast<pcre2_code*>(_pcre), reinterpret_cast<PCRE2_SPTR>(subject.c_str()), subject.size(), offset, matchOptions(options), matchData.get(), nullptr);
	if (rc == PCRE2_ERROR_NOMATCH)
	{
		mtch.offset = std::string::npos;
		mtch.length = 0;
		return 0;
	}
	if (rc <= 0) throwMatchError(rc);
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
	int rc = pcre2_match(reinterpret_cast<pcre2_code*>(_pcre), reinterpret_cast<PCRE2_SPTR>(subject.c_str()), subject.size(), offset, matchOptions(options), matchData.get(), nullptr);
	if (rc == PCRE2_ERROR_NOMATCH)
	{
		return 0;
	}
	if (rc <= 0) throwMatchError(rc);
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
	return substitute(subject, offset, replacement, options).count;
}


std::string::size_type RegularExpression::substOne(std::string& subject, std::string::size_type offset, const std::string& replacement, int options) const
{
	return substitute(subject, offset, replacement, options & ~RE_GLOBAL).end;
}


RegularExpression::SubstitutionResult RegularExpression::substitute(std::string& subject, std::string::size_type offset, const std::string& replacement, int options) const
{
	SubstitutionResult substitution;
	const std::string::size_type length = subject.length();
	if (offset > length) return substitution;

	pcre2_code* code = reinterpret_cast<pcre2_code*>(_pcre);
	const auto* chars = reinterpret_cast<PCRE2_SPTR>(subject.c_str());
	const std::uint32_t pcreOptions = matchOptions(options);
	MatchData matchData(code);
	std::string::size_type start = offset;
	int rc = pcre2_match(code, chars, length, start, pcreOptions, matchData.get(), nullptr);
	if (rc == PCRE2_ERROR_NOMATCH) return substitution;

	const bool global = (options & RE_GLOBAL) != 0;
	const bool vars = (options & RE_NO_VARS) == 0;
	// With offset 0, the first search has checked that the whole subject is valid UTF-8.
	// With an offset, the part before it is not checked, and every search checks again.
	const std::uint32_t nextOptions = pcreOptions | (offset == 0 ? PCRE2_NO_UTF_CHECK : 0);
	std::string result;
	result.reserve(length);
	std::string::size_type copied = 0; // the subject before this position is in result
	for (;;)
	{
		if (rc <= 0) throwMatchError(rc);
		const std::span<const PCRE2_SIZE> ovec(matchData.data(), 2*static_cast<std::size_t>(rc));
		// \K in a lookaround assertion, which PCRE2 allows before 10.38, can report
		// such a match; the search could not go on from it.
		if (ovec[0] < start || ovec[1] < ovec[0])
			throw RegularExpressionException("match outside of the searched part of the subject");

		result.append(subject, copied, ovec[0] - copied);
		appendReplacement(result, subject, replacement, ovec, vars);
		substitution.end = result.length();
		copied = ovec[1];
		++substitution.count;
		if (!global) break;

		start = ovec[1];
		if (start < length && isContinuationByte(subject[start]) && isUTF(code))
			throw RegularExpressionException("match ends inside a UTF-8 character");
		// After a match of the empty string, the next match must not be the empty string
		// at the same position. PCRE2 then steps on over a character, as in Perl.
		const std::uint32_t emptyMatchOptions = (ovec[0] == ovec[1]) ? PCRE2_NOTEMPTY_ATSTART : 0;
		rc = pcre2_match(code, chars, length, start, nextOptions | emptyMatchOptions, matchData.get(), nullptr);
		if (rc == PCRE2_ERROR_NOMATCH) break;
	}
	result.append(subject, copied, length - copied);
	subject.swap(result);
	return substitution;
}


bool RegularExpression::match(const std::string& subject, const std::string& pattern, int options)
{
	RegularExpression re(pattern, options);
	return re.match(subject, 0, options);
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
	if (options & RE_NO_UTF8_CHECK)
		pcreOptions |= PCRE2_NO_UTF_CHECK;

	return pcreOptions;
}


} // namespace Poco
