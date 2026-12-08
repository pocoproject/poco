/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison implementation for Yacc-like parsers in C

   Copyright (C) 1984, 1989-1990, 2000-2015, 2018-2021 Free Software Foundation,
   Inc.

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <https://www.gnu.org/licenses/>.  */

/* As a special exception, you may create a larger work that contains
   part or all of the Bison parser skeleton and distribute that work
   under terms of your choice, so long as that work isn't itself a
   parser generator using the skeleton or a modified version thereof
   as a parser skeleton.  Alternatively, if you modify or redistribute
   the parser skeleton itself, you may (at your option) remove this
   special exception, which will cause the skeleton and the resulting
   Bison output files to be licensed under the GNU General Public
   License without this special exception.

   This special exception was added by the Free Software Foundation in
   version 2.2 of Bison.  */

/* C LALR(1) parser skeleton written by Richard Stallman, by
   simplifying the original so-called "semantic" parser.  */

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output, and Bison version.  */
#define YYBISON 30802

/* Bison version string.  */
#define YYBISON_VERSION "3.8.2"

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 2

/* Push parsers.  */
#define YYPUSH 0

/* Pull parsers.  */
#define YYPULL 1

/* "%code top" blocks.  */
#line 157 "bison_parser.y"

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif

#line 74 "bison_parser.cpp"
/* Substitute the type names.  */
#define YYSTYPE         HSQL_STYPE
#define YYLTYPE         HSQL_LTYPE
/* Substitute the variable and function names.  */
#define yyparse         hsql_parse
#define yylex           hsql_lex
#define yyerror         hsql_error
#define yydebug         hsql_debug
#define yynerrs         hsql_nerrs

/* First part of user prologue.  */
#line 2 "bison_parser.y"


/**
 * bison_parser.y
 * defines bison_parser.h
 * outputs bison_parser.c
 *
 * Grammar File Spec: http://dinosaur.compilertools.net/bison/bison_6.html
 *
 */
/*********************************
 ** Section 1: C Declarations
 *********************************/

// clang-format on
#include "bison_parser.h"
#include "flex_lexer.h"

#include <stdio.h>
#include <string.h>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>

  using namespace hsql;

  int yyerror(YYLTYPE * llocp, SQLParserResult * result, yyscan_t scanner, const char* msg) {
    result->setIsValid(false);
    result->setErrorDetails(strdup(msg), llocp->first_line, llocp->first_column);
    return 0;
  }

  namespace {

  // Return the remaining input, or nullptr if there is no signed 64-bit decimal duration.
  const char* parseIntervalDuration(const char* text, std::int64_t& duration) {
    char* end = nullptr;
    errno = 0;
    const auto value = std::strtoll(text, &end, 10);
    if (end == text || errno == ERANGE || !std::in_range<std::int64_t>(value)) return nullptr;
    duration = static_cast<std::int64_t>(value);
    return end;
  }

  // Joins two name parts with a dot, taking ownership of both. Multi-part names
  // are folded into one string wherever the node has a single slot for them.
  char* dotJoin(char* first, char* second) {
    std::string combined(std::string(first) + "." + second);
    free(first);
    free(second);
    return strdup(combined.c_str());
  }

  // Flattens a possibly qualified name back into one string, taking ownership
  // of both parts. Used where the statement has a single name field, e.g. the
  // procedure of an ODBC call escape.
  char* qualifiedName(TableName name) {
    if (!name.schema) return name.name;
    return dotJoin(name.schema, name.name);
  }

  // Adds a set operation to the select whose result it combines with its
  // nested select.
  void addSetOperation(SelectStatement* stmt, SetOperation* op) {
    if (!stmt->setOperations) stmt->setOperations = new std::vector<SetOperation*>();
    stmt->setOperations->push_back(op);
  }

  // Attaches the clauses around a query expression body to its statement. The
  // WITH clause belongs to the outermost statement. ORDER BY and LIMIT after a
  // set operation describe the combined result and belong to the last set
  // operation of the leading select; otherwise they belong to the select
  // itself. Locking clauses belong to the leading select. A parenthesized
  // query expression takes a clause it does not have yet as its own, the way
  // PostgreSQL merges them: (SELECT a FROM t LIMIT 1) ORDER BY a reads as
  // SELECT a FROM t ORDER BY a LIMIT 1. Returns the message to report when a
  // clause cannot be attached - the statement then owns none of the clauses -
  // and nullptr when all of them are in place.
  const char* attachQueryClauses(const QueryBody& body, std::vector<WithDescription*>* with,
                                 std::vector<OrderDescription*>* order, LimitDescription* limit,
                                 std::vector<LockingClause*>* lockings) {
    SelectStatement* stmt = body.head;
    if (with && stmt->withDescriptions) return "The query expression already has a WITH clause.";
    if (lockings && stmt->lockings) return "The query expression already has a locking clause.";
    if (stmt->setOperations) {
      SetOperation* last = stmt->setOperations->back();
      if (order && last->resultOrder) return "The query expression already has an ORDER BY clause.";
      if (limit && last->resultLimit) return "The query expression already has a LIMIT clause.";
      if (order) last->resultOrder = order;
      if (limit) last->resultLimit = limit;
    } else {
      if (order && stmt->order) return "The query expression already has an ORDER BY clause.";
      if (limit && stmt->limit) {
        // A parenthesized query keeps the limit it has; otherwise the limit
        // comes from TOP. A parenthesized TOP may hold a placeholder, which is
        // also referenced from the parameter list the input rule walks;
        // deleting it here would leave that reference dangling. TOP with a
        // literal has no such reference, so "top 20 ... limit 10" keeps
        // working.
        if (body.parenthesized) return "The query expression already has a LIMIT clause.";
        if (stmt->limit->limit->type != kExprLiteralInt) return "TOP with an expression cannot be combined with LIMIT.";
        // OFFSET alone and LIMIT ALL give no row count, so the one of TOP stays.
        if (!limit->limit) {
          limit->limit = stmt->limit->limit;
          stmt->limit->limit = nullptr;
        }
        delete stmt->limit;
      }
      if (order) stmt->order = order;
      if (limit) stmt->limit = limit;
    }
    if (with) stmt->withDescriptions = with;
    if (lockings) stmt->lockings = lockings;
    return nullptr;
  }

  // Releases the clauses of a query expression its statement did not take.
  void deleteQueryClauses(std::vector<WithDescription*>* with, std::vector<OrderDescription*>* order,
                          LimitDescription* limit, std::vector<LockingClause*>* lockings) {
    if (with) {
      for (auto ptr : *with) delete ptr;
      delete with;
    }
    if (order) {
      for (auto ptr : *order) delete ptr;
      delete order;
    }
    delete limit;
    if (lockings) {
      for (auto ptr : *lockings) delete ptr;
      delete lockings;
    }
  }

  }  // namespace
  // clang-format off

#line 226 "bison_parser.cpp"

# ifndef YY_CAST
#  ifdef __cplusplus
#   define YY_CAST(Type, Val) static_cast<Type> (Val)
#   define YY_REINTERPRET_CAST(Type, Val) reinterpret_cast<Type> (Val)
#  else
#   define YY_CAST(Type, Val) ((Type) (Val))
#   define YY_REINTERPRET_CAST(Type, Val) ((Type) (Val))
#  endif
# endif
# ifndef YY_NULLPTR
#  if defined __cplusplus
#   if 201103L <= __cplusplus
#    define YY_NULLPTR nullptr
#   else
#    define YY_NULLPTR 0
#   endif
#  else
#   define YY_NULLPTR ((void*)0)
#  endif
# endif

#include "bison_parser.h"
/* Symbol kind.  */
enum yysymbol_kind_t
{
  YYSYMBOL_YYEMPTY = -2,
  YYSYMBOL_YYEOF = 0,                      /* "end of file"  */
  YYSYMBOL_YYerror = 1,                    /* error  */
  YYSYMBOL_YYUNDEF = 2,                    /* "invalid token"  */
  YYSYMBOL_IDENTIFIER = 3,                 /* IDENTIFIER  */
  YYSYMBOL_STRING = 4,                     /* STRING  */
  YYSYMBOL_FLOATVAL = 5,                   /* FLOATVAL  */
  YYSYMBOL_INTVAL = 6,                     /* INTVAL  */
  YYSYMBOL_DOLLAR_PARAM = 7,               /* DOLLAR_PARAM  */
  YYSYMBOL_NAMED_PARAM = 8,                /* NAMED_PARAM  */
  YYSYMBOL_DEALLOCATE = 9,                 /* DEALLOCATE  */
  YYSYMBOL_PARAMETERS = 10,                /* PARAMETERS  */
  YYSYMBOL_INTERSECT = 11,                 /* INTERSECT  */
  YYSYMBOL_TEMPORARY = 12,                 /* TEMPORARY  */
  YYSYMBOL_TIMESTAMP = 13,                 /* TIMESTAMP  */
  YYSYMBOL_DISTINCT = 14,                  /* DISTINCT  */
  YYSYMBOL_NVARCHAR = 15,                  /* NVARCHAR  */
  YYSYMBOL_RESTRICT = 16,                  /* RESTRICT  */
  YYSYMBOL_TRUNCATE = 17,                  /* TRUNCATE  */
  YYSYMBOL_ANALYZE = 18,                   /* ANALYZE  */
  YYSYMBOL_BETWEEN = 19,                   /* BETWEEN  */
  YYSYMBOL_CASCADE = 20,                   /* CASCADE  */
  YYSYMBOL_COLUMNS = 21,                   /* COLUMNS  */
  YYSYMBOL_CONTROL = 22,                   /* CONTROL  */
  YYSYMBOL_DEFAULT = 23,                   /* DEFAULT  */
  YYSYMBOL_EXECUTE = 24,                   /* EXECUTE  */
  YYSYMBOL_EXPLAIN = 25,                   /* EXPLAIN  */
  YYSYMBOL_ENCODING = 26,                  /* ENCODING  */
  YYSYMBOL_INTEGER = 27,                   /* INTEGER  */
  YYSYMBOL_NATURAL = 28,                   /* NATURAL  */
  YYSYMBOL_PREPARE = 29,                   /* PREPARE  */
  YYSYMBOL_SCHEMAS = 30,                   /* SCHEMAS  */
  YYSYMBOL_CHARACTER_VARYING = 31,         /* CHARACTER_VARYING  */
  YYSYMBOL_REAL = 32,                      /* REAL  */
  YYSYMBOL_DECIMAL = 33,                   /* DECIMAL  */
  YYSYMBOL_SMALLINT = 34,                  /* SMALLINT  */
  YYSYMBOL_BIGINT = 35,                    /* BIGINT  */
  YYSYMBOL_SPATIAL = 36,                   /* SPATIAL  */
  YYSYMBOL_VARCHAR = 37,                   /* VARCHAR  */
  YYSYMBOL_VIRTUAL = 38,                   /* VIRTUAL  */
  YYSYMBOL_DESCRIBE = 39,                  /* DESCRIBE  */
  YYSYMBOL_BEFORE = 40,                    /* BEFORE  */
  YYSYMBOL_COLUMN = 41,                    /* COLUMN  */
  YYSYMBOL_CREATE = 42,                    /* CREATE  */
  YYSYMBOL_DELETE = 43,                    /* DELETE  */
  YYSYMBOL_DIRECT = 44,                    /* DIRECT  */
  YYSYMBOL_DOUBLE = 45,                    /* DOUBLE  */
  YYSYMBOL_ESCAPE = 46,                    /* ESCAPE  */
  YYSYMBOL_EXCEPT = 47,                    /* EXCEPT  */
  YYSYMBOL_EXISTS = 48,                    /* EXISTS  */
  YYSYMBOL_EXTRACT = 49,                   /* EXTRACT  */
  YYSYMBOL_CAST = 50,                      /* CAST  */
  YYSYMBOL_FORMAT = 51,                    /* FORMAT  */
  YYSYMBOL_GLOBAL = 52,                    /* GLOBAL  */
  YYSYMBOL_HAVING = 53,                    /* HAVING  */
  YYSYMBOL_IMPORT = 54,                    /* IMPORT  */
  YYSYMBOL_INSERT = 55,                    /* INSERT  */
  YYSYMBOL_ISNULL = 56,                    /* ISNULL  */
  YYSYMBOL_OFFSET = 57,                    /* OFFSET  */
  YYSYMBOL_RENAME = 58,                    /* RENAME  */
  YYSYMBOL_SCHEMA = 59,                    /* SCHEMA  */
  YYSYMBOL_SELECT = 60,                    /* SELECT  */
  YYSYMBOL_SORTED = 61,                    /* SORTED  */
  YYSYMBOL_TABLES = 62,                    /* TABLES  */
  YYSYMBOL_UNLOAD = 63,                    /* UNLOAD  */
  YYSYMBOL_UPDATE = 64,                    /* UPDATE  */
  YYSYMBOL_VALUES = 65,                    /* VALUES  */
  YYSYMBOL_AFTER = 66,                     /* AFTER  */
  YYSYMBOL_ALTER = 67,                     /* ALTER  */
  YYSYMBOL_CROSS = 68,                     /* CROSS  */
  YYSYMBOL_DELTA = 69,                     /* DELTA  */
  YYSYMBOL_FLOAT = 70,                     /* FLOAT  */
  YYSYMBOL_GROUP = 71,                     /* GROUP  */
  YYSYMBOL_INDEX = 72,                     /* INDEX  */
  YYSYMBOL_INNER = 73,                     /* INNER  */
  YYSYMBOL_LIMIT = 74,                     /* LIMIT  */
  YYSYMBOL_LOCAL = 75,                     /* LOCAL  */
  YYSYMBOL_MERGE = 76,                     /* MERGE  */
  YYSYMBOL_MINUS = 77,                     /* MINUS  */
  YYSYMBOL_ORDER = 78,                     /* ORDER  */
  YYSYMBOL_OVER = 79,                      /* OVER  */
  YYSYMBOL_OUTER = 80,                     /* OUTER  */
  YYSYMBOL_RIGHT = 81,                     /* RIGHT  */
  YYSYMBOL_TABLE = 82,                     /* TABLE  */
  YYSYMBOL_UNION = 83,                     /* UNION  */
  YYSYMBOL_USING = 84,                     /* USING  */
  YYSYMBOL_WHERE = 85,                     /* WHERE  */
  YYSYMBOL_CALL = 86,                      /* CALL  */
  YYSYMBOL_CASE = 87,                      /* CASE  */
  YYSYMBOL_CHAR = 88,                      /* CHAR  */
  YYSYMBOL_COPY = 89,                      /* COPY  */
  YYSYMBOL_DATE = 90,                      /* DATE  */
  YYSYMBOL_DATETIME = 91,                  /* DATETIME  */
  YYSYMBOL_DESC = 92,                      /* DESC  */
  YYSYMBOL_DROP = 93,                      /* DROP  */
  YYSYMBOL_ELSE = 94,                      /* ELSE  */
  YYSYMBOL_FILE = 95,                      /* FILE  */
  YYSYMBOL_FROM = 96,                      /* FROM  */
  YYSYMBOL_FULL = 97,                      /* FULL  */
  YYSYMBOL_HASH = 98,                      /* HASH  */
  YYSYMBOL_HINT = 99,                      /* HINT  */
  YYSYMBOL_INTO = 100,                     /* INTO  */
  YYSYMBOL_JOIN = 101,                     /* JOIN  */
  YYSYMBOL_LEFT = 102,                     /* LEFT  */
  YYSYMBOL_LIKE = 103,                     /* LIKE  */
  YYSYMBOL_LOAD = 104,                     /* LOAD  */
  YYSYMBOL_LONG = 105,                     /* LONG  */
  YYSYMBOL_NULL = 106,                     /* NULL  */
  YYSYMBOL_PARTITION = 107,                /* PARTITION  */
  YYSYMBOL_PLAN = 108,                     /* PLAN  */
  YYSYMBOL_SHOW = 109,                     /* SHOW  */
  YYSYMBOL_TEXT = 110,                     /* TEXT  */
  YYSYMBOL_THEN = 111,                     /* THEN  */
  YYSYMBOL_TIME = 112,                     /* TIME  */
  YYSYMBOL_VIEW = 113,                     /* VIEW  */
  YYSYMBOL_WHEN = 114,                     /* WHEN  */
  YYSYMBOL_WITH = 115,                     /* WITH  */
  YYSYMBOL_ADD = 116,                      /* ADD  */
  YYSYMBOL_ALL = 117,                      /* ALL  */
  YYSYMBOL_AND = 118,                      /* AND  */
  YYSYMBOL_ASC = 119,                      /* ASC  */
  YYSYMBOL_END = 120,                      /* END  */
  YYSYMBOL_FOR = 121,                      /* FOR  */
  YYSYMBOL_INT = 122,                      /* INT  */
  YYSYMBOL_NOT = 123,                      /* NOT  */
  YYSYMBOL_OFF = 124,                      /* OFF  */
  YYSYMBOL_SET = 125,                      /* SET  */
  YYSYMBOL_TOP = 126,                      /* TOP  */
  YYSYMBOL_AS = 127,                       /* AS  */
  YYSYMBOL_BY = 128,                       /* BY  */
  YYSYMBOL_IF = 129,                       /* IF  */
  YYSYMBOL_IN = 130,                       /* IN  */
  YYSYMBOL_IS = 131,                       /* IS  */
  YYSYMBOL_OF = 132,                       /* OF  */
  YYSYMBOL_ON = 133,                       /* ON  */
  YYSYMBOL_OR = 134,                       /* OR  */
  YYSYMBOL_TO = 135,                       /* TO  */
  YYSYMBOL_NO = 136,                       /* NO  */
  YYSYMBOL_ARRAY = 137,                    /* ARRAY  */
  YYSYMBOL_CONCAT = 138,                   /* CONCAT  */
  YYSYMBOL_ILIKE = 139,                    /* ILIKE  */
  YYSYMBOL_SECOND = 140,                   /* SECOND  */
  YYSYMBOL_MINUTE = 141,                   /* MINUTE  */
  YYSYMBOL_HOUR = 142,                     /* HOUR  */
  YYSYMBOL_DAY = 143,                      /* DAY  */
  YYSYMBOL_MONTH = 144,                    /* MONTH  */
  YYSYMBOL_YEAR = 145,                     /* YEAR  */
  YYSYMBOL_SECONDS = 146,                  /* SECONDS  */
  YYSYMBOL_MINUTES = 147,                  /* MINUTES  */
  YYSYMBOL_HOURS = 148,                    /* HOURS  */
  YYSYMBOL_DAYS = 149,                     /* DAYS  */
  YYSYMBOL_MONTHS = 150,                   /* MONTHS  */
  YYSYMBOL_YEARS = 151,                    /* YEARS  */
  YYSYMBOL_INTERVAL = 152,                 /* INTERVAL  */
  YYSYMBOL_TRUE = 153,                     /* TRUE  */
  YYSYMBOL_FALSE = 154,                    /* FALSE  */
  YYSYMBOL_BOOLEAN = 155,                  /* BOOLEAN  */
  YYSYMBOL_TRANSACTION = 156,              /* TRANSACTION  */
  YYSYMBOL_BEGIN = 157,                    /* BEGIN  */
  YYSYMBOL_COMMIT = 158,                   /* COMMIT  */
  YYSYMBOL_ROLLBACK = 159,                 /* ROLLBACK  */
  YYSYMBOL_NOWAIT = 160,                   /* NOWAIT  */
  YYSYMBOL_SKIP = 161,                     /* SKIP  */
  YYSYMBOL_LOCKED = 162,                   /* LOCKED  */
  YYSYMBOL_SHARE = 163,                    /* SHARE  */
  YYSYMBOL_RANGE = 164,                    /* RANGE  */
  YYSYMBOL_ROWS = 165,                     /* ROWS  */
  YYSYMBOL_GROUPS = 166,                   /* GROUPS  */
  YYSYMBOL_UNBOUNDED = 167,                /* UNBOUNDED  */
  YYSYMBOL_FOLLOWING = 168,                /* FOLLOWING  */
  YYSYMBOL_PRECEDING = 169,                /* PRECEDING  */
  YYSYMBOL_CURRENT_ROW = 170,              /* CURRENT_ROW  */
  YYSYMBOL_CURRENT_DATE = 171,             /* CURRENT_DATE  */
  YYSYMBOL_CURRENT_TIME = 172,             /* CURRENT_TIME  */
  YYSYMBOL_CURRENT_TIMESTAMP = 173,        /* CURRENT_TIMESTAMP  */
  YYSYMBOL_FETCH = 174,                    /* FETCH  */
  YYSYMBOL_NEXT = 175,                     /* NEXT  */
  YYSYMBOL_ONLY = 176,                     /* ONLY  */
  YYSYMBOL_UNIQUE = 177,                   /* UNIQUE  */
  YYSYMBOL_PRIMARY = 178,                  /* PRIMARY  */
  YYSYMBOL_FOREIGN = 179,                  /* FOREIGN  */
  YYSYMBOL_KEY = 180,                      /* KEY  */
  YYSYMBOL_REFERENCES = 181,               /* REFERENCES  */
  YYSYMBOL_OUTERJOIN = 182,                /* OUTERJOIN  */
  YYSYMBOL_PRIOR = 183,                    /* PRIOR  */
  YYSYMBOL_ODBC_OJ = 184,                  /* ODBC_OJ  */
  YYSYMBOL_NEXT_VALUE_FOR = 185,           /* NEXT_VALUE_FOR  */
  YYSYMBOL_START_WITH = 186,               /* START_WITH  */
  YYSYMBOL_CONNECT_BY = 187,               /* CONNECT_BY  */
  YYSYMBOL_CONNECT_BY_NOCYCLE = 188,       /* CONNECT_BY_NOCYCLE  */
  YYSYMBOL_WITHIN_GROUP = 189,             /* WITHIN_GROUP  */
  YYSYMBOL_190_ = 190,                     /* '='  */
  YYSYMBOL_EQUALS = 191,                   /* EQUALS  */
  YYSYMBOL_NOTEQUALS = 192,                /* NOTEQUALS  */
  YYSYMBOL_193_ = 193,                     /* '<'  */
  YYSYMBOL_194_ = 194,                     /* '>'  */
  YYSYMBOL_LESS = 195,                     /* LESS  */
  YYSYMBOL_GREATER = 196,                  /* GREATER  */
  YYSYMBOL_LESSEQ = 197,                   /* LESSEQ  */
  YYSYMBOL_GREATEREQ = 198,                /* GREATEREQ  */
  YYSYMBOL_NOTNULL = 199,                  /* NOTNULL  */
  YYSYMBOL_200_ = 200,                     /* '+'  */
  YYSYMBOL_201_ = 201,                     /* '-'  */
  YYSYMBOL_202_ = 202,                     /* '*'  */
  YYSYMBOL_203_ = 203,                     /* '/'  */
  YYSYMBOL_204_ = 204,                     /* '%'  */
  YYSYMBOL_205_ = 205,                     /* '^'  */
  YYSYMBOL_UMINUS = 206,                   /* UMINUS  */
  YYSYMBOL_207_ = 207,                     /* '['  */
  YYSYMBOL_208_ = 208,                     /* ']'  */
  YYSYMBOL_SUBQUERY_AS_EXPR = 209,         /* SUBQUERY_AS_EXPR  */
  YYSYMBOL_210_ = 210,                     /* '('  */
  YYSYMBOL_211_ = 211,                     /* ')'  */
  YYSYMBOL_212_ = 212,                     /* '.'  */
  YYSYMBOL_213_ = 213,                     /* ';'  */
  YYSYMBOL_214_ = 214,                     /* ','  */
  YYSYMBOL_215_ = 215,                     /* '{'  */
  YYSYMBOL_216_ = 216,                     /* '}'  */
  YYSYMBOL_217_ = 217,                     /* '?'  */
  YYSYMBOL_YYACCEPT = 218,                 /* $accept  */
  YYSYMBOL_input = 219,                    /* input  */
  YYSYMBOL_statement_list = 220,           /* statement_list  */
  YYSYMBOL_statement = 221,                /* statement  */
  YYSYMBOL_preparable_statement = 222,     /* preparable_statement  */
  YYSYMBOL_opt_hints = 223,                /* opt_hints  */
  YYSYMBOL_hint_list = 224,                /* hint_list  */
  YYSYMBOL_hint = 225,                     /* hint  */
  YYSYMBOL_transaction_statement = 226,    /* transaction_statement  */
  YYSYMBOL_opt_transaction_keyword = 227,  /* opt_transaction_keyword  */
  YYSYMBOL_prepare_statement = 228,        /* prepare_statement  */
  YYSYMBOL_prepare_target_query = 229,     /* prepare_target_query  */
  YYSYMBOL_odbc_call_statement = 230,      /* odbc_call_statement  */
  YYSYMBOL_opt_odbc_return = 231,          /* opt_odbc_return  */
  YYSYMBOL_opt_call_args = 232,            /* opt_call_args  */
  YYSYMBOL_execute_statement = 233,        /* execute_statement  */
  YYSYMBOL_import_statement = 234,         /* import_statement  */
  YYSYMBOL_file_type = 235,                /* file_type  */
  YYSYMBOL_file_path = 236,                /* file_path  */
  YYSYMBOL_opt_import_export_options = 237, /* opt_import_export_options  */
  YYSYMBOL_import_export_options = 238,    /* import_export_options  */
  YYSYMBOL_csv_option = 239,               /* csv_option  */
  YYSYMBOL_export_statement = 240,         /* export_statement  */
  YYSYMBOL_show_statement = 241,           /* show_statement  */
  YYSYMBOL_create_statement = 242,         /* create_statement  */
  YYSYMBOL_opt_not_exists = 243,           /* opt_not_exists  */
  YYSYMBOL_table_elem_commalist = 244,     /* table_elem_commalist  */
  YYSYMBOL_table_elem = 245,               /* table_elem  */
  YYSYMBOL_column_def = 246,               /* column_def  */
  YYSYMBOL_column_type = 247,              /* column_type  */
  YYSYMBOL_opt_time_precision = 248,       /* opt_time_precision  */
  YYSYMBOL_opt_decimal_specification = 249, /* opt_decimal_specification  */
  YYSYMBOL_opt_column_constraints = 250,   /* opt_column_constraints  */
  YYSYMBOL_column_constraints = 251,       /* column_constraints  */
  YYSYMBOL_column_constraint = 252,        /* column_constraint  */
  YYSYMBOL_table_constraint = 253,         /* table_constraint  */
  YYSYMBOL_references_spec = 254,          /* references_spec  */
  YYSYMBOL_drop_statement = 255,           /* drop_statement  */
  YYSYMBOL_opt_exists = 256,               /* opt_exists  */
  YYSYMBOL_alter_statement = 257,          /* alter_statement  */
  YYSYMBOL_alter_action = 258,             /* alter_action  */
  YYSYMBOL_drop_action = 259,              /* drop_action  */
  YYSYMBOL_delete_statement = 260,         /* delete_statement  */
  YYSYMBOL_truncate_statement = 261,       /* truncate_statement  */
  YYSYMBOL_insert_statement = 262,         /* insert_statement  */
  YYSYMBOL_opt_column_list = 263,          /* opt_column_list  */
  YYSYMBOL_update_statement = 264,         /* update_statement  */
  YYSYMBOL_update_clause_commalist = 265,  /* update_clause_commalist  */
  YYSYMBOL_update_clause = 266,            /* update_clause  */
  YYSYMBOL_query_expression = 267,         /* query_expression  */
  YYSYMBOL_query_expression_body = 268,    /* query_expression_body  */
  YYSYMBOL_query_term = 269,               /* query_term  */
  YYSYMBOL_query_member = 270,             /* query_member  */
  YYSYMBOL_query_expression_parens = 271,  /* query_expression_parens  */
  YYSYMBOL_subquery = 272,                 /* subquery  */
  YYSYMBOL_union_operator = 273,           /* union_operator  */
  YYSYMBOL_intersect_operator = 274,       /* intersect_operator  */
  YYSYMBOL_opt_all = 275,                  /* opt_all  */
  YYSYMBOL_opt_hierarchical_clause = 276,  /* opt_hierarchical_clause  */
  YYSYMBOL_connect_by = 277,               /* connect_by  */
  YYSYMBOL_query_primary = 278,            /* query_primary  */
  YYSYMBOL_opt_distinct = 279,             /* opt_distinct  */
  YYSYMBOL_select_list = 280,              /* select_list  */
  YYSYMBOL_opt_from_clause = 281,          /* opt_from_clause  */
  YYSYMBOL_from_clause = 282,              /* from_clause  */
  YYSYMBOL_opt_where = 283,                /* opt_where  */
  YYSYMBOL_opt_group = 284,                /* opt_group  */
  YYSYMBOL_opt_having = 285,               /* opt_having  */
  YYSYMBOL_opt_within_group = 286,         /* opt_within_group  */
  YYSYMBOL_opt_order = 287,                /* opt_order  */
  YYSYMBOL_order_list = 288,               /* order_list  */
  YYSYMBOL_order_desc = 289,               /* order_desc  */
  YYSYMBOL_opt_order_type = 290,           /* opt_order_type  */
  YYSYMBOL_opt_null_ordering = 291,        /* opt_null_ordering  */
  YYSYMBOL_opt_top = 292,                  /* opt_top  */
  YYSYMBOL_opt_limit = 293,                /* opt_limit  */
  YYSYMBOL_expr_list = 294,                /* expr_list  */
  YYSYMBOL_opt_extended_literal_list = 295, /* opt_extended_literal_list  */
  YYSYMBOL_extended_literal_list = 296,    /* extended_literal_list  */
  YYSYMBOL_casted_extended_literal = 297,  /* casted_extended_literal  */
  YYSYMBOL_extended_literal = 298,         /* extended_literal  */
  YYSYMBOL_expr_alias = 299,               /* expr_alias  */
  YYSYMBOL_expr = 300,                     /* expr  */
  YYSYMBOL_operand = 301,                  /* operand  */
  YYSYMBOL_scalar_expr = 302,              /* scalar_expr  */
  YYSYMBOL_unary_expr = 303,               /* unary_expr  */
  YYSYMBOL_binary_expr = 304,              /* binary_expr  */
  YYSYMBOL_logic_expr = 305,               /* logic_expr  */
  YYSYMBOL_in_expr = 306,                  /* in_expr  */
  YYSYMBOL_in_row_list = 307,              /* in_row_list  */
  YYSYMBOL_row_expr_list = 308,            /* row_expr_list  */
  YYSYMBOL_case_expr = 309,                /* case_expr  */
  YYSYMBOL_case_list = 310,                /* case_list  */
  YYSYMBOL_exists_expr = 311,              /* exists_expr  */
  YYSYMBOL_comp_expr = 312,                /* comp_expr  */
  YYSYMBOL_table_function_expr = 313,      /* table_function_expr  */
  YYSYMBOL_function_expr = 314,            /* function_expr  */
  YYSYMBOL_opt_window = 315,               /* opt_window  */
  YYSYMBOL_opt_partition = 316,            /* opt_partition  */
  YYSYMBOL_opt_frame_clause = 317,         /* opt_frame_clause  */
  YYSYMBOL_frame_type = 318,               /* frame_type  */
  YYSYMBOL_frame_bound = 319,              /* frame_bound  */
  YYSYMBOL_extract_expr = 320,             /* extract_expr  */
  YYSYMBOL_next_value_expr = 321,          /* next_value_expr  */
  YYSYMBOL_cast_expr = 322,                /* cast_expr  */
  YYSYMBOL_datetime_field = 323,           /* datetime_field  */
  YYSYMBOL_datetime_field_plural = 324,    /* datetime_field_plural  */
  YYSYMBOL_duration_field = 325,           /* duration_field  */
  YYSYMBOL_interval_range = 326,           /* interval_range  */
  YYSYMBOL_array_expr = 327,               /* array_expr  */
  YYSYMBOL_array_index = 328,              /* array_index  */
  YYSYMBOL_between_expr = 329,             /* between_expr  */
  YYSYMBOL_column_name = 330,              /* column_name  */
  YYSYMBOL_nonreserved_keyword = 331,      /* nonreserved_keyword  */
  YYSYMBOL_datetime_keyword = 332,         /* datetime_keyword  */
  YYSYMBOL_name_after_qualifier = 333,     /* name_after_qualifier  */
  YYSYMBOL_qualified_name_or_keyword = 334, /* qualified_name_or_keyword  */
  YYSYMBOL_name_or_keyword = 335,          /* name_or_keyword  */
  YYSYMBOL_literal = 336,                  /* literal  */
  YYSYMBOL_string_literal = 337,           /* string_literal  */
  YYSYMBOL_bool_literal = 338,             /* bool_literal  */
  YYSYMBOL_num_literal = 339,              /* num_literal  */
  YYSYMBOL_int_literal = 340,              /* int_literal  */
  YYSYMBOL_null_literal = 341,             /* null_literal  */
  YYSYMBOL_date_literal = 342,             /* date_literal  */
  YYSYMBOL_time_literal = 343,             /* time_literal  */
  YYSYMBOL_timestamp_literal = 344,        /* timestamp_literal  */
  YYSYMBOL_interval_literal = 345,         /* interval_literal  */
  YYSYMBOL_param_expr = 346,               /* param_expr  */
  YYSYMBOL_table_ref = 347,                /* table_ref  */
  YYSYMBOL_table_ref_atomic = 348,         /* table_ref_atomic  */
  YYSYMBOL_nonjoin_table_ref_atomic = 349, /* nonjoin_table_ref_atomic  */
  YYSYMBOL_table_value_row_list = 350,     /* table_value_row_list  */
  YYSYMBOL_table_ref_commalist = 351,      /* table_ref_commalist  */
  YYSYMBOL_table_ref_name = 352,           /* table_ref_name  */
  YYSYMBOL_table_ref_name_no_alias = 353,  /* table_ref_name_no_alias  */
  YYSYMBOL_table_name = 354,               /* table_name  */
  YYSYMBOL_opt_index_name = 355,           /* opt_index_name  */
  YYSYMBOL_table_alias = 356,              /* table_alias  */
  YYSYMBOL_opt_table_alias = 357,          /* opt_table_alias  */
  YYSYMBOL_alias = 358,                    /* alias  */
  YYSYMBOL_opt_alias = 359,                /* opt_alias  */
  YYSYMBOL_opt_locking_clause = 360,       /* opt_locking_clause  */
  YYSYMBOL_opt_locking_clause_list = 361,  /* opt_locking_clause_list  */
  YYSYMBOL_locking_clause = 362,           /* locking_clause  */
  YYSYMBOL_row_lock_mode = 363,            /* row_lock_mode  */
  YYSYMBOL_opt_row_lock_policy = 364,      /* opt_row_lock_policy  */
  YYSYMBOL_with_clause = 365,              /* with_clause  */
  YYSYMBOL_with_description_list = 366,    /* with_description_list  */
  YYSYMBOL_with_description = 367,         /* with_description  */
  YYSYMBOL_join_clause = 368,              /* join_clause  */
  YYSYMBOL_opt_join_type = 369,            /* opt_join_type  */
  YYSYMBOL_join_condition = 370,           /* join_condition  */
  YYSYMBOL_opt_semicolon = 371,            /* opt_semicolon  */
  YYSYMBOL_ident_commalist = 372           /* ident_commalist  */
};
typedef enum yysymbol_kind_t yysymbol_kind_t;




#ifdef short
# undef short
#endif

/* On compilers that do not define __PTRDIFF_MAX__ etc., make sure
   <limits.h> and (if available) <stdint.h> are included
   so that the code can choose integer types of a good width.  */

#ifndef __PTRDIFF_MAX__
# include <limits.h> /* INFRINGES ON USER NAME SPACE */
# if defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stdint.h> /* INFRINGES ON USER NAME SPACE */
#  define YY_STDINT_H
# endif
#endif

/* Narrow types that promote to a signed type and that can represent a
   signed or unsigned integer of at least N bits.  In tables they can
   save space and decrease cache pressure.  Promoting to a signed type
   helps avoid bugs in integer arithmetic.  */

#ifdef __INT_LEAST8_MAX__
typedef __INT_LEAST8_TYPE__ yytype_int8;
#elif defined YY_STDINT_H
typedef int_least8_t yytype_int8;
#else
typedef signed char yytype_int8;
#endif

#ifdef __INT_LEAST16_MAX__
typedef __INT_LEAST16_TYPE__ yytype_int16;
#elif defined YY_STDINT_H
typedef int_least16_t yytype_int16;
#else
typedef short yytype_int16;
#endif

/* Work around bug in HP-UX 11.23, which defines these macros
   incorrectly for preprocessor constants.  This workaround can likely
   be removed in 2023, as HPE has promised support for HP-UX 11.23
   (aka HP-UX 11i v2) only through the end of 2022; see Table 2 of
   <https://h20195.www2.hpe.com/V2/getpdf.aspx/4AA4-7673ENW.pdf>.  */
#ifdef __hpux
# undef UINT_LEAST8_MAX
# undef UINT_LEAST16_MAX
# define UINT_LEAST8_MAX 255
# define UINT_LEAST16_MAX 65535
#endif

#if defined __UINT_LEAST8_MAX__ && __UINT_LEAST8_MAX__ <= __INT_MAX__
typedef __UINT_LEAST8_TYPE__ yytype_uint8;
#elif (!defined __UINT_LEAST8_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST8_MAX <= INT_MAX)
typedef uint_least8_t yytype_uint8;
#elif !defined __UINT_LEAST8_MAX__ && UCHAR_MAX <= INT_MAX
typedef unsigned char yytype_uint8;
#else
typedef short yytype_uint8;
#endif

#if defined __UINT_LEAST16_MAX__ && __UINT_LEAST16_MAX__ <= __INT_MAX__
typedef __UINT_LEAST16_TYPE__ yytype_uint16;
#elif (!defined __UINT_LEAST16_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST16_MAX <= INT_MAX)
typedef uint_least16_t yytype_uint16;
#elif !defined __UINT_LEAST16_MAX__ && USHRT_MAX <= INT_MAX
typedef unsigned short yytype_uint16;
#else
typedef int yytype_uint16;
#endif

#ifndef YYPTRDIFF_T
# if defined __PTRDIFF_TYPE__ && defined __PTRDIFF_MAX__
#  define YYPTRDIFF_T __PTRDIFF_TYPE__
#  define YYPTRDIFF_MAXIMUM __PTRDIFF_MAX__
# elif defined PTRDIFF_MAX
#  ifndef ptrdiff_t
#   include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  endif
#  define YYPTRDIFF_T ptrdiff_t
#  define YYPTRDIFF_MAXIMUM PTRDIFF_MAX
# else
#  define YYPTRDIFF_T long
#  define YYPTRDIFF_MAXIMUM LONG_MAX
# endif
#endif

#ifndef YYSIZE_T
# ifdef __SIZE_TYPE__
#  define YYSIZE_T __SIZE_TYPE__
# elif defined size_t
#  define YYSIZE_T size_t
# elif defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# else
#  define YYSIZE_T unsigned
# endif
#endif

#define YYSIZE_MAXIMUM                                  \
  YY_CAST (YYPTRDIFF_T,                                 \
           (YYPTRDIFF_MAXIMUM < YY_CAST (YYSIZE_T, -1)  \
            ? YYPTRDIFF_MAXIMUM                         \
            : YY_CAST (YYSIZE_T, -1)))

#define YYSIZEOF(X) YY_CAST (YYPTRDIFF_T, sizeof (X))


/* Stored state numbers (used for stacks). */
typedef yytype_int16 yy_state_t;

/* State numbers in computations.  */
typedef int yy_state_fast_t;

#ifndef YY_
# if defined YYENABLE_NLS && YYENABLE_NLS
#  if ENABLE_NLS
#   include <libintl.h> /* INFRINGES ON USER NAME SPACE */
#   define YY_(Msgid) dgettext ("bison-runtime", Msgid)
#  endif
# endif
# ifndef YY_
#  define YY_(Msgid) Msgid
# endif
#endif


#ifndef YY_ATTRIBUTE_PURE
# if defined __GNUC__ && 2 < __GNUC__ + (96 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_PURE __attribute__ ((__pure__))
# else
#  define YY_ATTRIBUTE_PURE
# endif
#endif

#ifndef YY_ATTRIBUTE_UNUSED
# if defined __GNUC__ && 2 < __GNUC__ + (7 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_UNUSED __attribute__ ((__unused__))
# else
#  define YY_ATTRIBUTE_UNUSED
# endif
#endif

/* Suppress unused-variable warnings by "using" E.  */
#if ! defined lint || defined __GNUC__
# define YY_USE(E) ((void) (E))
#else
# define YY_USE(E) /* empty */
#endif

/* Suppress an incorrect diagnostic about yylval being uninitialized.  */
#if defined __GNUC__ && ! defined __ICC && 406 <= __GNUC__ * 100 + __GNUC_MINOR__
# if __GNUC__ * 100 + __GNUC_MINOR__ < 407
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")
# else
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")              \
    _Pragma ("GCC diagnostic ignored \"-Wmaybe-uninitialized\"")
# endif
# define YY_IGNORE_MAYBE_UNINITIALIZED_END      \
    _Pragma ("GCC diagnostic pop")
#else
# define YY_INITIAL_VALUE(Value) Value
#endif
#ifndef YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_END
#endif
#ifndef YY_INITIAL_VALUE
# define YY_INITIAL_VALUE(Value) /* Nothing. */
#endif

#if defined __cplusplus && defined __GNUC__ && ! defined __ICC && 6 <= __GNUC__
# define YY_IGNORE_USELESS_CAST_BEGIN                          \
    _Pragma ("GCC diagnostic push")                            \
    _Pragma ("GCC diagnostic ignored \"-Wuseless-cast\"")
# define YY_IGNORE_USELESS_CAST_END            \
    _Pragma ("GCC diagnostic pop")
#endif
#ifndef YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_END
#endif


#define YY_ASSERT(E) ((void) (0 && (E)))

#if 1

/* The parser invokes alloca or malloc; define the necessary symbols.  */

# ifdef YYSTACK_USE_ALLOCA
#  if YYSTACK_USE_ALLOCA
#   ifdef __GNUC__
#    define YYSTACK_ALLOC __builtin_alloca
#   elif defined __BUILTIN_VA_ARG_INCR
#    include <alloca.h> /* INFRINGES ON USER NAME SPACE */
#   elif defined _AIX
#    define YYSTACK_ALLOC __alloca
#   elif defined _MSC_VER
#    include <malloc.h> /* INFRINGES ON USER NAME SPACE */
#    define alloca _alloca
#   else
#    define YYSTACK_ALLOC alloca
#    if ! defined _ALLOCA_H && ! defined EXIT_SUCCESS
#     include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
      /* Use EXIT_SUCCESS as a witness for stdlib.h.  */
#     ifndef EXIT_SUCCESS
#      define EXIT_SUCCESS 0
#     endif
#    endif
#   endif
#  endif
# endif

# ifdef YYSTACK_ALLOC
   /* Pacify GCC's 'empty if-body' warning.  */
#  define YYSTACK_FREE(Ptr) do { /* empty */; } while (0)
#  ifndef YYSTACK_ALLOC_MAXIMUM
    /* The OS might guarantee only one guard page at the bottom of the stack,
       and a page size can be as small as 4096 bytes.  So we cannot safely
       invoke alloca (N) if N exceeds 4096.  Use a slightly smaller number
       to allow for a few compiler-allocated temporary stack slots.  */
#   define YYSTACK_ALLOC_MAXIMUM 4032 /* reasonable circa 2006 */
#  endif
# else
#  define YYSTACK_ALLOC YYMALLOC
#  define YYSTACK_FREE YYFREE
#  ifndef YYSTACK_ALLOC_MAXIMUM
#   define YYSTACK_ALLOC_MAXIMUM YYSIZE_MAXIMUM
#  endif
#  if (defined __cplusplus && ! defined EXIT_SUCCESS \
       && ! ((defined YYMALLOC || defined malloc) \
             && (defined YYFREE || defined free)))
#   include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
#   ifndef EXIT_SUCCESS
#    define EXIT_SUCCESS 0
#   endif
#  endif
#  ifndef YYMALLOC
#   define YYMALLOC malloc
#   if ! defined malloc && ! defined EXIT_SUCCESS
void *malloc (YYSIZE_T); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
#  ifndef YYFREE
#   define YYFREE free
#   if ! defined free && ! defined EXIT_SUCCESS
void free (void *); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
# endif
#endif /* 1 */

#if (! defined yyoverflow \
     && (! defined __cplusplus \
         || (defined HSQL_LTYPE_IS_TRIVIAL && HSQL_LTYPE_IS_TRIVIAL \
             && defined HSQL_STYPE_IS_TRIVIAL && HSQL_STYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  yy_state_t yyss_alloc;
  YYSTYPE yyvs_alloc;
  YYLTYPE yyls_alloc;
};

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (YYSIZEOF (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (YYSIZEOF (yy_state_t) + YYSIZEOF (YYSTYPE) \
             + YYSIZEOF (YYLTYPE)) \
      + 2 * YYSTACK_GAP_MAXIMUM)

# define YYCOPY_NEEDED 1

/* Relocate STACK from its old location to the new one.  The
   local variables YYSIZE and YYSTACKSIZE give the old and new number of
   elements in the stack, and YYPTR gives the new location of the
   stack.  Advance YYPTR to a properly aligned location for the next
   stack.  */
# define YYSTACK_RELOCATE(Stack_alloc, Stack)                           \
    do                                                                  \
      {                                                                 \
        YYPTRDIFF_T yynewbytes;                                         \
        YYCOPY (&yyptr->Stack_alloc, Stack, yysize);                    \
        Stack = &yyptr->Stack_alloc;                                    \
        yynewbytes = yystacksize * YYSIZEOF (*Stack) + YYSTACK_GAP_MAXIMUM; \
        yyptr += yynewbytes / YYSIZEOF (*yyptr);                        \
      }                                                                 \
    while (0)

#endif

#if defined YYCOPY_NEEDED && YYCOPY_NEEDED
/* Copy COUNT objects from SRC to DST.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined __GNUC__ && 1 < __GNUC__
#   define YYCOPY(Dst, Src, Count) \
      __builtin_memcpy (Dst, Src, YY_CAST (YYSIZE_T, (Count)) * sizeof (*(Src)))
#  else
#   define YYCOPY(Dst, Src, Count)              \
      do                                        \
        {                                       \
          YYPTRDIFF_T yyi;                      \
          for (yyi = 0; yyi < (Count); yyi++)   \
            (Dst)[yyi] = (Src)[yyi];            \
        }                                       \
      while (0)
#  endif
# endif
#endif /* !YYCOPY_NEEDED */

/* YYFINAL -- State number of the termination state.  */
#define YYFINAL  115
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   2735

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  218
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  155
/* YYNRULES -- Number of rules.  */
#define YYNRULES  454
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  823

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   453


/* YYTRANSLATE(TOKEN-NUM) -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex, with out-of-bounds checking.  */
#define YYTRANSLATE(YYX)                                \
  (0 <= (YYX) && (YYX) <= YYMAXUTOK                     \
   ? YY_CAST (yysymbol_kind_t, yytranslate[YYX])        \
   : YYSYMBOL_YYUNDEF)

/* YYTRANSLATE[TOKEN-NUM] -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex.  */
static const yytype_uint8 yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,   204,     2,     2,
     210,   211,   202,   200,   214,   201,   212,   203,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,   213,
     193,   190,   194,   217,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,   207,     2,   208,   205,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,   215,     2,   216,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     1,     2,     3,     4,
       5,     6,     7,     8,     9,    10,    11,    12,    13,    14,
      15,    16,    17,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    61,    62,    63,    64,
      65,    66,    67,    68,    69,    70,    71,    72,    73,    74,
      75,    76,    77,    78,    79,    80,    81,    82,    83,    84,
      85,    86,    87,    88,    89,    90,    91,    92,    93,    94,
      95,    96,    97,    98,    99,   100,   101,   102,   103,   104,
     105,   106,   107,   108,   109,   110,   111,   112,   113,   114,
     115,   116,   117,   118,   119,   120,   121,   122,   123,   124,
     125,   126,   127,   128,   129,   130,   131,   132,   133,   134,
     135,   136,   137,   138,   139,   140,   141,   142,   143,   144,
     145,   146,   147,   148,   149,   150,   151,   152,   153,   154,
     155,   156,   157,   158,   159,   160,   161,   162,   163,   164,
     165,   166,   167,   168,   169,   170,   171,   172,   173,   174,
     175,   176,   177,   178,   179,   180,   181,   182,   183,   184,
     185,   186,   187,   188,   189,   191,   192,   195,   196,   197,
     198,   199,   206,   209
};

#if HSQL_DEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,   523,   523,   543,   549,   556,   560,   564,   565,   566,
     568,   569,   570,   571,   572,   573,   574,   575,   576,   577,
     578,   584,   585,   587,   591,   596,   600,   610,   611,   612,
     614,   614,   620,   626,   632,   641,   642,   644,   645,   647,
     659,   665,   682,   697,   699,   700,   701,   703,   717,   721,
     731,   735,   759,   767,   780,   787,   802,   822,   823,   828,
     839,   854,   866,   873,   881,   890,   891,   893,   897,   902,
     903,   905,   913,   914,   915,   916,   917,   918,   919,   923,
     924,   925,   926,   927,   928,   929,   930,   931,   932,   933,
     934,   935,   936,   938,   939,   941,   942,   943,   945,   946,
     948,   952,   956,   961,   969,   970,   971,   972,   974,   975,
     976,   978,   986,   992,   998,  1004,  1010,  1011,  1018,  1024,
    1026,  1036,  1043,  1054,  1064,  1070,  1078,  1079,  1086,  1093,
    1097,  1102,  1117,  1126,  1145,  1146,  1159,  1160,  1173,  1177,
    1179,  1180,  1186,  1188,  1193,  1199,  1205,  1206,  1210,  1211,
    1212,  1213,  1214,  1218,  1218,  1220,  1232,  1233,  1235,  1237,
    1238,  1240,  1242,  1243,  1245,  1250,  1252,  1253,  1258,  1259,
    1261,  1262,  1264,  1268,  1273,  1275,  1276,  1277,  1279,  1280,
    1304,  1305,  1306,  1308,  1309,  1310,  1311,  1312,  1313,  1314,
    1319,  1323,  1329,  1330,  1332,  1336,  1341,  1341,  1345,  1346,
    1347,  1349,  1358,  1358,  1358,  1358,  1358,  1360,  1361,  1361,
    1361,  1361,  1361,  1361,  1361,  1361,  1361,  1362,  1362,  1366,
    1366,  1370,  1372,  1374,  1375,  1376,  1377,  1378,  1380,  1380,
    1381,  1382,  1383,  1384,  1385,  1386,  1387,  1388,  1389,  1391,
    1392,  1394,  1395,  1396,  1397,  1401,  1402,  1404,  1405,  1409,
    1413,  1420,  1425,  1432,  1433,  1434,  1435,  1437,  1438,  1440,
    1441,  1443,  1444,  1445,  1446,  1447,  1448,  1449,  1453,  1456,
    1459,  1462,  1467,  1470,  1477,  1485,  1486,  1488,  1489,  1494,
    1495,  1496,  1500,  1501,  1502,  1504,  1505,  1506,  1507,  1508,
    1510,  1515,  1521,  1523,  1524,  1525,  1526,  1527,  1528,  1530,
    1531,  1532,  1533,  1534,  1535,  1537,  1537,  1543,  1566,  1572,
    1577,  1579,  1580,  1581,  1582,  1583,  1592,  1593,  1596,  1600,
    1606,  1607,  1608,  1616,  1617,  1618,  1619,  1620,  1621,  1622,
    1623,  1624,  1625,  1626,  1627,  1628,  1629,  1630,  1631,  1632,
    1633,  1634,  1635,  1636,  1642,  1643,  1644,  1647,  1647,  1650,
    1650,  1655,  1655,  1655,  1657,  1657,  1657,  1657,  1657,  1657,
    1657,  1658,  1658,  1660,  1662,  1663,  1665,  1666,  1668,  1670,
    1672,  1684,  1685,  1691,  1692,  1693,  1694,  1703,  1704,  1705,
    1706,  1715,  1716,  1729,  1730,  1763,  1768,  1780,  1789,  1789,
    1796,  1796,  1800,  1802,  1802,  1810,  1820,  1829,  1833,  1838,
    1842,  1847,  1855,  1865,  1869,  1873,  1877,  1881,  1889,  1890,
    1892,  1892,  1894,  1894,  1899,  1903,  1904,  1905,  1907,  1907,
    1913,  1914,  1916,  1920,  1925,  1931,  1938,  1939,  1940,  1941,
    1943,  1944,  1945,  1951,  1953,  1957,  1962,  1980,  1987,  1995,
    2004,  2005,  2006,  2007,  2008,  2009,  2010,  2011,  2012,  2013,
    2015,  2021,  2021,  2024,  2028
};
#endif

/** Accessing symbol of state STATE.  */
#define YY_ACCESSING_SYMBOL(State) YY_CAST (yysymbol_kind_t, yystos[State])

#if 1
/* The user-facing name of the symbol whose (internal) number is
   YYSYMBOL.  No bounds checking.  */
static const char *yysymbol_name (yysymbol_kind_t yysymbol) YY_ATTRIBUTE_UNUSED;

/* YYTNAME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals.  */
static const char *const yytname[] =
{
  "\"end of file\"", "error", "\"invalid token\"", "IDENTIFIER", "STRING",
  "FLOATVAL", "INTVAL", "DOLLAR_PARAM", "NAMED_PARAM", "DEALLOCATE",
  "PARAMETERS", "INTERSECT", "TEMPORARY", "TIMESTAMP", "DISTINCT",
  "NVARCHAR", "RESTRICT", "TRUNCATE", "ANALYZE", "BETWEEN", "CASCADE",
  "COLUMNS", "CONTROL", "DEFAULT", "EXECUTE", "EXPLAIN", "ENCODING",
  "INTEGER", "NATURAL", "PREPARE", "SCHEMAS", "CHARACTER_VARYING", "REAL",
  "DECIMAL", "SMALLINT", "BIGINT", "SPATIAL", "VARCHAR", "VIRTUAL",
  "DESCRIBE", "BEFORE", "COLUMN", "CREATE", "DELETE", "DIRECT", "DOUBLE",
  "ESCAPE", "EXCEPT", "EXISTS", "EXTRACT", "CAST", "FORMAT", "GLOBAL",
  "HAVING", "IMPORT", "INSERT", "ISNULL", "OFFSET", "RENAME", "SCHEMA",
  "SELECT", "SORTED", "TABLES", "UNLOAD", "UPDATE", "VALUES", "AFTER",
  "ALTER", "CROSS", "DELTA", "FLOAT", "GROUP", "INDEX", "INNER", "LIMIT",
  "LOCAL", "MERGE", "MINUS", "ORDER", "OVER", "OUTER", "RIGHT", "TABLE",
  "UNION", "USING", "WHERE", "CALL", "CASE", "CHAR", "COPY", "DATE",
  "DATETIME", "DESC", "DROP", "ELSE", "FILE", "FROM", "FULL", "HASH",
  "HINT", "INTO", "JOIN", "LEFT", "LIKE", "LOAD", "LONG", "NULL",
  "PARTITION", "PLAN", "SHOW", "TEXT", "THEN", "TIME", "VIEW", "WHEN",
  "WITH", "ADD", "ALL", "AND", "ASC", "END", "FOR", "INT", "NOT", "OFF",
  "SET", "TOP", "AS", "BY", "IF", "IN", "IS", "OF", "ON", "OR", "TO", "NO",
  "ARRAY", "CONCAT", "ILIKE", "SECOND", "MINUTE", "HOUR", "DAY", "MONTH",
  "YEAR", "SECONDS", "MINUTES", "HOURS", "DAYS", "MONTHS", "YEARS",
  "INTERVAL", "TRUE", "FALSE", "BOOLEAN", "TRANSACTION", "BEGIN", "COMMIT",
  "ROLLBACK", "NOWAIT", "SKIP", "LOCKED", "SHARE", "RANGE", "ROWS",
  "GROUPS", "UNBOUNDED", "FOLLOWING", "PRECEDING", "CURRENT_ROW",
  "CURRENT_DATE", "CURRENT_TIME", "CURRENT_TIMESTAMP", "FETCH", "NEXT",
  "ONLY", "UNIQUE", "PRIMARY", "FOREIGN", "KEY", "REFERENCES", "OUTERJOIN",
  "PRIOR", "ODBC_OJ", "NEXT_VALUE_FOR", "START_WITH", "CONNECT_BY",
  "CONNECT_BY_NOCYCLE", "WITHIN_GROUP", "'='", "EQUALS", "NOTEQUALS",
  "'<'", "'>'", "LESS", "GREATER", "LESSEQ", "GREATEREQ", "NOTNULL", "'+'",
  "'-'", "'*'", "'/'", "'%'", "'^'", "UMINUS", "'['", "']'",
  "SUBQUERY_AS_EXPR", "'('", "')'", "'.'", "';'", "','", "'{'", "'}'",
  "'?'", "$accept", "input", "statement_list", "statement",
  "preparable_statement", "opt_hints", "hint_list", "hint",
  "transaction_statement", "opt_transaction_keyword", "prepare_statement",
  "prepare_target_query", "odbc_call_statement", "opt_odbc_return",
  "opt_call_args", "execute_statement", "import_statement", "file_type",
  "file_path", "opt_import_export_options", "import_export_options",
  "csv_option", "export_statement", "show_statement", "create_statement",
  "opt_not_exists", "table_elem_commalist", "table_elem", "column_def",
  "column_type", "opt_time_precision", "opt_decimal_specification",
  "opt_column_constraints", "column_constraints", "column_constraint",
  "table_constraint", "references_spec", "drop_statement", "opt_exists",
  "alter_statement", "alter_action", "drop_action", "delete_statement",
  "truncate_statement", "insert_statement", "opt_column_list",
  "update_statement", "update_clause_commalist", "update_clause",
  "query_expression", "query_expression_body", "query_term",
  "query_member", "query_expression_parens", "subquery", "union_operator",
  "intersect_operator", "opt_all", "opt_hierarchical_clause", "connect_by",
  "query_primary", "opt_distinct", "select_list", "opt_from_clause",
  "from_clause", "opt_where", "opt_group", "opt_having",
  "opt_within_group", "opt_order", "order_list", "order_desc",
  "opt_order_type", "opt_null_ordering", "opt_top", "opt_limit",
  "expr_list", "opt_extended_literal_list", "extended_literal_list",
  "casted_extended_literal", "extended_literal", "expr_alias", "expr",
  "operand", "scalar_expr", "unary_expr", "binary_expr", "logic_expr",
  "in_expr", "in_row_list", "row_expr_list", "case_expr", "case_list",
  "exists_expr", "comp_expr", "table_function_expr", "function_expr",
  "opt_window", "opt_partition", "opt_frame_clause", "frame_type",
  "frame_bound", "extract_expr", "next_value_expr", "cast_expr",
  "datetime_field", "datetime_field_plural", "duration_field",
  "interval_range", "array_expr", "array_index", "between_expr",
  "column_name", "nonreserved_keyword", "datetime_keyword",
  "name_after_qualifier", "qualified_name_or_keyword", "name_or_keyword",
  "literal", "string_literal", "bool_literal", "num_literal",
  "int_literal", "null_literal", "date_literal", "time_literal",
  "timestamp_literal", "interval_literal", "param_expr", "table_ref",
  "table_ref_atomic", "nonjoin_table_ref_atomic", "table_value_row_list",
  "table_ref_commalist", "table_ref_name", "table_ref_name_no_alias",
  "table_name", "opt_index_name", "table_alias", "opt_table_alias",
  "alias", "opt_alias", "opt_locking_clause", "opt_locking_clause_list",
  "locking_clause", "row_lock_mode", "opt_row_lock_policy", "with_clause",
  "with_description_list", "with_description", "join_clause",
  "opt_join_type", "join_condition", "opt_semicolon", "ident_commalist", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-737)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-450)

#define yytable_value_is_error(Yyn) \
  ((Yyn) == YYTABLE_NINF)

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
    1725,    48,  2396,    64,    84,  2396,     7,     1,    26,    97,
      94,  2396,    69,  1747,   301,    55,  2411,    76,    76,    76,
     -12,    20,   247,    74,  -737,   136,  -737,   136,  -737,  -737,
    -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,   296,   264,  -737,  -737,  -737,   -30,   293,   103,  -737,
    -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,  -737,  -737,   126,  -737,  -737,  -737,   122,   303,  -737,
     241,   241,   241,  2396,   354,  2396,    29,   374,   287,  -737,
     290,  -737,   310,   120,   290,   290,   290,  2396,  -737,  -737,
    -737,   328,   235,  -737,  -737,  -737,  -737,  -737,   275,   286,
    -737,  -737,  -737,   375,   325,  -737,  1725,  -737,   408,  -737,
    -737,   404,   395,   404,   -30,   188,   404,   -30,   296,  -737,
    2560,  2560,   388,  -737,   525,   416,  2411,  2396,  2396,   459,
    -737,   461,    40,  -737,  1225,  -737,  -737,  1225,  2411,   500,
    2396,   560,   560,   560,  2411,  2396,  2396,  -737,   377,  2411,
    -737,  -737,  2396,  -737,  -737,   386,  -737,  -737,  1225,  -737,
     264,  1225,   915,   474,  -737,  -737,   188,  -737,  -737,  -737,
     387,  -737,  -737,   392,  -737,  -737,   687,   593,   390,   594,
    -737,   604,   605,  -737,  -737,   401,   402,   405,    51,   403,
     407,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,  -737,  -737,  -737,  -737,  -737,   568,  -737,   484,   -35,
     413,  1225,  -737,   560,  1551,   559,  -737,   -70,   593,   377,
     417,   418,  1070,  1380,   422,  1535,  2396,  1535,  -737,   760,
    -737,    -3,  2125,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,   441,  -737,  -737,  -737,  -737,  -737,  -737,  -737,   450,
     425,  -737,   540,   426,  -737,   189,   -43,  -737,   451,  -737,
     549,  -737,   -65,   -65,   -65,  -737,  -737,  -737,  -737,  -737,
     122,   640,   434,  -737,   250,   161,   592,   171,    30,  -737,
     474,  -737,   474,  2560,  2560,  -737,  -737,  -737,  -737,  -737,
    -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,
    -737,   672,  -737,  -737,   361,   439,     2,    19,  -737,  -737,
    -737,   388,  -737,  2396,   648,   -12,  2233,  2411,   532,    56,
     552,  -737,   -27,   462,    25,  1911,  -737,   361,  1225,  1225,
     222,   194,   377,  1535,   760,  1803,  1225,   467,  -737,   115,
      49,    -9,   153,  1225,  1225,  -737,  1535,  -737,  1535,   -39,
     465,   177,  1535,  1535,  1535,  1535,  1535,  1535,  1535,  1535,
    1535,  1535,  1535,  1535,  1535,  1535,  1535,   663,   471,   608,
    -737,    33,  1702,   459,  -737,  1225,  -737,  2246,  -737,  -737,
    -737,  2411,  -737,  1225,   642,  -737,  -737,   478,    62,  -737,
     459,  -737,   468,   479,   210,  -737,  1225,  -737,  -737,   689,
     519,  1225,  1225,  -737,   516,  -737,   534,   142,  -737,  -737,
    -737,  -737,   571,   567,  -737,  -737,   492,  -737,   495,  -737,
    -737,   503,   620,  -737,   506,   538,   539,   214,  -737,  -737,
    -737,  2567,   236,   -12,  2396,   -12,  2411,   388,  -737,  1225,
    -737,  -737,   192,   624,   273,   279,   261,  1225,  1225,  -737,
    -737,    38,   618,  -139,  -737,  1225,   174,  1225,  -737,   606,
     463,  1822,  1535,   512,   760,  -737,  -737,   617,   467,  1822,
    1822,  1822,  1822,   507,   507,   507,   507,   115,   115,    77,
      77,    77,   -66,   517,   649,   520,  -737,  -737,  1225,   231,
    1702,   -14,    96,    96,   257,  -737,   184,  -737,   521,  -737,
      96,  -737,   288,  -737,  -737,  -737,  -737,    56,   290,    62,
     722,   727,   354,   729,   243,  -737,  -737,  -737,   388,  -737,
     640,  -737,   731,  -737,   561,    56,    56,   673,  -737,  2411,
    -737,   576,  -737,  2567,   361,  -737,  -737,  2411,   560,  2411,
     529,   530,  -737,  2233,  -737,  -737,   536,  -737,   564,  -737,
    -737,   565,  -737,  -737,   566,  -737,  -737,  -737,  -737,   569,
    -737,   361,  -737,   228,  -737,  -737,  -737,  -737,  -737,   245,
     249,    35,  2060,  1225,  2567,  1225,  1225,  -737,   314,   292,
    -737,    56,   612,   570,    56,  1535,  1822,   760,  -737,   254,
    -737,  -737,   616,   662,   269,  2560,     5,   572,  2246,  -737,
    -737,  -737,  -737,   670,  -737,  -737,  -737,   697,   701,   703,
     684,  1702,  -737,  1225,  -737,  -737,   715,  1225,  2411,   274,
    -737,  -737,  -737,  -737,  -737,    79,   276,  -737,  -737,  1225,
    -737,   116,  -737,   577,  -737,   282,  -737,   298,  2411,  2411,
    -737,   784,   785,  -737,   786,   787,   788,  -737,   567,  -737,
    -737,   690,  -737,   615,  2396,  -737,   228,  -737,  -737,  -737,
    -737,  -737,  1225,  -737,  -737,   586,    61,   588,    56,   319,
    -737,  1225,   590,    44,  -737,  1803,   302,  -737,  1225,   675,
     723,  -737,   378,  -737,  1225,   306,   595,  1896,  -737,  -737,
    -737,  1702,   285,   160,   676,  -737,    70,  -737,  -737,   802,
     354,  -737,  -737,   172,  -737,  -737,  -737,  -737,   311,   316,
     596,   317,   601,   602,   603,  -737,  -737,   413,  -737,  -737,
     322,  2072,  -737,  -737,  -737,    56,    44,  -737,   760,   332,
    -737,   338,  1225,   419,   339,    96,   607,  2411,  -737,   349,
    1225,  1225,  1225,  -737,  -737,   639,  -737,   637,  -737,  -737,
     813,  -737,  -737,  -737,  -737,  -737,  -737,  -737,  -737,   343,
     -20,   344,  -737,   611,  -737,   426,  -737,  -737,  -737,   628,
      47,  -737,  -737,  1225,   351,   613,  1225,    56,    10,    56,
    -737,  -737,   629,  -737,  -737,  1225,  -737,   141,    68,   267,
    -737,  -737,   358,  -737,  2411,    56,  -737,  1225,  -737,  -737,
     359,  -737,  -737,   704,  -737,  -737,  -737,   360,    56,  -737,
      68,  -737,  -737
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_int16 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
     182,     0,     0,     0,     0,     0,     0,    31,    31,    31,
       0,    36,     0,   452,     3,    22,    20,    22,    19,    18,
       8,     9,     7,    11,    16,    17,    13,    14,    12,    15,
      10,   171,   134,   136,   139,   138,     0,     0,   351,   342,
     340,   338,   336,   335,   337,   341,   339,   323,   324,   325,
     326,   327,   328,   329,   330,   331,   332,   333,   334,   344,
     345,   346,   343,   352,   353,   403,   122,    38,     0,    59,
      66,    66,    66,     0,     0,     0,     0,   157,     0,   402,
     117,   142,     0,     0,   117,   117,   117,     0,    57,   351,
     352,     0,   433,   434,    30,    27,    29,    28,     0,   139,
     386,   387,   385,     0,     0,     1,   451,     2,     0,     6,
       5,   147,     0,   147,     0,   189,   147,     0,   171,   114,
       0,     0,   193,    39,     0,     0,   409,     0,     0,   163,
      42,     0,   127,   368,     0,   180,   156,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    58,     0,     0,
     140,   141,     0,    35,     4,     0,   146,   144,     0,   143,
     135,     0,     0,   421,   145,   137,   189,   347,   350,   348,
     349,   404,   349,   405,   363,   366,   368,     0,     0,     0,
     369,     0,     0,   364,   365,   371,   374,   378,     0,     0,
     192,   194,   196,   198,   354,   355,   356,   367,   357,   358,
     359,   360,   361,   362,    33,    32,     0,   408,     0,     0,
     127,     0,   121,     0,     0,     0,   124,   311,   342,     0,
       0,     0,     0,     0,     0,     0,     0,     0,   313,     0,
     218,     0,   202,   209,   210,   211,   204,   206,   212,   205,
     228,   169,   213,   214,   216,   215,   217,   208,   203,   219,
     315,   220,   160,   158,   190,   419,   163,   129,     0,   116,
       0,    43,    46,    46,    46,   115,   112,   113,   436,   435,
      38,     0,   170,   172,   177,   184,   186,   183,     0,   132,
     420,   422,   421,     0,     0,   293,   294,   295,   296,   297,
     298,   299,   300,   301,   302,   303,   304,   305,   306,   381,
     377,     0,   370,   373,   384,     0,     0,     0,   199,   200,
      37,     0,    65,     0,     0,     0,     0,     0,     0,   162,
       0,   453,     0,     0,   157,     0,   259,     0,     0,     0,
       0,     0,     0,     0,     0,   224,     0,   223,   291,   222,
     142,     0,     0,     0,     0,   181,     0,   225,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,   276,
     221,   157,     0,   163,   159,     0,   416,     0,   417,   418,
     201,     0,   128,     0,     0,   118,   119,     0,     0,    56,
     163,    55,     0,    25,     0,    23,     0,   176,   175,   178,
       0,     0,     0,   426,     0,   428,     0,   432,   423,   133,
     407,   406,     0,   382,   383,   372,     0,   375,     0,   379,
     195,     0,     0,    62,     0,     0,     0,     0,    67,    69,
      70,     0,     0,     0,     0,   126,     0,     0,   268,     0,
     314,   320,   312,     0,     0,     0,     0,     0,     0,   255,
     260,     0,     0,     0,   207,     0,     0,     0,   239,   240,
       0,   235,     0,     0,     0,   243,   226,     0,   238,   237,
     261,   262,   263,   264,   265,   266,   267,   230,   229,   232,
     231,   233,   234,     0,     0,     0,   274,   272,     0,   351,
       0,     0,   413,   413,   352,   161,   388,   390,     0,   393,
     413,   391,   152,   191,   415,   414,   130,   131,   117,     0,
       0,     0,     0,     0,     0,    52,    41,    34,     0,    21,
       0,   173,     0,   174,     0,   187,   185,     0,   429,     0,
     431,     0,   424,     0,     0,   376,   380,     0,     0,     0,
       0,     0,    61,     0,    91,    82,     0,    87,    97,    88,
      72,     0,    79,    80,     0,    76,    77,    86,    89,    94,
      81,    83,    73,    99,   126,    64,    40,   125,   454,     0,
       0,   157,     0,     0,     0,     0,     0,   253,     0,     0,
     308,   251,     0,     0,   252,     0,   236,     0,   244,     0,
     227,   309,     0,   278,     0,     0,   449,     0,     0,   412,
     394,   410,   395,     0,   448,   440,   446,   444,   447,   442,
       0,     0,   401,     0,   153,   154,   165,     0,     0,     0,
      53,    50,    48,    54,    45,     0,     0,    24,   179,     0,
     427,   432,   430,     0,   307,     0,    60,     0,     0,     0,
      68,     0,     0,    78,     0,     0,     0,    90,    84,    85,
     106,     0,   105,     0,     0,    71,    98,   100,   102,   123,
     269,   270,     0,   318,   321,   316,     0,     0,   257,     0,
     256,     0,     0,     0,   245,   310,     0,   241,     0,     0,
     171,   273,   349,   392,     0,     0,   414,     0,   443,   445,
     441,     0,   389,   150,     0,   155,   151,   120,    44,     0,
       0,    51,    26,     0,   425,   197,    63,   109,     0,     0,
       0,     0,     0,     0,     0,   107,   104,   127,   101,   103,
       0,     0,   290,   292,   254,   258,     0,   246,     0,     0,
     242,     0,     0,   281,     0,   413,     0,     0,   437,   449,
       0,     0,     0,    49,    47,     0,   108,     0,    75,    96,
       0,    92,    74,    93,   111,   271,   319,   322,   317,     0,
       0,     0,   247,     0,   168,   277,   282,   283,   284,     0,
       0,   397,   396,     0,     0,     0,     0,   148,   167,   149,
     188,   110,     0,   248,   249,     0,   275,     0,     0,     0,
     289,   279,     0,   411,     0,   450,   438,     0,   164,    95,
       0,   288,   286,     0,   287,   285,   398,     0,   166,   250,
       0,   439,   280
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -737,  -737,  -737,   725,  -737,   815,  -737,   323,  -737,   473,
    -737,  -737,  -737,  -737,   574,  -737,  -737,  -477,  -130,   304,
     327,   217,  -737,  -737,  -737,   510,  -737,   305,  -737,  -473,
    -737,  -737,  -737,  -737,   183,  -737,  -576,  -737,   -78,  -737,
    -737,  -737,  -737,  -737,  -737,  -216,  -737,  -737,   464,    21,
     810,   735,   733,    34,   -11,  -737,  -737,   453,  -737,   158,
    -737,  -310,  -737,  -737,  -737,  -214,  -737,  -737,  -737,  -123,
     175,   456,  -737,  -737,  -737,   688,  -331,  -737,  -379,   544,
     556,   483,  -113,   385,  -737,  -737,  -737,  -737,  -737,   133,
    -622,  -737,   531,  -737,  -737,  -362,  -737,  -737,  -737,  -737,
    -737,  -736,  -737,  -737,  -737,  -301,  -737,  -737,   299,  -737,
    -737,  -737,  -737,    -2,   -87,  -124,   -94,   -15,  -120,  -737,
    -737,   678,   -76,  -737,  -737,  -737,  -737,   679,   853,  -737,
    -459,   181,  -737,  -737,  -737,  -737,    27,  -737,  -737,  -484,
     614,  -737,   589,  -737,   597,  -737,   239,  -737,  -737,   726,
    -737,  -737,  -737,  -737,  -320
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,    22,    23,    24,    25,   119,   404,   405,    26,   105,
      27,   215,    28,   113,   133,    29,    30,   141,   272,   399,
     524,   525,    31,    32,    33,   136,   437,   438,   439,   573,
     657,   653,   665,   666,   667,   440,   668,    34,   150,    35,
     395,   396,    36,    37,    38,   225,    39,   266,   267,   108,
      41,    42,    43,    91,   240,   124,   127,   167,   626,   627,
      45,   147,   262,   383,   384,   222,   705,   808,   379,   125,
     282,   283,   409,   533,    87,   173,   263,   199,   200,   201,
     202,   264,   265,   242,   243,   244,   245,   246,   247,   739,
     352,   248,   341,   249,   250,   251,   252,   496,   690,   779,
     780,   801,   253,   254,   255,   307,   308,   309,   424,   256,
     257,   258,   259,   260,    74,   182,   181,    75,   261,   204,
     205,   206,   207,   208,   209,   210,   211,   212,   213,   505,
     506,   507,   695,   508,   509,    88,   510,   218,   609,   610,
     611,   390,   289,   290,   291,   417,   542,    46,   102,   103,
     511,   620,   806,   117,   332
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      73,   101,    92,    73,   328,   176,   180,   442,   426,    73,
     145,    73,   203,   423,   100,   463,   154,   155,   156,   612,
     503,    40,   273,   274,   449,   428,   622,   110,   111,    76,
      10,   241,    79,   613,    44,   143,   453,   183,    89,   146,
      93,   606,   221,   179,   179,   632,    10,   146,    10,   146,
     397,   607,   392,   797,   109,   284,   185,   186,   285,   287,
    -139,   324,   813,   807,   472,   520,   798,    77,   579,   590,
     643,   498,   362,   614,   797,   385,    97,    47,   615,    80,
      44,    73,   520,    73,   822,   616,   617,    78,   521,    81,
     729,   473,   325,   330,   413,    73,  -139,    83,   353,   386,
      10,    16,   618,    16,    10,   709,  -139,   619,   329,   353,
     139,   677,   142,   522,   354,   353,   771,    98,   580,   340,
      82,   217,    84,  -139,   157,   354,   351,  -139,   178,   178,
     710,   354,  -139,   268,   100,    73,    73,    40,   503,   275,
     334,   377,   335,   599,   101,   398,   100,   278,    73,   636,
      44,    90,   100,    73,    73,    16,   353,   100,    44,    16,
      73,    44,   702,   226,   219,   220,   414,   604,   523,   512,
    -139,   391,   354,   810,   353,   326,    44,   270,   388,   353,
      20,   791,   276,   277,   445,   523,   526,   446,   353,   280,
     354,   203,   386,   415,   465,   354,    20,    85,    20,   420,
     421,   203,   464,   192,   354,   465,   179,   179,   355,   331,
     416,   452,   613,   427,   799,   362,   152,   800,   336,   641,
      86,   693,   100,   608,   385,   454,   455,   645,   412,   647,
     429,   461,   104,   754,    73,   799,   448,   112,   800,   144,
     468,   469,   749,   644,   497,   171,   671,   115,   179,   464,
     224,   118,   614,   362,   738,   153,   752,   615,   109,   503,
     161,   782,   172,   348,   616,   617,   686,    69,    70,    71,
     658,   672,   732,   350,   539,   126,   540,   541,   353,   353,
     517,   618,   376,   476,   377,  -449,   619,   116,   457,   353,
     353,   178,   178,   284,   354,   354,   129,   592,   535,   536,
     477,   493,   540,   541,   593,   354,   354,   353,   458,   811,
     812,   441,   331,   613,   459,   130,   387,   373,   374,   375,
     376,    73,   377,   354,   100,   100,   410,   203,   718,   719,
     446,   460,   132,   451,   660,   503,   339,   755,   131,   503,
     353,   730,   407,   121,   588,   589,   433,   624,   625,   475,
     431,   661,   591,   614,   594,   586,   354,   140,   615,    44,
      69,    70,    71,   744,   466,   616,   617,   467,   353,   408,
     135,   502,   515,    94,   122,   458,   268,   613,   350,   123,
     504,   587,   618,    95,   354,   100,  -449,   619,   146,   100,
     585,   353,   184,   185,   186,   110,   111,   353,  -399,   134,
     584,   187,   581,   681,   582,   662,   663,   354,   203,   664,
     353,   775,   148,   354,    96,   388,   388,   614,   646,   149,
     788,   529,   615,   388,   530,   552,   354,   784,   553,   616,
     617,   578,   353,   785,   680,   814,   815,   353,   188,   734,
     628,   334,    73,   605,   100,   151,   618,   574,   354,   159,
     446,   619,   802,   354,   634,   158,   669,   635,   675,   321,
     670,   162,   598,   385,   575,   687,   577,   381,   385,   131,
     676,   576,   678,   679,   623,   624,   625,    44,   189,    44,
     691,   692,   786,   385,   817,   708,   160,   712,   635,   502,
     321,   106,   107,   716,   190,   179,   446,   161,   504,  -400,
     191,   295,   296,   297,   298,   299,   300,   165,   350,   717,
     703,   764,   446,   740,   706,   163,   385,   745,   179,   357,
     746,   166,   756,   168,   331,   446,   713,   757,   759,   214,
     446,   760,   331,   765,   331,   109,   385,   100,   441,   216,
     192,   193,   194,   772,   221,   100,   773,   100,   269,   774,
     781,   100,   406,   385,   793,   794,   223,   773,   467,   195,
     196,   197,   803,   357,   271,   446,   358,   743,   735,   816,
     819,   821,   385,   467,   446,   284,   169,   400,   401,   174,
     674,   595,   684,   776,   777,   778,   462,    20,   581,   198,
     293,   137,   138,   696,   361,   288,   281,   310,   312,   293,
     311,   362,   363,   178,   294,   112,   100,   768,   313,   314,
     502,   315,   316,   707,   320,   317,   322,   323,   345,   504,
     347,   321,   349,   327,   333,   770,   100,   337,   338,   346,
     378,   350,   380,   331,   331,   381,   382,   787,   361,   789,
     385,   393,   394,   403,   179,   362,   100,   100,   406,   411,
     425,   432,   444,   364,   365,   366,   367,   368,   388,   443,
     369,   370,    73,   371,   372,   373,   374,   375,   376,   143,
     377,   737,   447,   805,   377,   474,   184,   185,   186,   110,
     111,   494,   770,   518,   527,   187,   502,   495,   519,   528,
     502,   727,   532,   534,   818,   504,   537,   538,   543,   504,
    -450,  -450,   544,   545,  -450,  -450,   546,   371,   372,   373,
     374,   375,   376,   547,   377,   548,   549,   109,   550,   551,
     583,   472,   597,   600,   353,   601,   630,   602,   345,   767,
     603,   631,   331,   633,   638,   621,   639,   640,   642,   648,
     649,   470,   682,   471,   688,   100,   651,   478,   479,   480,
     481,   482,   483,   484,   485,   486,   487,   488,   489,   490,
     491,   492,   189,   227,   184,   185,   186,   110,   111,   689,
     109,   697,   350,   228,   652,   654,   655,   698,   190,   656,
     683,   699,   694,   700,   191,   701,   704,    50,   715,   331,
     720,   721,   722,   723,   724,   726,   725,    51,   731,   733,
     736,   122,   100,   742,   751,   747,   753,   758,   229,   230,
     231,    52,   761,   762,   763,   790,    53,   783,   664,   792,
      10,   795,   820,   804,   192,   193,   194,   295,   296,   297,
     298,   299,   300,   301,   302,   303,   304,   305,   306,   796,
     809,   164,   120,   195,   196,   197,   629,   232,    54,   728,
     189,    55,   711,   637,   402,   516,   128,   596,   650,   170,
     175,   750,   531,   741,   292,   430,   190,   422,   513,   769,
     659,   456,   191,   198,   114,    16,   318,   319,   748,   389,
     714,   419,    56,   233,     0,   279,     0,   418,     0,   112,
       0,     0,     0,     0,     0,     0,     0,   234,     0,     0,
      57,    58,    59,    60,    61,    62,    63,    64,    65,    66,
      67,    68,   192,   193,   194,     0,     0,     0,   227,   184,
     185,   186,   110,   111,     0,     0,     0,     0,   228,     0,
       0,   195,   196,   197,     0,    72,     0,     0,     0,     0,
       0,     0,    50,   235,     0,   236,     0,     0,     0,     0,
       0,     0,    51,     0,     0,     0,     0,     0,     0,     0,
       0,   237,   238,   229,   230,   231,    52,     0,     0,     0,
     239,    53,     0,     0,     0,     0,     0,   112,     0,     0,
     685,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   232,    54,     0,   189,    55,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   190,     0,     0,     0,     0,     0,   191,     0,     0,
       0,     0,   286,     0,     0,     0,     0,    56,   233,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   234,     0,     0,    57,    58,    59,    60,    61,
      62,    63,    64,    65,    66,    67,    68,   192,   193,   194,
       0,     0,     0,   227,   184,   185,   186,   110,   111,     0,
       0,     0,     0,   228,     0,     0,   195,   196,   197,     0,
      72,     0,     0,     0,     0,     0,     0,    50,   235,     0,
     236,     0,     0,     0,     0,     0,     0,    51,     0,     0,
       0,     0,     0,     0,     0,     0,   237,   238,   229,   230,
     231,    52,     0,     0,     0,   239,    53,     0,     0,     0,
       0,     0,   112,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   232,    54,     0,
     189,    55,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   190,     0,     0,     0,
       0,     0,   191,     0,   339,     0,     0,     0,     0,     0,
       0,     0,    56,   233,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   234,     0,     0,
      57,    58,    59,    60,    61,    62,    63,    64,    65,    66,
      67,    68,   192,   193,   194,     0,     0,     0,   227,   184,
     185,   186,   110,   111,     0,     0,     0,     0,   228,     0,
       0,   195,   196,   197,     0,    72,     0,     0,     0,     0,
       0,     0,    50,   235,     0,   236,     0,     0,     0,     0,
       0,     0,    51,     0,     0,     0,     0,     0,     0,     0,
       0,   237,   238,   229,   230,   231,    52,     0,     0,     0,
     239,    53,     0,     0,     0,     0,     0,   112,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   232,    54,     0,   189,    55,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   190,     0,     0,     0,     0,     0,   191,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    56,   233,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   234,     0,     0,    57,    58,    59,    60,    61,
      62,    63,    64,    65,    66,    67,    68,   192,   193,   194,
       0,     0,     0,   227,   184,   185,   186,   110,   111,     0,
       0,     0,     0,   228,     0,     0,   195,   196,   197,     0,
      72,     0,     0,     0,     0,     0,     0,    50,   235,     0,
     236,     0,     0,     0,     0,     0,     0,    51,     0,     0,
       0,     0,     0,     0,     0,     0,   237,   238,   342,   230,
     231,    52,     0,     0,     0,   239,    53,     0,     0,     0,
       0,     0,   112,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   232,    54,     0,
     189,    55,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   190,     0,     0,     0,
       0,     0,   191,     0,     0,     0,     0,     0,     0,     0,
       0,     0,    56,   343,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   234,     0,     0,
      57,    58,    59,    60,    61,    62,    63,    64,    65,    66,
      67,    68,   192,   193,   194,     0,     0,     0,   227,   184,
     185,   186,   110,   111,     0,     0,     0,     0,   228,     0,
       0,   195,   196,   197,    99,    72,     0,     0,     0,     0,
       0,     0,    50,   235,    49,   236,     0,     0,     0,     0,
       0,     0,    51,     0,     0,     0,     0,     0,    50,     0,
       0,   237,   238,     0,   230,   231,    52,     0,    51,     0,
     344,    53,     0,     0,     0,     0,     0,   112,     0,     0,
       0,     0,    52,     0,     0,     0,     0,    53,     0,     0,
       0,    10,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   232,    54,     0,   189,    55,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,    54,
       0,   190,    55,     0,     0,     0,     0,   191,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    56,   343,     0,
       0,     0,     0,     0,     0,     0,    16,     0,     0,     0,
       0,     0,   234,    56,     0,    57,    58,    59,    60,    61,
      62,    63,    64,    65,    66,    67,    68,   192,   193,   194,
       0,    57,    58,    59,    60,    61,    62,    63,    64,    65,
      66,    67,    68,     0,     0,   499,   195,   196,   197,     0,
      72,     0,     0,     0,     0,    49,     0,     0,   235,     0,
     236,     0,    69,    70,    71,     0,    72,     0,     0,    50,
       0,     0,     0,     0,     1,     0,   237,   238,     0,    51,
       0,     0,     2,     0,     0,   344,     0,     0,     0,     3,
      48,     0,   112,    52,     4,     0,     0,     0,    53,     0,
      49,    20,     0,     0,     5,     0,     0,     6,     7,     0,
       0,     0,     0,     0,    50,     0,     0,     0,     0,     8,
       9,     0,     0,     0,    51,    10,     0,     0,     0,    11,
      54,     0,    12,    55,     0,     0,     0,     0,    52,     0,
       0,     0,     0,    53,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    13,     0,     0,     0,    14,     0,
       0,     0,     0,     0,    56,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    15,    54,     0,     0,    55,     0,
      16,     0,    57,    58,    59,    60,    61,    62,    63,    64,
      65,    66,    67,    68,     0,     0,     0,     0,     0,   357,
       0,     0,     0,     0,     0,     0,     0,     0,     0,    56,
       0,     0,     0,    69,    70,    71,     0,    72,   357,     0,
       0,     0,    17,    18,    19,     0,   500,    57,    58,    59,
      60,    61,    62,    63,    64,    65,    66,    67,    68,   499,
       0,     0,     0,     0,     0,     0,   358,     0,     0,    49,
       0,     0,   501,     0,   177,     0,     0,     0,    69,    70,
      71,     0,    72,    50,    49,  -450,   462,     0,     0,     0,
       0,     0,     0,    51,   361,    20,     0,     0,    50,     0,
      21,   362,   363,     0,     0,     0,     0,    52,    51,     0,
       0,     0,    53,   361,     0,     0,     0,    20,     0,     0,
     362,  -450,    52,     0,     0,     0,     0,    53,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    54,     0,     0,    55,     0,     0,
       0,     0,     0,   364,   365,   366,   367,   368,     0,    54,
     369,   370,    55,   371,   372,   373,   374,   375,   376,     0,
     377,     0,  -450,  -450,  -450,   367,   368,     0,    56,   369,
     370,     0,   371,   372,   373,   374,   375,   376,     0,   377,
       0,     0,     0,    56,     0,     0,    57,    58,    59,    60,
      61,    62,    63,    64,    65,    66,    67,    68,     0,     0,
       0,    57,    58,    59,    60,    61,    62,    63,    64,    65,
      66,    67,    68,   177,     0,     0,     0,    69,    70,    71,
       0,    72,     0,    49,     0,   177,     0,     0,     0,     0,
       0,     0,    69,    70,    71,    49,    72,    50,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    51,     0,    50,
       0,     0,     0,     0,     0,     0,   501,     0,     0,    51,
       0,    52,     0,   450,     0,     0,    53,     0,     0,     0,
       0,     0,     0,    52,     0,     0,     0,     0,    53,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,   356,     0,     0,     0,    54,     0,
       0,    55,     0,     0,     0,     0,     0,     0,     0,     0,
      54,     0,     0,    55,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   357,    56,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    56,     0,     0,     0,     0,     0,
      57,    58,    59,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    57,    58,    59,    60,    61,    62,    63,    64,
      65,    66,    67,    68,     0,     0,     0,     0,   358,     0,
       0,    69,    70,    71,     0,    72,    99,     0,     0,     0,
       0,     0,     0,    69,    70,    71,    49,    72,   359,    99,
     514,     0,     0,     0,     0,   360,   361,     0,     0,    49,
      50,     0,   673,   362,   363,     0,     0,     0,     0,     0,
      51,     0,     0,    50,   766,     0,     0,     0,     0,     0,
       0,     0,     0,    51,    52,     0,     0,     0,     0,    53,
       0,     0,     0,     0,     0,     0,     0,    52,     0,     0,
       0,     0,    53,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,   364,   365,   366,   367,   368,
       0,    54,   369,   370,    55,   371,   372,   373,   374,   375,
     376,     0,   377,     0,    54,     0,     0,    55,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,    56,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,    56,     0,
       0,     0,     0,    57,    58,    59,    60,    61,    62,    63,
      64,    65,    66,    67,    68,     0,    57,    58,    59,    60,
      61,    62,    63,    64,    65,    66,    67,    68,     0,    48,
       0,     0,     0,     0,    69,    70,    71,     0,    72,    49,
     434,   435,   436,     0,    99,     0,     0,    69,    70,    71,
       0,    72,     0,    50,    49,     0,     0,     0,     0,     0,
       0,     0,     0,    51,     0,     0,     0,     0,    50,     0,
       0,     0,     0,     0,     0,     0,     0,    52,    51,     0,
       0,     0,    53,     0,     0,     0,     0,     0,     0,     0,
       0,     0,    52,     0,     0,     0,     0,    53,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    54,     0,     0,    55,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,    54,
       0,     0,    55,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,    56,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    56,     0,     0,    57,    58,    59,    60,
      61,    62,    63,    64,    65,    66,    67,    68,     0,     0,
       0,    57,    58,    59,    60,    61,    62,    63,    64,    65,
      66,    67,    68,   177,     0,     0,     0,    69,    70,    71,
       0,    72,     0,    49,     0,     0,     0,     0,     0,     0,
     554,     0,    69,    70,    71,     0,    72,    50,     0,     0,
       0,     0,     0,     0,   555,     0,     0,    51,   556,   557,
     558,   559,   560,     0,   561,     0,     0,     0,     0,     0,
       0,    52,   562,     0,     0,     0,    53,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   563,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,    54,     0,
       0,    55,     0,     0,     0,   564,     0,   565,   566,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   567,     0,     0,     0,     0,   568,     0,   569,
       0,     0,    56,     0,     0,     0,     0,     0,     0,   570,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
      57,    58,    59,    60,    61,    62,    63,    64,    65,    66,
      67,    68,     0,     0,     0,     0,     0,     0,     0,   571,
       0,     0,   572,     0,     0,     0,     0,     0,     0,     0,
       0,    69,    70,    71,     0,    72
};

static const yytype_int16 yycheck[] =
{
       2,    16,    13,     5,   220,   128,   130,   327,     6,    11,
      86,    13,   132,   314,    16,   346,    94,    95,    96,   503,
     382,     0,   152,   153,   334,     6,   510,     7,     8,     2,
      60,   144,     5,    28,     0,     6,   337,   131,    11,    14,
      13,   500,    85,   130,   131,   522,    60,    14,    60,    14,
     115,    65,   266,     6,    20,   168,     5,     6,   171,   172,
      11,    96,   798,    53,   103,     3,    19,     3,   447,   208,
     543,   381,   138,    68,     6,   214,    21,    29,    73,    72,
      46,    83,     3,    85,   820,    80,    81,     3,    26,    82,
     666,   130,   127,   223,    64,    97,    47,    96,   118,     3,
      60,   115,    97,   115,    60,    26,    57,   102,   221,   118,
      83,   584,    85,    51,   134,   118,   738,    62,   449,   232,
     113,   136,    96,    74,    97,   134,   239,    78,   130,   131,
      51,   134,    83,   148,   136,   137,   138,   116,   500,   154,
     210,   207,   212,   474,   159,   210,   148,   158,   150,   528,
     116,    82,   154,   155,   156,   115,   118,   159,   124,   115,
     162,   127,   621,   142,   137,   138,   136,   498,   106,   383,
     121,   214,   134,   795,   118,   210,   142,   150,   265,   118,
     210,   757,   155,   156,   211,   106,   400,   214,   118,   162,
     134,   311,     3,   163,   214,   134,   210,   100,   210,   293,
     294,   321,   211,   152,   134,   214,   293,   294,   211,   224,
     180,   335,    28,   211,   167,   138,    96,   170,   229,   539,
     126,   216,   224,   127,   214,   338,   339,   547,    57,   549,
     211,   344,   156,   710,   236,   167,   211,   217,   170,   210,
     353,   354,   701,   544,   211,    57,   211,     0,   335,   211,
     210,   115,    68,   138,   210,   135,   186,    73,   224,   621,
     211,   745,    74,   236,    80,    81,   597,   171,   172,   173,
     571,   581,   211,   239,   132,    11,   160,   161,   118,   118,
     393,    97,   205,   106,   207,   101,   102,   213,    94,   118,
     118,   293,   294,   406,   134,   134,     3,   123,   411,   412,
     123,   377,   160,   161,   130,   134,   134,   118,   114,   168,
     169,   326,   327,    28,   120,   212,   127,   202,   203,   204,
     205,   323,   207,   134,   326,   327,   165,   447,   648,   649,
     214,   342,   210,   335,   106,   697,   114,   165,   212,   701,
     118,   672,    92,    47,   457,   458,   325,   187,   188,   360,
     323,   123,   465,    68,   467,    94,   134,     3,    73,   325,
     171,   172,   173,   694,   211,    80,    81,   214,   118,   119,
     129,   382,   387,    72,    78,   114,   391,    28,   344,    83,
     382,   120,    97,    82,   134,   387,   101,   102,    14,   391,
     111,   118,     4,     5,     6,     7,     8,   118,   214,    96,
     127,    13,   210,   111,   212,   177,   178,   134,   528,   181,
     118,   742,   125,   134,   113,   502,   503,    68,   548,   129,
     751,   211,    73,   510,   214,   211,   134,   747,   214,    80,
      81,   446,   118,    84,   120,   168,   169,   118,    50,   120,
     518,   210,   444,   212,   446,   135,    97,   211,   134,   214,
     214,   102,   783,   134,   211,   127,   211,   214,   582,   214,
     211,    86,   473,   214,   443,   211,   445,   210,   214,   212,
     583,   444,   585,   586,   186,   187,   188,   443,    90,   445,
     211,   605,   133,   214,   804,   211,   211,   211,   214,   500,
     214,    18,    19,   211,   106,   582,   214,   211,   500,   214,
     112,   140,   141,   142,   143,   144,   145,    99,   474,   211,
     623,   727,   214,   211,   627,   190,   214,   211,   605,    56,
     214,   117,   211,   128,   539,   214,   639,   211,   211,     4,
     214,   214,   547,   211,   549,   501,   214,   539,   553,   123,
     152,   153,   154,   211,    85,   547,   214,   549,    48,   211,
     211,   553,   214,   214,   211,   211,    95,   214,   214,   171,
     172,   173,   211,    56,     4,   214,   103,   690,   681,   211,
     211,   211,   214,   214,   214,   688,   123,   273,   274,   126,
     582,   118,   593,   164,   165,   166,   123,   210,   210,   201,
     212,    81,    82,   608,   131,   121,   210,     4,     4,   212,
     210,   138,   139,   605,   212,   217,   608,   731,     4,     4,
     621,   210,   210,   628,   211,   210,    48,   133,   233,   621,
     235,   214,   237,   210,    65,   738,   628,   210,   210,   207,
     189,   597,   182,   648,   649,   210,    96,   750,   131,   752,
     214,   190,    93,     3,   731,   138,   648,   649,   214,    57,
     211,     3,   100,   190,   191,   192,   193,   194,   745,   127,
     197,   198,   664,   200,   201,   202,   203,   204,   205,     6,
     207,   682,   210,   786,   207,   210,     4,     5,     6,     7,
       8,   210,   795,    41,   216,    13,   697,    79,   210,   210,
     701,   664,     3,   174,   807,   697,   180,   163,   127,   701,
     193,   194,   135,   211,   197,   198,   211,   200,   201,   202,
     203,   204,   205,   210,   207,    95,   210,   683,   180,   180,
      96,   103,   210,   106,   118,   208,     4,    78,   343,   731,
     210,     4,   747,     4,     3,   214,   175,    64,   162,   210,
     210,   356,   130,   358,   128,   747,   210,   362,   363,   364,
     365,   366,   367,   368,   369,   370,   371,   372,   373,   374,
     375,   376,    90,     3,     4,     5,     6,     7,     8,   107,
     736,   101,   738,    13,   210,   210,   210,    80,   106,   210,
     210,    80,   210,    80,   112,   101,    71,    27,   211,   804,
       6,     6,     6,     6,     6,   180,   106,    37,   212,   211,
     210,    78,   804,   128,   128,   210,     4,   211,    48,    49,
      50,    51,   211,   211,   211,   176,    56,   210,   181,     6,
      60,   210,   118,   210,   152,   153,   154,   140,   141,   142,
     143,   144,   145,   146,   147,   148,   149,   150,   151,   211,
     211,   116,    27,   171,   172,   173,   519,    87,    88,   666,
      90,    91,   635,   530,   280,   391,    46,   472,   553,   124,
     127,   703,   406,   688,   176,   321,   106,   311,   385,   736,
     571,   340,   112,   201,    21,   115,   198,   198,   697,   265,
     641,   292,   122,   123,    -1,   159,    -1,   290,    -1,   217,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,   137,    -1,    -1,
     140,   141,   142,   143,   144,   145,   146,   147,   148,   149,
     150,   151,   152,   153,   154,    -1,    -1,    -1,     3,     4,
       5,     6,     7,     8,    -1,    -1,    -1,    -1,    13,    -1,
      -1,   171,   172,   173,    -1,   175,    -1,    -1,    -1,    -1,
      -1,    -1,    27,   183,    -1,   185,    -1,    -1,    -1,    -1,
      -1,    -1,    37,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,   201,   202,    48,    49,    50,    51,    -1,    -1,    -1,
     210,    56,    -1,    -1,    -1,    -1,    -1,   217,    -1,    -1,
     595,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    87,    88,    -1,    90,    91,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,   106,    -1,    -1,    -1,    -1,    -1,   112,    -1,    -1,
      -1,    -1,   117,    -1,    -1,    -1,    -1,   122,   123,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,   137,    -1,    -1,   140,   141,   142,   143,   144,
     145,   146,   147,   148,   149,   150,   151,   152,   153,   154,
      -1,    -1,    -1,     3,     4,     5,     6,     7,     8,    -1,
      -1,    -1,    -1,    13,    -1,    -1,   171,   172,   173,    -1,
     175,    -1,    -1,    -1,    -1,    -1,    -1,    27,   183,    -1,
     185,    -1,    -1,    -1,    -1,    -1,    -1,    37,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,   201,   202,    48,    49,
      50,    51,    -1,    -1,    -1,   210,    56,    -1,    -1,    -1,
      -1,    -1,   217,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    87,    88,    -1,
      90,    91,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,   106,    -1,    -1,    -1,
      -1,    -1,   112,    -1,   114,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,   122,   123,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,   137,    -1,    -1,
     140,   141,   142,   143,   144,   145,   146,   147,   148,   149,
     150,   151,   152,   153,   154,    -1,    -1,    -1,     3,     4,
       5,     6,     7,     8,    -1,    -1,    -1,    -1,    13,    -1,
      -1,   171,   172,   173,    -1,   175,    -1,    -1,    -1,    -1,
      -1,    -1,    27,   183,    -1,   185,    -1,    -1,    -1,    -1,
      -1,    -1,    37,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,   201,   202,    48,    49,    50,    51,    -1,    -1,    -1,
     210,    56,    -1,    -1,    -1,    -1,    -1,   217,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    87,    88,    -1,    90,    91,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,   106,    -1,    -1,    -1,    -1,    -1,   112,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,   122,   123,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,   137,    -1,    -1,   140,   141,   142,   143,   144,
     145,   146,   147,   148,   149,   150,   151,   152,   153,   154,
      -1,    -1,    -1,     3,     4,     5,     6,     7,     8,    -1,
      -1,    -1,    -1,    13,    -1,    -1,   171,   172,   173,    -1,
     175,    -1,    -1,    -1,    -1,    -1,    -1,    27,   183,    -1,
     185,    -1,    -1,    -1,    -1,    -1,    -1,    37,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,   201,   202,    48,    49,
      50,    51,    -1,    -1,    -1,   210,    56,    -1,    -1,    -1,
      -1,    -1,   217,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    87,    88,    -1,
      90,    91,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,   106,    -1,    -1,    -1,
      -1,    -1,   112,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,   122,   123,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,   137,    -1,    -1,
     140,   141,   142,   143,   144,   145,   146,   147,   148,   149,
     150,   151,   152,   153,   154,    -1,    -1,    -1,     3,     4,
       5,     6,     7,     8,    -1,    -1,    -1,    -1,    13,    -1,
      -1,   171,   172,   173,     3,   175,    -1,    -1,    -1,    -1,
      -1,    -1,    27,   183,    13,   185,    -1,    -1,    -1,    -1,
      -1,    -1,    37,    -1,    -1,    -1,    -1,    -1,    27,    -1,
      -1,   201,   202,    -1,    49,    50,    51,    -1,    37,    -1,
     210,    56,    -1,    -1,    -1,    -1,    -1,   217,    -1,    -1,
      -1,    -1,    51,    -1,    -1,    -1,    -1,    56,    -1,    -1,
      -1,    60,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    87,    88,    -1,    90,    91,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    88,
      -1,   106,    91,    -1,    -1,    -1,    -1,   112,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,   122,   123,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,   115,    -1,    -1,    -1,
      -1,    -1,   137,   122,    -1,   140,   141,   142,   143,   144,
     145,   146,   147,   148,   149,   150,   151,   152,   153,   154,
      -1,   140,   141,   142,   143,   144,   145,   146,   147,   148,
     149,   150,   151,    -1,    -1,     3,   171,   172,   173,    -1,
     175,    -1,    -1,    -1,    -1,    13,    -1,    -1,   183,    -1,
     185,    -1,   171,   172,   173,    -1,   175,    -1,    -1,    27,
      -1,    -1,    -1,    -1,     9,    -1,   201,   202,    -1,    37,
      -1,    -1,    17,    -1,    -1,   210,    -1,    -1,    -1,    24,
       3,    -1,   217,    51,    29,    -1,    -1,    -1,    56,    -1,
      13,   210,    -1,    -1,    39,    -1,    -1,    42,    43,    -1,
      -1,    -1,    -1,    -1,    27,    -1,    -1,    -1,    -1,    54,
      55,    -1,    -1,    -1,    37,    60,    -1,    -1,    -1,    64,
      88,    -1,    67,    91,    -1,    -1,    -1,    -1,    51,    -1,
      -1,    -1,    -1,    56,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    89,    -1,    -1,    -1,    93,    -1,
      -1,    -1,    -1,    -1,   122,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,   109,    88,    -1,    -1,    91,    -1,
     115,    -1,   140,   141,   142,   143,   144,   145,   146,   147,
     148,   149,   150,   151,    -1,    -1,    -1,    -1,    -1,    56,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,   122,
      -1,    -1,    -1,   171,   172,   173,    -1,   175,    56,    -1,
      -1,    -1,   157,   158,   159,    -1,   184,   140,   141,   142,
     143,   144,   145,   146,   147,   148,   149,   150,   151,     3,
      -1,    -1,    -1,    -1,    -1,    -1,   103,    -1,    -1,    13,
      -1,    -1,   210,    -1,     3,    -1,    -1,    -1,   171,   172,
     173,    -1,   175,    27,    13,   103,   123,    -1,    -1,    -1,
      -1,    -1,    -1,    37,   131,   210,    -1,    -1,    27,    -1,
     215,   138,   139,    -1,    -1,    -1,    -1,    51,    37,    -1,
      -1,    -1,    56,   131,    -1,    -1,    -1,   210,    -1,    -1,
     138,   139,    51,    -1,    -1,    -1,    -1,    56,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    88,    -1,    -1,    91,    -1,    -1,
      -1,    -1,    -1,   190,   191,   192,   193,   194,    -1,    88,
     197,   198,    91,   200,   201,   202,   203,   204,   205,    -1,
     207,    -1,   190,   191,   192,   193,   194,    -1,   122,   197,
     198,    -1,   200,   201,   202,   203,   204,   205,    -1,   207,
      -1,    -1,    -1,   122,    -1,    -1,   140,   141,   142,   143,
     144,   145,   146,   147,   148,   149,   150,   151,    -1,    -1,
      -1,   140,   141,   142,   143,   144,   145,   146,   147,   148,
     149,   150,   151,     3,    -1,    -1,    -1,   171,   172,   173,
      -1,   175,    -1,    13,    -1,     3,    -1,    -1,    -1,    -1,
      -1,    -1,   171,   172,   173,    13,   175,    27,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    37,    -1,    27,
      -1,    -1,    -1,    -1,    -1,    -1,   210,    -1,    -1,    37,
      -1,    51,    -1,   202,    -1,    -1,    56,    -1,    -1,    -1,
      -1,    -1,    -1,    51,    -1,    -1,    -1,    -1,    56,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    19,    -1,    -1,    -1,    88,    -1,
      -1,    91,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      88,    -1,    -1,    91,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    56,   122,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,   122,    -1,    -1,    -1,    -1,    -1,
     140,   141,   142,   143,   144,   145,   146,   147,   148,   149,
     150,   151,   140,   141,   142,   143,   144,   145,   146,   147,
     148,   149,   150,   151,    -1,    -1,    -1,    -1,   103,    -1,
      -1,   171,   172,   173,    -1,   175,     3,    -1,    -1,    -1,
      -1,    -1,    -1,   171,   172,   173,    13,   175,   123,     3,
       4,    -1,    -1,    -1,    -1,   130,   131,    -1,    -1,    13,
      27,    -1,   202,   138,   139,    -1,    -1,    -1,    -1,    -1,
      37,    -1,    -1,    27,   202,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    37,    51,    -1,    -1,    -1,    -1,    56,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    51,    -1,    -1,
      -1,    -1,    56,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,   190,   191,   192,   193,   194,
      -1,    88,   197,   198,    91,   200,   201,   202,   203,   204,
     205,    -1,   207,    -1,    88,    -1,    -1,    91,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,   122,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,   122,    -1,
      -1,    -1,    -1,   140,   141,   142,   143,   144,   145,   146,
     147,   148,   149,   150,   151,    -1,   140,   141,   142,   143,
     144,   145,   146,   147,   148,   149,   150,   151,    -1,     3,
      -1,    -1,    -1,    -1,   171,   172,   173,    -1,   175,    13,
     177,   178,   179,    -1,     3,    -1,    -1,   171,   172,   173,
      -1,   175,    -1,    27,    13,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    37,    -1,    -1,    -1,    -1,    27,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    51,    37,    -1,
      -1,    -1,    56,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    51,    -1,    -1,    -1,    -1,    56,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    88,    -1,    -1,    91,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    88,
      -1,    -1,    91,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,   122,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,   122,    -1,    -1,   140,   141,   142,   143,
     144,   145,   146,   147,   148,   149,   150,   151,    -1,    -1,
      -1,   140,   141,   142,   143,   144,   145,   146,   147,   148,
     149,   150,   151,     3,    -1,    -1,    -1,   171,   172,   173,
      -1,   175,    -1,    13,    -1,    -1,    -1,    -1,    -1,    -1,
      13,    -1,   171,   172,   173,    -1,   175,    27,    -1,    -1,
      -1,    -1,    -1,    -1,    27,    -1,    -1,    37,    31,    32,
      33,    34,    35,    -1,    37,    -1,    -1,    -1,    -1,    -1,
      -1,    51,    45,    -1,    -1,    -1,    56,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    70,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    88,    -1,
      -1,    91,    -1,    -1,    -1,    88,    -1,    90,    91,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,   105,    -1,    -1,    -1,    -1,   110,    -1,   112,
      -1,    -1,   122,    -1,    -1,    -1,    -1,    -1,    -1,   122,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
     140,   141,   142,   143,   144,   145,   146,   147,   148,   149,
     150,   151,    -1,    -1,    -1,    -1,    -1,    -1,    -1,   152,
      -1,    -1,   155,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,   171,   172,   173,    -1,   175
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_int16 yystos[] =
{
       0,     9,    17,    24,    29,    39,    42,    43,    54,    55,
      60,    64,    67,    89,    93,   109,   115,   157,   158,   159,
     210,   215,   219,   220,   221,   222,   226,   228,   230,   233,
     234,   240,   241,   242,   255,   257,   260,   261,   262,   264,
     267,   268,   269,   270,   271,   278,   365,    29,     3,    13,
      27,    37,    51,    56,    88,    91,   122,   140,   141,   142,
     143,   144,   145,   146,   147,   148,   149,   150,   151,   171,
     172,   173,   175,   331,   332,   335,   354,     3,     3,   354,
      72,    82,   113,    96,    96,   100,   126,   292,   353,   354,
      82,   271,   272,   354,    72,    82,   113,    21,    62,     3,
     331,   335,   366,   367,   156,   227,   227,   227,   267,   271,
       7,     8,   217,   231,   346,     0,   213,   371,   115,   223,
     223,    47,    78,    83,   273,   287,    11,   274,   268,     3,
     212,   212,   210,   232,    96,   129,   243,   243,   243,   354,
       3,   235,   354,     6,   210,   340,    14,   279,   125,   129,
     256,   135,    96,   135,   256,   256,   256,   354,   127,   214,
     211,   211,    86,   190,   221,    99,   117,   275,   128,   275,
     269,    57,    74,   293,   275,   270,   287,     3,   331,   332,
     333,   334,   333,   334,     4,     5,     6,    13,    50,    90,
     106,   112,   152,   153,   154,   171,   172,   173,   201,   295,
     296,   297,   298,   336,   337,   338,   339,   340,   341,   342,
     343,   344,   345,   346,     4,   229,   123,   335,   355,   354,
     354,    85,   283,    95,   210,   263,   267,     3,    13,    48,
      49,    50,    87,   123,   137,   183,   185,   201,   202,   210,
     272,   300,   301,   302,   303,   304,   305,   306,   309,   311,
     312,   313,   314,   320,   321,   322,   327,   328,   329,   330,
     331,   336,   280,   294,   299,   300,   265,   266,   335,    48,
     354,     4,   236,   236,   236,   335,   354,   354,   272,   367,
     354,   210,   288,   289,   300,   300,   117,   300,   121,   360,
     361,   362,   293,   212,   212,   140,   141,   142,   143,   144,
     145,   146,   147,   148,   149,   150,   151,   323,   324,   325,
       4,   210,     4,     4,     4,   210,   210,   210,   339,   345,
     211,   214,    48,   133,    96,   127,   210,   210,   263,   300,
     236,   335,   372,    65,   210,   212,   272,   210,   210,   114,
     300,   310,    48,   123,   210,   301,   207,   301,   354,   301,
     271,   300,   308,   118,   134,   211,    19,    56,   103,   123,
     130,   131,   138,   139,   190,   191,   192,   193,   194,   197,
     198,   200,   201,   202,   203,   204,   205,   207,   189,   286,
     182,   210,    96,   281,   282,   214,     3,   127,   332,   358,
     359,   214,   283,   190,    93,   258,   259,   115,   210,   237,
     237,   237,   232,     3,   224,   225,   214,    92,   119,   290,
     165,    57,    57,    64,   136,   163,   180,   363,   362,   360,
     334,   334,   298,   323,   326,   211,     6,   211,     6,   211,
     297,   354,     3,   267,   177,   178,   179,   244,   245,   246,
     253,   335,   372,   127,   100,   211,   214,   210,   211,   279,
     202,   331,   333,   323,   300,   300,   310,    94,   114,   120,
     272,   300,   123,   294,   211,   214,   211,   214,   300,   300,
     301,   301,   103,   130,   210,   272,   106,   123,   301,   301,
     301,   301,   301,   301,   301,   301,   301,   301,   301,   301,
     301,   301,   301,   340,   210,    79,   315,   211,   279,     3,
     184,   210,   272,   313,   331,   347,   348,   349,   351,   352,
     354,   368,   283,   299,     4,   335,   266,   300,    41,   210,
       3,    26,    51,   106,   238,   239,   283,   216,   210,   211,
     214,   289,     3,   291,   174,   300,   300,   180,   163,   132,
     160,   161,   364,   127,   135,   211,   211,   210,    95,   210,
     180,   180,   211,   214,    13,    27,    31,    32,    33,    34,
      35,    37,    45,    70,    88,    90,    91,   105,   110,   112,
     122,   152,   155,   247,   211,   267,   354,   267,   335,   296,
     294,   210,   212,    96,   127,   111,    94,   120,   300,   300,
     208,   300,   123,   130,   300,   118,   301,   210,   272,   294,
     106,   208,    78,   210,   294,   212,   348,    65,   127,   356,
     357,   358,   357,    28,    68,    73,    80,    81,    97,   102,
     369,   214,   357,   186,   187,   188,   276,   277,   256,   238,
       4,     4,   235,     4,   211,   214,   296,   225,     3,   175,
      64,   372,   162,   247,   323,   372,   236,   372,   210,   210,
     245,   210,   210,   249,   210,   210,   210,   248,   323,   326,
     106,   123,   177,   178,   181,   250,   251,   252,   254,   211,
     211,   211,   279,   202,   331,   333,   300,   247,   300,   300,
     120,   111,   130,   210,   272,   301,   294,   211,   128,   107,
     316,   211,   333,   216,   210,   350,   335,   101,    80,    80,
      80,   101,   348,   300,    71,   284,   300,   335,   211,    26,
      51,   239,   211,   300,   364,   211,   211,   211,   372,   372,
       6,     6,     6,     6,     6,   106,   180,   354,   252,   254,
     294,   212,   211,   211,   120,   300,   210,   272,   210,   307,
     211,   288,   128,   287,   294,   211,   214,   210,   349,   348,
     277,   128,   186,     4,   235,   165,   211,   211,   211,   211,
     214,   211,   211,   211,   263,   211,   202,   331,   333,   307,
     300,   308,   211,   214,   211,   294,   164,   165,   166,   317,
     318,   211,   357,   210,   372,    84,   133,   300,   294,   300,
     176,   254,     6,   211,   211,   210,   211,     6,    19,   167,
     170,   319,   294,   211,   210,   300,   370,    53,   285,   211,
     308,   168,   169,   319,   168,   169,   211,   372,   300,   211,
     118,   211,   319
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_int16 yyr1[] =
{
       0,   218,   219,   220,   220,   221,   221,   221,   221,   221,
     222,   222,   222,   222,   222,   222,   222,   222,   222,   222,
     222,   223,   223,   224,   224,   225,   225,   226,   226,   226,
     227,   227,   228,   229,   230,   231,   231,   232,   232,   233,
     234,   234,   235,   236,   237,   237,   237,   238,   238,   238,
     238,   238,   238,   239,   239,   240,   240,   241,   241,   241,
     242,   242,   242,   242,   242,   243,   243,   244,   244,   245,
     245,   246,   247,   247,   247,   247,   247,   247,   247,   247,
     247,   247,   247,   247,   247,   247,   247,   247,   247,   247,
     247,   247,   247,   248,   248,   249,   249,   249,   250,   250,
     251,   251,   251,   251,   252,   252,   252,   252,   253,   253,
     253,   254,   255,   255,   255,   255,   256,   256,   257,   258,
     259,   260,   261,   262,   262,   262,   263,   263,   264,   265,
     265,   266,   267,   267,   268,   268,   269,   269,   270,   270,
     271,   271,   272,   273,   273,   274,   275,   275,   276,   276,
     276,   276,   276,   277,   277,   278,   279,   279,   280,   281,
     281,   282,   283,   283,   284,   284,   285,   285,   286,   286,
     287,   287,   288,   288,   289,   290,   290,   290,   291,   291,
     292,   292,   292,   293,   293,   293,   293,   293,   293,   293,
     294,   294,   295,   295,   296,   296,   297,   297,   298,   298,
     298,   299,   300,   300,   300,   300,   300,   301,   301,   301,
     301,   301,   301,   301,   301,   301,   301,   301,   301,   302,
     302,   302,   303,   303,   303,   303,   303,   303,   304,   304,
     304,   304,   304,   304,   304,   304,   304,   304,   304,   305,
     305,   306,   306,   306,   306,   306,   306,   306,   306,   307,
     307,   308,   308,   309,   309,   309,   309,   310,   310,   311,
     311,   312,   312,   312,   312,   312,   312,   312,   313,   313,
     313,   313,   313,   313,   314,   315,   315,   316,   316,   317,
     317,   317,   318,   318,   318,   319,   319,   319,   319,   319,
     320,   321,   322,   323,   323,   323,   323,   323,   323,   324,
     324,   324,   324,   324,   324,   325,   325,   326,   327,   328,
     329,   330,   330,   330,   330,   330,   330,   330,   330,   330,
     330,   330,   330,   331,   331,   331,   331,   331,   331,   331,
     331,   331,   331,   331,   331,   331,   331,   331,   331,   331,
     331,   331,   331,   331,   332,   332,   332,   333,   333,   334,
     334,   335,   335,   335,   336,   336,   336,   336,   336,   336,
     336,   336,   336,   337,   338,   338,   339,   339,   340,   341,
     342,   342,   342,   343,   343,   343,   343,   344,   344,   344,
     344,   345,   345,   345,   345,   346,   346,   346,   347,   347,
     348,   348,   348,   349,   349,   349,   349,   350,   350,   351,
     351,   352,   353,   354,   354,   354,   354,   354,   355,   355,
     356,   356,   357,   357,   358,   358,   358,   358,   359,   359,
     360,   360,   361,   361,   362,   362,   363,   363,   363,   363,
     364,   364,   364,   365,   366,   366,   367,   368,   368,   368,
     369,   369,   369,   369,   369,   369,   369,   369,   369,   369,
     370,   371,   371,   372,   372
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     2,     1,     3,     2,     2,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     5,     0,     1,     3,     1,     4,     2,     2,     2,
       1,     0,     4,     1,     6,     2,     0,     3,     0,     3,
       7,     6,     1,     1,     4,     3,     0,     4,     2,     4,
       2,     3,     1,     2,     2,     5,     5,     2,     3,     2,
       8,     7,     6,     9,     7,     3,     0,     1,     3,     1,
       1,     3,     1,     1,     4,     4,     1,     1,     2,     1,
       1,     1,     1,     1,     2,     2,     1,     1,     1,     1,
       2,     1,     4,     3,     0,     5,     3,     0,     1,     0,
       1,     2,     1,     2,     2,     1,     1,     2,     5,     4,
       6,     3,     4,     4,     3,     4,     2,     0,     5,     1,
       4,     4,     2,     8,     4,     7,     3,     0,     5,     1,
       3,     3,     4,     5,     1,     3,     1,     3,     1,     1,
       3,     3,     1,     2,     2,     2,     1,     0,     4,     4,
       2,     2,     0,     1,     1,     8,     1,     0,     1,     1,
       0,     2,     2,     0,     4,     0,     2,     0,     6,     0,
       3,     0,     1,     3,     3,     1,     1,     0,     0,     2,
       2,     4,     0,     2,     2,     4,     2,     4,     8,     0,
       1,     3,     1,     0,     1,     3,     1,     6,     1,     2,
       2,     2,     1,     1,     1,     1,     1,     3,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     2,     2,     2,     2,     2,     3,     4,     1,     3,
       3,     3,     3,     3,     3,     3,     4,     3,     3,     3,
       3,     5,     6,     3,     4,     5,     6,     7,     8,     3,
       5,     3,     3,     4,     6,     3,     5,     4,     5,     2,
       3,     3,     3,     3,     3,     3,     3,     3,     3,     5,
       5,     7,     3,     5,     3,     6,     0,     3,     0,     2,
       5,     0,     1,     1,     1,     2,     2,     2,     2,     1,
       6,     2,     6,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     3,     4,     4,
       5,     1,     3,     1,     3,     1,     5,     7,     5,     7,
       3,     5,     7,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       2,     1,     3,     2,     1,     3,     4,     2,     1,     3,
       4,     2,     3,     3,     2,     1,     1,     1,     1,     3,
       1,     1,     3,     1,     2,     2,     5,     3,     5,     1,
       3,     2,     1,     1,     3,     3,     5,     5,     1,     0,
       1,     5,     1,     0,     2,     2,     1,     1,     1,     0,
       1,     0,     1,     2,     3,     5,     1,     3,     1,     2,
       2,     1,     0,     2,     1,     3,     3,     4,     6,     8,
       1,     2,     1,     2,     1,     2,     1,     1,     1,     0,
       1,     1,     0,     1,     3
};


enum { YYENOMEM = -2 };

#define yyerrok         (yyerrstatus = 0)
#define yyclearin       (yychar = SQL_HSQL_EMPTY)

#define YYACCEPT        goto yyacceptlab
#define YYABORT         goto yyabortlab
#define YYERROR         goto yyerrorlab
#define YYNOMEM         goto yyexhaustedlab


#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)                                    \
  do                                                              \
    if (yychar == SQL_HSQL_EMPTY)                                        \
      {                                                           \
        yychar = (Token);                                         \
        yylval = (Value);                                         \
        YYPOPSTACK (yylen);                                       \
        yystate = *yyssp;                                         \
        goto yybackup;                                            \
      }                                                           \
    else                                                          \
      {                                                           \
        yyerror (&yylloc, result, scanner, YY_("syntax error: cannot back up")); \
        YYERROR;                                                  \
      }                                                           \
  while (0)

/* Backward compatibility with an undocumented macro.
   Use SQL_HSQL_error or SQL_HSQL_UNDEF. */
#define YYERRCODE SQL_HSQL_UNDEF

/* YYLLOC_DEFAULT -- Set CURRENT to span from RHS[1] to RHS[N].
   If N is 0, then set CURRENT to the empty location which ends
   the previous symbol: RHS[0] (always defined).  */

#ifndef YYLLOC_DEFAULT
# define YYLLOC_DEFAULT(Current, Rhs, N)                                \
    do                                                                  \
      if (N)                                                            \
        {                                                               \
          (Current).first_line   = YYRHSLOC (Rhs, 1).first_line;        \
          (Current).first_column = YYRHSLOC (Rhs, 1).first_column;      \
          (Current).last_line    = YYRHSLOC (Rhs, N).last_line;         \
          (Current).last_column  = YYRHSLOC (Rhs, N).last_column;       \
        }                                                               \
      else                                                              \
        {                                                               \
          (Current).first_line   = (Current).last_line   =              \
            YYRHSLOC (Rhs, 0).last_line;                                \
          (Current).first_column = (Current).last_column =              \
            YYRHSLOC (Rhs, 0).last_column;                              \
        }                                                               \
    while (0)
#endif

#define YYRHSLOC(Rhs, K) ((Rhs)[K])


/* Enable debugging if requested.  */
#if HSQL_DEBUG

# ifndef YYFPRINTF
#  include <stdio.h> /* INFRINGES ON USER NAME SPACE */
#  define YYFPRINTF fprintf
# endif

# define YYDPRINTF(Args)                        \
do {                                            \
  if (yydebug)                                  \
    YYFPRINTF Args;                             \
} while (0)


/* YYLOCATION_PRINT -- Print the location on the stream.
   This macro was not mandated originally: define only if we know
   we won't break user code: when these are the locations we know.  */

# ifndef YYLOCATION_PRINT

#  if defined YY_LOCATION_PRINT

   /* Temporary convenience wrapper in case some people defined the
      undocumented and private YY_LOCATION_PRINT macros.  */
#   define YYLOCATION_PRINT(File, Loc)  YY_LOCATION_PRINT(File, *(Loc))

#  elif defined HSQL_LTYPE_IS_TRIVIAL && HSQL_LTYPE_IS_TRIVIAL

/* Print *YYLOCP on YYO.  Private, do not rely on its existence. */

YY_ATTRIBUTE_UNUSED
static int
yy_location_print_ (FILE *yyo, YYLTYPE const * const yylocp)
{
  int res = 0;
  int end_col = 0 != yylocp->last_column ? yylocp->last_column - 1 : 0;
  if (0 <= yylocp->first_line)
    {
      res += YYFPRINTF (yyo, "%d", yylocp->first_line);
      if (0 <= yylocp->first_column)
        res += YYFPRINTF (yyo, ".%d", yylocp->first_column);
    }
  if (0 <= yylocp->last_line)
    {
      if (yylocp->first_line < yylocp->last_line)
        {
          res += YYFPRINTF (yyo, "-%d", yylocp->last_line);
          if (0 <= end_col)
            res += YYFPRINTF (yyo, ".%d", end_col);
        }
      else if (0 <= end_col && yylocp->first_column < end_col)
        res += YYFPRINTF (yyo, "-%d", end_col);
    }
  return res;
}

#   define YYLOCATION_PRINT  yy_location_print_

    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT(File, Loc)  YYLOCATION_PRINT(File, &(Loc))

#  else

#   define YYLOCATION_PRINT(File, Loc) ((void) 0)
    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT  YYLOCATION_PRINT

#  endif
# endif /* !defined YYLOCATION_PRINT */


# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)                    \
do {                                                                      \
  if (yydebug)                                                            \
    {                                                                     \
      YYFPRINTF (stderr, "%s ", Title);                                   \
      yy_symbol_print (stderr,                                            \
                  Kind, Value, Location, result, scanner); \
      YYFPRINTF (stderr, "\n");                                           \
    }                                                                     \
} while (0)


/*-----------------------------------.
| Print this symbol's value on YYO.  |
`-----------------------------------*/

static void
yy_symbol_value_print (FILE *yyo,
                       yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp, hsql::SQLParserResult* result, yyscan_t scanner)
{
  FILE *yyoutput = yyo;
  YY_USE (yyoutput);
  YY_USE (yylocationp);
  YY_USE (result);
  YY_USE (scanner);
  if (!yyvaluep)
    return;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}


/*---------------------------.
| Print this symbol on YYO.  |
`---------------------------*/

static void
yy_symbol_print (FILE *yyo,
                 yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp, hsql::SQLParserResult* result, yyscan_t scanner)
{
  YYFPRINTF (yyo, "%s %s (",
             yykind < YYNTOKENS ? "token" : "nterm", yysymbol_name (yykind));

  YYLOCATION_PRINT (yyo, yylocationp);
  YYFPRINTF (yyo, ": ");
  yy_symbol_value_print (yyo, yykind, yyvaluep, yylocationp, result, scanner);
  YYFPRINTF (yyo, ")");
}

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

static void
yy_stack_print (yy_state_t *yybottom, yy_state_t *yytop)
{
  YYFPRINTF (stderr, "Stack now");
  for (; yybottom <= yytop; yybottom++)
    {
      int yybot = *yybottom;
      YYFPRINTF (stderr, " %d", yybot);
    }
  YYFPRINTF (stderr, "\n");
}

# define YY_STACK_PRINT(Bottom, Top)                            \
do {                                                            \
  if (yydebug)                                                  \
    yy_stack_print ((Bottom), (Top));                           \
} while (0)


/*------------------------------------------------.
| Report that the YYRULE is going to be reduced.  |
`------------------------------------------------*/

static void
yy_reduce_print (yy_state_t *yyssp, YYSTYPE *yyvsp, YYLTYPE *yylsp,
                 int yyrule, hsql::SQLParserResult* result, yyscan_t scanner)
{
  int yylno = yyrline[yyrule];
  int yynrhs = yyr2[yyrule];
  int yyi;
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %d):\n",
             yyrule - 1, yylno);
  /* The symbols being reduced.  */
  for (yyi = 0; yyi < yynrhs; yyi++)
    {
      YYFPRINTF (stderr, "   $%d = ", yyi + 1);
      yy_symbol_print (stderr,
                       YY_ACCESSING_SYMBOL (+yyssp[yyi + 1 - yynrhs]),
                       &yyvsp[(yyi + 1) - (yynrhs)],
                       &(yylsp[(yyi + 1) - (yynrhs)]), result, scanner);
      YYFPRINTF (stderr, "\n");
    }
}

# define YY_REDUCE_PRINT(Rule)          \
do {                                    \
  if (yydebug)                          \
    yy_reduce_print (yyssp, yyvsp, yylsp, Rule, result, scanner); \
} while (0)

/* Nonzero means print parse trace.  It is left uninitialized so that
   multiple parsers can coexist.  */
int yydebug;
#else /* !HSQL_DEBUG */
# define YYDPRINTF(Args) ((void) 0)
# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)
# define YY_STACK_PRINT(Bottom, Top)
# define YY_REDUCE_PRINT(Rule)
#endif /* !HSQL_DEBUG */


/* YYINITDEPTH -- initial size of the parser's stacks.  */
#ifndef YYINITDEPTH
# define YYINITDEPTH 200
#endif

/* YYMAXDEPTH -- maximum size the stacks can grow to (effective only
   if the built-in stack extension method is used).

   Do not make this value too large; the results are undefined if
   YYSTACK_ALLOC_MAXIMUM < YYSTACK_BYTES (YYMAXDEPTH)
   evaluated with infinite-precision integer arithmetic.  */

#ifndef YYMAXDEPTH
# define YYMAXDEPTH 10000
#endif


/* Context of a parse error.  */
typedef struct
{
  yy_state_t *yyssp;
  yysymbol_kind_t yytoken;
  YYLTYPE *yylloc;
} yypcontext_t;

/* Put in YYARG at most YYARGN of the expected tokens given the
   current YYCTX, and return the number of tokens stored in YYARG.  If
   YYARG is null, return the number of expected tokens (guaranteed to
   be less than YYNTOKENS).  Return YYENOMEM on memory exhaustion.
   Return 0 if there are more than YYARGN expected tokens, yet fill
   YYARG up to YYARGN. */
static int
yypcontext_expected_tokens (const yypcontext_t *yyctx,
                            yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
  int yycount = 0;
  int yyn = yypact[+*yyctx->yyssp];
  if (!yypact_value_is_default (yyn))
    {
      /* Start YYX at -YYN if negative to avoid negative indexes in
         YYCHECK.  In other words, skip the first -YYN actions for
         this state because they are default actions.  */
      int yyxbegin = yyn < 0 ? -yyn : 0;
      /* Stay within bounds of both yycheck and yytname.  */
      int yychecklim = YYLAST - yyn + 1;
      int yyxend = yychecklim < YYNTOKENS ? yychecklim : YYNTOKENS;
      int yyx;
      for (yyx = yyxbegin; yyx < yyxend; ++yyx)
        if (yycheck[yyx + yyn] == yyx && yyx != YYSYMBOL_YYerror
            && !yytable_value_is_error (yytable[yyx + yyn]))
          {
            if (!yyarg)
              ++yycount;
            else if (yycount == yyargn)
              return 0;
            else
              yyarg[yycount++] = YY_CAST (yysymbol_kind_t, yyx);
          }
    }
  if (yyarg && yycount == 0 && 0 < yyargn)
    yyarg[0] = YYSYMBOL_YYEMPTY;
  return yycount;
}




#ifndef yystrlen
# if defined __GLIBC__ && defined _STRING_H
#  define yystrlen(S) (YY_CAST (YYPTRDIFF_T, strlen (S)))
# else
/* Return the length of YYSTR.  */
static YYPTRDIFF_T
yystrlen (const char *yystr)
{
  YYPTRDIFF_T yylen;
  for (yylen = 0; yystr[yylen]; yylen++)
    continue;
  return yylen;
}
# endif
#endif

#ifndef yystpcpy
# if defined __GLIBC__ && defined _STRING_H && defined _GNU_SOURCE
#  define yystpcpy stpcpy
# else
/* Copy YYSRC to YYDEST, returning the address of the terminating '\0' in
   YYDEST.  */
static char *
yystpcpy (char *yydest, const char *yysrc)
{
  char *yyd = yydest;
  const char *yys = yysrc;

  while ((*yyd++ = *yys++) != '\0')
    continue;

  return yyd - 1;
}
# endif
#endif

#ifndef yytnamerr
/* Copy to YYRES the contents of YYSTR after stripping away unnecessary
   quotes and backslashes, so that it's suitable for yyerror.  The
   heuristic is that double-quoting is unnecessary unless the string
   contains an apostrophe, a comma, or backslash (other than
   backslash-backslash).  YYSTR is taken from yytname.  If YYRES is
   null, do not copy; instead, return the length of what the result
   would have been.  */
static YYPTRDIFF_T
yytnamerr (char *yyres, const char *yystr)
{
  if (*yystr == '"')
    {
      YYPTRDIFF_T yyn = 0;
      char const *yyp = yystr;
      for (;;)
        switch (*++yyp)
          {
          case '\'':
          case ',':
            goto do_not_strip_quotes;

          case '\\':
            if (*++yyp != '\\')
              goto do_not_strip_quotes;
            else
              goto append;

          append:
          default:
            if (yyres)
              yyres[yyn] = *yyp;
            yyn++;
            break;

          case '"':
            if (yyres)
              yyres[yyn] = '\0';
            return yyn;
          }
    do_not_strip_quotes: ;
    }

  if (yyres)
    return yystpcpy (yyres, yystr) - yyres;
  else
    return yystrlen (yystr);
}
#endif


static int
yy_syntax_error_arguments (const yypcontext_t *yyctx,
                           yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
  int yycount = 0;
  /* There are many possibilities here to consider:
     - If this state is a consistent state with a default action, then
       the only way this function was invoked is if the default action
       is an error action.  In that case, don't check for expected
       tokens because there are none.
     - The only way there can be no lookahead present (in yychar) is if
       this state is a consistent state with a default action.  Thus,
       detecting the absence of a lookahead is sufficient to determine
       that there is no unexpected or expected token to report.  In that
       case, just report a simple "syntax error".
     - Don't assume there isn't a lookahead just because this state is a
       consistent state with a default action.  There might have been a
       previous inconsistent state, consistent state with a non-default
       action, or user semantic action that manipulated yychar.
     - Of course, the expected token list depends on states to have
       correct lookahead information, and it depends on the parser not
       to perform extra reductions after fetching a lookahead from the
       scanner and before detecting a syntax error.  Thus, state merging
       (from LALR or IELR) and default reductions corrupt the expected
       token list.  However, the list is correct for canonical LR with
       one exception: it will still contain any token that will not be
       accepted due to an error action in a later state.
  */
  if (yyctx->yytoken != YYSYMBOL_YYEMPTY)
    {
      int yyn;
      if (yyarg)
        yyarg[yycount] = yyctx->yytoken;
      ++yycount;
      yyn = yypcontext_expected_tokens (yyctx,
                                        yyarg ? yyarg + 1 : yyarg, yyargn - 1);
      if (yyn == YYENOMEM)
        return YYENOMEM;
      else
        yycount += yyn;
    }
  return yycount;
}

/* Copy into *YYMSG, which is of size *YYMSG_ALLOC, an error message
   about the unexpected token YYTOKEN for the state stack whose top is
   YYSSP.

   Return 0 if *YYMSG was successfully written.  Return -1 if *YYMSG is
   not large enough to hold the message.  In that case, also set
   *YYMSG_ALLOC to the required number of bytes.  Return YYENOMEM if the
   required number of bytes is too large to store.  */
static int
yysyntax_error (YYPTRDIFF_T *yymsg_alloc, char **yymsg,
                const yypcontext_t *yyctx)
{
  enum { YYARGS_MAX = 5 };
  /* Internationalized format string. */
  const char *yyformat = YY_NULLPTR;
  /* Arguments of yyformat: reported tokens (one for the "unexpected",
     one per "expected"). */
  yysymbol_kind_t yyarg[YYARGS_MAX];
  /* Cumulated lengths of YYARG.  */
  YYPTRDIFF_T yysize = 0;

  /* Actual size of YYARG. */
  int yycount = yy_syntax_error_arguments (yyctx, yyarg, YYARGS_MAX);
  if (yycount == YYENOMEM)
    return YYENOMEM;

  switch (yycount)
    {
#define YYCASE_(N, S)                       \
      case N:                               \
        yyformat = S;                       \
        break
    default: /* Avoid compiler warnings. */
      YYCASE_(0, YY_("syntax error"));
      YYCASE_(1, YY_("syntax error, unexpected %s"));
      YYCASE_(2, YY_("syntax error, unexpected %s, expecting %s"));
      YYCASE_(3, YY_("syntax error, unexpected %s, expecting %s or %s"));
      YYCASE_(4, YY_("syntax error, unexpected %s, expecting %s or %s or %s"));
      YYCASE_(5, YY_("syntax error, unexpected %s, expecting %s or %s or %s or %s"));
#undef YYCASE_
    }

  /* Compute error message size.  Don't count the "%s"s, but reserve
     room for the terminator.  */
  yysize = yystrlen (yyformat) - 2 * yycount + 1;
  {
    int yyi;
    for (yyi = 0; yyi < yycount; ++yyi)
      {
        YYPTRDIFF_T yysize1
          = yysize + yytnamerr (YY_NULLPTR, yytname[yyarg[yyi]]);
        if (yysize <= yysize1 && yysize1 <= YYSTACK_ALLOC_MAXIMUM)
          yysize = yysize1;
        else
          return YYENOMEM;
      }
  }

  if (*yymsg_alloc < yysize)
    {
      *yymsg_alloc = 2 * yysize;
      if (! (yysize <= *yymsg_alloc
             && *yymsg_alloc <= YYSTACK_ALLOC_MAXIMUM))
        *yymsg_alloc = YYSTACK_ALLOC_MAXIMUM;
      return -1;
    }

  /* Avoid sprintf, as that infringes on the user's name space.
     Don't have undefined behavior even if the translation
     produced a string with the wrong number of "%s"s.  */
  {
    char *yyp = *yymsg;
    int yyi = 0;
    while ((*yyp = *yyformat) != '\0')
      if (*yyp == '%' && yyformat[1] == 's' && yyi < yycount)
        {
          yyp += yytnamerr (yyp, yytname[yyarg[yyi++]]);
          yyformat += 2;
        }
      else
        {
          ++yyp;
          ++yyformat;
        }
  }
  return 0;
}


/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

static void
yydestruct (const char *yymsg,
            yysymbol_kind_t yykind, YYSTYPE *yyvaluep, YYLTYPE *yylocationp, hsql::SQLParserResult* result, yyscan_t scanner)
{
  YY_USE (yyvaluep);
  YY_USE (yylocationp);
  YY_USE (result);
  YY_USE (scanner);
  if (!yymsg)
    yymsg = "Deleting";
  YY_SYMBOL_PRINT (yymsg, yykind, yyvaluep, yylocationp);

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  switch (yykind)
    {
    case YYSYMBOL_IDENTIFIER: /* IDENTIFIER  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 2722 "bison_parser.cpp"
        break;

    case YYSYMBOL_STRING: /* STRING  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 2728 "bison_parser.cpp"
        break;

    case YYSYMBOL_FLOATVAL: /* FLOATVAL  */
#line 324 "bison_parser.y"
            { }
#line 2734 "bison_parser.cpp"
        break;

    case YYSYMBOL_INTVAL: /* INTVAL  */
#line 324 "bison_parser.y"
            { }
#line 2740 "bison_parser.cpp"
        break;

    case YYSYMBOL_DOLLAR_PARAM: /* DOLLAR_PARAM  */
#line 324 "bison_parser.y"
            { }
#line 2746 "bison_parser.cpp"
        break;

    case YYSYMBOL_NAMED_PARAM: /* NAMED_PARAM  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 2752 "bison_parser.cpp"
        break;

    case YYSYMBOL_statement_list: /* statement_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).stmt_vec)) {
    for (auto ptr : *(((*yyvaluep).stmt_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).stmt_vec));
}
#line 2765 "bison_parser.cpp"
        break;

    case YYSYMBOL_statement: /* statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).statement)); }
#line 2771 "bison_parser.cpp"
        break;

    case YYSYMBOL_preparable_statement: /* preparable_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).statement)); }
#line 2777 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_hints: /* opt_hints  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 2790 "bison_parser.cpp"
        break;

    case YYSYMBOL_hint_list: /* hint_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 2803 "bison_parser.cpp"
        break;

    case YYSYMBOL_hint: /* hint  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 2809 "bison_parser.cpp"
        break;

    case YYSYMBOL_transaction_statement: /* transaction_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).transaction_stmt)); }
#line 2815 "bison_parser.cpp"
        break;

    case YYSYMBOL_prepare_statement: /* prepare_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).prep_stmt)); }
#line 2821 "bison_parser.cpp"
        break;

    case YYSYMBOL_prepare_target_query: /* prepare_target_query  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 2827 "bison_parser.cpp"
        break;

    case YYSYMBOL_odbc_call_statement: /* odbc_call_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).exec_stmt)); }
#line 2833 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_odbc_return: /* opt_odbc_return  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 2839 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_call_args: /* opt_call_args  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 2852 "bison_parser.cpp"
        break;

    case YYSYMBOL_execute_statement: /* execute_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).exec_stmt)); }
#line 2858 "bison_parser.cpp"
        break;

    case YYSYMBOL_import_statement: /* import_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).import_stmt)); }
#line 2864 "bison_parser.cpp"
        break;

    case YYSYMBOL_file_type: /* file_type  */
#line 324 "bison_parser.y"
            { }
#line 2870 "bison_parser.cpp"
        break;

    case YYSYMBOL_file_path: /* file_path  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 2876 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_import_export_options: /* opt_import_export_options  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).import_export_option_t)); }
#line 2882 "bison_parser.cpp"
        break;

    case YYSYMBOL_import_export_options: /* import_export_options  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).import_export_option_t)); }
#line 2888 "bison_parser.cpp"
        break;

    case YYSYMBOL_csv_option: /* csv_option  */
#line 351 "bison_parser.y"
            {
  free(((*yyvaluep).csv_option_t)->second);
  delete (((*yyvaluep).csv_option_t));
}
#line 2897 "bison_parser.cpp"
        break;

    case YYSYMBOL_export_statement: /* export_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).export_stmt)); }
#line 2903 "bison_parser.cpp"
        break;

    case YYSYMBOL_show_statement: /* show_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).show_stmt)); }
#line 2909 "bison_parser.cpp"
        break;

    case YYSYMBOL_create_statement: /* create_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).create_stmt)); }
#line 2915 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_not_exists: /* opt_not_exists  */
#line 324 "bison_parser.y"
            { }
#line 2921 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_elem_commalist: /* table_elem_commalist  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).table_element_vec)) {
    for (auto ptr : *(((*yyvaluep).table_element_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).table_element_vec));
}
#line 2934 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_elem: /* table_elem  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table_element_t)); }
#line 2940 "bison_parser.cpp"
        break;

    case YYSYMBOL_column_def: /* column_def  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).column_t)); }
#line 2946 "bison_parser.cpp"
        break;

    case YYSYMBOL_column_type: /* column_type  */
#line 324 "bison_parser.y"
            { }
#line 2952 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_time_precision: /* opt_time_precision  */
#line 324 "bison_parser.y"
            { }
#line 2958 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_decimal_specification: /* opt_decimal_specification  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).ival_pair)); }
#line 2964 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_column_constraints: /* opt_column_constraints  */
#line 355 "bison_parser.y"
            {
  // ColumnConstraints owns heap-allocated members (constraints, references).
  // The happy path transfers those pointers into a ColumnDefinition and then
  // deletes the wrapper; bison only reaches this destructor on parse error,
  // when the inner pointers are still owned by the wrapper and must be
  // released here to avoid leaks.
  if (((*yyvaluep).column_constraints_t)) {
    delete ((*yyvaluep).column_constraints_t)->constraints;
    if (((*yyvaluep).column_constraints_t)->references) {
      for (auto ptr : *(((*yyvaluep).column_constraints_t)->references)) {
        delete ptr;
      }
    }
    delete ((*yyvaluep).column_constraints_t)->references;
  }
  delete (((*yyvaluep).column_constraints_t));
}
#line 2986 "bison_parser.cpp"
        break;

    case YYSYMBOL_column_constraints: /* column_constraints  */
#line 355 "bison_parser.y"
            {
  // ColumnConstraints owns heap-allocated members (constraints, references).
  // The happy path transfers those pointers into a ColumnDefinition and then
  // deletes the wrapper; bison only reaches this destructor on parse error,
  // when the inner pointers are still owned by the wrapper and must be
  // released here to avoid leaks.
  if (((*yyvaluep).column_constraints_t)) {
    delete ((*yyvaluep).column_constraints_t)->constraints;
    if (((*yyvaluep).column_constraints_t)->references) {
      for (auto ptr : *(((*yyvaluep).column_constraints_t)->references)) {
        delete ptr;
      }
    }
    delete ((*yyvaluep).column_constraints_t)->references;
  }
  delete (((*yyvaluep).column_constraints_t));
}
#line 3008 "bison_parser.cpp"
        break;

    case YYSYMBOL_column_constraint: /* column_constraint  */
#line 324 "bison_parser.y"
            { }
#line 3014 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_constraint: /* table_constraint  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table_constraint_t)); }
#line 3020 "bison_parser.cpp"
        break;

    case YYSYMBOL_references_spec: /* references_spec  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).references_spec_t)); }
#line 3026 "bison_parser.cpp"
        break;

    case YYSYMBOL_drop_statement: /* drop_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).drop_stmt)); }
#line 3032 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_exists: /* opt_exists  */
#line 324 "bison_parser.y"
            { }
#line 3038 "bison_parser.cpp"
        break;

    case YYSYMBOL_alter_statement: /* alter_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alter_stmt)); }
#line 3044 "bison_parser.cpp"
        break;

    case YYSYMBOL_alter_action: /* alter_action  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alter_action_t)); }
#line 3050 "bison_parser.cpp"
        break;

    case YYSYMBOL_drop_action: /* drop_action  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).drop_action_t)); }
#line 3056 "bison_parser.cpp"
        break;

    case YYSYMBOL_delete_statement: /* delete_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).delete_stmt)); }
#line 3062 "bison_parser.cpp"
        break;

    case YYSYMBOL_truncate_statement: /* truncate_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).delete_stmt)); }
#line 3068 "bison_parser.cpp"
        break;

    case YYSYMBOL_insert_statement: /* insert_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).insert_stmt)); }
#line 3074 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_column_list: /* opt_column_list  */
#line 334 "bison_parser.y"
            {
  if (((*yyvaluep).str_vec)) {
    for (auto ptr : *(((*yyvaluep).str_vec))) {
      free(ptr);
    }
  }
  delete (((*yyvaluep).str_vec));
}
#line 3087 "bison_parser.cpp"
        break;

    case YYSYMBOL_update_statement: /* update_statement  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).update_stmt)); }
#line 3093 "bison_parser.cpp"
        break;

    case YYSYMBOL_update_clause_commalist: /* update_clause_commalist  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).update_vec)) {
    for (auto ptr : *(((*yyvaluep).update_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).update_vec));
}
#line 3106 "bison_parser.cpp"
        break;

    case YYSYMBOL_update_clause: /* update_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).update_t)); }
#line 3112 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_expression: /* query_expression  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).select_stmt)); }
#line 3118 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_expression_body: /* query_expression_body  */
#line 333 "bison_parser.y"
            { delete ((*yyvaluep).query_body_t).head; }
#line 3124 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_term: /* query_term  */
#line 333 "bison_parser.y"
            { delete ((*yyvaluep).query_body_t).head; }
#line 3130 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_member: /* query_member  */
#line 333 "bison_parser.y"
            { delete ((*yyvaluep).query_body_t).head; }
#line 3136 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_expression_parens: /* query_expression_parens  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).select_stmt)); }
#line 3142 "bison_parser.cpp"
        break;

    case YYSYMBOL_subquery: /* subquery  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).select_stmt)); }
#line 3148 "bison_parser.cpp"
        break;

    case YYSYMBOL_union_operator: /* union_operator  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).set_operator_t)); }
#line 3154 "bison_parser.cpp"
        break;

    case YYSYMBOL_intersect_operator: /* intersect_operator  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).set_operator_t)); }
#line 3160 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_all: /* opt_all  */
#line 324 "bison_parser.y"
            { }
#line 3166 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_hierarchical_clause: /* opt_hierarchical_clause  */
#line 329 "bison_parser.y"
            {
  delete ((*yyvaluep).hierarchical_t).startWith;
  delete ((*yyvaluep).hierarchical_t).connectBy;
}
#line 3175 "bison_parser.cpp"
        break;

    case YYSYMBOL_query_primary: /* query_primary  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).select_stmt)); }
#line 3181 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_distinct: /* opt_distinct  */
#line 324 "bison_parser.y"
            { }
#line 3187 "bison_parser.cpp"
        break;

    case YYSYMBOL_select_list: /* select_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3200 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_from_clause: /* opt_from_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3206 "bison_parser.cpp"
        break;

    case YYSYMBOL_from_clause: /* from_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3212 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_where: /* opt_where  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3218 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_group: /* opt_group  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).group_t)); }
#line 3224 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_having: /* opt_having  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3230 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_within_group: /* opt_within_group  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).order_vec)) {
    for (auto ptr : *(((*yyvaluep).order_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).order_vec));
}
#line 3243 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_order: /* opt_order  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).order_vec)) {
    for (auto ptr : *(((*yyvaluep).order_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).order_vec));
}
#line 3256 "bison_parser.cpp"
        break;

    case YYSYMBOL_order_list: /* order_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).order_vec)) {
    for (auto ptr : *(((*yyvaluep).order_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).order_vec));
}
#line 3269 "bison_parser.cpp"
        break;

    case YYSYMBOL_order_desc: /* order_desc  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).order)); }
#line 3275 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_order_type: /* opt_order_type  */
#line 324 "bison_parser.y"
            { }
#line 3281 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_null_ordering: /* opt_null_ordering  */
#line 324 "bison_parser.y"
            { }
#line 3287 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_top: /* opt_top  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).limit)); }
#line 3293 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_limit: /* opt_limit  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).limit)); }
#line 3299 "bison_parser.cpp"
        break;

    case YYSYMBOL_expr_list: /* expr_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3312 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_extended_literal_list: /* opt_extended_literal_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3325 "bison_parser.cpp"
        break;

    case YYSYMBOL_extended_literal_list: /* extended_literal_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3338 "bison_parser.cpp"
        break;

    case YYSYMBOL_casted_extended_literal: /* casted_extended_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3344 "bison_parser.cpp"
        break;

    case YYSYMBOL_extended_literal: /* extended_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3350 "bison_parser.cpp"
        break;

    case YYSYMBOL_expr_alias: /* expr_alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3356 "bison_parser.cpp"
        break;

    case YYSYMBOL_expr: /* expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3362 "bison_parser.cpp"
        break;

    case YYSYMBOL_operand: /* operand  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3368 "bison_parser.cpp"
        break;

    case YYSYMBOL_scalar_expr: /* scalar_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3374 "bison_parser.cpp"
        break;

    case YYSYMBOL_unary_expr: /* unary_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3380 "bison_parser.cpp"
        break;

    case YYSYMBOL_binary_expr: /* binary_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3386 "bison_parser.cpp"
        break;

    case YYSYMBOL_logic_expr: /* logic_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3392 "bison_parser.cpp"
        break;

    case YYSYMBOL_in_expr: /* in_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3398 "bison_parser.cpp"
        break;

    case YYSYMBOL_in_row_list: /* in_row_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3411 "bison_parser.cpp"
        break;

    case YYSYMBOL_row_expr_list: /* row_expr_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3424 "bison_parser.cpp"
        break;

    case YYSYMBOL_case_expr: /* case_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3430 "bison_parser.cpp"
        break;

    case YYSYMBOL_case_list: /* case_list  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3436 "bison_parser.cpp"
        break;

    case YYSYMBOL_exists_expr: /* exists_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3442 "bison_parser.cpp"
        break;

    case YYSYMBOL_comp_expr: /* comp_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3448 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_function_expr: /* table_function_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3454 "bison_parser.cpp"
        break;

    case YYSYMBOL_function_expr: /* function_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3460 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_window: /* opt_window  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).window_description)); }
#line 3466 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_partition: /* opt_partition  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3479 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_frame_clause: /* opt_frame_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).frame_description)); }
#line 3485 "bison_parser.cpp"
        break;

    case YYSYMBOL_frame_type: /* frame_type  */
#line 324 "bison_parser.y"
            { }
#line 3491 "bison_parser.cpp"
        break;

    case YYSYMBOL_frame_bound: /* frame_bound  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).frame_bound)); }
#line 3497 "bison_parser.cpp"
        break;

    case YYSYMBOL_extract_expr: /* extract_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3503 "bison_parser.cpp"
        break;

    case YYSYMBOL_next_value_expr: /* next_value_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3509 "bison_parser.cpp"
        break;

    case YYSYMBOL_cast_expr: /* cast_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3515 "bison_parser.cpp"
        break;

    case YYSYMBOL_datetime_field: /* datetime_field  */
#line 324 "bison_parser.y"
            { }
#line 3521 "bison_parser.cpp"
        break;

    case YYSYMBOL_datetime_field_plural: /* datetime_field_plural  */
#line 324 "bison_parser.y"
            { }
#line 3527 "bison_parser.cpp"
        break;

    case YYSYMBOL_duration_field: /* duration_field  */
#line 324 "bison_parser.y"
            { }
#line 3533 "bison_parser.cpp"
        break;

    case YYSYMBOL_interval_range: /* interval_range  */
#line 324 "bison_parser.y"
            { }
#line 3539 "bison_parser.cpp"
        break;

    case YYSYMBOL_array_expr: /* array_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3545 "bison_parser.cpp"
        break;

    case YYSYMBOL_array_index: /* array_index  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3551 "bison_parser.cpp"
        break;

    case YYSYMBOL_between_expr: /* between_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3557 "bison_parser.cpp"
        break;

    case YYSYMBOL_column_name: /* column_name  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3563 "bison_parser.cpp"
        break;

    case YYSYMBOL_nonreserved_keyword: /* nonreserved_keyword  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3569 "bison_parser.cpp"
        break;

    case YYSYMBOL_datetime_keyword: /* datetime_keyword  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3575 "bison_parser.cpp"
        break;

    case YYSYMBOL_name_after_qualifier: /* name_after_qualifier  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3581 "bison_parser.cpp"
        break;

    case YYSYMBOL_qualified_name_or_keyword: /* qualified_name_or_keyword  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3587 "bison_parser.cpp"
        break;

    case YYSYMBOL_name_or_keyword: /* name_or_keyword  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3593 "bison_parser.cpp"
        break;

    case YYSYMBOL_literal: /* literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3599 "bison_parser.cpp"
        break;

    case YYSYMBOL_string_literal: /* string_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3605 "bison_parser.cpp"
        break;

    case YYSYMBOL_bool_literal: /* bool_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3611 "bison_parser.cpp"
        break;

    case YYSYMBOL_num_literal: /* num_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3617 "bison_parser.cpp"
        break;

    case YYSYMBOL_int_literal: /* int_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3623 "bison_parser.cpp"
        break;

    case YYSYMBOL_null_literal: /* null_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3629 "bison_parser.cpp"
        break;

    case YYSYMBOL_date_literal: /* date_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3635 "bison_parser.cpp"
        break;

    case YYSYMBOL_time_literal: /* time_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3641 "bison_parser.cpp"
        break;

    case YYSYMBOL_timestamp_literal: /* timestamp_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3647 "bison_parser.cpp"
        break;

    case YYSYMBOL_interval_literal: /* interval_literal  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3653 "bison_parser.cpp"
        break;

    case YYSYMBOL_param_expr: /* param_expr  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3659 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_ref: /* table_ref  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3665 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_ref_atomic: /* table_ref_atomic  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3671 "bison_parser.cpp"
        break;

    case YYSYMBOL_nonjoin_table_ref_atomic: /* nonjoin_table_ref_atomic  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3677 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_value_row_list: /* table_value_row_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).expr_vec)) {
    for (auto ptr : *(((*yyvaluep).expr_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).expr_vec));
}
#line 3690 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_ref_commalist: /* table_ref_commalist  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).table_vec)) {
    for (auto ptr : *(((*yyvaluep).table_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).table_vec));
}
#line 3703 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_ref_name: /* table_ref_name  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3709 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_ref_name_no_alias: /* table_ref_name_no_alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3715 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_name: /* table_name  */
#line 325 "bison_parser.y"
            {
  free(((*yyvaluep).table_name).name);
  free(((*yyvaluep).table_name).schema);
}
#line 3724 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_index_name: /* opt_index_name  */
#line 342 "bison_parser.y"
            { free(((*yyvaluep).sval)); }
#line 3730 "bison_parser.cpp"
        break;

    case YYSYMBOL_table_alias: /* table_alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alias_t)); }
#line 3736 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_table_alias: /* opt_table_alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alias_t)); }
#line 3742 "bison_parser.cpp"
        break;

    case YYSYMBOL_alias: /* alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alias_t)); }
#line 3748 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_alias: /* opt_alias  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).alias_t)); }
#line 3754 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_locking_clause: /* opt_locking_clause  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).locking_clause_vec)) {
    for (auto ptr : *(((*yyvaluep).locking_clause_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).locking_clause_vec));
}
#line 3767 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_locking_clause_list: /* opt_locking_clause_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).locking_clause_vec)) {
    for (auto ptr : *(((*yyvaluep).locking_clause_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).locking_clause_vec));
}
#line 3780 "bison_parser.cpp"
        break;

    case YYSYMBOL_locking_clause: /* locking_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).locking_t)); }
#line 3786 "bison_parser.cpp"
        break;

    case YYSYMBOL_row_lock_mode: /* row_lock_mode  */
#line 324 "bison_parser.y"
            { }
#line 3792 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_row_lock_policy: /* opt_row_lock_policy  */
#line 324 "bison_parser.y"
            { }
#line 3798 "bison_parser.cpp"
        break;

    case YYSYMBOL_with_clause: /* with_clause  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).with_description_vec)) {
    for (auto ptr : *(((*yyvaluep).with_description_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).with_description_vec));
}
#line 3811 "bison_parser.cpp"
        break;

    case YYSYMBOL_with_description_list: /* with_description_list  */
#line 343 "bison_parser.y"
            {
  if (((*yyvaluep).with_description_vec)) {
    for (auto ptr : *(((*yyvaluep).with_description_vec))) {
      delete ptr;
    }
  }
  delete (((*yyvaluep).with_description_vec));
}
#line 3824 "bison_parser.cpp"
        break;

    case YYSYMBOL_with_description: /* with_description  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).with_description_t)); }
#line 3830 "bison_parser.cpp"
        break;

    case YYSYMBOL_join_clause: /* join_clause  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).table)); }
#line 3836 "bison_parser.cpp"
        break;

    case YYSYMBOL_opt_join_type: /* opt_join_type  */
#line 324 "bison_parser.y"
            { }
#line 3842 "bison_parser.cpp"
        break;

    case YYSYMBOL_join_condition: /* join_condition  */
#line 372 "bison_parser.y"
            { delete (((*yyvaluep).expr)); }
#line 3848 "bison_parser.cpp"
        break;

    case YYSYMBOL_ident_commalist: /* ident_commalist  */
#line 334 "bison_parser.y"
            {
  if (((*yyvaluep).str_vec)) {
    for (auto ptr : *(((*yyvaluep).str_vec))) {
      free(ptr);
    }
  }
  delete (((*yyvaluep).str_vec));
}
#line 3861 "bison_parser.cpp"
        break;

      default:
        break;
    }
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}






/*----------.
| yyparse.  |
`----------*/

int
yyparse (hsql::SQLParserResult* result, yyscan_t scanner)
{
/* Lookahead token kind.  */
int yychar;


/* The semantic value of the lookahead symbol.  */
/* Default value used for initialization, for pacifying older GCCs
   or non-GCC compilers.  */
YY_INITIAL_VALUE (static YYSTYPE yyval_default;)
YYSTYPE yylval YY_INITIAL_VALUE (= yyval_default);

/* Location data for the lookahead symbol.  */
static YYLTYPE yyloc_default
# if defined HSQL_LTYPE_IS_TRIVIAL && HSQL_LTYPE_IS_TRIVIAL
  = { 1, 1, 1, 1 }
# endif
;
YYLTYPE yylloc = yyloc_default;

    /* Number of syntax errors so far.  */
    int yynerrs = 0;

    yy_state_fast_t yystate = 0;
    /* Number of tokens to shift before error messages enabled.  */
    int yyerrstatus = 0;

    /* Refer to the stacks through separate pointers, to allow yyoverflow
       to reallocate them elsewhere.  */

    /* Their size.  */
    YYPTRDIFF_T yystacksize = YYINITDEPTH;

    /* The state stack: array, bottom, top.  */
    yy_state_t yyssa[YYINITDEPTH];
    yy_state_t *yyss = yyssa;
    yy_state_t *yyssp = yyss;

    /* The semantic value stack: array, bottom, top.  */
    YYSTYPE yyvsa[YYINITDEPTH];
    YYSTYPE *yyvs = yyvsa;
    YYSTYPE *yyvsp = yyvs;

    /* The location stack: array, bottom, top.  */
    YYLTYPE yylsa[YYINITDEPTH];
    YYLTYPE *yyls = yylsa;
    YYLTYPE *yylsp = yyls;

  int yyn;
  /* The return value of yyparse.  */
  int yyresult;
  /* Lookahead symbol kind.  */
  yysymbol_kind_t yytoken = YYSYMBOL_YYEMPTY;
  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;
  YYLTYPE yyloc;

  /* The locations where the error started and ended.  */
  YYLTYPE yyerror_range[3];

  /* Buffer for error messages, and its allocated size.  */
  char yymsgbuf[128];
  char *yymsg = yymsgbuf;
  YYPTRDIFF_T yymsg_alloc = sizeof yymsgbuf;

#define YYPOPSTACK(N)   (yyvsp -= (N), yyssp -= (N), yylsp -= (N))

  /* The number of symbols on the RHS of the reduced rule.
     Keep to zero when no symbol should be popped.  */
  int yylen = 0;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yychar = SQL_HSQL_EMPTY; /* Cause a token to be read.  */


/* User initialization code.  */
#line 222 "bison_parser.y"
{
  // Initialize
  yylloc.first_column = 0;
  yylloc.last_column = 0;
  yylloc.first_line = 0;
  yylloc.last_line = 0;
  yylloc.total_column = 0;
  yylloc.string_length = 0;
}

#line 3969 "bison_parser.cpp"

  yylsp[0] = yylloc;
  goto yysetstate;


/*------------------------------------------------------------.
| yynewstate -- push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed.  So pushing a state here evens the stacks.  */
  yyssp++;


/*--------------------------------------------------------------------.
| yysetstate -- set current state (the top of the stack) to yystate.  |
`--------------------------------------------------------------------*/
yysetstate:
  YYDPRINTF ((stderr, "Entering state %d\n", yystate));
  YY_ASSERT (0 <= yystate && yystate < YYNSTATES);
  YY_IGNORE_USELESS_CAST_BEGIN
  *yyssp = YY_CAST (yy_state_t, yystate);
  YY_IGNORE_USELESS_CAST_END
  YY_STACK_PRINT (yyss, yyssp);

  if (yyss + yystacksize - 1 <= yyssp)
#if !defined yyoverflow && !defined YYSTACK_RELOCATE
    YYNOMEM;
#else
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYPTRDIFF_T yysize = yyssp - yyss + 1;

# if defined yyoverflow
      {
        /* Give user a chance to reallocate the stack.  Use copies of
           these so that the &'s don't force the real ones into
           memory.  */
        yy_state_t *yyss1 = yyss;
        YYSTYPE *yyvs1 = yyvs;
        YYLTYPE *yyls1 = yyls;

        /* Each stack pointer address is followed by the size of the
           data in use in that stack, in bytes.  This used to be a
           conditional around just the two extra args, but that might
           be undefined if yyoverflow is a macro.  */
        yyoverflow (YY_("memory exhausted"),
                    &yyss1, yysize * YYSIZEOF (*yyssp),
                    &yyvs1, yysize * YYSIZEOF (*yyvsp),
                    &yyls1, yysize * YYSIZEOF (*yylsp),
                    &yystacksize);
        yyss = yyss1;
        yyvs = yyvs1;
        yyls = yyls1;
      }
# else /* defined YYSTACK_RELOCATE */
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
        YYNOMEM;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
        yystacksize = YYMAXDEPTH;

      {
        yy_state_t *yyss1 = yyss;
        union yyalloc *yyptr =
          YY_CAST (union yyalloc *,
                   YYSTACK_ALLOC (YY_CAST (YYSIZE_T, YYSTACK_BYTES (yystacksize))));
        if (! yyptr)
          YYNOMEM;
        YYSTACK_RELOCATE (yyss_alloc, yyss);
        YYSTACK_RELOCATE (yyvs_alloc, yyvs);
        YYSTACK_RELOCATE (yyls_alloc, yyls);
#  undef YYSTACK_RELOCATE
        if (yyss1 != yyssa)
          YYSTACK_FREE (yyss1);
      }
# endif

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;
      yylsp = yyls + yysize - 1;

      YY_IGNORE_USELESS_CAST_BEGIN
      YYDPRINTF ((stderr, "Stack size increased to %ld\n",
                  YY_CAST (long, yystacksize)));
      YY_IGNORE_USELESS_CAST_END

      if (yyss + yystacksize - 1 <= yyssp)
        YYABORT;
    }
#endif /* !defined yyoverflow && !defined YYSTACK_RELOCATE */


  if (yystate == YYFINAL)
    YYACCEPT;

  goto yybackup;


/*-----------.
| yybackup.  |
`-----------*/
yybackup:
  /* Do appropriate processing given the current state.  Read a
     lookahead token if we need one and don't already have one.  */

  /* First try to decide what to do without reference to lookahead token.  */
  yyn = yypact[yystate];
  if (yypact_value_is_default (yyn))
    goto yydefault;

  /* Not known => get a lookahead token if don't already have one.  */

  /* YYCHAR is either empty, or end-of-input, or a valid lookahead.  */
  if (yychar == SQL_HSQL_EMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token\n"));
      yychar = yylex (&yylval, &yylloc, scanner);
    }

  if (yychar <= SQL_YYEOF)
    {
      yychar = SQL_YYEOF;
      yytoken = YYSYMBOL_YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else if (yychar == SQL_HSQL_error)
    {
      /* The scanner already issued an error message, process directly
         to error recovery.  But do not keep the error token as
         lookahead, it is too special and may lead us to an endless
         loop in error recovery. */
      yychar = SQL_HSQL_UNDEF;
      yytoken = YYSYMBOL_YYerror;
      yyerror_range[1] = yylloc;
      goto yyerrlab1;
    }
  else
    {
      yytoken = YYTRANSLATE (yychar);
      YY_SYMBOL_PRINT ("Next token is", yytoken, &yylval, &yylloc);
    }

  /* If the proper action on seeing token YYTOKEN is to reduce or to
     detect an error, take that action.  */
  yyn += yytoken;
  if (yyn < 0 || YYLAST < yyn || yycheck[yyn] != yytoken)
    goto yydefault;
  yyn = yytable[yyn];
  if (yyn <= 0)
    {
      if (yytable_value_is_error (yyn))
        goto yyerrlab;
      yyn = -yyn;
      goto yyreduce;
    }

  /* Count tokens shifted since error; after three, turn off error
     status.  */
  if (yyerrstatus)
    yyerrstatus--;

  /* Shift the lookahead token.  */
  YY_SYMBOL_PRINT ("Shifting", yytoken, &yylval, &yylloc);
  yystate = yyn;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END
  *++yylsp = yylloc;

  /* Discard the shifted token.  */
  yychar = SQL_HSQL_EMPTY;
  goto yynewstate;


/*-----------------------------------------------------------.
| yydefault -- do the default action for the current state.  |
`-----------------------------------------------------------*/
yydefault:
  yyn = yydefact[yystate];
  if (yyn == 0)
    goto yyerrlab;
  goto yyreduce;


/*-----------------------------.
| yyreduce -- do a reduction.  |
`-----------------------------*/
yyreduce:
  /* yyn is the number of a rule to reduce with.  */
  yylen = yyr2[yyn];

  /* If YYLEN is nonzero, implement the default value of the action:
     '$$ = $1'.

     Otherwise, the following line sets YYVAL to garbage.
     This behavior is undocumented and Bison
     users should not rely upon it.  Assigning to YYVAL
     unconditionally makes the parser a bit smaller, and it avoids a
     GCC warning that YYVAL may be used uninitialized.  */
  yyval = yyvsp[1-yylen];

  /* Default location. */
  YYLLOC_DEFAULT (yyloc, (yylsp - yylen), yylen);
  yyerror_range[1] = yyloc;
  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
  case 2: /* input: statement_list opt_semicolon  */
#line 523 "bison_parser.y"
                                     {
  for (SQLStatement* stmt : *(yyvsp[-1].stmt_vec)) {
    // Transfers ownership of the statement.
    result->addStatement(stmt);
  }

  unsigned param_id = 0;
  for (void* param : yyloc.param_list) {
    if (param) {
      Expr* expr = (Expr*)param;
      if (expr->type == kExprParameter) {
        expr->ival = param_id++;
      }
      result->addParameter(expr);
    }
  }
    delete (yyvsp[-1].stmt_vec);
  }
#line 4199 "bison_parser.cpp"
    break;

  case 3: /* statement_list: statement  */
#line 543 "bison_parser.y"
                           {
  (yyvsp[0].statement)->stringLength = yylloc.string_length;
  yylloc.string_length = 0;
  (yyval.stmt_vec) = new std::vector<SQLStatement*>();
  (yyval.stmt_vec)->push_back((yyvsp[0].statement));
}
#line 4210 "bison_parser.cpp"
    break;

  case 4: /* statement_list: statement_list ';' statement  */
#line 549 "bison_parser.y"
                               {
  (yyvsp[0].statement)->stringLength = yylloc.string_length;
  yylloc.string_length = 0;
  (yyvsp[-2].stmt_vec)->push_back((yyvsp[0].statement));
  (yyval.stmt_vec) = (yyvsp[-2].stmt_vec);
}
#line 4221 "bison_parser.cpp"
    break;

  case 5: /* statement: prepare_statement opt_hints  */
#line 556 "bison_parser.y"
                                        {
  (yyval.statement) = (yyvsp[-1].prep_stmt);
  (yyval.statement)->hints = (yyvsp[0].expr_vec);
}
#line 4230 "bison_parser.cpp"
    break;

  case 6: /* statement: preparable_statement opt_hints  */
#line 560 "bison_parser.y"
                                 {
  (yyval.statement) = (yyvsp[-1].statement);
  (yyval.statement)->hints = (yyvsp[0].expr_vec);
}
#line 4239 "bison_parser.cpp"
    break;

  case 7: /* statement: show_statement  */
#line 564 "bison_parser.y"
                 { (yyval.statement) = (yyvsp[0].show_stmt); }
#line 4245 "bison_parser.cpp"
    break;

  case 8: /* statement: import_statement  */
#line 565 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].import_stmt); }
#line 4251 "bison_parser.cpp"
    break;

  case 9: /* statement: export_statement  */
#line 566 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].export_stmt); }
#line 4257 "bison_parser.cpp"
    break;

  case 10: /* preparable_statement: query_expression  */
#line 568 "bison_parser.y"
                                        { (yyval.statement) = (yyvsp[0].select_stmt); }
#line 4263 "bison_parser.cpp"
    break;

  case 11: /* preparable_statement: create_statement  */
#line 569 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].create_stmt); }
#line 4269 "bison_parser.cpp"
    break;

  case 12: /* preparable_statement: insert_statement  */
#line 570 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].insert_stmt); }
#line 4275 "bison_parser.cpp"
    break;

  case 13: /* preparable_statement: delete_statement  */
#line 571 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].delete_stmt); }
#line 4281 "bison_parser.cpp"
    break;

  case 14: /* preparable_statement: truncate_statement  */
#line 572 "bison_parser.y"
                     { (yyval.statement) = (yyvsp[0].delete_stmt); }
#line 4287 "bison_parser.cpp"
    break;

  case 15: /* preparable_statement: update_statement  */
#line 573 "bison_parser.y"
                   { (yyval.statement) = (yyvsp[0].update_stmt); }
#line 4293 "bison_parser.cpp"
    break;

  case 16: /* preparable_statement: drop_statement  */
#line 574 "bison_parser.y"
                 { (yyval.statement) = (yyvsp[0].drop_stmt); }
#line 4299 "bison_parser.cpp"
    break;

  case 17: /* preparable_statement: alter_statement  */
#line 575 "bison_parser.y"
                  { (yyval.statement) = (yyvsp[0].alter_stmt); }
#line 4305 "bison_parser.cpp"
    break;

  case 18: /* preparable_statement: execute_statement  */
#line 576 "bison_parser.y"
                    { (yyval.statement) = (yyvsp[0].exec_stmt); }
#line 4311 "bison_parser.cpp"
    break;

  case 19: /* preparable_statement: odbc_call_statement  */
#line 577 "bison_parser.y"
                      { (yyval.statement) = (yyvsp[0].exec_stmt); }
#line 4317 "bison_parser.cpp"
    break;

  case 20: /* preparable_statement: transaction_statement  */
#line 578 "bison_parser.y"
                        { (yyval.statement) = (yyvsp[0].transaction_stmt); }
#line 4323 "bison_parser.cpp"
    break;

  case 21: /* opt_hints: WITH HINT '(' hint_list ')'  */
#line 584 "bison_parser.y"
                                        { (yyval.expr_vec) = (yyvsp[-1].expr_vec); }
#line 4329 "bison_parser.cpp"
    break;

  case 22: /* opt_hints: %empty  */
#line 585 "bison_parser.y"
              { (yyval.expr_vec) = nullptr; }
#line 4335 "bison_parser.cpp"
    break;

  case 23: /* hint_list: hint  */
#line 587 "bison_parser.y"
                 {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back((yyvsp[0].expr));
}
#line 4344 "bison_parser.cpp"
    break;

  case 24: /* hint_list: hint_list ',' hint  */
#line 591 "bison_parser.y"
                     {
  (yyvsp[-2].expr_vec)->push_back((yyvsp[0].expr));
  (yyval.expr_vec) = (yyvsp[-2].expr_vec);
}
#line 4353 "bison_parser.cpp"
    break;

  case 25: /* hint: IDENTIFIER  */
#line 596 "bison_parser.y"
                  {
  (yyval.expr) = Expr::make(kExprHint);
  (yyval.expr)->name = (yyvsp[0].sval);
}
#line 4362 "bison_parser.cpp"
    break;

  case 26: /* hint: IDENTIFIER '(' extended_literal_list ')'  */
#line 600 "bison_parser.y"
                                           {
  (yyval.expr) = Expr::make(kExprHint);
  (yyval.expr)->name = (yyvsp[-3].sval);
  (yyval.expr)->exprList = (yyvsp[-1].expr_vec);
}
#line 4372 "bison_parser.cpp"
    break;

  case 27: /* transaction_statement: BEGIN opt_transaction_keyword  */
#line 610 "bison_parser.y"
                                                      { (yyval.transaction_stmt) = new TransactionStatement(kBeginTransaction); }
#line 4378 "bison_parser.cpp"
    break;

  case 28: /* transaction_statement: ROLLBACK opt_transaction_keyword  */
#line 611 "bison_parser.y"
                                   { (yyval.transaction_stmt) = new TransactionStatement(kRollbackTransaction); }
#line 4384 "bison_parser.cpp"
    break;

  case 29: /* transaction_statement: COMMIT opt_transaction_keyword  */
#line 612 "bison_parser.y"
                                 { (yyval.transaction_stmt) = new TransactionStatement(kCommitTransaction); }
#line 4390 "bison_parser.cpp"
    break;

  case 32: /* prepare_statement: PREPARE IDENTIFIER FROM prepare_target_query  */
#line 620 "bison_parser.y"
                                                                 {
  (yyval.prep_stmt) = new PrepareStatement();
  (yyval.prep_stmt)->name = (yyvsp[-2].sval);
  (yyval.prep_stmt)->query = (yyvsp[0].sval);
}
#line 4400 "bison_parser.cpp"
    break;

  case 34: /* odbc_call_statement: '{' opt_odbc_return CALL table_name opt_call_args '}'  */
#line 632 "bison_parser.y"
                                                                            {
  (yyval.exec_stmt) = new ExecuteStatement();
  (yyval.exec_stmt)->returnValue = (yyvsp[-4].expr);
  (yyval.exec_stmt)->name = qualifiedName((yyvsp[-2].table_name));
  (yyval.exec_stmt)->parameters = (yyvsp[-1].expr_vec);
}
#line 4411 "bison_parser.cpp"
    break;

  case 35: /* opt_odbc_return: param_expr '='  */
#line 641 "bison_parser.y"
                                 { (yyval.expr) = (yyvsp[-1].expr); }
#line 4417 "bison_parser.cpp"
    break;

  case 36: /* opt_odbc_return: %empty  */
#line 642 "bison_parser.y"
              { (yyval.expr) = nullptr; }
#line 4423 "bison_parser.cpp"
    break;

  case 37: /* opt_call_args: '(' opt_extended_literal_list ')'  */
#line 644 "bison_parser.y"
                                                  { (yyval.expr_vec) = (yyvsp[-1].expr_vec); }
#line 4429 "bison_parser.cpp"
    break;

  case 38: /* opt_call_args: %empty  */
#line 645 "bison_parser.y"
              { (yyval.expr_vec) = nullptr; }
#line 4435 "bison_parser.cpp"
    break;

  case 39: /* execute_statement: EXECUTE IDENTIFIER opt_call_args  */
#line 647 "bison_parser.y"
                                                     {
  (yyval.exec_stmt) = new ExecuteStatement();
  (yyval.exec_stmt)->name = (yyvsp[-1].sval);
  (yyval.exec_stmt)->parameters = (yyvsp[0].expr_vec);
}
#line 4445 "bison_parser.cpp"
    break;

  case 40: /* import_statement: IMPORT FROM file_type FILE file_path INTO table_name  */
#line 659 "bison_parser.y"
                                                                        {
  (yyval.import_stmt) = new ImportStatement((yyvsp[-4].import_type_t));
  (yyval.import_stmt)->filePath = (yyvsp[-2].sval);
  (yyval.import_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.import_stmt)->tableName = (yyvsp[0].table_name).name;
}
#line 4456 "bison_parser.cpp"
    break;

  case 41: /* import_statement: COPY table_name FROM file_path opt_import_export_options opt_where  */
#line 665 "bison_parser.y"
                                                                     {
  (yyval.import_stmt) = new ImportStatement((yyvsp[-1].import_export_option_t)->format);
  (yyval.import_stmt)->filePath = (yyvsp[-2].sval);
  (yyval.import_stmt)->schema = (yyvsp[-4].table_name).schema;
  (yyval.import_stmt)->tableName = (yyvsp[-4].table_name).name;
  (yyval.import_stmt)->whereClause = (yyvsp[0].expr);
  if ((yyvsp[-1].import_export_option_t)->encoding) {
    (yyval.import_stmt)->encoding = (yyvsp[-1].import_export_option_t)->encoding;
    (yyvsp[-1].import_export_option_t)->encoding = nullptr;
  }
  if ((yyvsp[-1].import_export_option_t)->csv_options) {
    (yyval.import_stmt)->csv_options = (yyvsp[-1].import_export_option_t)->csv_options;
    (yyvsp[-1].import_export_option_t)->csv_options = nullptr;
  }
  delete (yyvsp[-1].import_export_option_t);
}
#line 4477 "bison_parser.cpp"
    break;

  case 42: /* file_type: IDENTIFIER  */
#line 682 "bison_parser.y"
                       {
  if (strcasecmp((yyvsp[0].sval), "csv") == 0) {
    (yyval.import_type_t) = kImportCSV;
  } else if (strcasecmp((yyvsp[0].sval), "tbl") == 0) {
    (yyval.import_type_t) = kImportTbl;
  } else if (strcasecmp((yyvsp[0].sval), "binary") == 0 || strcasecmp((yyvsp[0].sval), "bin") == 0) {
    (yyval.import_type_t) = kImportBinary;
  } else {
    free((yyvsp[0].sval));
    yyerror(&yyloc, result, scanner, "File type is unknown.");
    YYERROR;
  }
  free((yyvsp[0].sval));
}
#line 4496 "bison_parser.cpp"
    break;

  case 43: /* file_path: STRING  */
#line 697 "bison_parser.y"
                   { (yyval.sval) = (yyvsp[0].sval); }
#line 4502 "bison_parser.cpp"
    break;

  case 44: /* opt_import_export_options: WITH '(' import_export_options ')'  */
#line 699 "bison_parser.y"
                                                               { (yyval.import_export_option_t) = (yyvsp[-1].import_export_option_t); }
#line 4508 "bison_parser.cpp"
    break;

  case 45: /* opt_import_export_options: '(' import_export_options ')'  */
#line 700 "bison_parser.y"
                                { (yyval.import_export_option_t) = (yyvsp[-1].import_export_option_t); }
#line 4514 "bison_parser.cpp"
    break;

  case 46: /* opt_import_export_options: %empty  */
#line 701 "bison_parser.y"
              { (yyval.import_export_option_t) = new ImportExportOptions{}; }
#line 4520 "bison_parser.cpp"
    break;

  case 47: /* import_export_options: import_export_options ',' FORMAT file_type  */
#line 703 "bison_parser.y"
                                                                   {
  if ((yyvsp[-3].import_export_option_t)->format != kImportAuto) {
    delete (yyvsp[-3].import_export_option_t);
    yyerror(&yyloc, result, scanner, "File type must only be provided once.");
    YYERROR;
  }
  if ((yyvsp[-3].import_export_option_t)->csv_options && (yyvsp[0].import_type_t) != kImportCSV && (yyvsp[0].import_type_t) != kImportAuto) {
    delete (yyvsp[-3].import_export_option_t);
    yyerror(&yyloc, result, scanner, "CSV options (DELIMITER, NULL, QUOTE) are only allowed for CSV files.");
    YYERROR;
  }
  (yyvsp[-3].import_export_option_t)->format = (yyvsp[0].import_type_t);
  (yyval.import_export_option_t) = (yyvsp[-3].import_export_option_t);
}
#line 4539 "bison_parser.cpp"
    break;

  case 48: /* import_export_options: FORMAT file_type  */
#line 717 "bison_parser.y"
                   {
  (yyval.import_export_option_t) = new ImportExportOptions{};
  (yyval.import_export_option_t)->format = (yyvsp[0].import_type_t);
}
#line 4548 "bison_parser.cpp"
    break;

  case 49: /* import_export_options: import_export_options ',' ENCODING STRING  */
#line 721 "bison_parser.y"
                                            {
  if ((yyvsp[-3].import_export_option_t)->encoding) {
    delete (yyvsp[-3].import_export_option_t);
    free((yyvsp[0].sval));
    yyerror(&yyloc, result, scanner, "Encoding type must only be provided once.");
    YYERROR;
  }
  (yyvsp[-3].import_export_option_t)->encoding = (yyvsp[0].sval);
  (yyval.import_export_option_t) = (yyvsp[-3].import_export_option_t);
}
#line 4563 "bison_parser.cpp"
    break;

  case 50: /* import_export_options: ENCODING STRING  */
#line 731 "bison_parser.y"
                  {
  (yyval.import_export_option_t) = new ImportExportOptions{};
  (yyval.import_export_option_t)->encoding = (yyvsp[0].sval);
}
#line 4572 "bison_parser.cpp"
    break;

  case 51: /* import_export_options: import_export_options ',' csv_option  */
#line 735 "bison_parser.y"
                                       {
  if ((yyvsp[-2].import_export_option_t)->format != kImportAuto && (yyvsp[-2].import_export_option_t)->format != kImportCSV) {
    delete (yyvsp[-2].import_export_option_t);
    free((yyvsp[0].csv_option_t)->second);
    delete (yyvsp[0].csv_option_t);
    yyerror(&yyloc, result, scanner, "CSV options (DELIMITER, NULL, QUOTE) are only allowed for CSV files.");
    YYERROR;
  }

  if ((yyvsp[-2].import_export_option_t)->csv_options == nullptr) {
    (yyvsp[-2].import_export_option_t)->csv_options = new CsvOptions{};
  }

  if (!(yyvsp[-2].import_export_option_t)->csv_options->accept_csv_option((yyvsp[0].csv_option_t))) {
    free((yyvsp[0].csv_option_t)->second);
    delete (yyvsp[0].csv_option_t);
    delete (yyvsp[-2].import_export_option_t);
    yyerror(&yyloc, result, scanner, "CSV options (DELIMITER, NULL, QUOTE) cannot be provided more than once.");
    YYERROR;
  }

  delete (yyvsp[0].csv_option_t);
  (yyval.import_export_option_t) = (yyvsp[-2].import_export_option_t);
}
#line 4601 "bison_parser.cpp"
    break;

  case 52: /* import_export_options: csv_option  */
#line 759 "bison_parser.y"
             {
  (yyval.import_export_option_t) = new ImportExportOptions{};
  (yyval.import_export_option_t)->csv_options = new CsvOptions{};
  (yyval.import_export_option_t)->csv_options->accept_csv_option((yyvsp[0].csv_option_t));

  delete (yyvsp[0].csv_option_t);
}
#line 4613 "bison_parser.cpp"
    break;

  case 53: /* csv_option: IDENTIFIER STRING  */
#line 767 "bison_parser.y"
                               {
  if (strcasecmp((yyvsp[-1].sval), "DELIMITER") == 0) {
    (yyval.csv_option_t) = new std::pair<CsvOptionType, char*>(CsvOptionType::Delimiter, (yyvsp[0].sval));
  } else if (strcasecmp((yyvsp[-1].sval), "QUOTE") == 0) {
    (yyval.csv_option_t) = new std::pair<CsvOptionType, char*>(CsvOptionType::Quote, (yyvsp[0].sval));
  } else {
    free((yyvsp[-1].sval));
    free((yyvsp[0].sval));
    yyerror(&yyloc, result, scanner, "Unknown CSV option.");
    YYERROR;
  }
  free((yyvsp[-1].sval));
}
#line 4631 "bison_parser.cpp"
    break;

  case 54: /* csv_option: NULL STRING  */
#line 780 "bison_parser.y"
              { (yyval.csv_option_t) = new std::pair<CsvOptionType, char*>(CsvOptionType::Null, (yyvsp[0].sval)); }
#line 4637 "bison_parser.cpp"
    break;

  case 55: /* export_statement: COPY table_name TO file_path opt_import_export_options  */
#line 787 "bison_parser.y"
                                                                          {
  (yyval.export_stmt) = new ExportStatement((yyvsp[0].import_export_option_t)->format);
  (yyval.export_stmt)->filePath = (yyvsp[-1].sval);
  (yyval.export_stmt)->schema = (yyvsp[-3].table_name).schema;
  (yyval.export_stmt)->tableName = (yyvsp[-3].table_name).name;
  if ((yyvsp[0].import_export_option_t)->encoding) {
    (yyval.export_stmt)->encoding = (yyvsp[0].import_export_option_t)->encoding;
    (yyvsp[0].import_export_option_t)->encoding = nullptr;
  }
  if ((yyvsp[0].import_export_option_t)->csv_options) {
    (yyval.export_stmt)->csv_options = (yyvsp[0].import_export_option_t)->csv_options;
    (yyvsp[0].import_export_option_t)->csv_options = nullptr;
  }
  delete (yyvsp[0].import_export_option_t);
}
#line 4657 "bison_parser.cpp"
    break;

  case 56: /* export_statement: COPY subquery TO file_path opt_import_export_options  */
#line 802 "bison_parser.y"
                                                       {
  (yyval.export_stmt) = new ExportStatement((yyvsp[0].import_export_option_t)->format);
  (yyval.export_stmt)->filePath = (yyvsp[-1].sval);
  (yyval.export_stmt)->select = (yyvsp[-3].select_stmt);
  if ((yyvsp[0].import_export_option_t)->encoding) {
    (yyval.export_stmt)->encoding = (yyvsp[0].import_export_option_t)->encoding;
    (yyvsp[0].import_export_option_t)->encoding = nullptr;
  }
  if ((yyvsp[0].import_export_option_t)->csv_options) {
    (yyval.export_stmt)->csv_options = (yyvsp[0].import_export_option_t)->csv_options;
    (yyvsp[0].import_export_option_t)->csv_options = nullptr;
  }
  delete (yyvsp[0].import_export_option_t);
}
#line 4676 "bison_parser.cpp"
    break;

  case 57: /* show_statement: SHOW TABLES  */
#line 822 "bison_parser.y"
                             { (yyval.show_stmt) = new ShowStatement(kShowTables); }
#line 4682 "bison_parser.cpp"
    break;

  case 58: /* show_statement: SHOW COLUMNS table_name  */
#line 823 "bison_parser.y"
                          {
  (yyval.show_stmt) = new ShowStatement(kShowColumns);
  (yyval.show_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.show_stmt)->name = (yyvsp[0].table_name).name;
}
#line 4692 "bison_parser.cpp"
    break;

  case 59: /* show_statement: DESCRIBE table_name  */
#line 828 "bison_parser.y"
                      {
  (yyval.show_stmt) = new ShowStatement(kShowColumns);
  (yyval.show_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.show_stmt)->name = (yyvsp[0].table_name).name;
}
#line 4702 "bison_parser.cpp"
    break;

  case 60: /* create_statement: CREATE TABLE opt_not_exists table_name FROM IDENTIFIER FILE file_path  */
#line 839 "bison_parser.y"
                                                                                         {
  (yyval.create_stmt) = new CreateStatement(kCreateTableFromTbl);
  (yyval.create_stmt)->ifNotExists = (yyvsp[-5].bval);
  (yyval.create_stmt)->schema = (yyvsp[-4].table_name).schema;
  (yyval.create_stmt)->tableName = (yyvsp[-4].table_name).name;
  if (strcasecmp((yyvsp[-2].sval), "tbl") != 0) {
    free((yyvsp[-2].sval));
    free((yyvsp[0].sval));
    delete (yyval.create_stmt);
    yyerror(&yyloc, result, scanner, "File type is unknown.");
    YYERROR;
  }
  free((yyvsp[-2].sval));
  (yyval.create_stmt)->filePath = (yyvsp[0].sval);
}
#line 4722 "bison_parser.cpp"
    break;

  case 61: /* create_statement: CREATE TABLE opt_not_exists table_name '(' table_elem_commalist ')'  */
#line 854 "bison_parser.y"
                                                                      {
  (yyval.create_stmt) = new CreateStatement(kCreateTable);
  (yyval.create_stmt)->ifNotExists = (yyvsp[-4].bval);
  (yyval.create_stmt)->schema = (yyvsp[-3].table_name).schema;
  (yyval.create_stmt)->tableName = (yyvsp[-3].table_name).name;
  (yyval.create_stmt)->setColumnDefsAndConstraints((yyvsp[-1].table_element_vec));
  delete (yyvsp[-1].table_element_vec);
  if (result->errorMsg()) {
    delete (yyval.create_stmt);
    YYERROR;
  }
}
#line 4739 "bison_parser.cpp"
    break;

  case 62: /* create_statement: CREATE TABLE opt_not_exists table_name AS query_expression  */
#line 866 "bison_parser.y"
                                                             {
  (yyval.create_stmt) = new CreateStatement(kCreateTable);
  (yyval.create_stmt)->ifNotExists = (yyvsp[-3].bval);
  (yyval.create_stmt)->schema = (yyvsp[-2].table_name).schema;
  (yyval.create_stmt)->tableName = (yyvsp[-2].table_name).name;
  (yyval.create_stmt)->select = (yyvsp[0].select_stmt);
}
#line 4751 "bison_parser.cpp"
    break;

  case 63: /* create_statement: CREATE INDEX opt_not_exists opt_index_name ON table_name '(' ident_commalist ')'  */
#line 873 "bison_parser.y"
                                                                                   {
  (yyval.create_stmt) = new CreateStatement(kCreateIndex);
  (yyval.create_stmt)->indexName = (yyvsp[-5].sval);
  (yyval.create_stmt)->ifNotExists = (yyvsp[-6].bval);
  (yyval.create_stmt)->schema = (yyvsp[-3].table_name).schema;
  (yyval.create_stmt)->tableName = (yyvsp[-3].table_name).name;
  (yyval.create_stmt)->indexColumns = (yyvsp[-1].str_vec);
}
#line 4764 "bison_parser.cpp"
    break;

  case 64: /* create_statement: CREATE VIEW opt_not_exists table_name opt_column_list AS query_expression  */
#line 881 "bison_parser.y"
                                                                            {
  (yyval.create_stmt) = new CreateStatement(kCreateView);
  (yyval.create_stmt)->ifNotExists = (yyvsp[-4].bval);
  (yyval.create_stmt)->schema = (yyvsp[-3].table_name).schema;
  (yyval.create_stmt)->tableName = (yyvsp[-3].table_name).name;
  (yyval.create_stmt)->viewColumns = (yyvsp[-2].str_vec);
  (yyval.create_stmt)->select = (yyvsp[0].select_stmt);
}
#line 4777 "bison_parser.cpp"
    break;

  case 65: /* opt_not_exists: IF NOT EXISTS  */
#line 890 "bison_parser.y"
                               { (yyval.bval) = true; }
#line 4783 "bison_parser.cpp"
    break;

  case 66: /* opt_not_exists: %empty  */
#line 891 "bison_parser.y"
              { (yyval.bval) = false; }
#line 4789 "bison_parser.cpp"
    break;

  case 67: /* table_elem_commalist: table_elem  */
#line 893 "bison_parser.y"
                                  {
  (yyval.table_element_vec) = new std::vector<TableElement*>();
  (yyval.table_element_vec)->push_back((yyvsp[0].table_element_t));
}
#line 4798 "bison_parser.cpp"
    break;

  case 68: /* table_elem_commalist: table_elem_commalist ',' table_elem  */
#line 897 "bison_parser.y"
                                      {
  (yyvsp[-2].table_element_vec)->push_back((yyvsp[0].table_element_t));
  (yyval.table_element_vec) = (yyvsp[-2].table_element_vec);
}
#line 4807 "bison_parser.cpp"
    break;

  case 69: /* table_elem: column_def  */
#line 902 "bison_parser.y"
                        { (yyval.table_element_t) = (yyvsp[0].column_t); }
#line 4813 "bison_parser.cpp"
    break;

  case 70: /* table_elem: table_constraint  */
#line 903 "bison_parser.y"
                   { (yyval.table_element_t) = (yyvsp[0].table_constraint_t); }
#line 4819 "bison_parser.cpp"
    break;

  case 71: /* column_def: name_or_keyword column_type opt_column_constraints  */
#line 905 "bison_parser.y"
                                                                {
  (yyval.column_t) = new ColumnDefinition((yyvsp[-2].sval), (yyvsp[-1].column_type_t), (yyvsp[0].column_constraints_t)->constraints, (yyvsp[0].column_constraints_t)->references);
  if (!(yyval.column_t)->trySetNullableExplicit()) {
    yyerror(&yyloc, result, scanner, ("Conflicting nullability constraints for " + std::string{(yyvsp[-2].sval)}).c_str());
  }
  delete (yyvsp[0].column_constraints_t);
}
#line 4831 "bison_parser.cpp"
    break;

  case 72: /* column_type: BIGINT  */
#line 913 "bison_parser.y"
                     { (yyval.column_type_t) = ColumnType{DataType::BIGINT}; }
#line 4837 "bison_parser.cpp"
    break;

  case 73: /* column_type: BOOLEAN  */
#line 914 "bison_parser.y"
          { (yyval.column_type_t) = ColumnType{DataType::BOOLEAN}; }
#line 4843 "bison_parser.cpp"
    break;

  case 74: /* column_type: CHAR '(' INTVAL ')'  */
#line 915 "bison_parser.y"
                      { (yyval.column_type_t) = ColumnType{DataType::CHAR, (yyvsp[-1].ival)}; }
#line 4849 "bison_parser.cpp"
    break;

  case 75: /* column_type: CHARACTER_VARYING '(' INTVAL ')'  */
#line 916 "bison_parser.y"
                                   { (yyval.column_type_t) = ColumnType{DataType::VARCHAR, (yyvsp[-1].ival)}; }
#line 4855 "bison_parser.cpp"
    break;

  case 76: /* column_type: DATE  */
#line 917 "bison_parser.y"
       { (yyval.column_type_t) = ColumnType{DataType::DATE}; }
#line 4861 "bison_parser.cpp"
    break;

  case 77: /* column_type: DATETIME  */
#line 918 "bison_parser.y"
           { (yyval.column_type_t) = ColumnType{DataType::DATETIME}; }
#line 4867 "bison_parser.cpp"
    break;

  case 78: /* column_type: DECIMAL opt_decimal_specification  */
#line 919 "bison_parser.y"
                                    {
  (yyval.column_type_t) = ColumnType{DataType::DECIMAL, 0, (yyvsp[0].ival_pair)->first, (yyvsp[0].ival_pair)->second};
  delete (yyvsp[0].ival_pair);
}
#line 4876 "bison_parser.cpp"
    break;

  case 79: /* column_type: DOUBLE  */
#line 923 "bison_parser.y"
         { (yyval.column_type_t) = ColumnType{DataType::DOUBLE}; }
#line 4882 "bison_parser.cpp"
    break;

  case 80: /* column_type: FLOAT  */
#line 924 "bison_parser.y"
        { (yyval.column_type_t) = ColumnType{DataType::FLOAT}; }
#line 4888 "bison_parser.cpp"
    break;

  case 81: /* column_type: INT  */
#line 925 "bison_parser.y"
      { (yyval.column_type_t) = ColumnType{DataType::INT}; }
#line 4894 "bison_parser.cpp"
    break;

  case 82: /* column_type: INTEGER  */
#line 926 "bison_parser.y"
          { (yyval.column_type_t) = ColumnType{DataType::INT}; }
#line 4900 "bison_parser.cpp"
    break;

  case 83: /* column_type: INTERVAL  */
#line 927 "bison_parser.y"
           { (yyval.column_type_t) = ColumnType{DataType::INTERVAL}; }
#line 4906 "bison_parser.cpp"
    break;

  case 84: /* column_type: INTERVAL datetime_field  */
#line 928 "bison_parser.y"
                          { (yyval.column_type_t) = ColumnType{DataType::INTERVAL, 0, 0, 0, (yyvsp[0].datetime_field)}; }
#line 4912 "bison_parser.cpp"
    break;

  case 85: /* column_type: INTERVAL interval_range  */
#line 929 "bison_parser.y"
                          { (yyval.column_type_t) = ColumnType{DataType::INTERVAL, 0, 0, 0, (yyvsp[0].datetime_field)}; }
#line 4918 "bison_parser.cpp"
    break;

  case 86: /* column_type: LONG  */
#line 930 "bison_parser.y"
       { (yyval.column_type_t) = ColumnType{DataType::LONG}; }
#line 4924 "bison_parser.cpp"
    break;

  case 87: /* column_type: REAL  */
#line 931 "bison_parser.y"
       { (yyval.column_type_t) = ColumnType{DataType::REAL}; }
#line 4930 "bison_parser.cpp"
    break;

  case 88: /* column_type: SMALLINT  */
#line 932 "bison_parser.y"
           { (yyval.column_type_t) = ColumnType{DataType::SMALLINT}; }
#line 4936 "bison_parser.cpp"
    break;

  case 89: /* column_type: TEXT  */
#line 933 "bison_parser.y"
       { (yyval.column_type_t) = ColumnType{DataType::TEXT}; }
#line 4942 "bison_parser.cpp"
    break;

  case 90: /* column_type: TIME opt_time_precision  */
#line 934 "bison_parser.y"
                          { (yyval.column_type_t) = ColumnType{DataType::TIME, 0, (yyvsp[0].ival)}; }
#line 4948 "bison_parser.cpp"
    break;

  case 91: /* column_type: TIMESTAMP  */
#line 935 "bison_parser.y"
            { (yyval.column_type_t) = ColumnType{DataType::DATETIME}; }
#line 4954 "bison_parser.cpp"
    break;

  case 92: /* column_type: VARCHAR '(' INTVAL ')'  */
#line 936 "bison_parser.y"
                         { (yyval.column_type_t) = ColumnType{DataType::VARCHAR, (yyvsp[-1].ival)}; }
#line 4960 "bison_parser.cpp"
    break;

  case 93: /* opt_time_precision: '(' INTVAL ')'  */
#line 938 "bison_parser.y"
                                    { (yyval.ival) = (yyvsp[-1].ival); }
#line 4966 "bison_parser.cpp"
    break;

  case 94: /* opt_time_precision: %empty  */
#line 939 "bison_parser.y"
              { (yyval.ival) = 0; }
#line 4972 "bison_parser.cpp"
    break;

  case 95: /* opt_decimal_specification: '(' INTVAL ',' INTVAL ')'  */
#line 941 "bison_parser.y"
                                                      { (yyval.ival_pair) = new std::pair<int64_t, int64_t>{(yyvsp[-3].ival), (yyvsp[-1].ival)}; }
#line 4978 "bison_parser.cpp"
    break;

  case 96: /* opt_decimal_specification: '(' INTVAL ')'  */
#line 942 "bison_parser.y"
                 { (yyval.ival_pair) = new std::pair<int64_t, int64_t>{(yyvsp[-1].ival), 0}; }
#line 4984 "bison_parser.cpp"
    break;

  case 97: /* opt_decimal_specification: %empty  */
#line 943 "bison_parser.y"
              { (yyval.ival_pair) = new std::pair<int64_t, int64_t>{0, 0}; }
#line 4990 "bison_parser.cpp"
    break;

  case 98: /* opt_column_constraints: column_constraints  */
#line 945 "bison_parser.y"
                                            { (yyval.column_constraints_t) = (yyvsp[0].column_constraints_t); }
#line 4996 "bison_parser.cpp"
    break;

  case 99: /* opt_column_constraints: %empty  */
#line 946 "bison_parser.y"
              { (yyval.column_constraints_t) = new ColumnConstraints(); }
#line 5002 "bison_parser.cpp"
    break;

  case 100: /* column_constraints: column_constraint  */
#line 948 "bison_parser.y"
                                       {
  (yyval.column_constraints_t) = new ColumnConstraints();
  (yyval.column_constraints_t)->constraints->insert((yyvsp[0].column_constraint_t));
}
#line 5011 "bison_parser.cpp"
    break;

  case 101: /* column_constraints: column_constraints column_constraint  */
#line 952 "bison_parser.y"
                                       {
  (yyvsp[-1].column_constraints_t)->constraints->insert((yyvsp[0].column_constraint_t));
  (yyval.column_constraints_t) = (yyvsp[-1].column_constraints_t);
}
#line 5020 "bison_parser.cpp"
    break;

  case 102: /* column_constraints: references_spec  */
#line 956 "bison_parser.y"
                  {
  (yyval.column_constraints_t) = new ColumnConstraints();
  (yyval.column_constraints_t)->constraints->insert(ConstraintType::ForeignKey);
  (yyval.column_constraints_t)->references->emplace_back((yyvsp[0].references_spec_t));
}
#line 5030 "bison_parser.cpp"
    break;

  case 103: /* column_constraints: column_constraints references_spec  */
#line 961 "bison_parser.y"
                                     {
  // Multiple foreign keys for the same column could be possible, so we do not raise an error in that case.
  // Think of foreign keys referenced on multiple levels (returned item references sold item references items).
  (yyvsp[-1].column_constraints_t)->constraints->insert(ConstraintType::ForeignKey);
  (yyvsp[-1].column_constraints_t)->references->emplace_back((yyvsp[0].references_spec_t));
  (yyval.column_constraints_t) = (yyvsp[-1].column_constraints_t);
}
#line 5042 "bison_parser.cpp"
    break;

  case 104: /* column_constraint: PRIMARY KEY  */
#line 969 "bison_parser.y"
                                { (yyval.column_constraint_t) = ConstraintType::PrimaryKey; }
#line 5048 "bison_parser.cpp"
    break;

  case 105: /* column_constraint: UNIQUE  */
#line 970 "bison_parser.y"
         { (yyval.column_constraint_t) = ConstraintType::Unique; }
#line 5054 "bison_parser.cpp"
    break;

  case 106: /* column_constraint: NULL  */
#line 971 "bison_parser.y"
       { (yyval.column_constraint_t) = ConstraintType::Null; }
#line 5060 "bison_parser.cpp"
    break;

  case 107: /* column_constraint: NOT NULL  */
#line 972 "bison_parser.y"
           { (yyval.column_constraint_t) = ConstraintType::NotNull; }
#line 5066 "bison_parser.cpp"
    break;

  case 108: /* table_constraint: PRIMARY KEY '(' ident_commalist ')'  */
#line 974 "bison_parser.y"
                                                       { (yyval.table_constraint_t) = new TableConstraint(ConstraintType::PrimaryKey, (yyvsp[-1].str_vec)); }
#line 5072 "bison_parser.cpp"
    break;

  case 109: /* table_constraint: UNIQUE '(' ident_commalist ')'  */
#line 975 "bison_parser.y"
                                 { (yyval.table_constraint_t) = new TableConstraint(ConstraintType::Unique, (yyvsp[-1].str_vec)); }
#line 5078 "bison_parser.cpp"
    break;

  case 110: /* table_constraint: FOREIGN KEY '(' ident_commalist ')' references_spec  */
#line 976 "bison_parser.y"
                                                      { (yyval.table_constraint_t) = new ForeignKeyConstraint((yyvsp[-2].str_vec), (yyvsp[0].references_spec_t)); }
#line 5084 "bison_parser.cpp"
    break;

  case 111: /* references_spec: REFERENCES table_name opt_column_list  */
#line 978 "bison_parser.y"
                                                        { (yyval.references_spec_t) = new ReferencesSpecification((yyvsp[-1].table_name).schema, (yyvsp[-1].table_name).name, (yyvsp[0].str_vec)); }
#line 5090 "bison_parser.cpp"
    break;

  case 112: /* drop_statement: DROP TABLE opt_exists table_name  */
#line 986 "bison_parser.y"
                                                  {
  (yyval.drop_stmt) = new DropStatement(kDropTable);
  (yyval.drop_stmt)->ifExists = (yyvsp[-1].bval);
  (yyval.drop_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.drop_stmt)->name = (yyvsp[0].table_name).name;
}
#line 5101 "bison_parser.cpp"
    break;

  case 113: /* drop_statement: DROP VIEW opt_exists table_name  */
#line 992 "bison_parser.y"
                                  {
  (yyval.drop_stmt) = new DropStatement(kDropView);
  (yyval.drop_stmt)->ifExists = (yyvsp[-1].bval);
  (yyval.drop_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.drop_stmt)->name = (yyvsp[0].table_name).name;
}
#line 5112 "bison_parser.cpp"
    break;

  case 114: /* drop_statement: DEALLOCATE PREPARE IDENTIFIER  */
#line 998 "bison_parser.y"
                                {
  (yyval.drop_stmt) = new DropStatement(kDropPreparedStatement);
  (yyval.drop_stmt)->ifExists = false;
  (yyval.drop_stmt)->name = (yyvsp[0].sval);
}
#line 5122 "bison_parser.cpp"
    break;

  case 115: /* drop_statement: DROP INDEX opt_exists name_or_keyword  */
#line 1004 "bison_parser.y"
                                        {
  (yyval.drop_stmt) = new DropStatement(kDropIndex);
  (yyval.drop_stmt)->ifExists = (yyvsp[-1].bval);
  (yyval.drop_stmt)->indexName = (yyvsp[0].sval);
}
#line 5132 "bison_parser.cpp"
    break;

  case 116: /* opt_exists: IF EXISTS  */
#line 1010 "bison_parser.y"
                       { (yyval.bval) = true; }
#line 5138 "bison_parser.cpp"
    break;

  case 117: /* opt_exists: %empty  */
#line 1011 "bison_parser.y"
              { (yyval.bval) = false; }
#line 5144 "bison_parser.cpp"
    break;

  case 118: /* alter_statement: ALTER TABLE opt_exists table_name alter_action  */
#line 1018 "bison_parser.y"
                                                                 {
  (yyval.alter_stmt) = new AlterStatement((yyvsp[-1].table_name).name, (yyvsp[0].alter_action_t));
  (yyval.alter_stmt)->ifTableExists = (yyvsp[-2].bval);
  (yyval.alter_stmt)->schema = (yyvsp[-1].table_name).schema;
}
#line 5154 "bison_parser.cpp"
    break;

  case 119: /* alter_action: drop_action  */
#line 1024 "bison_parser.y"
                           { (yyval.alter_action_t) = (yyvsp[0].drop_action_t); }
#line 5160 "bison_parser.cpp"
    break;

  case 120: /* drop_action: DROP COLUMN opt_exists name_or_keyword  */
#line 1026 "bison_parser.y"
                                                     {
  (yyval.drop_action_t) = new DropColumnAction((yyvsp[0].sval));
  (yyval.drop_action_t)->ifExists = (yyvsp[-1].bval);
}
#line 5169 "bison_parser.cpp"
    break;

  case 121: /* delete_statement: DELETE FROM table_name opt_where  */
#line 1036 "bison_parser.y"
                                                    {
  (yyval.delete_stmt) = new DeleteStatement();
  (yyval.delete_stmt)->schema = (yyvsp[-1].table_name).schema;
  (yyval.delete_stmt)->tableName = (yyvsp[-1].table_name).name;
  (yyval.delete_stmt)->expr = (yyvsp[0].expr);
}
#line 5180 "bison_parser.cpp"
    break;

  case 122: /* truncate_statement: TRUNCATE table_name  */
#line 1043 "bison_parser.y"
                                         {
  (yyval.delete_stmt) = new DeleteStatement();
  (yyval.delete_stmt)->schema = (yyvsp[0].table_name).schema;
  (yyval.delete_stmt)->tableName = (yyvsp[0].table_name).name;
}
#line 5190 "bison_parser.cpp"
    break;

  case 123: /* insert_statement: INSERT INTO table_name opt_column_list VALUES '(' extended_literal_list ')'  */
#line 1054 "bison_parser.y"
                                                                                               {
  (yyval.insert_stmt) = new InsertStatement(kInsertValues);
  (yyval.insert_stmt)->schema = (yyvsp[-5].table_name).schema;
  (yyval.insert_stmt)->tableName = (yyvsp[-5].table_name).name;
  (yyval.insert_stmt)->columns = (yyvsp[-4].str_vec);
  (yyval.insert_stmt)->values = (yyvsp[-1].expr_vec);
}
#line 5202 "bison_parser.cpp"
    break;

  case 124: /* insert_statement: INSERT INTO table_name query_expression  */
#line 1064 "bison_parser.y"
                                          {
  (yyval.insert_stmt) = new InsertStatement(kInsertSelect);
  (yyval.insert_stmt)->schema = (yyvsp[-1].table_name).schema;
  (yyval.insert_stmt)->tableName = (yyvsp[-1].table_name).name;
  (yyval.insert_stmt)->select = (yyvsp[0].select_stmt);
}
#line 5213 "bison_parser.cpp"
    break;

  case 125: /* insert_statement: INSERT INTO table_name '(' ident_commalist ')' query_expression  */
#line 1070 "bison_parser.y"
                                                                  {
  (yyval.insert_stmt) = new InsertStatement(kInsertSelect);
  (yyval.insert_stmt)->schema = (yyvsp[-4].table_name).schema;
  (yyval.insert_stmt)->tableName = (yyvsp[-4].table_name).name;
  (yyval.insert_stmt)->columns = (yyvsp[-2].str_vec);
  (yyval.insert_stmt)->select = (yyvsp[0].select_stmt);
}
#line 5225 "bison_parser.cpp"
    break;

  case 126: /* opt_column_list: '(' ident_commalist ')'  */
#line 1078 "bison_parser.y"
                                          { (yyval.str_vec) = (yyvsp[-1].str_vec); }
#line 5231 "bison_parser.cpp"
    break;

  case 127: /* opt_column_list: %empty  */
#line 1079 "bison_parser.y"
              { (yyval.str_vec) = nullptr; }
#line 5237 "bison_parser.cpp"
    break;

  case 128: /* update_statement: UPDATE table_ref_name_no_alias SET update_clause_commalist opt_where  */
#line 1086 "bison_parser.y"
                                                                                        {
  (yyval.update_stmt) = new UpdateStatement();
  (yyval.update_stmt)->table = (yyvsp[-3].table);
  (yyval.update_stmt)->updates = (yyvsp[-1].update_vec);
  (yyval.update_stmt)->where = (yyvsp[0].expr);
}
#line 5248 "bison_parser.cpp"
    break;

  case 129: /* update_clause_commalist: update_clause  */
#line 1093 "bison_parser.y"
                                        {
  (yyval.update_vec) = new std::vector<UpdateClause*>();
  (yyval.update_vec)->push_back((yyvsp[0].update_t));
}
#line 5257 "bison_parser.cpp"
    break;

  case 130: /* update_clause_commalist: update_clause_commalist ',' update_clause  */
#line 1097 "bison_parser.y"
                                            {
  (yyvsp[-2].update_vec)->push_back((yyvsp[0].update_t));
  (yyval.update_vec) = (yyvsp[-2].update_vec);
}
#line 5266 "bison_parser.cpp"
    break;

  case 131: /* update_clause: name_or_keyword '=' expr  */
#line 1102 "bison_parser.y"
                                         {
  (yyval.update_t) = new UpdateClause();
  (yyval.update_t)->column = (yyvsp[-2].sval);
  (yyval.update_t)->value = (yyvsp[0].expr);
}
#line 5276 "bison_parser.cpp"
    break;

  case 132: /* query_expression: query_expression_body opt_order opt_limit opt_locking_clause  */
#line 1117 "bison_parser.y"
                                                                                {
  (yyval.select_stmt) = (yyvsp[-3].query_body_t).head;
  if (const char* error = attachQueryClauses((yyvsp[-3].query_body_t), nullptr, (yyvsp[-2].order_vec), (yyvsp[-1].limit), (yyvsp[0].locking_clause_vec))) {
    delete (yyval.select_stmt);
    deleteQueryClauses(nullptr, (yyvsp[-2].order_vec), (yyvsp[-1].limit), (yyvsp[0].locking_clause_vec));
    yyerror(&yyloc, result, scanner, error);
    YYERROR;
  }
}
#line 5290 "bison_parser.cpp"
    break;

  case 133: /* query_expression: with_clause query_expression_body opt_order opt_limit opt_locking_clause  */
#line 1126 "bison_parser.y"
                                                                           {
  (yyval.select_stmt) = (yyvsp[-3].query_body_t).head;
  if (const char* error = attachQueryClauses((yyvsp[-3].query_body_t), (yyvsp[-4].with_description_vec), (yyvsp[-2].order_vec), (yyvsp[-1].limit), (yyvsp[0].locking_clause_vec))) {
    delete (yyval.select_stmt);
    deleteQueryClauses((yyvsp[-4].with_description_vec), (yyvsp[-2].order_vec), (yyvsp[-1].limit), (yyvsp[0].locking_clause_vec));
    yyerror(&yyloc, result, scanner, error);
    YYERROR;
  }
}
#line 5304 "bison_parser.cpp"
    break;

  case 135: /* query_expression_body: query_expression_body union_operator query_term  */
#line 1146 "bison_parser.y"
                                                  {
  if ((yyvsp[-2].query_body_t).head->withDescriptions) {
    delete (yyvsp[-2].query_body_t).head;
    delete (yyvsp[-1].set_operator_t);
    delete (yyvsp[0].query_body_t).head;
    yyerror(&yyloc, result, scanner, "A WITH clause in parentheses cannot be followed by a set operation.");
    YYERROR;
  }
  (yyvsp[-1].set_operator_t)->nestedSelectStatement = (yyvsp[0].query_body_t).head;
  addSetOperation((yyvsp[-2].query_body_t).head, (yyvsp[-1].set_operator_t));
  (yyval.query_body_t) = QueryBody{(yyvsp[-2].query_body_t).head, false};
}
#line 5321 "bison_parser.cpp"
    break;

  case 137: /* query_term: query_term intersect_operator query_member  */
#line 1160 "bison_parser.y"
                                             {
  if ((yyvsp[-2].query_body_t).head->withDescriptions) {
    delete (yyvsp[-2].query_body_t).head;
    delete (yyvsp[-1].set_operator_t);
    delete (yyvsp[0].query_body_t).head;
    yyerror(&yyloc, result, scanner, "A WITH clause in parentheses cannot be followed by a set operation.");
    YYERROR;
  }
  (yyvsp[-1].set_operator_t)->nestedSelectStatement = (yyvsp[0].query_body_t).head;
  addSetOperation((yyvsp[-2].query_body_t).head, (yyvsp[-1].set_operator_t));
  (yyval.query_body_t) = QueryBody{(yyvsp[-2].query_body_t).head, false};
}
#line 5338 "bison_parser.cpp"
    break;

  case 138: /* query_member: query_primary  */
#line 1173 "bison_parser.y"
                             { (yyval.query_body_t) = QueryBody{(yyvsp[0].select_stmt), false}; }
#line 5344 "bison_parser.cpp"
    break;

  case 139: /* query_member: query_expression_parens  */
#line 1177 "bison_parser.y"
                                                 { (yyval.query_body_t) = QueryBody{(yyvsp[0].select_stmt), true}; }
#line 5350 "bison_parser.cpp"
    break;

  case 140: /* query_expression_parens: '(' query_expression ')'  */
#line 1179 "bison_parser.y"
                                                   { (yyval.select_stmt) = (yyvsp[-1].select_stmt); }
#line 5356 "bison_parser.cpp"
    break;

  case 141: /* query_expression_parens: '(' query_expression_parens ')'  */
#line 1180 "bison_parser.y"
                                  { (yyval.select_stmt) = (yyvsp[-1].select_stmt); }
#line 5362 "bison_parser.cpp"
    break;

  case 143: /* union_operator: UNION opt_all  */
#line 1188 "bison_parser.y"
                               {
  (yyval.set_operator_t) = new SetOperation();
  (yyval.set_operator_t)->setType = SetType::kSetUnion;
  (yyval.set_operator_t)->isAll = (yyvsp[0].bval);
}
#line 5372 "bison_parser.cpp"
    break;

  case 144: /* union_operator: EXCEPT opt_all  */
#line 1193 "bison_parser.y"
                 {
  (yyval.set_operator_t) = new SetOperation();
  (yyval.set_operator_t)->setType = SetType::kSetExcept;
  (yyval.set_operator_t)->isAll = (yyvsp[0].bval);
}
#line 5382 "bison_parser.cpp"
    break;

  case 145: /* intersect_operator: INTERSECT opt_all  */
#line 1199 "bison_parser.y"
                                       {
  (yyval.set_operator_t) = new SetOperation();
  (yyval.set_operator_t)->setType = SetType::kSetIntersect;
  (yyval.set_operator_t)->isAll = (yyvsp[0].bval);
}
#line 5392 "bison_parser.cpp"
    break;

  case 146: /* opt_all: ALL  */
#line 1205 "bison_parser.y"
              { (yyval.bval) = true; }
#line 5398 "bison_parser.cpp"
    break;

  case 147: /* opt_all: %empty  */
#line 1206 "bison_parser.y"
              { (yyval.bval) = false; }
#line 5404 "bison_parser.cpp"
    break;

  case 148: /* opt_hierarchical_clause: START_WITH expr connect_by expr  */
#line 1210 "bison_parser.y"
                                                          { (yyval.hierarchical_t) = HierarchicalClause{(yyvsp[-2].expr), (yyvsp[0].expr)}; }
#line 5410 "bison_parser.cpp"
    break;

  case 149: /* opt_hierarchical_clause: connect_by expr START_WITH expr  */
#line 1211 "bison_parser.y"
                                  { (yyval.hierarchical_t) = HierarchicalClause{(yyvsp[0].expr), (yyvsp[-2].expr)}; }
#line 5416 "bison_parser.cpp"
    break;

  case 150: /* opt_hierarchical_clause: START_WITH expr  */
#line 1212 "bison_parser.y"
                  { (yyval.hierarchical_t) = HierarchicalClause{(yyvsp[0].expr), nullptr}; }
#line 5422 "bison_parser.cpp"
    break;

  case 151: /* opt_hierarchical_clause: connect_by expr  */
#line 1213 "bison_parser.y"
                  { (yyval.hierarchical_t) = HierarchicalClause{nullptr, (yyvsp[0].expr)}; }
#line 5428 "bison_parser.cpp"
    break;

  case 152: /* opt_hierarchical_clause: %empty  */
#line 1214 "bison_parser.y"
              { (yyval.hierarchical_t) = HierarchicalClause{nullptr, nullptr}; }
#line 5434 "bison_parser.cpp"
    break;

  case 155: /* query_primary: SELECT opt_top opt_distinct select_list opt_from_clause opt_where opt_hierarchical_clause opt_group  */
#line 1220 "bison_parser.y"
                                                                                                                    {
  (yyval.select_stmt) = new SelectStatement();
  (yyval.select_stmt)->limit = (yyvsp[-6].limit);
  (yyval.select_stmt)->selectDistinct = (yyvsp[-5].bval);
  (yyval.select_stmt)->selectList = (yyvsp[-4].expr_vec);
  (yyval.select_stmt)->fromTable = (yyvsp[-3].table);
  (yyval.select_stmt)->whereClause = (yyvsp[-2].expr);
  (yyval.select_stmt)->startWith = (yyvsp[-1].hierarchical_t).startWith;
  (yyval.select_stmt)->connectBy = (yyvsp[-1].hierarchical_t).connectBy;
  (yyval.select_stmt)->groupBy = (yyvsp[0].group_t);
}
#line 5450 "bison_parser.cpp"
    break;

  case 156: /* opt_distinct: DISTINCT  */
#line 1232 "bison_parser.y"
                        { (yyval.bval) = true; }
#line 5456 "bison_parser.cpp"
    break;

  case 157: /* opt_distinct: %empty  */
#line 1233 "bison_parser.y"
              { (yyval.bval) = false; }
#line 5462 "bison_parser.cpp"
    break;

  case 159: /* opt_from_clause: from_clause  */
#line 1237 "bison_parser.y"
                              { (yyval.table) = (yyvsp[0].table); }
#line 5468 "bison_parser.cpp"
    break;

  case 160: /* opt_from_clause: %empty  */
#line 1238 "bison_parser.y"
              { (yyval.table) = nullptr; }
#line 5474 "bison_parser.cpp"
    break;

  case 161: /* from_clause: FROM table_ref  */
#line 1240 "bison_parser.y"
                             { (yyval.table) = (yyvsp[0].table); }
#line 5480 "bison_parser.cpp"
    break;

  case 162: /* opt_where: WHERE expr  */
#line 1242 "bison_parser.y"
                       { (yyval.expr) = (yyvsp[0].expr); }
#line 5486 "bison_parser.cpp"
    break;

  case 163: /* opt_where: %empty  */
#line 1243 "bison_parser.y"
              { (yyval.expr) = nullptr; }
#line 5492 "bison_parser.cpp"
    break;

  case 164: /* opt_group: GROUP BY expr_list opt_having  */
#line 1245 "bison_parser.y"
                                          {
  (yyval.group_t) = new GroupByDescription();
  (yyval.group_t)->columns = (yyvsp[-1].expr_vec);
  (yyval.group_t)->having = (yyvsp[0].expr);
}
#line 5502 "bison_parser.cpp"
    break;

  case 165: /* opt_group: %empty  */
#line 1250 "bison_parser.y"
              { (yyval.group_t) = nullptr; }
#line 5508 "bison_parser.cpp"
    break;

  case 166: /* opt_having: HAVING expr  */
#line 1252 "bison_parser.y"
                         { (yyval.expr) = (yyvsp[0].expr); }
#line 5514 "bison_parser.cpp"
    break;

  case 167: /* opt_having: %empty  */
#line 1253 "bison_parser.y"
              { (yyval.expr) = nullptr; }
#line 5520 "bison_parser.cpp"
    break;

  case 168: /* opt_within_group: WITHIN_GROUP '(' ORDER BY order_list ')'  */
#line 1258 "bison_parser.y"
                                                            { (yyval.order_vec) = (yyvsp[-1].order_vec); }
#line 5526 "bison_parser.cpp"
    break;

  case 169: /* opt_within_group: %empty  */
#line 1259 "bison_parser.y"
              { (yyval.order_vec) = nullptr; }
#line 5532 "bison_parser.cpp"
    break;

  case 170: /* opt_order: ORDER BY order_list  */
#line 1261 "bison_parser.y"
                                { (yyval.order_vec) = (yyvsp[0].order_vec); }
#line 5538 "bison_parser.cpp"
    break;

  case 171: /* opt_order: %empty  */
#line 1262 "bison_parser.y"
              { (yyval.order_vec) = nullptr; }
#line 5544 "bison_parser.cpp"
    break;

  case 172: /* order_list: order_desc  */
#line 1264 "bison_parser.y"
                        {
  (yyval.order_vec) = new std::vector<OrderDescription*>();
  (yyval.order_vec)->push_back((yyvsp[0].order));
}
#line 5553 "bison_parser.cpp"
    break;

  case 173: /* order_list: order_list ',' order_desc  */
#line 1268 "bison_parser.y"
                            {
  (yyvsp[-2].order_vec)->push_back((yyvsp[0].order));
  (yyval.order_vec) = (yyvsp[-2].order_vec);
}
#line 5562 "bison_parser.cpp"
    break;

  case 174: /* order_desc: expr opt_order_type opt_null_ordering  */
#line 1273 "bison_parser.y"
                                                   { (yyval.order) = new OrderDescription((yyvsp[-1].order_type), (yyvsp[-2].expr), (yyvsp[0].null_ordering_t)); }
#line 5568 "bison_parser.cpp"
    break;

  case 175: /* opt_order_type: ASC  */
#line 1275 "bison_parser.y"
                     { (yyval.order_type) = kOrderAsc; }
#line 5574 "bison_parser.cpp"
    break;

  case 176: /* opt_order_type: DESC  */
#line 1276 "bison_parser.y"
       { (yyval.order_type) = kOrderDesc; }
#line 5580 "bison_parser.cpp"
    break;

  case 177: /* opt_order_type: %empty  */
#line 1277 "bison_parser.y"
              { (yyval.order_type) = kOrderAsc; }
#line 5586 "bison_parser.cpp"
    break;

  case 178: /* opt_null_ordering: %empty  */
#line 1279 "bison_parser.y"
                                { (yyval.null_ordering_t) = NullOrdering::Undefined; }
#line 5592 "bison_parser.cpp"
    break;

  case 179: /* opt_null_ordering: IDENTIFIER IDENTIFIER  */
#line 1280 "bison_parser.y"
                        {
  auto null_ordering = NullOrdering::Undefined;
  if (strcasecmp((yyvsp[-1].sval), "nulls") == 0) {
    if (strcasecmp((yyvsp[0].sval), "first") == 0) {
      null_ordering = NullOrdering::First;
    } else if (strcasecmp((yyvsp[0].sval), "last") == 0) {
      null_ordering = NullOrdering::Last;
    }
  }
  free((yyvsp[-1].sval));
  free((yyvsp[0].sval));

  if (null_ordering == NullOrdering::Undefined) {
    yyerror(&yyloc, result, scanner, "Expected NULLS FIRST or NULLS LAST ordering.");
    YYERROR;
  }

  (yyval.null_ordering_t) = null_ordering;
}
#line 5616 "bison_parser.cpp"
    break;

  case 180: /* opt_top: TOP int_literal  */
#line 1304 "bison_parser.y"
                          { (yyval.limit) = new LimitDescription((yyvsp[0].expr), nullptr); }
#line 5622 "bison_parser.cpp"
    break;

  case 181: /* opt_top: TOP '(' expr ')'  */
#line 1305 "bison_parser.y"
                   { (yyval.limit) = new LimitDescription((yyvsp[-1].expr), nullptr); }
#line 5628 "bison_parser.cpp"
    break;

  case 182: /* opt_top: %empty  */
#line 1306 "bison_parser.y"
              { (yyval.limit) = nullptr; }
#line 5634 "bison_parser.cpp"
    break;

  case 183: /* opt_limit: LIMIT expr  */
#line 1308 "bison_parser.y"
                       { (yyval.limit) = new LimitDescription((yyvsp[0].expr), nullptr); }
#line 5640 "bison_parser.cpp"
    break;

  case 184: /* opt_limit: OFFSET expr  */
#line 1309 "bison_parser.y"
              { (yyval.limit) = new LimitDescription(nullptr, (yyvsp[0].expr)); }
#line 5646 "bison_parser.cpp"
    break;

  case 185: /* opt_limit: LIMIT expr OFFSET expr  */
#line 1310 "bison_parser.y"
                         { (yyval.limit) = new LimitDescription((yyvsp[-2].expr), (yyvsp[0].expr)); }
#line 5652 "bison_parser.cpp"
    break;

  case 186: /* opt_limit: LIMIT ALL  */
#line 1311 "bison_parser.y"
            { (yyval.limit) = new LimitDescription(nullptr, nullptr); }
#line 5658 "bison_parser.cpp"
    break;

  case 187: /* opt_limit: LIMIT ALL OFFSET expr  */
#line 1312 "bison_parser.y"
                        { (yyval.limit) = new LimitDescription(nullptr, (yyvsp[0].expr)); }
#line 5664 "bison_parser.cpp"
    break;

  case 188: /* opt_limit: OFFSET expr ROWS FETCH NEXT expr ROWS ONLY  */
#line 1313 "bison_parser.y"
                                             { (yyval.limit) = new LimitDescription((yyvsp[-2].expr), (yyvsp[-6].expr)); }
#line 5670 "bison_parser.cpp"
    break;

  case 189: /* opt_limit: %empty  */
#line 1314 "bison_parser.y"
              { (yyval.limit) = nullptr; }
#line 5676 "bison_parser.cpp"
    break;

  case 190: /* expr_list: expr_alias  */
#line 1319 "bison_parser.y"
                       {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back((yyvsp[0].expr));
}
#line 5685 "bison_parser.cpp"
    break;

  case 191: /* expr_list: expr_list ',' expr_alias  */
#line 1323 "bison_parser.y"
                           {
  (yyvsp[-2].expr_vec)->push_back((yyvsp[0].expr));
  (yyval.expr_vec) = (yyvsp[-2].expr_vec);
}
#line 5694 "bison_parser.cpp"
    break;

  case 192: /* opt_extended_literal_list: extended_literal_list  */
#line 1329 "bison_parser.y"
                                                  { (yyval.expr_vec) = (yyvsp[0].expr_vec); }
#line 5700 "bison_parser.cpp"
    break;

  case 193: /* opt_extended_literal_list: %empty  */
#line 1330 "bison_parser.y"
              { (yyval.expr_vec) = nullptr; }
#line 5706 "bison_parser.cpp"
    break;

  case 194: /* extended_literal_list: casted_extended_literal  */
#line 1332 "bison_parser.y"
                                                {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back((yyvsp[0].expr));
}
#line 5715 "bison_parser.cpp"
    break;

  case 195: /* extended_literal_list: extended_literal_list ',' casted_extended_literal  */
#line 1336 "bison_parser.y"
                                                    {
  (yyvsp[-2].expr_vec)->push_back((yyvsp[0].expr));
  (yyval.expr_vec) = (yyvsp[-2].expr_vec);
}
#line 5724 "bison_parser.cpp"
    break;

  case 197: /* casted_extended_literal: CAST '(' extended_literal AS column_type ')'  */
#line 1341 "bison_parser.y"
                                                                                          {
  (yyval.expr) = Expr::makeCast((yyvsp[-3].expr), (yyvsp[-1].column_type_t));
}
#line 5732 "bison_parser.cpp"
    break;

  case 198: /* extended_literal: literal  */
#line 1345 "bison_parser.y"
                           { (yyval.expr) = (yyvsp[0].expr); }
#line 5738 "bison_parser.cpp"
    break;

  case 199: /* extended_literal: '-' num_literal  */
#line 1346 "bison_parser.y"
                  { (yyval.expr) = Expr::makeOpUnary(kOpUnaryMinus, (yyvsp[0].expr)); }
#line 5744 "bison_parser.cpp"
    break;

  case 200: /* extended_literal: '-' interval_literal  */
#line 1347 "bison_parser.y"
                       { (yyval.expr) = Expr::makeOpUnary(kOpUnaryMinus, (yyvsp[0].expr)); }
#line 5750 "bison_parser.cpp"
    break;

  case 201: /* expr_alias: expr opt_alias  */
#line 1349 "bison_parser.y"
                            {
  (yyval.expr) = (yyvsp[-1].expr);
  if ((yyvsp[0].alias_t)) {
    (yyval.expr)->alias = (yyvsp[0].alias_t)->name;
    (yyvsp[0].alias_t)->name = nullptr;
    delete (yyvsp[0].alias_t);
  }
}
#line 5763 "bison_parser.cpp"
    break;

  case 207: /* operand: '(' expr ')'  */
#line 1360 "bison_parser.y"
                       { (yyval.expr) = (yyvsp[-1].expr); }
#line 5769 "bison_parser.cpp"
    break;

  case 218: /* operand: subquery  */
#line 1362 "bison_parser.y"
                          {
  (yyval.expr) = Expr::makeSelect((yyvsp[0].select_stmt));
}
#line 5777 "bison_parser.cpp"
    break;

  case 221: /* scalar_expr: column_name OUTERJOIN  */
#line 1370 "bison_parser.y"
                        { (yyval.expr) = Expr::makeOpUnary(kOpOuterJoin, (yyvsp[-1].expr)); }
#line 5783 "bison_parser.cpp"
    break;

  case 222: /* unary_expr: '-' operand  */
#line 1372 "bison_parser.y"
                         { (yyval.expr) = Expr::makeOpUnary(kOpUnaryMinus, (yyvsp[0].expr)); }
#line 5789 "bison_parser.cpp"
    break;

  case 223: /* unary_expr: PRIOR operand  */
#line 1374 "bison_parser.y"
                { (yyval.expr) = Expr::makeOpUnary(kOpPrior, (yyvsp[0].expr)); }
#line 5795 "bison_parser.cpp"
    break;

  case 224: /* unary_expr: NOT operand  */
#line 1375 "bison_parser.y"
              { (yyval.expr) = Expr::makeOpUnary(kOpNot, (yyvsp[0].expr)); }
#line 5801 "bison_parser.cpp"
    break;

  case 225: /* unary_expr: operand ISNULL  */
#line 1376 "bison_parser.y"
                 { (yyval.expr) = Expr::makeOpUnary(kOpIsNull, (yyvsp[-1].expr)); }
#line 5807 "bison_parser.cpp"
    break;

  case 226: /* unary_expr: operand IS NULL  */
#line 1377 "bison_parser.y"
                  { (yyval.expr) = Expr::makeOpUnary(kOpIsNull, (yyvsp[-2].expr)); }
#line 5813 "bison_parser.cpp"
    break;

  case 227: /* unary_expr: operand IS NOT NULL  */
#line 1378 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeOpUnary(kOpIsNull, (yyvsp[-3].expr))); }
#line 5819 "bison_parser.cpp"
    break;

  case 229: /* binary_expr: operand '-' operand  */
#line 1380 "bison_parser.y"
                                              { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpMinus, (yyvsp[0].expr)); }
#line 5825 "bison_parser.cpp"
    break;

  case 230: /* binary_expr: operand '+' operand  */
#line 1381 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpPlus, (yyvsp[0].expr)); }
#line 5831 "bison_parser.cpp"
    break;

  case 231: /* binary_expr: operand '/' operand  */
#line 1382 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpSlash, (yyvsp[0].expr)); }
#line 5837 "bison_parser.cpp"
    break;

  case 232: /* binary_expr: operand '*' operand  */
#line 1383 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpAsterisk, (yyvsp[0].expr)); }
#line 5843 "bison_parser.cpp"
    break;

  case 233: /* binary_expr: operand '%' operand  */
#line 1384 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpPercentage, (yyvsp[0].expr)); }
#line 5849 "bison_parser.cpp"
    break;

  case 234: /* binary_expr: operand '^' operand  */
#line 1385 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpCaret, (yyvsp[0].expr)); }
#line 5855 "bison_parser.cpp"
    break;

  case 235: /* binary_expr: operand LIKE operand  */
#line 1386 "bison_parser.y"
                       { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpLike, (yyvsp[0].expr)); }
#line 5861 "bison_parser.cpp"
    break;

  case 236: /* binary_expr: operand NOT LIKE operand  */
#line 1387 "bison_parser.y"
                           { (yyval.expr) = Expr::makeOpBinary((yyvsp[-3].expr), kOpNotLike, (yyvsp[0].expr)); }
#line 5867 "bison_parser.cpp"
    break;

  case 237: /* binary_expr: operand ILIKE operand  */
#line 1388 "bison_parser.y"
                        { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpILike, (yyvsp[0].expr)); }
#line 5873 "bison_parser.cpp"
    break;

  case 238: /* binary_expr: operand CONCAT operand  */
#line 1389 "bison_parser.y"
                         { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpConcat, (yyvsp[0].expr)); }
#line 5879 "bison_parser.cpp"
    break;

  case 239: /* logic_expr: expr AND expr  */
#line 1391 "bison_parser.y"
                           { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpAnd, (yyvsp[0].expr)); }
#line 5885 "bison_parser.cpp"
    break;

  case 240: /* logic_expr: expr OR expr  */
#line 1392 "bison_parser.y"
               { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpOr, (yyvsp[0].expr)); }
#line 5891 "bison_parser.cpp"
    break;

  case 241: /* in_expr: operand IN '(' expr_list ')'  */
#line 1394 "bison_parser.y"
                                       { (yyval.expr) = Expr::makeInOperator((yyvsp[-4].expr), (yyvsp[-1].expr_vec)); }
#line 5897 "bison_parser.cpp"
    break;

  case 242: /* in_expr: operand NOT IN '(' expr_list ')'  */
#line 1395 "bison_parser.y"
                                   { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeInOperator((yyvsp[-5].expr), (yyvsp[-1].expr_vec))); }
#line 5903 "bison_parser.cpp"
    break;

  case 243: /* in_expr: operand IN subquery  */
#line 1396 "bison_parser.y"
                      { (yyval.expr) = Expr::makeInOperator((yyvsp[-2].expr), (yyvsp[0].select_stmt)); }
#line 5909 "bison_parser.cpp"
    break;

  case 244: /* in_expr: operand NOT IN subquery  */
#line 1397 "bison_parser.y"
                          { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeInOperator((yyvsp[-3].expr), (yyvsp[0].select_stmt))); }
#line 5915 "bison_parser.cpp"
    break;

  case 245: /* in_expr: '(' row_expr_list ')' IN subquery  */
#line 1401 "bison_parser.y"
                                    { (yyval.expr) = Expr::makeInOperator(Expr::makeArray((yyvsp[-3].expr_vec)), (yyvsp[0].select_stmt)); }
#line 5921 "bison_parser.cpp"
    break;

  case 246: /* in_expr: '(' row_expr_list ')' NOT IN subquery  */
#line 1402 "bison_parser.y"
                                        { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeInOperator(Expr::makeArray((yyvsp[-4].expr_vec)), (yyvsp[0].select_stmt))); }
#line 5927 "bison_parser.cpp"
    break;

  case 247: /* in_expr: '(' row_expr_list ')' IN '(' in_row_list ')'  */
#line 1404 "bison_parser.y"
                                               { (yyval.expr) = Expr::makeInOperator(Expr::makeArray((yyvsp[-5].expr_vec)), (yyvsp[-1].expr_vec)); }
#line 5933 "bison_parser.cpp"
    break;

  case 248: /* in_expr: '(' row_expr_list ')' NOT IN '(' in_row_list ')'  */
#line 1405 "bison_parser.y"
                                                   { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeInOperator(Expr::makeArray((yyvsp[-6].expr_vec)), (yyvsp[-1].expr_vec))); }
#line 5939 "bison_parser.cpp"
    break;

  case 249: /* in_row_list: '(' row_expr_list ')'  */
#line 1409 "bison_parser.y"
                                    {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back(Expr::makeArray((yyvsp[-1].expr_vec)));
}
#line 5948 "bison_parser.cpp"
    break;

  case 250: /* in_row_list: in_row_list ',' '(' row_expr_list ')'  */
#line 1413 "bison_parser.y"
                                        {
  (yyvsp[-4].expr_vec)->push_back(Expr::makeArray((yyvsp[-1].expr_vec)));
  (yyval.expr_vec) = (yyvsp[-4].expr_vec);
}
#line 5957 "bison_parser.cpp"
    break;

  case 251: /* row_expr_list: expr ',' expr  */
#line 1420 "bison_parser.y"
                              {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back((yyvsp[-2].expr));
  (yyval.expr_vec)->push_back((yyvsp[0].expr));
}
#line 5967 "bison_parser.cpp"
    break;

  case 252: /* row_expr_list: row_expr_list ',' expr  */
#line 1425 "bison_parser.y"
                         {
  (yyvsp[-2].expr_vec)->push_back((yyvsp[0].expr));
  (yyval.expr_vec) = (yyvsp[-2].expr_vec);
}
#line 5976 "bison_parser.cpp"
    break;

  case 253: /* case_expr: CASE expr case_list END  */
#line 1432 "bison_parser.y"
                                    { (yyval.expr) = Expr::makeCase((yyvsp[-2].expr), (yyvsp[-1].expr), nullptr); }
#line 5982 "bison_parser.cpp"
    break;

  case 254: /* case_expr: CASE expr case_list ELSE expr END  */
#line 1433 "bison_parser.y"
                                    { (yyval.expr) = Expr::makeCase((yyvsp[-4].expr), (yyvsp[-3].expr), (yyvsp[-1].expr)); }
#line 5988 "bison_parser.cpp"
    break;

  case 255: /* case_expr: CASE case_list END  */
#line 1434 "bison_parser.y"
                     { (yyval.expr) = Expr::makeCase(nullptr, (yyvsp[-1].expr), nullptr); }
#line 5994 "bison_parser.cpp"
    break;

  case 256: /* case_expr: CASE case_list ELSE expr END  */
#line 1435 "bison_parser.y"
                               { (yyval.expr) = Expr::makeCase(nullptr, (yyvsp[-3].expr), (yyvsp[-1].expr)); }
#line 6000 "bison_parser.cpp"
    break;

  case 257: /* case_list: WHEN expr THEN expr  */
#line 1437 "bison_parser.y"
                                { (yyval.expr) = Expr::makeCaseList(Expr::makeCaseListElement((yyvsp[-2].expr), (yyvsp[0].expr))); }
#line 6006 "bison_parser.cpp"
    break;

  case 258: /* case_list: case_list WHEN expr THEN expr  */
#line 1438 "bison_parser.y"
                                { (yyval.expr) = Expr::caseListAppend((yyvsp[-4].expr), Expr::makeCaseListElement((yyvsp[-2].expr), (yyvsp[0].expr))); }
#line 6012 "bison_parser.cpp"
    break;

  case 259: /* exists_expr: EXISTS subquery  */
#line 1440 "bison_parser.y"
                              { (yyval.expr) = Expr::makeExists((yyvsp[0].select_stmt)); }
#line 6018 "bison_parser.cpp"
    break;

  case 260: /* exists_expr: NOT EXISTS subquery  */
#line 1441 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpUnary(kOpNot, Expr::makeExists((yyvsp[0].select_stmt))); }
#line 6024 "bison_parser.cpp"
    break;

  case 261: /* comp_expr: operand '=' operand  */
#line 1443 "bison_parser.y"
                                { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpEquals, (yyvsp[0].expr)); }
#line 6030 "bison_parser.cpp"
    break;

  case 262: /* comp_expr: operand EQUALS operand  */
#line 1444 "bison_parser.y"
                         { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpEquals, (yyvsp[0].expr)); }
#line 6036 "bison_parser.cpp"
    break;

  case 263: /* comp_expr: operand NOTEQUALS operand  */
#line 1445 "bison_parser.y"
                            { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpNotEquals, (yyvsp[0].expr)); }
#line 6042 "bison_parser.cpp"
    break;

  case 264: /* comp_expr: operand '<' operand  */
#line 1446 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpLess, (yyvsp[0].expr)); }
#line 6048 "bison_parser.cpp"
    break;

  case 265: /* comp_expr: operand '>' operand  */
#line 1447 "bison_parser.y"
                      { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpGreater, (yyvsp[0].expr)); }
#line 6054 "bison_parser.cpp"
    break;

  case 266: /* comp_expr: operand LESSEQ operand  */
#line 1448 "bison_parser.y"
                         { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpLessEq, (yyvsp[0].expr)); }
#line 6060 "bison_parser.cpp"
    break;

  case 267: /* comp_expr: operand GREATEREQ operand  */
#line 1449 "bison_parser.y"
                            { (yyval.expr) = Expr::makeOpBinary((yyvsp[-2].expr), kOpGreaterEq, (yyvsp[0].expr)); }
#line 6066 "bison_parser.cpp"
    break;

  case 268: /* table_function_expr: IDENTIFIER '(' ')'  */
#line 1453 "bison_parser.y"
                                         {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-2].sval), new std::vector<Expr*>(), false, nullptr);
}
#line 6074 "bison_parser.cpp"
    break;

  case 269: /* table_function_expr: IDENTIFIER '(' opt_distinct expr_list ')'  */
#line 1456 "bison_parser.y"
                                            {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-4].sval), (yyvsp[-1].expr_vec), (yyvsp[-2].bval), nullptr);
}
#line 6082 "bison_parser.cpp"
    break;

  case 270: /* table_function_expr: IDENTIFIER '.' name_after_qualifier '(' ')'  */
#line 1459 "bison_parser.y"
                                              {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-2].sval), (yyvsp[-4].sval), new std::vector<Expr*>(), false, nullptr);
}
#line 6090 "bison_parser.cpp"
    break;

  case 271: /* table_function_expr: IDENTIFIER '.' name_after_qualifier '(' opt_distinct expr_list ')'  */
#line 1462 "bison_parser.y"
                                                                     {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-4].sval), (yyvsp[-6].sval), (yyvsp[-1].expr_vec), (yyvsp[-2].bval), nullptr);
}
#line 6098 "bison_parser.cpp"
    break;

  case 272: /* table_function_expr: nonreserved_keyword '(' ')'  */
#line 1467 "bison_parser.y"
                              {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-2].sval), new std::vector<Expr*>(), false, nullptr);
}
#line 6106 "bison_parser.cpp"
    break;

  case 273: /* table_function_expr: nonreserved_keyword '(' opt_distinct expr_list ')'  */
#line 1470 "bison_parser.y"
                                                     {
  (yyval.expr) = Expr::makeFunctionRef((yyvsp[-4].sval), (yyvsp[-1].expr_vec), (yyvsp[-2].bval), nullptr);
}
#line 6114 "bison_parser.cpp"
    break;

  case 274: /* function_expr: table_function_expr opt_within_group opt_window  */
#line 1477 "bison_parser.y"
                                                                {
  (yyval.expr) = (yyvsp[-2].expr);
  (yyval.expr)->withinGroupOrder = (yyvsp[-1].order_vec);
  (yyval.expr)->windowDescription = (yyvsp[0].window_description);
}
#line 6124 "bison_parser.cpp"
    break;

  case 275: /* opt_window: OVER '(' opt_partition opt_order opt_frame_clause ')'  */
#line 1485 "bison_parser.y"
                                                                   { (yyval.window_description) = new WindowDescription((yyvsp[-3].expr_vec), (yyvsp[-2].order_vec), (yyvsp[-1].frame_description)); }
#line 6130 "bison_parser.cpp"
    break;

  case 276: /* opt_window: %empty  */
#line 1486 "bison_parser.y"
              { (yyval.window_description) = nullptr; }
#line 6136 "bison_parser.cpp"
    break;

  case 277: /* opt_partition: PARTITION BY expr_list  */
#line 1488 "bison_parser.y"
                                       { (yyval.expr_vec) = (yyvsp[0].expr_vec); }
#line 6142 "bison_parser.cpp"
    break;

  case 278: /* opt_partition: %empty  */
#line 1489 "bison_parser.y"
              { (yyval.expr_vec) = nullptr; }
#line 6148 "bison_parser.cpp"
    break;

  case 279: /* opt_frame_clause: frame_type frame_bound  */
#line 1494 "bison_parser.y"
                                          { (yyval.frame_description) = new FrameDescription{(yyvsp[-1].frame_type), (yyvsp[0].frame_bound), new FrameBound{0, kCurrentRow, false}}; }
#line 6154 "bison_parser.cpp"
    break;

  case 280: /* opt_frame_clause: frame_type BETWEEN frame_bound AND frame_bound  */
#line 1495 "bison_parser.y"
                                                 { (yyval.frame_description) = new FrameDescription{(yyvsp[-4].frame_type), (yyvsp[-2].frame_bound), (yyvsp[0].frame_bound)}; }
#line 6160 "bison_parser.cpp"
    break;

  case 281: /* opt_frame_clause: %empty  */
#line 1496 "bison_parser.y"
              {
  (yyval.frame_description) = new FrameDescription{kRange, new FrameBound{0, kPreceding, true}, new FrameBound{0, kCurrentRow, false}};
}
#line 6168 "bison_parser.cpp"
    break;

  case 282: /* frame_type: RANGE  */
#line 1500 "bison_parser.y"
                   { (yyval.frame_type) = kRange; }
#line 6174 "bison_parser.cpp"
    break;

  case 283: /* frame_type: ROWS  */
#line 1501 "bison_parser.y"
       { (yyval.frame_type) = kRows; }
#line 6180 "bison_parser.cpp"
    break;

  case 284: /* frame_type: GROUPS  */
#line 1502 "bison_parser.y"
         { (yyval.frame_type) = kGroups; }
#line 6186 "bison_parser.cpp"
    break;

  case 285: /* frame_bound: UNBOUNDED PRECEDING  */
#line 1504 "bison_parser.y"
                                  { (yyval.frame_bound) = new FrameBound{0, kPreceding, true}; }
#line 6192 "bison_parser.cpp"
    break;

  case 286: /* frame_bound: INTVAL PRECEDING  */
#line 1505 "bison_parser.y"
                   { (yyval.frame_bound) = new FrameBound{(yyvsp[-1].ival), kPreceding, false}; }
#line 6198 "bison_parser.cpp"
    break;

  case 287: /* frame_bound: UNBOUNDED FOLLOWING  */
#line 1506 "bison_parser.y"
                      { (yyval.frame_bound) = new FrameBound{0, kFollowing, true}; }
#line 6204 "bison_parser.cpp"
    break;

  case 288: /* frame_bound: INTVAL FOLLOWING  */
#line 1507 "bison_parser.y"
                   { (yyval.frame_bound) = new FrameBound{(yyvsp[-1].ival), kFollowing, false}; }
#line 6210 "bison_parser.cpp"
    break;

  case 289: /* frame_bound: CURRENT_ROW  */
#line 1508 "bison_parser.y"
              { (yyval.frame_bound) = new FrameBound{0, kCurrentRow, false}; }
#line 6216 "bison_parser.cpp"
    break;

  case 290: /* extract_expr: EXTRACT '(' datetime_field FROM expr ')'  */
#line 1510 "bison_parser.y"
                                                        { (yyval.expr) = Expr::makeExtract((yyvsp[-3].datetime_field), (yyvsp[-1].expr)); }
#line 6222 "bison_parser.cpp"
    break;

  case 291: /* next_value_expr: NEXT_VALUE_FOR table_name  */
#line 1515 "bison_parser.y"
                                            {
  auto args = new std::vector<Expr*>();
  args->push_back(Expr::makeColumnRef(qualifiedName((yyvsp[0].table_name))));
  (yyval.expr) = Expr::makeFunctionRef(strdup("NEXT VALUE FOR"), args, false, nullptr);
}
#line 6232 "bison_parser.cpp"
    break;

  case 292: /* cast_expr: CAST '(' expr AS column_type ')'  */
#line 1521 "bison_parser.y"
                                             { (yyval.expr) = Expr::makeCast((yyvsp[-3].expr), (yyvsp[-1].column_type_t)); }
#line 6238 "bison_parser.cpp"
    break;

  case 293: /* datetime_field: SECOND  */
#line 1523 "bison_parser.y"
                        { (yyval.datetime_field) = kDatetimeSecond; }
#line 6244 "bison_parser.cpp"
    break;

  case 294: /* datetime_field: MINUTE  */
#line 1524 "bison_parser.y"
         { (yyval.datetime_field) = kDatetimeMinute; }
#line 6250 "bison_parser.cpp"
    break;

  case 295: /* datetime_field: HOUR  */
#line 1525 "bison_parser.y"
       { (yyval.datetime_field) = kDatetimeHour; }
#line 6256 "bison_parser.cpp"
    break;

  case 296: /* datetime_field: DAY  */
#line 1526 "bison_parser.y"
      { (yyval.datetime_field) = kDatetimeDay; }
#line 6262 "bison_parser.cpp"
    break;

  case 297: /* datetime_field: MONTH  */
#line 1527 "bison_parser.y"
        { (yyval.datetime_field) = kDatetimeMonth; }
#line 6268 "bison_parser.cpp"
    break;

  case 298: /* datetime_field: YEAR  */
#line 1528 "bison_parser.y"
       { (yyval.datetime_field) = kDatetimeYear; }
#line 6274 "bison_parser.cpp"
    break;

  case 299: /* datetime_field_plural: SECONDS  */
#line 1530 "bison_parser.y"
                                { (yyval.datetime_field) = kDatetimeSecond; }
#line 6280 "bison_parser.cpp"
    break;

  case 300: /* datetime_field_plural: MINUTES  */
#line 1531 "bison_parser.y"
          { (yyval.datetime_field) = kDatetimeMinute; }
#line 6286 "bison_parser.cpp"
    break;

  case 301: /* datetime_field_plural: HOURS  */
#line 1532 "bison_parser.y"
        { (yyval.datetime_field) = kDatetimeHour; }
#line 6292 "bison_parser.cpp"
    break;

  case 302: /* datetime_field_plural: DAYS  */
#line 1533 "bison_parser.y"
       { (yyval.datetime_field) = kDatetimeDay; }
#line 6298 "bison_parser.cpp"
    break;

  case 303: /* datetime_field_plural: MONTHS  */
#line 1534 "bison_parser.y"
         { (yyval.datetime_field) = kDatetimeMonth; }
#line 6304 "bison_parser.cpp"
    break;

  case 304: /* datetime_field_plural: YEARS  */
#line 1535 "bison_parser.y"
        { (yyval.datetime_field) = kDatetimeYear; }
#line 6310 "bison_parser.cpp"
    break;

  case 307: /* interval_range: datetime_field TO datetime_field  */
#line 1543 "bison_parser.y"
                                                  {
  if ((yyvsp[-2].datetime_field) == kDatetimeYear && (yyvsp[0].datetime_field) == kDatetimeMonth) {
    (yyval.datetime_field) = kIntervalYearToMonth;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeDay && (yyvsp[0].datetime_field) == kDatetimeHour) {
    (yyval.datetime_field) = kIntervalDayToHour;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeDay && (yyvsp[0].datetime_field) == kDatetimeMinute) {
    (yyval.datetime_field) = kIntervalDayToMinute;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeDay && (yyvsp[0].datetime_field) == kDatetimeSecond) {
    (yyval.datetime_field) = kIntervalDayToSecond;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeHour && (yyvsp[0].datetime_field) == kDatetimeMinute) {
    (yyval.datetime_field) = kIntervalHourToMinute;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeHour && (yyvsp[0].datetime_field) == kDatetimeSecond) {
    (yyval.datetime_field) = kIntervalHourToSecond;
  } else if ((yyvsp[-2].datetime_field) == kDatetimeMinute && (yyvsp[0].datetime_field) == kDatetimeSecond) {
    (yyval.datetime_field) = kIntervalMinuteToSecond;
  } else {
    yyerror(&yyloc, result, scanner,
            "Found incorrect interval field range. Expected one of: YEAR TO MONTH, DAY TO HOUR, DAY TO MINUTE, "
            "DAY TO SECOND, HOUR TO MINUTE, HOUR TO SECOND, MINUTE TO SECOND");
    YYERROR;
  }
}
#line 6337 "bison_parser.cpp"
    break;

  case 308: /* array_expr: ARRAY '[' expr_list ']'  */
#line 1566 "bison_parser.y"
                                     { (yyval.expr) = Expr::makeArray((yyvsp[-1].expr_vec)); }
#line 6343 "bison_parser.cpp"
    break;

  case 309: /* array_index: operand '[' int_literal ']'  */
#line 1572 "bison_parser.y"
                                          {
  (yyval.expr) = Expr::makeArrayIndex((yyvsp[-3].expr), (yyvsp[-1].expr)->ival);
  delete (yyvsp[-1].expr);
}
#line 6352 "bison_parser.cpp"
    break;

  case 310: /* between_expr: operand BETWEEN operand AND operand  */
#line 1577 "bison_parser.y"
                                                   { (yyval.expr) = Expr::makeBetween((yyvsp[-4].expr), (yyvsp[-2].expr), (yyvsp[0].expr)); }
#line 6358 "bison_parser.cpp"
    break;

  case 311: /* column_name: IDENTIFIER  */
#line 1579 "bison_parser.y"
                         { (yyval.expr) = Expr::makeColumnRef((yyvsp[0].sval)); }
#line 6364 "bison_parser.cpp"
    break;

  case 312: /* column_name: IDENTIFIER '.' name_after_qualifier  */
#line 1580 "bison_parser.y"
                                      { (yyval.expr) = Expr::makeColumnRef((yyvsp[-2].sval), (yyvsp[0].sval)); }
#line 6370 "bison_parser.cpp"
    break;

  case 313: /* column_name: '*'  */
#line 1581 "bison_parser.y"
      { (yyval.expr) = Expr::makeStar(); }
#line 6376 "bison_parser.cpp"
    break;

  case 314: /* column_name: IDENTIFIER '.' '*'  */
#line 1582 "bison_parser.y"
                     { (yyval.expr) = Expr::makeStar((yyvsp[-2].sval)); }
#line 6382 "bison_parser.cpp"
    break;

  case 315: /* column_name: nonreserved_keyword  */
#line 1583 "bison_parser.y"
                      { (yyval.expr) = Expr::makeColumnRef((yyvsp[0].sval)); }
#line 6388 "bison_parser.cpp"
    break;

  case 316: /* column_name: IDENTIFIER '.' name_after_qualifier '.' name_after_qualifier  */
#line 1592 "bison_parser.y"
                                                               { (yyval.expr) = Expr::makeColumnRef((yyvsp[-4].sval), (yyvsp[-2].sval), (yyvsp[0].sval)); }
#line 6394 "bison_parser.cpp"
    break;

  case 317: /* column_name: IDENTIFIER '.' name_after_qualifier '.' name_after_qualifier '.' name_after_qualifier  */
#line 1593 "bison_parser.y"
                                                                                        {
  (yyval.expr) = Expr::makeColumnRef(dotJoin((yyvsp[-6].sval), (yyvsp[-4].sval)), (yyvsp[-2].sval), (yyvsp[0].sval));
}
#line 6402 "bison_parser.cpp"
    break;

  case 318: /* column_name: IDENTIFIER '.' name_after_qualifier '.' '*'  */
#line 1596 "bison_parser.y"
                                              {
  (yyval.expr) = Expr::makeStar((yyvsp[-2].sval));
  (yyval.expr)->schema = (yyvsp[-4].sval);
}
#line 6411 "bison_parser.cpp"
    break;

  case 319: /* column_name: IDENTIFIER '.' name_after_qualifier '.' name_after_qualifier '.' '*'  */
#line 1600 "bison_parser.y"
                                                                       {
  (yyval.expr) = Expr::makeStar((yyvsp[-2].sval));
  (yyval.expr)->schema = dotJoin((yyvsp[-6].sval), (yyvsp[-4].sval));
}
#line 6420 "bison_parser.cpp"
    break;

  case 320: /* column_name: IDENTIFIER '.' nonreserved_keyword  */
#line 1606 "bison_parser.y"
                                     { (yyval.expr) = Expr::makeColumnRef((yyvsp[-2].sval), (yyvsp[0].sval)); }
#line 6426 "bison_parser.cpp"
    break;

  case 321: /* column_name: IDENTIFIER '.' name_after_qualifier '.' nonreserved_keyword  */
#line 1607 "bison_parser.y"
                                                              { (yyval.expr) = Expr::makeColumnRef((yyvsp[-4].sval), (yyvsp[-2].sval), (yyvsp[0].sval)); }
#line 6432 "bison_parser.cpp"
    break;

  case 322: /* column_name: IDENTIFIER '.' name_after_qualifier '.' name_after_qualifier '.' nonreserved_keyword  */
#line 1608 "bison_parser.y"
                                                                                       {
  (yyval.expr) = Expr::makeColumnRef(dotJoin((yyvsp[-6].sval), (yyvsp[-4].sval)), (yyvsp[-2].sval), (yyvsp[0].sval));
}
#line 6440 "bison_parser.cpp"
    break;

  case 323: /* nonreserved_keyword: SECOND  */
#line 1616 "bison_parser.y"
                             { (yyval.sval) = strdup("SECOND"); }
#line 6446 "bison_parser.cpp"
    break;

  case 324: /* nonreserved_keyword: MINUTE  */
#line 1617 "bison_parser.y"
         { (yyval.sval) = strdup("MINUTE"); }
#line 6452 "bison_parser.cpp"
    break;

  case 325: /* nonreserved_keyword: HOUR  */
#line 1618 "bison_parser.y"
       { (yyval.sval) = strdup("HOUR"); }
#line 6458 "bison_parser.cpp"
    break;

  case 326: /* nonreserved_keyword: DAY  */
#line 1619 "bison_parser.y"
      { (yyval.sval) = strdup("DAY"); }
#line 6464 "bison_parser.cpp"
    break;

  case 327: /* nonreserved_keyword: MONTH  */
#line 1620 "bison_parser.y"
        { (yyval.sval) = strdup("MONTH"); }
#line 6470 "bison_parser.cpp"
    break;

  case 328: /* nonreserved_keyword: YEAR  */
#line 1621 "bison_parser.y"
       { (yyval.sval) = strdup("YEAR"); }
#line 6476 "bison_parser.cpp"
    break;

  case 329: /* nonreserved_keyword: SECONDS  */
#line 1622 "bison_parser.y"
          { (yyval.sval) = strdup("SECONDS"); }
#line 6482 "bison_parser.cpp"
    break;

  case 330: /* nonreserved_keyword: MINUTES  */
#line 1623 "bison_parser.y"
          { (yyval.sval) = strdup("MINUTES"); }
#line 6488 "bison_parser.cpp"
    break;

  case 331: /* nonreserved_keyword: HOURS  */
#line 1624 "bison_parser.y"
        { (yyval.sval) = strdup("HOURS"); }
#line 6494 "bison_parser.cpp"
    break;

  case 332: /* nonreserved_keyword: DAYS  */
#line 1625 "bison_parser.y"
       { (yyval.sval) = strdup("DAYS"); }
#line 6500 "bison_parser.cpp"
    break;

  case 333: /* nonreserved_keyword: MONTHS  */
#line 1626 "bison_parser.y"
         { (yyval.sval) = strdup("MONTHS"); }
#line 6506 "bison_parser.cpp"
    break;

  case 334: /* nonreserved_keyword: YEARS  */
#line 1627 "bison_parser.y"
        { (yyval.sval) = strdup("YEARS"); }
#line 6512 "bison_parser.cpp"
    break;

  case 335: /* nonreserved_keyword: ISNULL  */
#line 1628 "bison_parser.y"
         { (yyval.sval) = strdup("ISNULL"); }
#line 6518 "bison_parser.cpp"
    break;

  case 336: /* nonreserved_keyword: FORMAT  */
#line 1629 "bison_parser.y"
         { (yyval.sval) = strdup("FORMAT"); }
#line 6524 "bison_parser.cpp"
    break;

  case 337: /* nonreserved_keyword: CHAR  */
#line 1630 "bison_parser.y"
       { (yyval.sval) = strdup("CHAR"); }
#line 6530 "bison_parser.cpp"
    break;

  case 338: /* nonreserved_keyword: VARCHAR  */
#line 1631 "bison_parser.y"
          { (yyval.sval) = strdup("VARCHAR"); }
#line 6536 "bison_parser.cpp"
    break;

  case 339: /* nonreserved_keyword: INT  */
#line 1632 "bison_parser.y"
      { (yyval.sval) = strdup("INT"); }
#line 6542 "bison_parser.cpp"
    break;

  case 340: /* nonreserved_keyword: INTEGER  */
#line 1633 "bison_parser.y"
          { (yyval.sval) = strdup("INTEGER"); }
#line 6548 "bison_parser.cpp"
    break;

  case 341: /* nonreserved_keyword: DATETIME  */
#line 1634 "bison_parser.y"
           { (yyval.sval) = strdup("DATETIME"); }
#line 6554 "bison_parser.cpp"
    break;

  case 342: /* nonreserved_keyword: TIMESTAMP  */
#line 1635 "bison_parser.y"
            { (yyval.sval) = strdup("TIMESTAMP"); }
#line 6560 "bison_parser.cpp"
    break;

  case 343: /* nonreserved_keyword: NEXT  */
#line 1636 "bison_parser.y"
       { (yyval.sval) = strdup("NEXT"); }
#line 6566 "bison_parser.cpp"
    break;

  case 344: /* datetime_keyword: CURRENT_DATE  */
#line 1642 "bison_parser.y"
                                { (yyval.sval) = strdup("CURRENT_DATE"); }
#line 6572 "bison_parser.cpp"
    break;

  case 345: /* datetime_keyword: CURRENT_TIME  */
#line 1643 "bison_parser.y"
               { (yyval.sval) = strdup("CURRENT_TIME"); }
#line 6578 "bison_parser.cpp"
    break;

  case 346: /* datetime_keyword: CURRENT_TIMESTAMP  */
#line 1644 "bison_parser.y"
                    { (yyval.sval) = strdup("CURRENT_TIMESTAMP"); }
#line 6584 "bison_parser.cpp"
    break;

  case 363: /* string_literal: STRING  */
#line 1660 "bison_parser.y"
                        { (yyval.expr) = Expr::makeLiteral((yyvsp[0].sval)); }
#line 6590 "bison_parser.cpp"
    break;

  case 364: /* bool_literal: TRUE  */
#line 1662 "bison_parser.y"
                    { (yyval.expr) = Expr::makeLiteral(true); }
#line 6596 "bison_parser.cpp"
    break;

  case 365: /* bool_literal: FALSE  */
#line 1663 "bison_parser.y"
        { (yyval.expr) = Expr::makeLiteral(false); }
#line 6602 "bison_parser.cpp"
    break;

  case 366: /* num_literal: FLOATVAL  */
#line 1665 "bison_parser.y"
                       { (yyval.expr) = Expr::makeLiteral((yyvsp[0].fval)); }
#line 6608 "bison_parser.cpp"
    break;

  case 368: /* int_literal: INTVAL  */
#line 1668 "bison_parser.y"
                     { (yyval.expr) = Expr::makeLiteral((yyvsp[0].ival)); }
#line 6614 "bison_parser.cpp"
    break;

  case 369: /* null_literal: NULL  */
#line 1670 "bison_parser.y"
                    { (yyval.expr) = Expr::makeNullLiteral(); }
#line 6620 "bison_parser.cpp"
    break;

  case 370: /* date_literal: DATE STRING  */
#line 1672 "bison_parser.y"
                           {
  int day{0}, month{0}, year{0}, chars_parsed{0};
  // If the whole string is parsed, chars_parsed points to the terminating null byte after the last character
  if (sscanf((yyvsp[0].sval), "%4d-%2d-%2d%n", &day, &month, &year, &chars_parsed) != 3 || (yyvsp[0].sval)[chars_parsed] != 0) {
    free((yyvsp[0].sval));
    yyerror(&yyloc, result, scanner, "Found incorrect date format. Expected format: YYYY-MM-DD");
    YYERROR;
  }
  (yyval.expr) = Expr::makeDateLiteral((yyvsp[0].sval));
}
#line 6635 "bison_parser.cpp"
    break;

  case 371: /* date_literal: CURRENT_DATE  */
#line 1684 "bison_parser.y"
               { (yyval.expr) = Expr::makeDateLiteral(nullptr); }
#line 6641 "bison_parser.cpp"
    break;

  case 372: /* date_literal: CURRENT_DATE '(' ')'  */
#line 1685 "bison_parser.y"
                       { (yyval.expr) = Expr::makeDateLiteral(nullptr); }
#line 6647 "bison_parser.cpp"
    break;

  case 373: /* time_literal: TIME STRING  */
#line 1691 "bison_parser.y"
                           { (yyval.expr) = Expr::makeTimeLiteral((yyvsp[0].sval)); }
#line 6653 "bison_parser.cpp"
    break;

  case 374: /* time_literal: CURRENT_TIME  */
#line 1692 "bison_parser.y"
               { (yyval.expr) = Expr::makeTimeLiteral(nullptr); }
#line 6659 "bison_parser.cpp"
    break;

  case 375: /* time_literal: CURRENT_TIME '(' ')'  */
#line 1693 "bison_parser.y"
                       { (yyval.expr) = Expr::makeTimeLiteral(nullptr); }
#line 6665 "bison_parser.cpp"
    break;

  case 376: /* time_literal: CURRENT_TIME '(' INTVAL ')'  */
#line 1694 "bison_parser.y"
                              {
  if ((yyvsp[-1].ival) < 0) {
    yyerror(&yyloc, result, scanner, "The precision of CURRENT_TIME cannot be negative.");
    YYERROR;
  }
  (yyval.expr) = Expr::makeTimeLiteral(nullptr);
  (yyval.expr)->ival = (yyvsp[-1].ival);
}
#line 6678 "bison_parser.cpp"
    break;

  case 377: /* timestamp_literal: TIMESTAMP STRING  */
#line 1703 "bison_parser.y"
                                     { (yyval.expr) = Expr::makeTimestampLiteral((yyvsp[0].sval)); }
#line 6684 "bison_parser.cpp"
    break;

  case 378: /* timestamp_literal: CURRENT_TIMESTAMP  */
#line 1704 "bison_parser.y"
                    { (yyval.expr) = Expr::makeTimestampLiteral(nullptr); }
#line 6690 "bison_parser.cpp"
    break;

  case 379: /* timestamp_literal: CURRENT_TIMESTAMP '(' ')'  */
#line 1705 "bison_parser.y"
                            { (yyval.expr) = Expr::makeTimestampLiteral(nullptr); }
#line 6696 "bison_parser.cpp"
    break;

  case 380: /* timestamp_literal: CURRENT_TIMESTAMP '(' INTVAL ')'  */
#line 1706 "bison_parser.y"
                                   {
  if ((yyvsp[-1].ival) < 0) {
    yyerror(&yyloc, result, scanner, "The precision of CURRENT_TIMESTAMP cannot be negative.");
    YYERROR;
  }
  (yyval.expr) = Expr::makeTimestampLiteral(nullptr);
  (yyval.expr)->ival = (yyvsp[-1].ival);
}
#line 6709 "bison_parser.cpp"
    break;

  case 381: /* interval_literal: INTVAL duration_field  */
#line 1715 "bison_parser.y"
                                         { (yyval.expr) = Expr::makeIntervalLiteral((yyvsp[-1].ival), (yyvsp[0].datetime_field)); }
#line 6715 "bison_parser.cpp"
    break;

  case 382: /* interval_literal: INTERVAL STRING datetime_field  */
#line 1716 "bison_parser.y"
                                 {
  std::int64_t duration{};
  const char* end = parseIntervalDuration((yyvsp[-1].sval), duration);
  // With an explicit field, keep the original text unless the whole value fits in ival.
  if (end && *end == '\0') {
    free((yyvsp[-1].sval));
    (yyval.expr) = Expr::makeIntervalLiteral(duration, (yyvsp[0].datetime_field));
  } else {
    (yyval.expr) = Expr::makeIntervalRangeLiteral((yyvsp[-1].sval), (yyvsp[0].datetime_field));
  }
}
#line 6731 "bison_parser.cpp"
    break;

  case 383: /* interval_literal: INTERVAL STRING interval_range  */
#line 1729 "bison_parser.y"
                                 { (yyval.expr) = Expr::makeIntervalRangeLiteral((yyvsp[-1].sval), (yyvsp[0].datetime_field)); }
#line 6737 "bison_parser.cpp"
    break;

  case 384: /* interval_literal: INTERVAL STRING  */
#line 1730 "bison_parser.y"
                  {
  std::int64_t duration{};
  const char* end = parseIntervalDuration((yyvsp[0].sval), duration);
  // 'seconds' and 'minutes' are the longest accepted interval qualifiers (7 chars) + null byte
  char unit_string[8];
  char trailing{};
  if (!end || sscanf(end, "%7s%c", unit_string, &trailing) != 1) {
    free((yyvsp[0].sval));
    yyerror(&yyloc, result, scanner, "Found incorrect interval format. Expected format: INTEGER INTERVAL_QUALIFIER");
    YYERROR;
  }
  free((yyvsp[0].sval));

  DatetimeField unit = kDatetimeNone;
  if (strcasecmp(unit_string, "second") == 0 || strcasecmp(unit_string, "seconds") == 0) {
    unit = kDatetimeSecond;
  } else if (strcasecmp(unit_string, "minute") == 0 || strcasecmp(unit_string, "minutes") == 0) {
    unit = kDatetimeMinute;
  } else if (strcasecmp(unit_string, "hour") == 0 || strcasecmp(unit_string, "hours") == 0) {
    unit = kDatetimeHour;
  } else if (strcasecmp(unit_string, "day") == 0 || strcasecmp(unit_string, "days") == 0) {
    unit = kDatetimeDay;
  } else if (strcasecmp(unit_string, "month") == 0 || strcasecmp(unit_string, "months") == 0) {
    unit = kDatetimeMonth;
  } else if (strcasecmp(unit_string, "year") == 0 || strcasecmp(unit_string, "years") == 0) {
    unit = kDatetimeYear;
  } else {
    yyerror(&yyloc, result, scanner, "Interval qualifier is unknown.");
    YYERROR;
  }
  (yyval.expr) = Expr::makeIntervalLiteral(duration, unit);
}
#line 6774 "bison_parser.cpp"
    break;

  case 385: /* param_expr: '?'  */
#line 1763 "bison_parser.y"
                 {
  (yyval.expr) = Expr::makeParameter(yylloc.total_column);
  (yyval.expr)->ival2 = yylloc.total_column - 1;  // source column (0-based) of the '?' token
  yyloc.param_list.push_back((yyval.expr));
}
#line 6784 "bison_parser.cpp"
    break;

  case 386: /* param_expr: DOLLAR_PARAM  */
#line 1768 "bison_parser.y"
               {
  if ((yyvsp[0].ival) < 1) {
    yyerror(&yyloc, result, scanner, "$0 is not a valid positional parameter.");
    YYERROR;
  }
  (yyval.expr) = Expr::makeDollarParameter((yyvsp[0].ival));
  // length of $N token: 1 for '$' + digit count of N
  int64_t dollarLen = 1;
  for (int64_t v = (yyvsp[0].ival); v > 0; v /= 10) ++dollarLen;
  (yyval.expr)->ival2 = yylloc.total_column - dollarLen;
  yyloc.param_list.push_back((yyval.expr));
}
#line 6801 "bison_parser.cpp"
    break;

  case 387: /* param_expr: NAMED_PARAM  */
#line 1780 "bison_parser.y"
              {
  (yyval.expr) = Expr::makeNamedParameter((yyvsp[0].sval));
  (yyval.expr)->ival2 = yylloc.total_column - 1 - (int64_t)strlen((yyvsp[0].sval));
  yyloc.param_list.push_back((yyval.expr));
}
#line 6811 "bison_parser.cpp"
    break;

  case 389: /* table_ref: table_ref_commalist ',' table_ref_atomic  */
#line 1789 "bison_parser.y"
                                                                        {
  (yyvsp[-2].table_vec)->push_back((yyvsp[0].table));
  auto tbl = new TableRef(kTableCrossProduct);
  tbl->list = (yyvsp[-2].table_vec);
  (yyval.table) = tbl;
}
#line 6822 "bison_parser.cpp"
    break;

  case 392: /* table_ref_atomic: ODBC_OJ table_ref_atomic '}'  */
#line 1800 "bison_parser.y"
                               { (yyval.table) = (yyvsp[-1].table); }
#line 6828 "bison_parser.cpp"
    break;

  case 394: /* nonjoin_table_ref_atomic: subquery opt_table_alias  */
#line 1802 "bison_parser.y"
                                                                     {
  auto tbl = new TableRef(kTableSelect);
  tbl->select = (yyvsp[-1].select_stmt);
  tbl->alias = (yyvsp[0].alias_t);
  (yyval.table) = tbl;
}
#line 6839 "bison_parser.cpp"
    break;

  case 395: /* nonjoin_table_ref_atomic: table_function_expr opt_table_alias  */
#line 1810 "bison_parser.y"
                                      {
  auto tbl = new TableRef(kTableFunc);
  tbl->func = (yyvsp[-1].expr);
  tbl->name = strdup((yyvsp[-1].expr)->name);
  if ((yyvsp[-1].expr)->schema) tbl->schema = strdup((yyvsp[-1].expr)->schema);
  tbl->alias = (yyvsp[0].alias_t);
  (yyval.table) = tbl;
}
#line 6852 "bison_parser.cpp"
    break;

  case 396: /* nonjoin_table_ref_atomic: '(' VALUES table_value_row_list ')' opt_table_alias  */
#line 1820 "bison_parser.y"
                                                      {
  auto tbl = new TableRef(kTableValues);
  tbl->values = (yyvsp[-2].expr_vec);
  tbl->alias = (yyvsp[0].alias_t);
  (yyval.table) = tbl;
}
#line 6863 "bison_parser.cpp"
    break;

  case 397: /* table_value_row_list: '(' expr_list ')'  */
#line 1829 "bison_parser.y"
                                         {
  (yyval.expr_vec) = new std::vector<Expr*>();
  (yyval.expr_vec)->push_back(Expr::makeArray((yyvsp[-1].expr_vec)));
}
#line 6872 "bison_parser.cpp"
    break;

  case 398: /* table_value_row_list: table_value_row_list ',' '(' expr_list ')'  */
#line 1833 "bison_parser.y"
                                             {
  (yyvsp[-4].expr_vec)->push_back(Expr::makeArray((yyvsp[-1].expr_vec)));
  (yyval.expr_vec) = (yyvsp[-4].expr_vec);
}
#line 6881 "bison_parser.cpp"
    break;

  case 399: /* table_ref_commalist: table_ref_atomic  */
#line 1838 "bison_parser.y"
                                       {
  (yyval.table_vec) = new std::vector<TableRef*>();
  (yyval.table_vec)->push_back((yyvsp[0].table));
}
#line 6890 "bison_parser.cpp"
    break;

  case 400: /* table_ref_commalist: table_ref_commalist ',' table_ref_atomic  */
#line 1842 "bison_parser.y"
                                           {
  (yyvsp[-2].table_vec)->push_back((yyvsp[0].table));
  (yyval.table_vec) = (yyvsp[-2].table_vec);
}
#line 6899 "bison_parser.cpp"
    break;

  case 401: /* table_ref_name: table_name opt_table_alias  */
#line 1847 "bison_parser.y"
                                            {
  auto tbl = new TableRef(kTableName);
  tbl->schema = (yyvsp[-1].table_name).schema;
  tbl->name = (yyvsp[-1].table_name).name;
  tbl->alias = (yyvsp[0].alias_t);
  (yyval.table) = tbl;
}
#line 6911 "bison_parser.cpp"
    break;

  case 402: /* table_ref_name_no_alias: table_name  */
#line 1855 "bison_parser.y"
                                     {
  (yyval.table) = new TableRef(kTableName);
  (yyval.table)->schema = (yyvsp[0].table_name).schema;
  (yyval.table)->name = (yyvsp[0].table_name).name;
}
#line 6921 "bison_parser.cpp"
    break;

  case 403: /* table_name: name_or_keyword  */
#line 1865 "bison_parser.y"
                             {
  (yyval.table_name).schema = nullptr;
  (yyval.table_name).name = (yyvsp[0].sval);
}
#line 6930 "bison_parser.cpp"
    break;

  case 404: /* table_name: IDENTIFIER '.' qualified_name_or_keyword  */
#line 1869 "bison_parser.y"
                                           {
  (yyval.table_name).schema = (yyvsp[-2].sval);
  (yyval.table_name).name = (yyvsp[0].sval);
}
#line 6939 "bison_parser.cpp"
    break;

  case 405: /* table_name: nonreserved_keyword '.' qualified_name_or_keyword  */
#line 1873 "bison_parser.y"
                                                    {
  (yyval.table_name).schema = (yyvsp[-2].sval);
  (yyval.table_name).name = (yyvsp[0].sval);
}
#line 6948 "bison_parser.cpp"
    break;

  case 406: /* table_name: nonreserved_keyword '.' qualified_name_or_keyword '.' qualified_name_or_keyword  */
#line 1877 "bison_parser.y"
                                                                                  {
  (yyval.table_name).schema = dotJoin((yyvsp[-4].sval), (yyvsp[-2].sval));
  (yyval.table_name).name = (yyvsp[0].sval);
}
#line 6957 "bison_parser.cpp"
    break;

  case 407: /* table_name: IDENTIFIER '.' name_after_qualifier '.' qualified_name_or_keyword  */
#line 1881 "bison_parser.y"
                                                                    {
  // Three-part (database.schema.table) name. TableName has no separate
  // database slot, so fold database+schema into schema as "database.schema" -
  // callers here only need the statement to parse, not the individual parts.
  (yyval.table_name).schema = dotJoin((yyvsp[-4].sval), (yyvsp[-2].sval));
  (yyval.table_name).name = (yyvsp[0].sval);
}
#line 6969 "bison_parser.cpp"
    break;

  case 408: /* opt_index_name: name_or_keyword  */
#line 1889 "bison_parser.y"
                                 { (yyval.sval) = (yyvsp[0].sval); }
#line 6975 "bison_parser.cpp"
    break;

  case 409: /* opt_index_name: %empty  */
#line 1890 "bison_parser.y"
              { (yyval.sval) = nullptr; }
#line 6981 "bison_parser.cpp"
    break;

  case 411: /* table_alias: AS name_or_keyword '(' ident_commalist ')'  */
#line 1892 "bison_parser.y"
                                                                 { (yyval.alias_t) = new Alias((yyvsp[-3].sval), (yyvsp[-1].str_vec)); }
#line 6987 "bison_parser.cpp"
    break;

  case 413: /* opt_table_alias: %empty  */
#line 1894 "bison_parser.y"
                                            { (yyval.alias_t) = nullptr; }
#line 6993 "bison_parser.cpp"
    break;

  case 414: /* alias: AS name_or_keyword  */
#line 1899 "bison_parser.y"
                           { (yyval.alias_t) = new Alias((yyvsp[0].sval)); }
#line 6999 "bison_parser.cpp"
    break;

  case 415: /* alias: AS STRING  */
#line 1903 "bison_parser.y"
            { (yyval.alias_t) = new Alias((yyvsp[0].sval)); }
#line 7005 "bison_parser.cpp"
    break;

  case 416: /* alias: IDENTIFIER  */
#line 1904 "bison_parser.y"
             { (yyval.alias_t) = new Alias((yyvsp[0].sval)); }
#line 7011 "bison_parser.cpp"
    break;

  case 417: /* alias: datetime_keyword  */
#line 1905 "bison_parser.y"
                   { (yyval.alias_t) = new Alias((yyvsp[0].sval)); }
#line 7017 "bison_parser.cpp"
    break;

  case 419: /* opt_alias: %empty  */
#line 1907 "bison_parser.y"
                                { (yyval.alias_t) = nullptr; }
#line 7023 "bison_parser.cpp"
    break;

  case 420: /* opt_locking_clause: opt_locking_clause_list  */
#line 1913 "bison_parser.y"
                                             { (yyval.locking_clause_vec) = (yyvsp[0].locking_clause_vec); }
#line 7029 "bison_parser.cpp"
    break;

  case 421: /* opt_locking_clause: %empty  */
#line 1914 "bison_parser.y"
              { (yyval.locking_clause_vec) = nullptr; }
#line 7035 "bison_parser.cpp"
    break;

  case 422: /* opt_locking_clause_list: locking_clause  */
#line 1916 "bison_parser.y"
                                         {
  (yyval.locking_clause_vec) = new std::vector<LockingClause*>();
  (yyval.locking_clause_vec)->push_back((yyvsp[0].locking_t));
}
#line 7044 "bison_parser.cpp"
    break;

  case 423: /* opt_locking_clause_list: opt_locking_clause_list locking_clause  */
#line 1920 "bison_parser.y"
                                         {
  (yyvsp[-1].locking_clause_vec)->push_back((yyvsp[0].locking_t));
  (yyval.locking_clause_vec) = (yyvsp[-1].locking_clause_vec);
}
#line 7053 "bison_parser.cpp"
    break;

  case 424: /* locking_clause: FOR row_lock_mode opt_row_lock_policy  */
#line 1925 "bison_parser.y"
                                                       {
  (yyval.locking_t) = new LockingClause();
  (yyval.locking_t)->rowLockMode = (yyvsp[-1].lock_mode_t);
  (yyval.locking_t)->rowLockWaitPolicy = (yyvsp[0].lock_wait_policy_t);
  (yyval.locking_t)->tables = nullptr;
}
#line 7064 "bison_parser.cpp"
    break;

  case 425: /* locking_clause: FOR row_lock_mode OF ident_commalist opt_row_lock_policy  */
#line 1931 "bison_parser.y"
                                                           {
  (yyval.locking_t) = new LockingClause();
  (yyval.locking_t)->rowLockMode = (yyvsp[-3].lock_mode_t);
  (yyval.locking_t)->tables = (yyvsp[-1].str_vec);
  (yyval.locking_t)->rowLockWaitPolicy = (yyvsp[0].lock_wait_policy_t);
}
#line 7075 "bison_parser.cpp"
    break;

  case 426: /* row_lock_mode: UPDATE  */
#line 1938 "bison_parser.y"
                       { (yyval.lock_mode_t) = RowLockMode::ForUpdate; }
#line 7081 "bison_parser.cpp"
    break;

  case 427: /* row_lock_mode: NO KEY UPDATE  */
#line 1939 "bison_parser.y"
                { (yyval.lock_mode_t) = RowLockMode::ForNoKeyUpdate; }
#line 7087 "bison_parser.cpp"
    break;

  case 428: /* row_lock_mode: SHARE  */
#line 1940 "bison_parser.y"
        { (yyval.lock_mode_t) = RowLockMode::ForShare; }
#line 7093 "bison_parser.cpp"
    break;

  case 429: /* row_lock_mode: KEY SHARE  */
#line 1941 "bison_parser.y"
            { (yyval.lock_mode_t) = RowLockMode::ForKeyShare; }
#line 7099 "bison_parser.cpp"
    break;

  case 430: /* opt_row_lock_policy: SKIP LOCKED  */
#line 1943 "bison_parser.y"
                                  { (yyval.lock_wait_policy_t) = RowLockWaitPolicy::SkipLocked; }
#line 7105 "bison_parser.cpp"
    break;

  case 431: /* opt_row_lock_policy: NOWAIT  */
#line 1944 "bison_parser.y"
         { (yyval.lock_wait_policy_t) = RowLockWaitPolicy::NoWait; }
#line 7111 "bison_parser.cpp"
    break;

  case 432: /* opt_row_lock_policy: %empty  */
#line 1945 "bison_parser.y"
              { (yyval.lock_wait_policy_t) = RowLockWaitPolicy::None; }
#line 7117 "bison_parser.cpp"
    break;

  case 433: /* with_clause: WITH with_description_list  */
#line 1951 "bison_parser.y"
                                         { (yyval.with_description_vec) = (yyvsp[0].with_description_vec); }
#line 7123 "bison_parser.cpp"
    break;

  case 434: /* with_description_list: with_description  */
#line 1953 "bison_parser.y"
                                         {
  (yyval.with_description_vec) = new std::vector<WithDescription*>();
  (yyval.with_description_vec)->push_back((yyvsp[0].with_description_t));
}
#line 7132 "bison_parser.cpp"
    break;

  case 435: /* with_description_list: with_description_list ',' with_description  */
#line 1957 "bison_parser.y"
                                             {
  (yyvsp[-2].with_description_vec)->push_back((yyvsp[0].with_description_t));
  (yyval.with_description_vec) = (yyvsp[-2].with_description_vec);
}
#line 7141 "bison_parser.cpp"
    break;

  case 436: /* with_description: name_or_keyword AS subquery  */
#line 1962 "bison_parser.y"
                                               {
  // The query expression of a WITH description cannot carry a WITH clause of
  // its own.
  if ((yyvsp[0].select_stmt)->withDescriptions) {
    free((yyvsp[-2].sval));
    delete (yyvsp[0].select_stmt);
    yyerror(&yyloc, result, scanner, "Nested CTE is not allowed.");
    YYERROR;
  }
  (yyval.with_description_t) = new WithDescription();
  (yyval.with_description_t)->alias = (yyvsp[-2].sval);
  (yyval.with_description_t)->select = (yyvsp[0].select_stmt);
}
#line 7159 "bison_parser.cpp"
    break;

  case 437: /* join_clause: table_ref_atomic NATURAL JOIN nonjoin_table_ref_atomic  */
#line 1980 "bison_parser.y"
                                                                     {
  (yyval.table) = new TableRef(kTableJoin);
  (yyval.table)->join = new JoinDefinition();
  (yyval.table)->join->type = kJoinNatural;
  (yyval.table)->join->left = (yyvsp[-3].table);
  (yyval.table)->join->right = (yyvsp[0].table);
}
#line 7171 "bison_parser.cpp"
    break;

  case 438: /* join_clause: table_ref_atomic opt_join_type JOIN table_ref_atomic ON join_condition  */
#line 1987 "bison_parser.y"
                                                                         {
  (yyval.table) = new TableRef(kTableJoin);
  (yyval.table)->join = new JoinDefinition();
  (yyval.table)->join->type = (JoinType)(yyvsp[-4].join_type);
  (yyval.table)->join->left = (yyvsp[-5].table);
  (yyval.table)->join->right = (yyvsp[-2].table);
  (yyval.table)->join->condition = (yyvsp[0].expr);
}
#line 7184 "bison_parser.cpp"
    break;

  case 439: /* join_clause: table_ref_atomic opt_join_type JOIN table_ref_atomic USING '(' ident_commalist ')'  */
#line 1995 "bison_parser.y"
                                                                                     {
  (yyval.table) = new TableRef(kTableJoin);
  (yyval.table)->join = new JoinDefinition();
  (yyval.table)->join->type = (yyvsp[-6].join_type);
  (yyval.table)->join->left = (yyvsp[-7].table);
  (yyval.table)->join->right = (yyvsp[-4].table);
  (yyval.table)->join->namedColumns = (yyvsp[-1].str_vec);
}
#line 7197 "bison_parser.cpp"
    break;

  case 440: /* opt_join_type: INNER  */
#line 2004 "bison_parser.y"
                      { (yyval.join_type) = kJoinInner; }
#line 7203 "bison_parser.cpp"
    break;

  case 441: /* opt_join_type: LEFT OUTER  */
#line 2005 "bison_parser.y"
             { (yyval.join_type) = kJoinLeft; }
#line 7209 "bison_parser.cpp"
    break;

  case 442: /* opt_join_type: LEFT  */
#line 2006 "bison_parser.y"
       { (yyval.join_type) = kJoinLeft; }
#line 7215 "bison_parser.cpp"
    break;

  case 443: /* opt_join_type: RIGHT OUTER  */
#line 2007 "bison_parser.y"
              { (yyval.join_type) = kJoinRight; }
#line 7221 "bison_parser.cpp"
    break;

  case 444: /* opt_join_type: RIGHT  */
#line 2008 "bison_parser.y"
        { (yyval.join_type) = kJoinRight; }
#line 7227 "bison_parser.cpp"
    break;

  case 445: /* opt_join_type: FULL OUTER  */
#line 2009 "bison_parser.y"
             { (yyval.join_type) = kJoinFull; }
#line 7233 "bison_parser.cpp"
    break;

  case 446: /* opt_join_type: OUTER  */
#line 2010 "bison_parser.y"
        { (yyval.join_type) = kJoinFull; }
#line 7239 "bison_parser.cpp"
    break;

  case 447: /* opt_join_type: FULL  */
#line 2011 "bison_parser.y"
       { (yyval.join_type) = kJoinFull; }
#line 7245 "bison_parser.cpp"
    break;

  case 448: /* opt_join_type: CROSS  */
#line 2012 "bison_parser.y"
        { (yyval.join_type) = kJoinCross; }
#line 7251 "bison_parser.cpp"
    break;

  case 449: /* opt_join_type: %empty  */
#line 2013 "bison_parser.y"
                       { (yyval.join_type) = kJoinInner; }
#line 7257 "bison_parser.cpp"
    break;

  case 453: /* ident_commalist: name_or_keyword  */
#line 2024 "bison_parser.y"
                                  {
  (yyval.str_vec) = new std::vector<char*>();
  (yyval.str_vec)->push_back((yyvsp[0].sval));
}
#line 7266 "bison_parser.cpp"
    break;

  case 454: /* ident_commalist: ident_commalist ',' name_or_keyword  */
#line 2028 "bison_parser.y"
                                      {
  (yyvsp[-2].str_vec)->push_back((yyvsp[0].sval));
  (yyval.str_vec) = (yyvsp[-2].str_vec);
}
#line 7275 "bison_parser.cpp"
    break;


#line 7279 "bison_parser.cpp"

      default: break;
    }
  /* User semantic actions sometimes alter yychar, and that requires
     that yytoken be updated with the new translation.  We take the
     approach of translating immediately before every use of yytoken.
     One alternative is translating here after every semantic action,
     but that translation would be missed if the semantic action invokes
     YYABORT, YYACCEPT, or YYERROR immediately after altering yychar or
     if it invokes YYBACKUP.  In the case of YYABORT or YYACCEPT, an
     incorrect destructor might then be invoked immediately.  In the
     case of YYERROR or YYBACKUP, subsequent parser actions might lead
     to an incorrect destructor call or verbose syntax error message
     before the lookahead is translated.  */
  YY_SYMBOL_PRINT ("-> $$ =", YY_CAST (yysymbol_kind_t, yyr1[yyn]), &yyval, &yyloc);

  YYPOPSTACK (yylen);
  yylen = 0;

  *++yyvsp = yyval;
  *++yylsp = yyloc;

  /* Now 'shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */
  {
    const int yylhs = yyr1[yyn] - YYNTOKENS;
    const int yyi = yypgoto[yylhs] + *yyssp;
    yystate = (0 <= yyi && yyi <= YYLAST && yycheck[yyi] == *yyssp
               ? yytable[yyi]
               : yydefgoto[yylhs]);
  }

  goto yynewstate;


/*--------------------------------------.
| yyerrlab -- here on detecting error.  |
`--------------------------------------*/
yyerrlab:
  /* Make sure we have latest lookahead translation.  See comments at
     user semantic actions for why this is necessary.  */
  yytoken = yychar == SQL_HSQL_EMPTY ? YYSYMBOL_YYEMPTY : YYTRANSLATE (yychar);
  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
      {
        yypcontext_t yyctx
          = {yyssp, yytoken, &yylloc};
        char const *yymsgp = YY_("syntax error");
        int yysyntax_error_status;
        yysyntax_error_status = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
        if (yysyntax_error_status == 0)
          yymsgp = yymsg;
        else if (yysyntax_error_status == -1)
          {
            if (yymsg != yymsgbuf)
              YYSTACK_FREE (yymsg);
            yymsg = YY_CAST (char *,
                             YYSTACK_ALLOC (YY_CAST (YYSIZE_T, yymsg_alloc)));
            if (yymsg)
              {
                yysyntax_error_status
                  = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
                yymsgp = yymsg;
              }
            else
              {
                yymsg = yymsgbuf;
                yymsg_alloc = sizeof yymsgbuf;
                yysyntax_error_status = YYENOMEM;
              }
          }
        yyerror (&yylloc, result, scanner, yymsgp);
        if (yysyntax_error_status == YYENOMEM)
          YYNOMEM;
      }
    }

  yyerror_range[1] = yylloc;
  if (yyerrstatus == 3)
    {
      /* If just tried and failed to reuse lookahead token after an
         error, discard it.  */

      if (yychar <= SQL_YYEOF)
        {
          /* Return failure if at end of input.  */
          if (yychar == SQL_YYEOF)
            YYABORT;
        }
      else
        {
          yydestruct ("Error: discarding",
                      yytoken, &yylval, &yylloc, result, scanner);
          yychar = SQL_HSQL_EMPTY;
        }
    }

  /* Else will try to reuse lookahead token after shifting the error
     token.  */
  goto yyerrlab1;


/*---------------------------------------------------.
| yyerrorlab -- error raised explicitly by YYERROR.  |
`---------------------------------------------------*/
yyerrorlab:
  /* Pacify compilers when the user code never invokes YYERROR and the
     label yyerrorlab therefore never appears in user code.  */
  if (0)
    YYERROR;
  ++yynerrs;

  /* Do not reclaim the symbols of the rule whose action triggered
     this YYERROR.  */
  YYPOPSTACK (yylen);
  yylen = 0;
  YY_STACK_PRINT (yyss, yyssp);
  yystate = *yyssp;
  goto yyerrlab1;


/*-------------------------------------------------------------.
| yyerrlab1 -- common code for both syntax error and YYERROR.  |
`-------------------------------------------------------------*/
yyerrlab1:
  yyerrstatus = 3;      /* Each real token shifted decrements this.  */

  /* Pop stack until we find a state that shifts the error token.  */
  while (true)
    {
      yyn = yypact[yystate];
      if (!yypact_value_is_default (yyn))
        {
          yyn += YYSYMBOL_YYerror;
          if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYSYMBOL_YYerror)
            {
              yyn = yytable[yyn];
              if (0 < yyn)
                break;
            }
        }

      /* Pop the current state because it cannot handle the error token.  */
      if (yyssp == yyss)
        YYABORT;

      yyerror_range[1] = *yylsp;
      yydestruct ("Error: popping",
                  YY_ACCESSING_SYMBOL (yystate), yyvsp, yylsp, result, scanner);
      YYPOPSTACK (1);
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END

  yyerror_range[2] = yylloc;
  ++yylsp;
  YYLLOC_DEFAULT (*yylsp, yyerror_range, 2);

  /* Shift the error token.  */
  YY_SYMBOL_PRINT ("Shifting", YY_ACCESSING_SYMBOL (yyn), yyvsp, yylsp);

  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturnlab;


/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturnlab;


/*-----------------------------------------------------------.
| yyexhaustedlab -- YYNOMEM (memory exhaustion) comes here.  |
`-----------------------------------------------------------*/
yyexhaustedlab:
  yyerror (&yylloc, result, scanner, YY_("memory exhausted"));
  yyresult = 2;
  goto yyreturnlab;


/*----------------------------------------------------------.
| yyreturnlab -- parsing is finished, clean up and return.  |
`----------------------------------------------------------*/
yyreturnlab:
  if (yychar != SQL_HSQL_EMPTY)
    {
      /* Make sure we have latest lookahead translation.  See comments at
         user semantic actions for why this is necessary.  */
      yytoken = YYTRANSLATE (yychar);
      yydestruct ("Cleanup: discarding lookahead",
                  yytoken, &yylval, &yylloc, result, scanner);
    }
  /* Do not reclaim the symbols of the rule whose action triggered
     this YYABORT or YYACCEPT.  */
  YYPOPSTACK (yylen);
  YY_STACK_PRINT (yyss, yyssp);
  while (yyssp != yyss)
    {
      yydestruct ("Cleanup: popping",
                  YY_ACCESSING_SYMBOL (+*yyssp), yyvsp, yylsp, result, scanner);
      YYPOPSTACK (1);
    }
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif
  if (yymsg != yymsgbuf)
    YYSTACK_FREE (yymsg);
  return yyresult;
}

#line 2034 "bison_parser.y"


/*********************************
 ** Section 4: Additional C code
 *********************************/

/* empty */

    // clang-format on
