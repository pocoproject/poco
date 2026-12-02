/*
 * sql_tests.cpp
 */

#include "thirdparty/microtest/microtest.h"

#include <cstring>
#include <iostream>
#include <sstream>

#include "SQLParser.h"
#include "util/sqlhelper.h"

#include "sql_asserts.h"

namespace hsql {

TEST(DeleteStatementTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("DELETE FROM students WHERE grade > 2.0;", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);
  ASSERT(result.getStatement(0)->type() == kStmtDelete);

  const DeleteStatement* stmt = (const DeleteStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->tableName, "students");
  ASSERT_NOTNULL(stmt->expr);
  ASSERT(stmt->expr->isType(kExprOperator));
  ASSERT_STREQ(stmt->expr->expr->name, "grade");
  ASSERT_EQ(stmt->expr->expr2->fval, 2.0);
}

TEST(CreateStatementTest) {
  auto result = SQLParserResult{};
  SQLParser::parse(
      "CREATE TABLE dummy_table ("
      "  c_bigint BIGINT, "
      "  c_boolean BOOLEAN, "
      "  c_char CHAR(42), "
      "  c_date DATE, "
      "  c_datetime DATETIME, "
      "  c_decimal DECIMAL, "
      "  c_decimal_precision DECIMAL(13), "
      "  c_decimal_precision_scale DECIMAL(13,37), "
      "  c_double_not_null DOUBLE NOT NULL, "
      "  c_float FLOAT, "
      "  c_int INT, "
      "  PRIMARY KEY(c_char, c_int), "
      "  c_integer_null INTEGER NULL, "
      "  c_long LONG, "
      "  c_real REAL, "
      "  c_smallint SMALLINT, "
      "  c_text TEXT UNIQUE PRIMARY KEY NOT NULL, "
      "  c_time TIME, "
      "  c_time_precision TIME(17), "
      "  c_timestamp TIMESTAMP, "
      "  c_varchar VARCHAR(50), "
      "  c_char_varying CHARACTER VARYING(60)"
      ")",
      &result);
  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);
  ASSERT_EQ(result.getStatement(0)->type(), kStmtCreate);

  const CreateStatement* stmt = (const CreateStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_STREQ(stmt->tableName, "dummy_table");
  ASSERT_NOTNULL(stmt->columns);
  ASSERT_EQ(stmt->columns->size(), 21);
  // c_bigint BIGINT
  ASSERT_STREQ(stmt->columns->at(0)->name, "c_bigint");
  ASSERT_EQ(stmt->columns->at(0)->type, (ColumnType{DataType::BIGINT}));
  ASSERT_EQ(stmt->columns->at(0)->nullable, true);
  // c_boolean BOOLEAN
  ASSERT_STREQ(stmt->columns->at(1)->name, "c_boolean");
  ASSERT_EQ(stmt->columns->at(1)->type, (ColumnType{DataType::BOOLEAN}));
  ASSERT_EQ(stmt->columns->at(1)->nullable, true);
  // c_char CHAR(42)
  ASSERT_STREQ(stmt->columns->at(2)->name, "c_char");
  ASSERT_EQ(stmt->columns->at(2)->type, (ColumnType{DataType::CHAR, 42}));
  ASSERT_NEQ(stmt->columns->at(2)->type, (ColumnType{DataType::CHAR, 43}));
  ASSERT_EQ(stmt->columns->at(2)->nullable, true);
  // c_date DATE
  ASSERT_STREQ(stmt->columns->at(3)->name, "c_date");
  ASSERT_EQ(stmt->columns->at(3)->type, (ColumnType{DataType::DATE}));
  ASSERT_EQ(stmt->columns->at(3)->nullable, true);
  // c_datetime DATETIME
  ASSERT_STREQ(stmt->columns->at(4)->name, "c_datetime");
  ASSERT_EQ(stmt->columns->at(4)->type, (ColumnType{DataType::DATETIME}));
  ASSERT_EQ(stmt->columns->at(4)->nullable, true);
  // c_decimal DECIMAL
  ASSERT_STREQ(stmt->columns->at(5)->name, "c_decimal");
  ASSERT_EQ(stmt->columns->at(5)->type, (ColumnType{DataType::DECIMAL}));
  ASSERT_EQ(stmt->columns->at(5)->nullable, true);
  // c_decimal_precision DECIMAL(13)
  ASSERT_STREQ(stmt->columns->at(6)->name, "c_decimal_precision");
  ASSERT_EQ(stmt->columns->at(6)->type, (ColumnType{DataType::DECIMAL, 0, 13}));
  ASSERT_NEQ(stmt->columns->at(6)->type, (ColumnType{DataType::DECIMAL, 0, 14}));
  ASSERT_NEQ(stmt->columns->at(6)->type, (ColumnType{DataType::DECIMAL, 1, 13}));
  ASSERT_EQ(stmt->columns->at(6)->nullable, true);
  // c_decimal_precision_scale DECIMAL(13,37)
  ASSERT_STREQ(stmt->columns->at(7)->name, "c_decimal_precision_scale");
  ASSERT_EQ(stmt->columns->at(7)->type, (ColumnType{DataType::DECIMAL, 0, 13, 37}));
  ASSERT_NEQ(stmt->columns->at(7)->type, (ColumnType{DataType::DECIMAL, 0, 14, 37}));
  ASSERT_NEQ(stmt->columns->at(7)->type, (ColumnType{DataType::DECIMAL, 0, 13, 38}));
  ASSERT_NEQ(stmt->columns->at(7)->type, (ColumnType{DataType::DECIMAL, 1, 13, 37}));
  ASSERT_EQ(stmt->columns->at(7)->nullable, true);
  // c_double_not_null DOUBLE NOT NULL
  ASSERT_STREQ(stmt->columns->at(8)->name, "c_double_not_null");
  ASSERT_EQ(stmt->columns->at(8)->type, (ColumnType{DataType::DOUBLE}));
  ASSERT_EQ(stmt->columns->at(8)->nullable, false);
  ASSERT_EQ(stmt->columns->at(8)->column_constraints->size(), 1);
  ASSERT(stmt->columns->at(8)->column_constraints->count(ConstraintType::NotNull));
  // c_float FLOAT
  ASSERT_STREQ(stmt->columns->at(9)->name, "c_float");
  ASSERT_EQ(stmt->columns->at(9)->type, (ColumnType{DataType::FLOAT}));
  ASSERT_EQ(stmt->columns->at(9)->nullable, true);
  // c_int INT
  ASSERT_STREQ(stmt->columns->at(10)->name, "c_int");
  ASSERT_EQ(stmt->columns->at(10)->type, (ColumnType{DataType::INT}));
  ASSERT_EQ(stmt->columns->at(10)->nullable, true);
  // c_integer INTEGER NULL
  ASSERT_STREQ(stmt->columns->at(11)->name, "c_integer_null");
  ASSERT_EQ(stmt->columns->at(11)->type, (ColumnType{DataType::INT}));
  ASSERT_EQ(stmt->columns->at(11)->nullable, true);
  ASSERT_EQ(stmt->columns->at(11)->column_constraints->size(), 1);
  ASSERT(stmt->columns->at(11)->column_constraints->count(ConstraintType::Null));
  // c_long LONG
  ASSERT_STREQ(stmt->columns->at(12)->name, "c_long");
  ASSERT_EQ(stmt->columns->at(12)->type, (ColumnType{DataType::LONG}));
  ASSERT_EQ(stmt->columns->at(12)->nullable, true);
  // c_real REAL
  ASSERT_STREQ(stmt->columns->at(13)->name, "c_real");
  ASSERT_EQ(stmt->columns->at(13)->type, (ColumnType{DataType::REAL}));
  ASSERT_EQ(stmt->columns->at(13)->nullable, true);
  // c_smallint SMALLINT
  ASSERT_STREQ(stmt->columns->at(14)->name, "c_smallint");
  ASSERT_EQ(stmt->columns->at(14)->type, (ColumnType{DataType::SMALLINT}));
  ASSERT_EQ(stmt->columns->at(14)->nullable, true);
  // c_text TEXT UNIQUE PRIMARY KEY NOT NULL
  ASSERT_STREQ(stmt->columns->at(15)->name, "c_text");
  ASSERT_EQ(stmt->columns->at(15)->type, (ColumnType{DataType::TEXT}));
  ASSERT_EQ(stmt->columns->at(15)->nullable, false);
  // Expecting two elements in column_constraints since information about NULL constraints is separately stored in
  // ColumnDefinition::nullable
  ASSERT_EQ(stmt->columns->at(15)->column_constraints->size(), 3);
  ASSERT(stmt->columns->at(15)->column_constraints->count(ConstraintType::Unique));
  ASSERT(stmt->columns->at(15)->column_constraints->count(ConstraintType::PrimaryKey));
  ASSERT(stmt->columns->at(15)->column_constraints->count(ConstraintType::NotNull));
  // c_time TIME
  ASSERT_STREQ(stmt->columns->at(16)->name, "c_time");
  ASSERT_EQ(stmt->columns->at(16)->type, (ColumnType{DataType::TIME}));
  ASSERT_EQ(stmt->columns->at(16)->nullable, true);
  // c_time_precision TIME(17)
  ASSERT_STREQ(stmt->columns->at(17)->name, "c_time_precision");
  ASSERT_EQ(stmt->columns->at(17)->type, (ColumnType{DataType::TIME, 0, 17}));
  ASSERT_NEQ(stmt->columns->at(17)->type, (ColumnType{DataType::TIME, 0, 18}));
  ASSERT_NEQ(stmt->columns->at(17)->type, (ColumnType{DataType::TIME, 1, 17}));
  ASSERT_EQ(stmt->columns->at(17)->nullable, true);
  // c_timestamp TIMESTAMP
  ASSERT_STREQ(stmt->columns->at(18)->name, "c_timestamp");
  ASSERT_EQ(stmt->columns->at(18)->type, (ColumnType{DataType::DATETIME}));
  ASSERT_EQ(stmt->columns->at(18)->nullable, true);
  // c_varchar VARCHAR(50)
  ASSERT_STREQ(stmt->columns->at(19)->name, "c_varchar");
  ASSERT_EQ(stmt->columns->at(19)->type, (ColumnType{DataType::VARCHAR, 50}));
  ASSERT_NEQ(stmt->columns->at(19)->type, (ColumnType{DataType::VARCHAR, 51}));
  ASSERT_EQ(stmt->columns->at(19)->nullable, true);
  // c_char_varying CHARACTER VARYING(60)
  ASSERT_STREQ(stmt->columns->at(20)->name, "c_char_varying");
  ASSERT_EQ(stmt->columns->at(20)->type, (ColumnType{DataType::VARCHAR, 60}));
  ASSERT_NEQ(stmt->columns->at(20)->type, (ColumnType{DataType::VARCHAR, 61}));
  // Table constraints are identified and separated during the parsing of the SQL string
  // Table constraints:
  // - PRIMARY KEY(c_char, c_int)
  ASSERT_EQ(stmt->tableConstraints->size(), 1);
  ASSERT(stmt->tableConstraints->at(0)->type == ConstraintType::PrimaryKey);
  ASSERT_STREQ(stmt->tableConstraints->at(0)->columnNames->at(0), "c_char");
  ASSERT_STREQ(stmt->tableConstraints->at(0)->columnNames->at(1), "c_int");
}

TEST(CreateStatementForeignKeyTest) {
  auto result = SQLParserResult{};
  SQLParser::parse(
      "CREATE TABLE foo (a int, b int REFERENCES bar.baz (x)); "
      "CREATE TABLE foo (a int, b int, FOREIGN KEY (a, b) REFERENCES bar.baz (x, y)); "
      "CREATE TABLE foo (a int, b int, FOREIGN KEY (b) REFERENCES baz)",
      &result);
  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 3);
  ASSERT_EQ(result.getStatement(0)->type(), kStmtCreate);
  const auto* stmt = (const CreateStatement*)result.getStatement(0);
  // We focus on the correct parsing of the FKs here. The remaining functionality is tested in CreateStatementTest.
  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_TRUE(stmt->tableConstraints->empty());
  ASSERT_TRUE(stmt->columns);
  ASSERT_EQ(stmt->columns->size(), 2);
  ASSERT_TRUE(stmt->columns->at(1));
  ASSERT_STREQ(stmt->columns->at(1)->name, "b");
  ASSERT_TRUE(stmt->columns->at(1)->references);
  ASSERT_EQ(stmt->columns->at(1)->references->size(), 1);
  ASSERT_STREQ(stmt->columns->at(1)->references->at(0)->schema, "bar");
  ASSERT_STREQ(stmt->columns->at(1)->references->at(0)->table, "baz");
  ASSERT_TRUE(stmt->columns->at(1)->references->at(0)->columns);
  ASSERT_EQ(stmt->columns->at(1)->references->at(0)->columns->size(), 1);
  ASSERT_STREQ(stmt->columns->at(1)->references->at(0)->columns->at(0), "x");

  ASSERT_EQ(result.getStatement(1)->type(), kStmtCreate);
  stmt = (const CreateStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_TRUE(stmt->tableConstraints);
  ASSERT_EQ(stmt->tableConstraints->size(), 1);
  ASSERT_EQ(stmt->tableConstraints->at(0)->type, ConstraintType::ForeignKey);
  const auto* foreign_key = (const ForeignKeyConstraint*)stmt->tableConstraints->at(0);
  ASSERT_TRUE(foreign_key->columnNames);
  ASSERT_EQ(foreign_key->columnNames->size(), 2);
  ASSERT_STREQ(foreign_key->columnNames->at(0), "a");
  ASSERT_STREQ(foreign_key->columnNames->at(1), "b");
  ASSERT_TRUE(foreign_key->references);
  ASSERT_STREQ(foreign_key->references->schema, "bar");
  ASSERT_STREQ(foreign_key->references->table, "baz");
  ASSERT_TRUE(foreign_key->references->columns);
  ASSERT_EQ(foreign_key->references->columns->size(), 2);
  ASSERT_STREQ(foreign_key->references->columns->at(0), "x");
  ASSERT_STREQ(foreign_key->references->columns->at(1), "y");

  ASSERT_EQ(result.getStatement(2)->type(), kStmtCreate);
  stmt = (const CreateStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_TRUE(stmt->tableConstraints);
  ASSERT_EQ(stmt->tableConstraints->size(), 1);
  ASSERT_EQ(stmt->tableConstraints->at(0)->type, ConstraintType::ForeignKey);
  foreign_key = (const ForeignKeyConstraint*)stmt->tableConstraints->at(0);
  ASSERT_TRUE(foreign_key->columnNames);
  printf("%zu\n", foreign_key->columnNames->size());
  ASSERT_EQ(foreign_key->columnNames->size(), 1);
  ASSERT_STREQ(foreign_key->columnNames->at(0), "b");
  ASSERT_TRUE(foreign_key->references);
  ASSERT_FALSE(foreign_key->references->schema);
  ASSERT_STREQ(foreign_key->references->table, "baz");
  ASSERT_FALSE(foreign_key->references->columns);
}

TEST(CreateAsSelectStatementTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("CREATE TABLE students_2 AS SELECT student_number, grade FROM students", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);
  ASSERT_EQ(result.getStatement(0)->type(), kStmtCreate);

  const CreateStatement* stmt = (const CreateStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_STREQ(stmt->tableName, "students_2");
  ASSERT_NULL(stmt->columns);
  ASSERT_NOTNULL(stmt->select);
  ASSERT(stmt->select->selectList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->select->selectList->at(0)->getName(), "student_number");
  ASSERT(stmt->select->selectList->at(1)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->select->selectList->at(1)->getName(), "grade");
}

TEST(UpdateStatementTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("UPDATE students SET grade = 5.0, name = 'test' WHERE name = 'Max O''Mustermann';", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);
  ASSERT_EQ(result.getStatement(0)->type(), kStmtUpdate);

  const UpdateStatement* stmt = (const UpdateStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->table);
  ASSERT_STREQ(stmt->table->name, "students");

  ASSERT_NOTNULL(stmt->updates);
  ASSERT_EQ(stmt->updates->size(), 2);
  ASSERT_STREQ(stmt->updates->at(0)->column, "grade");
  ASSERT_STREQ(stmt->updates->at(1)->column, "name");
  ASSERT(stmt->updates->at(0)->value->isType(kExprLiteralFloat));
  ASSERT(stmt->updates->at(1)->value->isType(kExprLiteralString));
  ASSERT_EQ(stmt->updates->at(0)->value->fval, 5.0);
  ASSERT_STREQ(stmt->updates->at(1)->value->name, "test");

  ASSERT_NOTNULL(stmt->where);
  ASSERT(stmt->where->isType(kExprOperator));
  ASSERT_EQ(stmt->where->opType, kOpEquals);
  ASSERT_STREQ(stmt->where->expr->name, "name");
  ASSERT_STREQ(stmt->where->expr2->name, "Max O'Mustermann");
}

TEST(InsertStatementTest) {
  TEST_PARSE_SINGLE_SQL(
      "INSERT INTO students VALUES ('Max Mustermann', 12345, 'Musterhausen', 2.0, -1, 1 month, "
      " CAST('2000-02-02' AS DATE), - INTERVAL '3 seconds', DATE '2000-02-02', FALSE, NULL)",
      kStmtInsert, InsertStatement, result, stmt);

  ASSERT_EQ(stmt->values->size(), 11);
  ASSERT_EQ(stmt->values->at(0)->type, kExprLiteralString);
  ASSERT_STREQ(stmt->values->at(0)->name, "Max Mustermann");
  ASSERT_EQ(stmt->values->at(1)->type, kExprLiteralInt);
  ASSERT_EQ(stmt->values->at(1)->ival, 12345);
  ASSERT_EQ(stmt->values->at(2)->type, kExprLiteralString);
  ASSERT_STREQ(stmt->values->at(2)->name, "Musterhausen");
  ASSERT_EQ(stmt->values->at(3)->type, kExprLiteralFloat);
  ASSERT_EQ(stmt->values->at(3)->fval, 2.0);
  ASSERT_EQ(stmt->values->at(4)->type, kExprOperator);
  ASSERT_EQ(stmt->values->at(4)->opType, kOpUnaryMinus);
  ASSERT(stmt->values->at(4)->expr);
  ASSERT_EQ(stmt->values->at(4)->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->values->at(4)->expr->ival, 1);
  ASSERT_EQ(stmt->values->at(5)->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(5)->ival, 1);
  ASSERT_EQ(stmt->values->at(5)->datetimeField, kDatetimeMonth);
  ASSERT_EQ(stmt->values->at(6)->type, kExprCast);
  ASSERT_EQ(stmt->values->at(6)->columnType, ColumnType{DataType::DATE});
  ASSERT(stmt->values->at(6)->expr);
  ASSERT_EQ(stmt->values->at(6)->expr->type, kExprLiteralString);
  ASSERT_STREQ(stmt->values->at(6)->expr->name, "2000-02-02");
  ASSERT_EQ(stmt->values->at(7)->type, kExprOperator);
  ASSERT_EQ(stmt->values->at(7)->opType, kOpUnaryMinus);
  ASSERT(stmt->values->at(7)->expr);
  ASSERT_EQ(stmt->values->at(7)->expr->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(7)->expr->ival, 3);
  ASSERT_EQ(stmt->values->at(7)->expr->datetimeField, kDatetimeSecond);
  ASSERT_EQ(stmt->values->at(8)->type, kExprLiteralDate);
  ASSERT_STREQ(stmt->values->at(8)->name, "2000-02-02");
  ASSERT_EQ(stmt->values->at(9)->type, kExprLiteralInt);
  ASSERT_EQ(stmt->values->at(9)->ival, 0);
  ASSERT_TRUE(stmt->values->at(9)->isBoolLiteral);
  ASSERT_EQ(stmt->values->at(10)->type, kExprLiteralNull);
}

TEST(AlterStatementDropActionTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("ALTER TABLE mytable DROP COLUMN IF EXISTS mycolumn", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);

  const AlterStatement* stmt = (const AlterStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->name, "mytable");
  ASSERT_EQ(stmt->ifTableExists, false);

  auto dropAction = (const DropColumnAction*)stmt->action;

  ASSERT_EQ(dropAction->type, ActionType::DropColumn);
  ASSERT_STREQ(dropAction->columnName, "mycolumn");
}

TEST(CreateIndexStatementTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("CREATE INDEX myindex ON myTable (col1);", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);

  const CreateStatement* stmt = (const CreateStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->indexName, "myindex");
  ASSERT_STREQ(stmt->tableName, "myTable");
  ASSERT_EQ(stmt->type, kCreateIndex);
  ASSERT_EQ(stmt->ifNotExists, false);
  ASSERT_EQ(stmt->indexColumns->size(), 1);
}

TEST(CreateIndexStatementIfNotExistsTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("CREATE INDEX IF NOT EXISTS myindex ON myTable (col1, col2);", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);

  const CreateStatement* stmt = (const CreateStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->indexName, "myindex");
  ASSERT_STREQ(stmt->tableName, "myTable");
  ASSERT_EQ(stmt->type, kCreateIndex);
  ASSERT_EQ(stmt->ifNotExists, true);
  ASSERT_EQ(stmt->indexColumns->size(), 2);
}

TEST(CreateIndexQualifiedTableTest) {
  TEST_PARSE_SINGLE_SQL("CREATE INDEX myindex ON myschema.students (name);", kStmtCreate, CreateStatement, result,
                        stmt);

  ASSERT_EQ(stmt->type, kCreateIndex);
  ASSERT_STREQ(stmt->indexName, "myindex");
  ASSERT_STREQ(stmt->schema, "myschema");
  ASSERT_STREQ(stmt->tableName, "students");
}

TEST(DropIndexTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("DROP INDEX myindex", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);

  const DropStatement* stmt = (const DropStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->indexName, "myindex");
  ASSERT_EQ(stmt->ifExists, false);
}

TEST(DropIndexIfExistsTest) {
  auto result = SQLParserResult{};
  SQLParser::parse("DROP INDEX IF EXISTS myindex", &result);

  ASSERT(result.isValid());
  ASSERT_EQ(result.size(), 1);

  const DropStatement* stmt = (const DropStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->indexName, "myindex");
  ASSERT_EQ(stmt->ifExists, true);
}

TEST(DropTableStatementTest) {
  TEST_PARSE_SINGLE_SQL("DROP TABLE students", kStmtDrop, DropStatement, result, stmt);

  ASSERT_FALSE(stmt->ifExists);
  ASSERT_EQ(stmt->type, kDropTable);
  ASSERT_NOTNULL(stmt->name);
  ASSERT_STREQ(stmt->name, "students");
}

TEST(DropTableIfExistsStatementTest) {
  TEST_PARSE_SINGLE_SQL("DROP TABLE IF EXISTS students", kStmtDrop, DropStatement, result, stmt);

  ASSERT_TRUE(stmt->ifExists);
  ASSERT_EQ(stmt->type, kDropTable);
  ASSERT_NOTNULL(stmt->name);
  ASSERT_STREQ(stmt->name, "students");
}

TEST(ReleaseStatementTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(1, result.size());
  ASSERT_NULL(stmt->whereClause);

  std::vector<SQLStatement*> statements = result.releaseStatements();

  ASSERT_EQ(0, result.size());

  for (SQLStatement* stmt : statements) {
    delete stmt;
  }
}

TEST(ShowTableStatementTest) {
  TEST_PARSE_SINGLE_SQL("SHOW TABLES;", kStmtShow, ShowStatement, result, stmt);

  ASSERT_EQ(stmt->type, kShowTables);
  ASSERT_NULL(stmt->name);
}

TEST(ShowColumnsStatementTest) {
  TEST_PARSE_SINGLE_SQL("SHOW COLUMNS students;", kStmtShow, ShowStatement, result, stmt);

  ASSERT_EQ(stmt->type, kShowColumns);
  ASSERT_NOTNULL(stmt->name);
  ASSERT_STREQ(stmt->name, "students");
}

TEST(DescribeStatementTest) {
  TEST_PARSE_SINGLE_SQL("DESCRIBE students;", kStmtShow, ShowStatement, result, stmt);

  ASSERT_EQ(stmt->type, kShowColumns);
  ASSERT_NOTNULL(stmt->name);
  ASSERT_STREQ(stmt->name, "students");
}

TEST(ImportStatementTest) {
  TEST_PARSE_SINGLE_SQL("IMPORT FROM TBL FILE 'students_file' INTO students;", kStmtImport, ImportStatement, result,
                        stmt);

  ASSERT_EQ(stmt->type, kImportTbl);
  ASSERT_NOTNULL(stmt->tableName);
  ASSERT_STREQ(stmt->tableName, "students");
  ASSERT_STREQ(stmt->filePath, "students_file");
  ASSERT_NULL(stmt->encoding);
}

TEST(CopyStatementTest) {
  TEST_PARSE_SINGLE_SQL("COPY students FROM 'students_file' WITH (FORMAT CSV, DELIMITER '|', NULL '', QUOTE '\"');",
                        kStmtImport, ImportStatement, import_result, import_stmt);

  ASSERT_EQ(import_stmt->type, kImportCSV);
  ASSERT_NOTNULL(import_stmt->tableName);
  ASSERT_STREQ(import_stmt->tableName, "students");
  ASSERT_NOTNULL(import_stmt->filePath);
  ASSERT_STREQ(import_stmt->filePath, "students_file");
  ASSERT_NULL(import_stmt->whereClause);
  ASSERT_NULL(import_stmt->encoding);
  ASSERT_NOTNULL(import_stmt->csv_options);
  ASSERT_NOTNULL(import_stmt->csv_options->delimiter);
  ASSERT_STREQ(import_stmt->csv_options->delimiter, "|");
  ASSERT_NOTNULL(import_stmt->csv_options->null);
  ASSERT_STREQ(import_stmt->csv_options->null, "");
  ASSERT_NOTNULL(import_stmt->csv_options->quote);
  ASSERT_STREQ(import_stmt->csv_options->quote, "\"");

  TEST_PARSE_SINGLE_SQL("COPY students FROM 'students_file' WHERE lastname = 'Potter';", kStmtImport, ImportStatement,
                        import_filter_result, import_filter_stmt);

  ASSERT_EQ(import_filter_stmt->type, kImportAuto);
  ASSERT_NOTNULL(import_filter_stmt->tableName);
  ASSERT_STREQ(import_filter_stmt->tableName, "students");
  ASSERT_NOTNULL(import_filter_stmt->filePath);
  ASSERT_STREQ(import_filter_stmt->filePath, "students_file");
  ASSERT_NOTNULL(import_filter_stmt->whereClause);
  ASSERT_EQ(import_filter_stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(import_filter_stmt->whereClause->expr->type, kExprColumnRef);
  ASSERT_STREQ(import_filter_stmt->whereClause->expr->name, "lastname");
  ASSERT_EQ(import_filter_stmt->whereClause->expr2->type, kExprLiteralString);
  ASSERT_STREQ(import_filter_stmt->whereClause->expr2->name, "Potter");
  ASSERT_NULL(import_filter_stmt->encoding);
  ASSERT_NULL(import_filter_stmt->csv_options);

  TEST_PARSE_SINGLE_SQL("COPY students TO 'students_file' WITH (ENCODING 'FSST', FORMAT BINARY);", kStmtExport,
                        ExportStatement, export_table_result, export_table_stmt);

  ASSERT_EQ(export_table_stmt->type, kImportBinary);
  ASSERT_NOTNULL(export_table_stmt->tableName);
  ASSERT_STREQ(export_table_stmt->tableName, "students");
  ASSERT_NOTNULL(export_table_stmt->filePath);
  ASSERT_STREQ(export_table_stmt->filePath, "students_file");
  ASSERT_NULL(export_table_stmt->select);
  ASSERT_STREQ(export_table_stmt->encoding, "FSST");
  ASSERT_NULL(export_table_stmt->csv_options);

  TEST_PARSE_SINGLE_SQL(
      "COPY (SELECT firstname, lastname FROM students) TO 'students_file' WITH (ENCODING 'Dictionary');", kStmtExport,
      ExportStatement, export_select_result, export_select_stmt);

  ASSERT_EQ(export_select_stmt->type, kImportAuto);
  ASSERT_NULL(export_select_stmt->tableName);
  ASSERT_NOTNULL(export_select_stmt->filePath);
  ASSERT_STREQ(export_select_stmt->filePath, "students_file");
  ASSERT_STREQ(export_select_stmt->encoding, "Dictionary");
  ASSERT_NULL(export_select_stmt->csv_options);

  ASSERT_NOTNULL(export_select_stmt->select);
  const auto& select_stmt = export_select_stmt->select;
  ASSERT_NULL(select_stmt->whereClause);
  ASSERT_NULL(select_stmt->groupBy);
  ASSERT_EQ(select_stmt->selectList->size(), 2);
  ASSERT(select_stmt->selectList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(select_stmt->selectList->at(0)->getName(), "firstname");
  ASSERT(select_stmt->selectList->at(1)->isType(kExprColumnRef));
  ASSERT_STREQ(select_stmt->selectList->at(1)->getName(), "lastname");
  ASSERT_NOTNULL(select_stmt->fromTable);
  ASSERT_STREQ(select_stmt->fromTable->name, "students");
}

SQLParserResult parse_and_move(std::string query) {
  auto result = SQLParserResult{};
  SQLParser::parse(query, &result);
  // Moves on return.
  return result;
}

SQLParserResult move_in_and_back(SQLParserResult res) {
  // Moves on return.
  return res;
}

TEST(MoveSQLResultTest) {
  auto res = parse_and_move("SELECT * FROM test;");
  ASSERT(res.isValid());
  ASSERT_EQ(1, res.size());

  // Moved around.
  auto new_res = move_in_and_back(std::move(res));

  // Original object should be invalid.
  ASSERT_FALSE(res.isValid());
  ASSERT_EQ(0, res.size());

  ASSERT(new_res.isValid());
  ASSERT_EQ(1, new_res.size());
}

TEST(HintTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WITH HINT(NO_CACHE, SAMPLE_RATE(10));", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_NOTNULL(stmt->hints);
  ASSERT_EQ(2, stmt->hints->size());
  ASSERT_STREQ("NO_CACHE", stmt->hints->at(0)->name);
  ASSERT_STREQ("SAMPLE_RATE", stmt->hints->at(1)->name);
  ASSERT_EQ(1, stmt->hints->at(1)->exprList->size());
  ASSERT_EQ(10, stmt->hints->at(1)->exprList->at(0)->ival);
}

TEST(StringLengthTest) {
  TEST_PARSE_SQL_QUERY("SELECT * FROM bar; INSERT INTO foo VALUES (4);\t\n SELECT * FROM foo;", result, 3);

  ASSERT_EQ(result.getStatement(0)->stringLength, 18);
  ASSERT_EQ(result.getStatement(1)->stringLength, 28);
  ASSERT_EQ(result.getStatement(2)->stringLength, 21);
}

TEST(ExceptOperatorTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students EXCEPT SELECT * FROM students_2;", kStmtSelect, SelectStatement, result,
                        stmt);

  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "students_2");
  ASSERT_STREQ(stmt->fromTable->name, "students");
  ASSERT_EQ(stmt->setOperations->back()->setType, kSetExcept);
}

TEST(IntersectOperatorTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students INTERSECT SELECT * FROM students_2;", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "students_2");
  ASSERT_STREQ(stmt->fromTable->name, "students");
  ASSERT_EQ(stmt->setOperations->back()->setType, kSetIntersect);
}

TEST(UnionOperatorTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students UNION SELECT * FROM students_2;", kStmtSelect, SelectStatement, result,
                        stmt);

  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "students_2");
  ASSERT_STREQ(stmt->fromTable->name, "students");
  ASSERT_EQ(stmt->setOperations->back()->setType, kSetUnion);
  ASSERT_FALSE(stmt->setOperations->back()->isAll);
}

TEST(UnionAllOperatorTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students UNION ALL SELECT * FROM students_2;", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "students_2");
  ASSERT_STREQ(stmt->fromTable->name, "students");
  ASSERT_TRUE(stmt->setOperations->back()->isAll);
}

TEST(NestedSetOperationTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students INTERSECT SELECT grade FROM students_2 UNION SELECT * FROM employees;",
                        kStmtSelect, SelectStatement, result, stmt);

  // INTERSECT binds tighter than UNION, and the set operations apply from left
  // to right: (students INTERSECT students_2) UNION employees.
  ASSERT_STREQ(stmt->fromTable->name, "students");
  ASSERT_EQ(stmt->setOperations->size(), 2);
  ASSERT_EQ(stmt->setOperations->at(0)->setType, kSetIntersect);
  ASSERT_STREQ(stmt->setOperations->at(0)->nestedSelectStatement->fromTable->name, "students_2");
  ASSERT_NULL(stmt->setOperations->at(0)->nestedSelectStatement->setOperations);
  ASSERT_EQ(stmt->setOperations->at(1)->setType, kSetUnion);
  ASSERT_STREQ(stmt->setOperations->at(1)->nestedSelectStatement->fromTable->name, "employees");
  ASSERT_FALSE(stmt->setOperations->back()->isAll);
}

TEST(OrderByFullStatementTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM students INTERSECT SELECT grade FROM students_2 UNION SELECT * FROM employees ORDER BY grade ASC;",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->setOperations->back()->resultOrder->at(0)->type, kOrderAsc);
  ASSERT_STREQ(stmt->setOperations->back()->resultOrder->at(0)->expr->name, "grade");
  ASSERT_FALSE(stmt->setOperations->back()->isAll);
}

TEST(SetOperationSubQueryOrder) {
  TEST_PARSE_SINGLE_SQL(
      "(SELECT * FROM students ORDER BY name DESC) INTERSECT SELECT grade FROM students_2 UNION SELECT * FROM "
      "employees ORDER BY grade ASC;",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->order->at(0)->type, kOrderDesc);
  ASSERT_STREQ(stmt->order->at(0)->expr->name, "name");

  ASSERT_EQ(stmt->setOperations->back()->resultOrder->at(0)->type, kOrderAsc);
  ASSERT_STREQ(stmt->setOperations->back()->resultOrder->at(0)->expr->name, "grade");
  ASSERT_FALSE(stmt->setOperations->back()->isAll);
}

TEST(SetOperationLastSubQueryOrder) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM students INTERSECT SELECT grade FROM students_2 UNION (SELECT * FROM employees ORDER BY name "
      "DESC) ORDER BY grade ASC;",
      kStmtSelect, SelectStatement, result, stmt);

  // (students INTERSECT students_2) UNION (employees ORDER BY name DESC): the
  // parenthesized member keeps its ORDER BY, the one after it orders the result.
  ASSERT_EQ(stmt->setOperations->size(), 2);
  ASSERT_EQ(stmt->setOperations->back()->nestedSelectStatement->order->at(0)->type, kOrderDesc);
  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->order->at(0)->expr->name, "name");

  ASSERT_EQ(stmt->setOperations->back()->resultOrder->at(0)->type, kOrderAsc);
  ASSERT_STREQ(stmt->setOperations->back()->resultOrder->at(0)->expr->name, "grade");
  ASSERT_FALSE(stmt->setOperations->back()->isAll);
}

TEST(NestedDifferentSetOperationsWithWithClause) {
  TEST_PARSE_SINGLE_SQL(
      "WITH UNION_FIRST AS (SELECT * FROM A UNION SELECT * FROM B) SELECT * FROM UNION_FIRST EXCEPT SELECT * FROM C",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_STREQ(stmt->withDescriptions->back()->alias, "UNION_FIRST");
  ASSERT_EQ(stmt->withDescriptions->back()->select->setOperations->back()->setType, kSetUnion);
  ASSERT_STREQ(stmt->withDescriptions->back()->select->fromTable->name, "A");
  ASSERT_STREQ(stmt->withDescriptions->back()->select->setOperations->back()->nestedSelectStatement->fromTable->name,
               "B");

  ASSERT_EQ(stmt->setOperations->back()->setType, kSetExcept);
  ASSERT_STREQ(stmt->fromTable->name, "UNION_FIRST");
  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "C");
}

TEST(NestedAllSetOperationsWithWithClause) {
  TEST_PARSE_SINGLE_SQL(
      "WITH UNION_FIRST AS (SELECT * FROM A UNION SELECT * FROM B) SELECT * FROM UNION_FIRST EXCEPT SELECT * FROM "
      "(SELECT * FROM C INTERSECT SELECT * FROM D)",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_STREQ(stmt->withDescriptions->back()->alias, "UNION_FIRST");
  ASSERT_EQ(stmt->withDescriptions->back()->select->setOperations->back()->setType, kSetUnion);
  ASSERT_STREQ(stmt->withDescriptions->back()->select->fromTable->name, "A");
  ASSERT_STREQ(stmt->withDescriptions->back()->select->setOperations->back()->nestedSelectStatement->fromTable->name,
               "B");

  ASSERT_EQ(stmt->setOperations->back()->setType, kSetExcept);
  ASSERT_STREQ(stmt->fromTable->name, "UNION_FIRST");
  ASSERT_EQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->select->setOperations->back()->setType,
            kSetIntersect);
  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->select->fromTable->name, "C");
  ASSERT_STREQ(stmt->setOperations->back()
                   ->nestedSelectStatement->fromTable->select->setOperations->back()
                   ->nestedSelectStatement->fromTable->name,
               "D");
}

TEST(NestedSetOperationsWithMultipleWithClauses) {
  TEST_PARSE_SINGLE_SQL(
      "WITH UNION_FIRST AS (SELECT * FROM A UNION SELECT * FROM B),INTERSECT_SECOND AS (SELECT * FROM UNION_FIRST "
      "INTERSECT SELECT * FROM C) SELECT * FROM UNION_FIRST EXCEPT SELECT * FROM INTERSECT_SECOND",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_STREQ(stmt->withDescriptions->at(0)->alias, "UNION_FIRST");
  ASSERT_STREQ(stmt->withDescriptions->back()->alias, "INTERSECT_SECOND");

  ASSERT_EQ(stmt->withDescriptions->at(0)->select->setOperations->back()->setType, kSetUnion);
  ASSERT_STREQ(stmt->withDescriptions->at(0)->select->fromTable->name, "A");
  ASSERT_STREQ(stmt->withDescriptions->at(0)->select->setOperations->back()->nestedSelectStatement->fromTable->name,
               "B");

  ASSERT_EQ(stmt->withDescriptions->back()->select->setOperations->back()->setType, kSetIntersect);
  ASSERT_STREQ(stmt->withDescriptions->back()->select->fromTable->name, "UNION_FIRST");
  ASSERT_STREQ(stmt->withDescriptions->back()->select->setOperations->back()->nestedSelectStatement->fromTable->name,
               "C");

  ASSERT_EQ(stmt->setOperations->back()->setType, kSetExcept);
  ASSERT_STREQ(stmt->fromTable->name, "UNION_FIRST");
  ASSERT_STREQ(stmt->setOperations->back()->nestedSelectStatement->fromTable->name, "INTERSECT_SECOND");
}

TEST(WrongOrderByStatementTest) {
  auto res = parse_and_move("SELECT * FROM students ORDER BY name INTERSECT SELECT grade FROM students_2;");
  ASSERT_FALSE(res.isValid());
}

TEST(BeginTransactionTest) {
  {
    TEST_PARSE_SINGLE_SQL("BEGIN TRANSACTION;", kStmtTransaction, TransactionStatement, transaction_result,
                          transaction_stmt);

    ASSERT_EQ(transaction_stmt->command, kBeginTransaction);
  }

  {
    TEST_PARSE_SINGLE_SQL("BEGIN;", kStmtTransaction, TransactionStatement, transaction_result, transaction_stmt);

    ASSERT_EQ(transaction_stmt->command, kBeginTransaction);
  }
}

TEST(RollbackTransactionTest) {
  TEST_PARSE_SINGLE_SQL("ROLLBACK TRANSACTION;", kStmtTransaction, TransactionStatement, transaction_result,
                        transaction_stmt);

  ASSERT_EQ(transaction_stmt->command, kRollbackTransaction);
}

TEST(CommitTransactionTest) {
  TEST_PARSE_SINGLE_SQL("COMMIT TRANSACTION;", kStmtTransaction, TransactionStatement, transaction_result,
                        transaction_stmt);

  ASSERT_EQ(transaction_stmt->command, kCommitTransaction);
}

TEST(CastAsType) {
  TEST_PARSE_SINGLE_SQL("SELECT CAST(ID AS VARCHAR(8)) FROM TEST", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(result.isValid());
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->front()->columnType.data_type, DataType::VARCHAR);
  ASSERT_EQ(stmt->selectList->front()->columnType.length, 8);
}

TEST(IntervalColumnTypeTest) {
  TEST_PARSE_SINGLE_SQL("CREATE TABLE interval_table (c_interval INTERVAL, c_interval_range INTERVAL DAY TO SECOND)",
                        kStmtCreate, CreateStatement, result, stmt);

  ASSERT_EQ(stmt->type, kCreateTable);
  ASSERT_STREQ(stmt->tableName, "interval_table");
  ASSERT_NOTNULL(stmt->columns);
  ASSERT_EQ(stmt->columns->size(), 2);

  // c_interval INTERVAL: a bare interval type has no field.
  ASSERT_STREQ(stmt->columns->at(0)->name, "c_interval");
  ASSERT_EQ(stmt->columns->at(0)->type, (ColumnType{DataType::INTERVAL}));
  ASSERT_EQ(stmt->columns->at(0)->type.datetime_field, kDatetimeNone);
  ASSERT_EQ(stmt->columns->at(0)->nullable, true);

  // c_interval_range INTERVAL DAY TO SECOND: the field is part of the type.
  ASSERT_STREQ(stmt->columns->at(1)->name, "c_interval_range");
  ASSERT_EQ(stmt->columns->at(1)->type, (ColumnType{DataType::INTERVAL, 0, 0, 0, kIntervalDayToSecond}));
  ASSERT_NEQ(stmt->columns->at(1)->type, (ColumnType{DataType::INTERVAL}));
  ASSERT_NEQ(stmt->columns->at(1)->type, (ColumnType{DataType::INTERVAL, 0, 0, 0, kIntervalDayToMinute}));

  // The field is part of how the type prints.
  std::stringstream printed;
  printed << stmt->columns->at(0)->type << ", " << stmt->columns->at(1)->type << ", "
          << ColumnType{DataType::INTERVAL, 0, 0, 0, kDatetimeYear};
  ASSERT_EQ(printed.str(), std::string("INTERVAL, INTERVAL DAY TO SECOND, INTERVAL YEAR"));
}

TEST(IntervalInsertTest) {
  TEST_PARSE_SINGLE_SQL(
      "INSERT INTO interval_table VALUES (INTERVAL '1' YEAR, INTERVAL '1-2' YEAR TO MONTH, INTERVAL '0.001' SECOND)",
      kStmtInsert, InsertStatement, result, stmt);

  ASSERT_EQ(stmt->values->size(), 3);

  // INTERVAL '1' YEAR: a whole integer is stored in ival.
  ASSERT_EQ(stmt->values->at(0)->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(0)->ival, 1);
  ASSERT_NULL(stmt->values->at(0)->name);
  ASSERT_EQ(stmt->values->at(0)->datetimeField, kDatetimeYear);

  // INTERVAL '1-2' YEAR TO MONTH: a field range keeps the formatted string.
  ASSERT_EQ(stmt->values->at(1)->type, kExprLiteralInterval);
  ASSERT_STREQ(stmt->values->at(1)->name, "1-2");
  ASSERT_EQ(stmt->values->at(1)->ival, 0);
  ASSERT_EQ(stmt->values->at(1)->datetimeField, kIntervalYearToMonth);

  const Expr* fractional = stmt->values->at(2);
  ASSERT_EQ(fractional->type, kExprLiteralInterval);
  ASSERT_NOTNULL(fractional->name);
  ASSERT_STREQ(fractional->name, "0.001");
  ASSERT_EQ(fractional->ival, 0);
  ASSERT_EQ(fractional->datetimeField, kDatetimeSecond);
}

TEST(CurrentDateTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE graduation_date = CURRENT_DATE;", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralDate);
  ASSERT_TRUE(stmt->whereClause->expr2->isCurrentDatetime);
  ASSERT_NULL(stmt->whereClause->expr2->name);
  ASSERT_TRUE(stmt->whereClause->expr2->isLiteral());
}

TEST(CurrentTimeTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE class_time = CURRENT_TIME;", kStmtSelect, SelectStatement, result,
                        stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "class_time");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralTime);
  ASSERT_TRUE(stmt->whereClause->expr2->isCurrentDatetime);
  ASSERT_NULL(stmt->whereClause->expr2->name);
  ASSERT_EQ(stmt->whereClause->expr2->ival, -1);
  ASSERT_TRUE(stmt->whereClause->expr2->isLiteral());
}

TEST(CurrentTimestampTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE last_update = CURRENT_TIMESTAMP;", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "last_update");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralTimestamp);
  ASSERT_TRUE(stmt->whereClause->expr2->isCurrentDatetime);
  ASSERT_NULL(stmt->whereClause->expr2->name);
  ASSERT_EQ(stmt->whereClause->expr2->ival, -1);
  ASSERT_TRUE(stmt->whereClause->expr2->isLiteral());
}

TEST(CurrentDateTimePrecisionTest) {
  // The fractional seconds precision in parentheses goes to ival, -1 when none
  // is given, so CURRENT_TIMESTAMP(0) stays apart from CURRENT_TIMESTAMP. The
  // MySQL spelling with empty parentheses is the same literal as the bare
  // keyword.
  TEST_PARSE_SINGLE_SQL(
      "SELECT CURRENT_TIMESTAMP(), CURRENT_TIMESTAMP(3), CURRENT_TIMESTAMP(0), CURRENT_TIME(), CURRENT_TIME(6), "
      "CURRENT_DATE() FROM t;",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 6);
  const ExprType expectedTypes[] = {kExprLiteralTimestamp, kExprLiteralTimestamp, kExprLiteralTimestamp,
                                    kExprLiteralTime,      kExprLiteralTime,      kExprLiteralDate};
  const int64_t expectedPrecisions[] = {-1, 3, 0, -1, 6, -1};
  for (size_t i = 0; i < 6; ++i) {
    ASSERT_EQ(stmt->selectList->at(i)->type, expectedTypes[i]);
    ASSERT_TRUE(stmt->selectList->at(i)->isCurrentDatetime);
    ASSERT_NULL(stmt->selectList->at(i)->name);
    ASSERT_EQ(stmt->selectList->at(i)->ival, expectedPrecisions[i]);
  }

  // The precision is a count of digits, never negative.
  SQLParserResult rejected;
  SQLParser::parse("SELECT CURRENT_TIMESTAMP(-9223372036854775808);", &rejected);
  ASSERT_FALSE(rejected.isValid());
}

TEST(PrintQualifiedColumnsAndDatetimeLiteralsTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT dbo.T.*, dbo.T.C, CURRENT_TIMESTAMP(0), CURRENT_TIME, INTERVAL '1-2' YEAR TO MONTH FROM T;", kStmtSelect,
      SelectStatement, result, stmt);

  std::stringstream printed;
  std::streambuf* original = std::cout.rdbuf(printed.rdbuf());
  printStatementInfo(stmt);
  std::cout.rdbuf(original);

  // A qualified star and a qualified column show their table and schema, a
  // current datetime literal its name and a precision given, also 0, and a
  // field range interval its value string.
  const std::string text = printed.str();
  ASSERT_TRUE(text.find("\t\t*\n\t\t\tTable:\n\t\t\t\tT\n\t\t\tSchema:\n\t\t\t\tdbo\n") != std::string::npos);
  ASSERT_TRUE(text.find("\t\tC\n\t\t\tTable:\n\t\t\t\tT\n\t\t\tSchema:\n\t\t\t\tdbo\n") != std::string::npos);
  ASSERT_TRUE(text.find("\t\tCURRENT_TIMESTAMP\n\t\t\t0  \n") != std::string::npos);
  ASSERT_TRUE(text.find("\t\tCURRENT_TIME\n\t\tINTERVAL\n\t\t\t1-2\n\t\t\tYEAR TO MONTH\n") != std::string::npos);
}

TEST(CurrentDateTimeFunctionsInInsertTest) {
  TEST_PARSE_SINGLE_SQL("INSERT INTO logs VALUES (101, CURRENT_TIMESTAMP, CURRENT_DATE, CURRENT_TIME);", kStmtInsert,
                        InsertStatement, result, stmt);

  ASSERT_EQ(stmt->values->size(), 4);

  // First value is a regular integer
  ASSERT_EQ(stmt->values->at(0)->type, kExprLiteralInt);
  ASSERT_EQ(stmt->values->at(0)->ival, 101);

  // CURRENT_TIMESTAMP
  ASSERT_EQ(stmt->values->at(1)->type, kExprLiteralTimestamp);
  ASSERT_TRUE(stmt->values->at(1)->isCurrentDatetime);

  // CURRENT_DATE
  ASSERT_EQ(stmt->values->at(2)->type, kExprLiteralDate);
  ASSERT_TRUE(stmt->values->at(2)->isCurrentDatetime);

  // CURRENT_TIME
  ASSERT_EQ(stmt->values->at(3)->type, kExprLiteralTime);
  ASSERT_TRUE(stmt->values->at(3)->isCurrentDatetime);
}

TEST(CurrentDateTimeFunctionsInUpdateTest) {
  TEST_PARSE_SINGLE_SQL(
      "UPDATE logs SET timestamp_col = CURRENT_TIMESTAMP, date_col = CURRENT_DATE, time_col = CURRENT_TIME WHERE id = "
      "101;",
      kStmtUpdate, UpdateStatement, result, stmt);

  ASSERT_EQ(stmt->updates->size(), 3);

  // CURRENT_TIMESTAMP
  ASSERT_STREQ(stmt->updates->at(0)->column, "timestamp_col");
  ASSERT_EQ(stmt->updates->at(0)->value->type, kExprLiteralTimestamp);
  ASSERT_TRUE(stmt->updates->at(0)->value->isCurrentDatetime);

  // CURRENT_DATE
  ASSERT_STREQ(stmt->updates->at(1)->column, "date_col");
  ASSERT_EQ(stmt->updates->at(1)->value->type, kExprLiteralDate);
  ASSERT_TRUE(stmt->updates->at(1)->value->isCurrentDatetime);

  // CURRENT_TIME
  ASSERT_STREQ(stmt->updates->at(2)->column, "time_col");
  ASSERT_EQ(stmt->updates->at(2)->value->type, kExprLiteralTime);
  ASSERT_TRUE(stmt->updates->at(2)->value->isCurrentDatetime);
}

TEST(CurrentDateWithIntervalTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE graduation_date = CURRENT_DATE + INTERVAL '1' YEAR;", kStmtSelect,
                        SelectStatement, result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpPlus);
  ASSERT_EQ(stmt->whereClause->expr2->expr->type, kExprLiteralDate);
  ASSERT_TRUE(stmt->whereClause->expr2->expr->isCurrentDatetime);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->ival, 1);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->datetimeField, kDatetimeYear);
}

TEST(QualifiedCurrentDatetimeColumnTest) {
  // After a qualifier the datetime keywords name a column; on their own they
  // stay the current value.
  TEST_PARSE_SINGLE_SQL("SELECT t.current_date, dbo.t.CURRENT_TIME, mydb.dbo.t.current_timestamp, current_date FROM t;",
                        kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 4);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_NULL(stmt->selectList->at(0)->schema);
  ASSERT_STREQ(stmt->selectList->at(0)->table, "t");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "CURRENT_DATE");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(1)->table, "t");
  ASSERT_STREQ(stmt->selectList->at(1)->name, "CURRENT_TIME");
  ASSERT_EQ(stmt->selectList->at(2)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(2)->schema, "mydb.dbo");
  ASSERT_STREQ(stmt->selectList->at(2)->table, "t");
  ASSERT_STREQ(stmt->selectList->at(2)->name, "CURRENT_TIMESTAMP");
  ASSERT_EQ(stmt->selectList->at(3)->type, kExprLiteralDate);
  ASSERT_TRUE(stmt->selectList->at(3)->isCurrentDatetime);
}

TEST(QualifiedCurrentDatetimeNameTest) {
  // After a qualifier the datetime keywords are names in every part: the table
  // of a column reference or a star, a table name and a qualified call.
  TEST_PARSE_SQL_QUERY(
      "SELECT dbo.current_date.a, db.dbo.current_time.b, dbo.current_date.* FROM dbo.current_date;"
      "SELECT dbo.current_timestamp(), dbo.current_time(1) FROM db.current_time.t;",
      result, 2);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 3);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "CURRENT_DATE");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "a");
  ASSERT_STREQ(stmt->selectList->at(1)->schema, "db.dbo");
  ASSERT_STREQ(stmt->selectList->at(1)->table, "CURRENT_TIME");
  ASSERT_STREQ(stmt->selectList->at(1)->name, "b");
  ASSERT_EQ(stmt->selectList->at(2)->type, kExprStar);
  ASSERT_STREQ(stmt->selectList->at(2)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(2)->table, "CURRENT_DATE");
  ASSERT_STREQ(stmt->fromTable->schema, "dbo");
  ASSERT_STREQ(stmt->fromTable->name, "CURRENT_DATE");

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "CURRENT_TIMESTAMP");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(1)->name, "CURRENT_TIME");
  ASSERT_STREQ(stmt->fromTable->schema, "db.CURRENT_TIME");
  ASSERT_STREQ(stmt->fromTable->name, "t");
}

TEST(IntervalLiteralFactoryTest) {
  // A duration of 0 is a plain integer: the factory for a field range value has
  // a name of its own, so the call is not ambiguous.
  Expr* single = Expr::makeIntervalLiteral(0, kDatetimeSecond);
  ASSERT_EQ(single->type, kExprLiteralInterval);
  ASSERT_EQ(single->ival, 0);
  ASSERT_NULL(single->name);
  ASSERT_EQ(single->datetimeField, kDatetimeSecond);
  delete single;

  Expr* range = Expr::makeIntervalRangeLiteral(strdup("1-2"), kIntervalYearToMonth);
  ASSERT_EQ(range->type, kExprLiteralInterval);
  ASSERT_STREQ(range->name, "1-2");
  ASSERT_EQ(range->datetimeField, kIntervalYearToMonth);
  delete range;
}

TEST(IntervalYearTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE graduation_date = DATE '2025-04-04' + INTERVAL '1' YEAR;",
                        kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpPlus);
  ASSERT_EQ(stmt->whereClause->expr2->expr->type, kExprLiteralDate);
  ASSERT_STREQ(stmt->whereClause->expr2->expr->name, "2025-04-04");
  ASSERT_FALSE(stmt->whereClause->expr2->expr->isCurrentDatetime);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->ival, 1);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->datetimeField, kDatetimeYear);
}

TEST(IntervalYearToMonthTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM students WHERE graduation_date = DATE '2025-04-04' + INTERVAL '1-2' YEAR TO MONTH;", kStmtSelect,
      SelectStatement, result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpPlus);
  ASSERT_EQ(stmt->whereClause->expr2->expr->type, kExprLiteralDate);
  ASSERT_STREQ(stmt->whereClause->expr2->expr->name, "2025-04-04");
  ASSERT_EQ(stmt->whereClause->expr2->expr2->type, kExprLiteralInterval);
  ASSERT_STREQ(stmt->whereClause->expr2->expr2->name, "1-2");
  ASSERT_EQ(stmt->whereClause->expr2->expr2->ival, 0);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->datetimeField, kIntervalYearToMonth);
}

TEST(IntervalDayToSecondTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM students WHERE graduation_date = DATE '2025-04-04' + INTERVAL '2 21:46:20.123' DAY TO SECOND;",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpPlus);
  ASSERT_EQ(stmt->whereClause->expr2->expr->type, kExprLiteralDate);
  ASSERT_STREQ(stmt->whereClause->expr2->expr->name, "2025-04-04");
  ASSERT_EQ(stmt->whereClause->expr2->expr2->type, kExprLiteralInterval);
  ASSERT_STREQ(stmt->whereClause->expr2->expr2->name, "2 21:46:20.123");
  ASSERT_EQ(stmt->whereClause->expr2->expr2->ival, 0);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->datetimeField, kIntervalDayToSecond);
}

TEST(NegativeIntervalTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students WHERE graduation_date = DATE '2025-04-04' - INTERVAL '1' YEAR;",
                        kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr->name, "graduation_date");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpMinus);
  ASSERT_EQ(stmt->whereClause->expr2->expr->type, kExprLiteralDate);
  ASSERT_STREQ(stmt->whereClause->expr2->expr->name, "2025-04-04");
  ASSERT_EQ(stmt->whereClause->expr2->expr2->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->ival, 1);
  ASSERT_EQ(stmt->whereClause->expr2->expr2->datetimeField, kDatetimeYear);
}

TEST(IntervalLiteralsInInsertTest) {
  TEST_PARSE_SINGLE_SQL("INSERT INTO interval_table VALUES (INTERVAL '1 YEAR', INTERVAL '2 MONTHS', INTERVAL '1 DAY');",
                        kStmtInsert, InsertStatement, result, stmt);

  ASSERT_EQ(stmt->values->size(), 3);

  // INTERVAL '1 YEAR'
  ASSERT_EQ(stmt->values->at(0)->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(0)->ival, 1);
  ASSERT_EQ(stmt->values->at(0)->datetimeField, kDatetimeYear);

  // INTERVAL '2 MONTHS'
  ASSERT_EQ(stmt->values->at(1)->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(1)->ival, 2);
  ASSERT_EQ(stmt->values->at(1)->datetimeField, kDatetimeMonth);

  // INTERVAL '1 DAY'
  ASSERT_EQ(stmt->values->at(2)->type, kExprLiteralInterval);
  ASSERT_EQ(stmt->values->at(2)->ival, 1);
  ASSERT_EQ(stmt->values->at(2)->datetimeField, kDatetimeDay);
}

TEST(OdbcCallEscapeTest) {
  // ODBC procedure call escape. The optional "? =" is the driver's return value
  // marker and carries nothing the statement needs, so both forms produce the
  // same ExecuteStatement an EXECUTE would.
  TEST_PARSE_SQL_QUERY(
      "{? = call some_proc(?, 'a', 1)};"
      "{call some_proc(?)};"
      "{ ? = call [mydb].[dbo].[some_proc]('a') };",
      result, 3);

  ASSERT_EQ(result.getStatement(0)->type(), kStmtExecute);
  auto stmt = (ExecuteStatement*)result.getStatement(0);
  ASSERT_STREQ(stmt->name, "some_proc");
  ASSERT_NOTNULL(stmt->parameters);
  ASSERT_EQ(stmt->parameters->size(), 3);

  ASSERT_EQ(result.getStatement(1)->type(), kStmtExecute);
  ASSERT_STREQ(((ExecuteStatement*)result.getStatement(1))->name, "some_proc");

  // A qualified procedure name is kept whole.
  ASSERT_EQ(result.getStatement(2)->type(), kStmtExecute);
  ASSERT_STREQ(((ExecuteStatement*)result.getStatement(2))->name, "mydb.dbo.some_proc");

  // Plain EXECUTE is unchanged.
  TEST_PARSE_SQL_QUERY("EXECUTE some_proc(1, 2);", execResult, 1);
  ASSERT_EQ(execResult.getStatement(0)->type(), kStmtExecute);
  ASSERT_STREQ(((ExecuteStatement*)execResult.getStatement(0))->name, "some_proc");
}

TEST(FailedParseHasNoStatementsTest) {
  // A statement list is complete before the token after it is read, so a parse
  // can fail after statements were built. The result holds none of them, and
  // no parameter, but keeps the error.
  SQLParserResult result;
  SQLParser::parse("SELECT ? DELETE FROM t WHERE a = ?", &result);
  ASSERT_FALSE(result.isValid());
  ASSERT_EQ(result.size(), 0);
  ASSERT_EQ(result.parameters().size(), 0);
  ASSERT_NOTNULL(result.errorMsg());
  ASSERT_EQ(result.errorLine(), 0);
  ASSERT_EQ(result.errorColumn(), 9);
}

TEST(UnreadableInputTest) {
  // Input the lexer cannot read fails the parse instead of ending the input, so
  // the statements before it do not look complete: a byte outside the
  // characters SQL uses, an unterminated string, an integer out of range.
  const char* invalid[] = {"SELECT 1 \xc3\xa9 DELETE FROM t;",
                           "SELECT 1 `x`; DROP TABLE t;",
                           "SELECT 1 ~ 2; DELETE FROM t;",
                           "SELECT a FROM t WHERE b = 1 $ OR 1 = 1;",
                           "SELECT 1 'abc",
                           "SELECT 99999999999999999999;"};
  for (const char* query : invalid) {
    SQLParserResult result;
    SQLParser::parse(query, &result);
    ASSERT_FALSE(result.isValid());
    ASSERT_EQ(result.size(), 0);
  }

  // Inside a string or a quoted identifier, any byte belongs to the value.
  TEST_PARSE_SINGLE_SQL("SELECT 'caf\xc3\xa9', \"caf\xc3\xa9\" FROM t;", kStmtSelect, SelectStatement, result, stmt);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "caf\xc3\xa9");
  ASSERT_STREQ(stmt->selectList->at(1)->name, "caf\xc3\xa9");

  // Tokenizing goes on past unreadable input and ends with the input.
  std::vector<int16_t> tokens;
  ASSERT_TRUE(SQLParser::tokenize("SELECT 1 \xc3\xa9 'abc", &tokens));
  ASSERT_EQ(tokens.size(), 5);
}

}  // namespace hsql

TEST_MAIN();
