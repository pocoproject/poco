//
// Utility.h
//
// Library: Data
// Package: DataCore
// Module:  Utility
//
// Definition of the Utility class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Utility_INCLUDED
#define Data_Utility_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/Binding.h"
#include "Poco/Data/DataException.h"
#include "Poco/Data/RenderingBinder.h"
#include "Poco/Data/TypeHandler.h"
#include "Poco/Exception.h"
#include "Poco/Nullable.h"
#include "Poco/NumberFormatter.h"
#include "Poco/SharedPtr.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include "Poco/UnicodeConverter.h"
#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>


namespace Poco {

class DateTime;
class LocalDateTime;

namespace Dynamic { class Var; }

} // namespace Poco


namespace Poco::Data {


class Date;
class Time;

template <typename T> class LOB;
using BLOB = LOB<unsigned char>;
using CLOB = LOB<char>;


namespace UtilityDetail
{
	template <typename> struct IsPocoNullable: std::false_type {};
	template <typename U> struct IsPocoNullable<Poco::Nullable<U>>: std::true_type {};

	template <typename> struct IsStdOptional: std::false_type {};
	template <typename U> struct IsStdOptional<std::optional<U>>: std::true_type {};
}


class Data_API Utility
	/// General-purpose Poco::Data helpers — SQL rendering for diagnostics
	/// and a templated SQL execution wrapper that reports the outcome via
	/// a structured callback.
{
public:
	struct ExecResult
		/// Outcome of Utility::executeSQL, handed to the callback.
	{
		std::string  sql;                  /// Bound SQL (placeholders substituted).
		bool         ok = false;
		std::size_t  rowsAffected = 0;
		std::string  error;                /// Populated iff !ok.
		std::int64_t tsMicros = 0;         /// Wall-clock at execute start.
		std::int64_t executionMicros = 0;  /// stmt.execute() duration in microseconds.
		std::string  context;              /// Empty iff caller passed nullptr.
	};

	using Callback = std::function<void(const ExecResult&)>;

	static std::string toJSON(const ExecResult& r);
		/// Serialises an ExecResult as a JSON object.
		/// Field order: sql, ok, tsMicros, then rowsAffected (when ok) or
		/// error (when !ok), then context (when non-empty). String values
		/// are escaped per RFC 8259; control characters become `\uXXXX`.

	template <typename T>
	static std::string renderValue([[maybe_unused]] const T& v)
		/// Renders a single C++ value as a SQL literal. This is the single
		/// source of truth for value → SQL-literal conversion; the
		/// RenderingBinder dispatches through it for every captured scalar.
		///
		/// Handled types:
		///   * std::nullptr_t and Poco::Data::NullData → "NULL"
		///   * Poco::Nullable and std::optional → "NULL" or recurse on the
		///     inner value
		///   * bool → "1"/"0"
		///   * char → single-character quoted string literal
		///   * remaining integral types via Poco::NumberFormatter
		///   * floating-point via the shortest round-trip Poco::NumberFormatter
		///   * Poco::Data::Date / Time / Poco::DateTime / LocalDateTime → SQL
		///     literals
		///   * Poco::Data::BLOB → X'…' hex; CLOB → quoted text
		///   * Poco::Dynamic::Var → inspected and dispatched
		///   * Poco::UUID → quoted text
		///   * Poco::UTF16String → quoted UTF-8 text after conversion
		///   * std::string / const char* / anything string-view-convertible →
		///     single-quoted with internal ' doubled
		///
		/// Any other type returns "?" so the diagnostic SQL stays valid-shaped
		/// (the actual statement still binds the value via its TypeHandler).
	{
		if constexpr (std::is_same_v<std::remove_cv_t<T>, std::nullptr_t>)
		{
			return "NULL";
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, NullData>)
		{
			return "NULL";
		}
		else if constexpr (UtilityDetail::IsPocoNullable<std::remove_cv_t<T>>::value)
		{
			return v.isNull() ? std::string("NULL") : renderValue(v.value());
		}
		else if constexpr (UtilityDetail::IsStdOptional<std::remove_cv_t<T>>::value)
		{
			return v.has_value() ? renderValue(*v) : std::string("NULL");
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, bool>)
		{
			return v ? "1" : "0";
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, char>)
		{
			// char is a TEXT(1) in SQL, not a number. Quote as a 1-char string.
			return quoteString(std::string(1, v));
		}
		else if constexpr (std::is_integral_v<T>)
		{
			return Poco::NumberFormatter::format(v);
		}
		else if constexpr (std::is_floating_point_v<T>)
		{
			return Poco::NumberFormatter::format(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Date>)
		{
			return formatDate(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Time>)
		{
			return formatTime(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Poco::DateTime>)
		{
			return formatDateTime(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Poco::LocalDateTime>)
		{
			return formatLocalDateTime(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Poco::Dynamic::Var>)
		{
			return formatVar(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, BLOB>)
		{
			return formatBLOB(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, CLOB>)
		{
			return formatCLOB(v);
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Poco::UUID>)
		{
			return quoteString(v.toString());
		}
		else if constexpr (std::is_same_v<std::remove_cv_t<T>, Poco::UTF16String>)
		{
			std::string utf8;
			Poco::UnicodeConverter::convert(v, utf8);
			return quoteString(utf8);
		}
		else if constexpr (std::is_convertible_v<const T&, std::string_view>)
		{
			// Character pointer types (const char*, char*) are convertible to
			// string_view via its const char* constructor, which is UB if the
			// pointer is null (it calls traits::length on nullptr). A null
			// char pointer maps to SQL NULL, matching what the bind layer
			// would emit. The if-constexpr around is_pointer_v keeps the
			// runtime branch out of the std::string / string_view fast path.
			if constexpr (std::is_pointer_v<std::remove_cv_t<T>>)
			{
				if (v == nullptr) return "NULL";
			}
			return quoteString(std::string_view(v));
		}
		else
		{
			return "?";
		}
	}

	template <typename... Args>
	static std::string boundSQL(const std::string& sql, [[maybe_unused]] const Args&... bindings)
		/// Renders a parameterised SQL template by substituting placeholders
		/// with stringified bindings. Supports three placeholder styles:
		///   * `?`     — positional; one binding consumed per occurrence.
		///   * `$N`    — numbered; `$N` substitutes bindings[N-1] and may repeat.
		///   * `:name` — named; left verbatim (pass-through, no substitution).
		/// Placeholder positions are obtained from the SQL parser, so literals
		/// and comments are handled by the parser's lexer rather than a local
		/// scanner; placeholders inside single-quoted strings are inert.
		/// Mixing `?` and `$N` in one statement throws
		/// Poco::InvalidArgumentException.
		/// Arity:
		///   * `?`-style — count of `?` must equal sizeof...(Args).
		///   * `$N`-style — the maximum N referenced must equal sizeof...(Args);
		///     `$0` is rejected by the parser.
		/// Arity mismatches throw Poco::InvalidArgumentException.
		///
		/// Bindings flow through a RenderingBinder, which dispatches through
		/// Poco::Data's full TypeHandler machinery. This means STL containers
		/// (std::vector/deque/list) and user types with custom TypeHandler
		/// specializations render with their actual bound values, not "?".
		/// For bulk container bindings, only the first row is rendered by
		/// default; use boundSQLBulk to render more.
		///
		/// When the parser is disabled (POCO_DATA_NO_SQL_PARSER), or its lexer
		/// cannot read the SQL (for example PostgreSQL's `~` operator or a MySQL
		/// `#` comment), falls back to a hand-rolled scanner that supports `?`
		/// and `$N` only and skips single-quoted literals, but not comments.
	{
		return boundSQLBulk(sql, 1, bindings...);
	}

	template <typename... Args>
	static std::string boundSQLBulk(const std::string& sql, std::size_t maxRows, [[maybe_unused]] const Args&... bindings)
		/// Variant of boundSQL that retains up to maxRows entries per binding
		/// position. For scalar bindings the value is the same in every row;
		/// for STL container bindings the iterator advances row by row. The
		/// result is up to maxRows rendered statements joined by ";\n". If
		/// the largest container has more rows than maxRows, a trailing
		/// "-- (+N more rows)" comment is appended. maxRows == 0 is treated
		/// as 1.
	{
		Poco::SharedPtr<RenderingBinder> rbPtr = new RenderingBinder(maxRows);
		AbstractBinder::Ptr abPtr = rbPtr;

		[[maybe_unused]] std::size_t pos = 0;
		((TypeHandler<Args>::bind(pos, bindings, abPtr, AbstractBinder::PD_IN),
		  pos += TypeHandler<Args>::size()), ...);

		return boundSQLImpl(sql, *rbPtr);
	}

	static std::string boundSQL(const Statement& stmt);
		/// Renders the SQL template that stmt would execute, with the values
		/// already bound to it substituted into the placeholders. Only the
		/// first row of any bulk binding is included; if any binding has
		/// more rows, a "-- (+N more rows)" comment is appended.
		///
		/// SAFETY: the returned string contains the actual bound values.
		/// Bound values frequently carry sensitive data (passwords, PII,
		/// tokens). Do not log this unconditionally — call it only where the
		/// operator has authorised exposure of bound values, typically inside
		/// a catch block where diagnostic detail outweighs PII risk.
		///
		/// The helper does not consume the bindings. It temporarily swaps
		/// each binding's binder to a RenderingBinder, drives bind() row by
		/// row, and restores the original binder plus calls reset(). Safe to
		/// call before or after stmt.execute().
		///
		/// Not thread-safe with respect to the Statement: do not call
		/// concurrently with stmt.execute() or with another boundSQL(stmt) /
		/// boundSQLBulk(stmt) on the same Statement. The helper mutates each
		/// binding (binder swap, reset(), iterator walk) and assumes a single
		/// driver at a time.

	static std::string boundSQLBulk(const Statement& stmt, std::size_t maxRows);
		/// As above, but renders up to maxRows rows joined by ";\n". maxRows
		/// == 0 is treated as 1. The "-- (+N more rows)" suffix appears when
		/// the largest binding has more rows than maxRows. The same
		/// not-thread-safe-with-respect-to-the-Statement contract as
		/// boundSQL(stmt) applies.

	template <typename... Args>
	static std::size_t executeSQL(Session& session,
		const std::string& sql,
		std::string context,
		Callback callback,
		[[maybe_unused]] const Args&... bindings)
		/// Executes sql against session with the given bindings.
		/// Returns the number of affected rows (0 on failure).
		/// If callback is set, invokes it with an ExecResult describing the
		/// outcome. The context string is moved into ExecResult::context
		/// (pass an empty string when no context is needed). If callback is
		/// empty, no ExecResult is constructed.
	{
		const auto tsMicros = std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();

		std::string rendered;
		try
		{
			rendered = boundSQL(sql, bindings...);
		}
		catch (const Poco::Exception&)
		{
			rendered = sql;
		}

		bool ok = false;
		std::size_t rowsAffected = 0;
		std::string error;
		std::int64_t executionMicros = 0;

		try
		{
			Statement stmt(session);
			stmt << sql;
			((stmt, Keywords::bind(bindings)), ...);
			const auto t0 = std::chrono::steady_clock::now();
			rowsAffected = stmt.execute();
			const auto t1 = std::chrono::steady_clock::now();
			executionMicros = std::chrono::duration_cast<std::chrono::microseconds>(
				t1 - t0).count();
			ok = true;
		}
		catch (const Poco::Data::DataException& e)
		{
			error = e.displayText();
		}
		catch (const Poco::Exception& e)
		{
			error = e.displayText();
		}
		catch (const std::exception& e)
		{
			error = e.what();
		}
		catch (...)
		{
			error = "unknown exception";
		}

		if (callback != nullptr)
		{
			ExecResult r;
			r.sql             = std::move(rendered);
			r.ok              = ok;
			r.rowsAffected    = ok ? rowsAffected : 0;
			r.error           = std::move(error);
			r.tsMicros        = static_cast<std::int64_t>(tsMicros);
			r.executionMicros = executionMicros;
			r.context = std::move(context);
			callback(r);
		}

		return ok ? rowsAffected : 0;
	}

	static std::string quoteString(std::string_view s);
		/// SQL-quotes a string literal: surrounds with ' and doubles internal '.

	static std::string escapeJSON(std::string_view s);
		/// Escapes a string for inclusion as a JSON string value.

	static std::string formatDate(const Date& d);
		/// Renders Poco::Data::Date as the SQL literal 'YYYY-MM-DD'.

	static std::string formatTime(const Time& t);
		/// Renders Poco::Data::Time as the SQL literal 'HH:MM:SS'.

	static std::string formatDateTime(const Poco::DateTime& dt);
		/// Renders Poco::DateTime as 'YYYY-MM-DD HH:MM:SS' (UTC, sortable).

	static std::string formatLocalDateTime(const Poco::LocalDateTime& ldt);
		/// Renders Poco::LocalDateTime as 'YYYY-MM-DD HH:MM:SS' in local time.

	static std::string formatVar(const Poco::Dynamic::Var& v);
		/// Inspects a Poco::Dynamic::Var and renders it as a SQL literal,
		/// recursively dispatching to the appropriate branch (NULL for
		/// empty; booleans, integers, floats; strings via quoteString;
		/// DateTime / LocalDateTime / Date / Time via the corresponding
		/// helpers; otherwise stringified via Var::convert<std::string>
		/// and quoted).

	static std::string formatBLOB(const BLOB& b);
		/// Renders Poco::Data::BLOB as the SQL hex literal X'AABB…'.
		/// This is the standard-SQL / SQLite / MySQL form. Not portable to
		/// PostgreSQL (which expects bytea literals like E'\\xAABB' or
		/// '\\xAABB') or MS SQL Server (which uses 0xAABB). Fine for the
		/// intended use as a diagnostic-only renderer (boundSQL output);
		/// rewrite if you need to feed it back into a non-SQLite/MySQL
		/// engine.

	static std::string formatCLOB(const CLOB& c);
		/// Renders Poco::Data::CLOB as a quoted SQL text literal.

private:
	static std::string boundSQLImpl(const std::string& sql, const RenderingBinder& rb);
		/// Non-template back-end for boundSQL: takes a RenderingBinder
		/// populated with per-position captures and performs the placeholder
		/// substitution. Lives in Utility.cpp so that the SQL parser headers
		/// do not appear on the public include surface.
};


} // namespace Poco::Data


#endif // Data_Utility_INCLUDED
