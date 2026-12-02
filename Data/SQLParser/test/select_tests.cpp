#include <climits>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "SQLParser.h"
#include "sql_asserts.h"
#include "thirdparty/microtest/microtest.h"

namespace hsql {

TEST(SelectTest) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NULL(stmt->whereClause);
  ASSERT_NULL(stmt->groupBy);
}

TEST(SelectExprTest) {
  TEST_PARSE_SINGLE_SQL("SELECT a, MAX(b), CUSTOM(c, F(un)) FROM students;", kStmtSelect, SelectStatement, result,
                        stmt);

  ASSERT_NULL(stmt->whereClause);
  ASSERT_NULL(stmt->groupBy);

  ASSERT_EQ(stmt->selectList->size(), 3);

  ASSERT(stmt->selectList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(0)->getName(), "a");

  ASSERT(stmt->selectList->at(1)->isType(kExprFunctionRef));
  ASSERT_STREQ(stmt->selectList->at(1)->getName(), "MAX");
  ASSERT_NOTNULL(stmt->selectList->at(1)->exprList);
  ASSERT_EQ(stmt->selectList->at(1)->exprList->size(), 1);
  ASSERT(stmt->selectList->at(1)->exprList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(1)->exprList->at(0)->getName(), "b");

  ASSERT(stmt->selectList->at(2)->isType(kExprFunctionRef));
  ASSERT_STREQ(stmt->selectList->at(2)->getName(), "CUSTOM");
  ASSERT_NOTNULL(stmt->selectList->at(2)->exprList);
  ASSERT_EQ(stmt->selectList->at(2)->exprList->size(), 2);
  ASSERT(stmt->selectList->at(2)->exprList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(2)->exprList->at(0)->getName(), "c");

  ASSERT(stmt->selectList->at(2)->exprList->at(1)->isType(kExprFunctionRef));
  ASSERT_STREQ(stmt->selectList->at(2)->exprList->at(1)->getName(), "F");
  ASSERT_EQ(stmt->selectList->at(2)->exprList->at(1)->exprList->size(), 1);
  ASSERT(stmt->selectList->at(2)->exprList->at(1)->exprList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(2)->exprList->at(1)->exprList->at(0)->getName(), "un");
}

TEST(SelectThreePartColumnRefTest) {
  TEST_PARSE_SINGLE_SQL("SELECT catalog.students.grade FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT(stmt->selectList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "catalog");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "students");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "grade");
}

TEST(SelectThreePartStarTest) {
  TEST_PARSE_SINGLE_SQL("SELECT catalog.students.* FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT(stmt->selectList->at(0)->isType(kExprStar));
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "catalog");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "students");
}

TEST(SelectUnaryMinusTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT 10 - 20, 10 + -20, 10 +-20, 10+-20, 9223372036854775807, -9223372036854775808, 10-5.2, 10+-5.2",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 8);

  ASSERT_EQ(stmt->selectList->at(0)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(0)->opType, kOpMinus);
  ASSERT_EQ(stmt->selectList->at(0)->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(0)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(0)->expr2->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(0)->expr2->ival, 20);

  ASSERT_EQ(stmt->selectList->at(1)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(1)->opType, kOpPlus);
  ASSERT_EQ(stmt->selectList->at(1)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->opType, kOpUnaryMinus);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->expr->ival, 20);

  ASSERT_EQ(stmt->selectList->at(2)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(2)->opType, kOpPlus);
  ASSERT_EQ(stmt->selectList->at(2)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(2)->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(2)->expr2->opType, kOpUnaryMinus);
  ASSERT_EQ(stmt->selectList->at(2)->expr2->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(2)->expr2->expr->ival, 20);

  ASSERT_EQ(stmt->selectList->at(3)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(3)->opType, kOpPlus);
  ASSERT_EQ(stmt->selectList->at(3)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(3)->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(3)->expr2->opType, kOpUnaryMinus);
  ASSERT_EQ(stmt->selectList->at(3)->expr2->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(3)->expr2->expr->ival, 20);

  ASSERT_EQ(stmt->selectList->at(4)->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(4)->ival, LLONG_MAX);

  ASSERT_EQ(stmt->selectList->at(5)->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(5)->ival, LLONG_MIN);

  ASSERT_EQ(stmt->selectList->at(6)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(6)->opType, kOpMinus);
  ASSERT_EQ(stmt->selectList->at(6)->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(6)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(6)->expr2->type, kExprLiteralFloat);
  ASSERT_EQ(stmt->selectList->at(6)->expr2->fval, 5.2);

  ASSERT_EQ(stmt->selectList->at(7)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(7)->opType, kOpPlus);
  ASSERT_EQ(stmt->selectList->at(7)->expr->ival, 10);
  ASSERT_EQ(stmt->selectList->at(7)->expr2->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(7)->expr2->opType, kOpUnaryMinus);
  ASSERT_EQ(stmt->selectList->at(7)->expr2->expr->type, kExprLiteralFloat);
  ASSERT_EQ(stmt->selectList->at(7)->expr2->expr->fval, 5.2);
}

TEST(SelectSubstrTest) {
  TEST_PARSE_SINGLE_SQL("SELECT SUBSTR(a, 3, 5) FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NULL(stmt->whereClause);
  ASSERT_NULL(stmt->groupBy);

  ASSERT_EQ(stmt->selectList->size(), 1);

  ASSERT(stmt->selectList->at(0)->isType(kExprFunctionRef));
  ASSERT_STREQ(stmt->selectList->at(0)->getName(), "SUBSTR");

  ASSERT_NOTNULL(stmt->selectList->at(0)->exprList);
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 3);

  ASSERT(stmt->selectList->at(0)->exprList->at(0)->isType(kExprColumnRef));
  ASSERT_STREQ(stmt->selectList->at(0)->exprList->at(0)->getName(), "a");

  ASSERT(stmt->selectList->at(0)->exprList->at(1)->isType(kExprLiteralInt));
  ASSERT_EQ(stmt->selectList->at(0)->exprList->at(1)->ival, 3);

  ASSERT(stmt->selectList->at(0)->exprList->at(2)->isType(kExprLiteralInt));
  ASSERT_EQ(stmt->selectList->at(0)->exprList->at(2)->ival, 5);
}

TEST(SelectHavingTest) {
  TEST_PARSE_SINGLE_SQL("SELECT city, AVG(grade) AS avg_grade FROM students GROUP BY city HAVING AVG(grade) < -2.0",
                        kStmtSelect, SelectStatement, result, stmt);

  ASSERT_FALSE(stmt->selectDistinct);

  GroupByDescription* group = stmt->groupBy;
  ASSERT_NOTNULL(group);
  ASSERT_EQ(group->columns->size(), 1);
  ASSERT_EQ(group->having->opType, kOpLess);
  ASSERT(group->having->expr->isType(kExprFunctionRef));
  ASSERT(group->having->expr2->isType(kExprOperator));
  ASSERT_EQ(group->having->expr2->opType, kOpUnaryMinus);
  ASSERT_EQ(group->having->expr2->expr->fval, 2.0);
}

TEST(SelectDistinctTest) {
  TEST_PARSE_SINGLE_SQL("SELECT DISTINCT grade, city FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT(stmt->selectDistinct);
  ASSERT_NULL(stmt->whereClause);
}

TEST(SelectSchemaTest) {
  TEST_PARSE_SINGLE_SQL("SELECT grade FROM some_schema.students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT(stmt->fromTable);
  ASSERT_EQ(std::string(stmt->fromTable->schema), "some_schema");
}

TEST(SelectGroupDistinctTest) {
  TEST_PARSE_SINGLE_SQL("SELECT city, COUNT(name), COUNT(DISTINCT grade) FROM students GROUP BY city;", kStmtSelect,
                        SelectStatement, result, stmt);

  ASSERT_FALSE(stmt->selectDistinct);
  ASSERT_EQ(stmt->selectList->size(), 3);
  ASSERT(!stmt->selectList->at(1)->distinct);
  ASSERT(stmt->selectList->at(2)->distinct);
}

TEST(OrderByTest) {
  TEST_PARSE_SINGLE_SQL("SELECT grade, city FROM students ORDER BY grade, city DESC NULLS FIRST, name NULLS LAST;",
                        kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NULL(stmt->whereClause);
  ASSERT_NOTNULL(stmt->order);

  ASSERT_EQ(stmt->order->size(), 3);
  ASSERT_EQ(stmt->order->at(0)->type, kOrderAsc);
  ASSERT_STREQ(stmt->order->at(0)->expr->name, "grade");
  ASSERT_EQ(stmt->order->at(0)->null_ordering, NullOrdering::Undefined);

  ASSERT_EQ(stmt->order->at(1)->type, kOrderDesc);
  ASSERT_STREQ(stmt->order->at(1)->expr->name, "city");
  ASSERT_EQ(stmt->order->at(1)->null_ordering, NullOrdering::First);

  ASSERT_EQ(stmt->order->at(2)->type, kOrderAsc);
  ASSERT_STREQ(stmt->order->at(2)->expr->name, "name");
  ASSERT_EQ(stmt->order->at(2)->null_ordering, NullOrdering::Last);
}

TEST(SelectBetweenTest) {
  TEST_PARSE_SINGLE_SQL("SELECT grade, city FROM students WHERE grade BETWEEN 1 and c;", kStmtSelect, SelectStatement,
                        result, stmt);

  Expr* where = stmt->whereClause;
  ASSERT_NOTNULL(where);
  ASSERT(where->isType(kExprOperator));
  ASSERT_EQ(where->opType, kOpBetween);

  ASSERT_STREQ(where->expr->getName(), "grade");
  ASSERT(where->expr->isType(kExprColumnRef));

  ASSERT_EQ(where->exprList->size(), 2);
  ASSERT(where->exprList->at(0)->isType(kExprLiteralInt));
  ASSERT_EQ(where->exprList->at(0)->ival, 1);
  ASSERT(where->exprList->at(1)->isType(kExprColumnRef));
  ASSERT_STREQ(where->exprList->at(1)->getName(), "c");
}

TEST(SelectConditionalSelectTest) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM t WHERE a = (SELECT MIN(v) FROM tt) AND EXISTS (SELECT * FROM test WHERE x < a);", kStmtSelect,
      SelectStatement, result, stmt);

  Expr* where = stmt->whereClause;
  ASSERT_NOTNULL(where);
  ASSERT(where->isType(kExprOperator));
  ASSERT_EQ(where->opType, kOpAnd);

  // a = (SELECT ...)
  Expr* cond1 = where->expr;
  ASSERT_NOTNULL(cond1);
  ASSERT_NOTNULL(cond1->expr);
  ASSERT_EQ(cond1->opType, kOpEquals);
  ASSERT_STREQ(cond1->expr->getName(), "a");
  ASSERT(cond1->expr->isType(kExprColumnRef));

  ASSERT_NOTNULL(cond1->expr2);
  ASSERT(cond1->expr2->isType(kExprSelect));

  SelectStatement* select2 = cond1->expr2->select;
  ASSERT_NOTNULL(select2);
  ASSERT_STREQ(select2->fromTable->getName(), "tt");

  // EXISTS (SELECT ...)
  Expr* cond2 = where->expr2;
  ASSERT_EQ(cond2->opType, kOpExists);
  ASSERT_NOTNULL(cond2->select);

  SelectStatement* ex_select = cond2->select;
  ASSERT_STREQ(ex_select->fromTable->getName(), "test");
}

TEST(SelectCaseWhen) {
  TEST_PARSE_SINGLE_SQL("SELECT MAX(CASE WHEN a = 'foo' THEN x ELSE 0 END) FROM test;", kStmtSelect, SelectStatement,
                        result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 1);
  Expr* func = stmt->selectList->at(0);

  ASSERT_NOTNULL(func);
  ASSERT(func->isType(kExprFunctionRef));
  ASSERT_EQ(func->exprList->size(), 1);

  Expr* caseExpr = func->exprList->at(0);
  ASSERT_NOTNULL(caseExpr);
  ASSERT(caseExpr->isType(kExprOperator));
  ASSERT_EQ(caseExpr->opType, kOpCase);
  ASSERT_NULL(caseExpr->expr);
  ASSERT_NOTNULL(caseExpr->exprList);
  ASSERT_NOTNULL(caseExpr->expr2);
  ASSERT_EQ(caseExpr->exprList->size(), 1);
  ASSERT(caseExpr->expr2->isType(kExprLiteralInt));

  Expr* whenExpr = caseExpr->exprList->at(0);
  ASSERT(whenExpr->expr->isType(kExprOperator));
  ASSERT_EQ(whenExpr->expr->opType, kOpEquals);
  ASSERT(whenExpr->expr->expr->isType(kExprColumnRef));
  ASSERT(whenExpr->expr->expr2->isType(kExprLiteralString));
}

TEST(SelectCaseWhenWhen) {
  TEST_PARSE_SINGLE_SQL("SELECT CASE WHEN x = 1 THEN 1 WHEN 1.25 < x THEN 2 END FROM test;", kStmtSelect,
                        SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 1);
  Expr* caseExpr = stmt->selectList->at(0);
  ASSERT_NOTNULL(caseExpr);
  ASSERT(caseExpr->isType(kExprOperator));
  ASSERT_EQ(caseExpr->opType, kOpCase);
  // CASE [expr] [exprList]                                    [expr2]
  //             [expr]                  [expr]
  //             [expr]     [expr2]      [expr]        [expr2]
  // CASE (null) WHEN X = 1 THEN 1       WHEN 1.25 < x THEN 2  (null)
  ASSERT_NULL(caseExpr->expr);
  ASSERT_NOTNULL(caseExpr->exprList);
  ASSERT_NULL(caseExpr->expr2);
  ASSERT_EQ(caseExpr->exprList->size(), 2);

  Expr* whenExpr = caseExpr->exprList->at(0);
  ASSERT_EQ(whenExpr->expr->opType, kOpEquals);
  ASSERT(whenExpr->expr->expr->isType(kExprColumnRef));
  ASSERT(whenExpr->expr->expr2->isType(kExprLiteralInt));

  Expr* whenExpr2 = caseExpr->exprList->at(1);
  ASSERT_EQ(whenExpr2->expr->opType, kOpLess);
  ASSERT(whenExpr2->expr->expr->isType(kExprLiteralFloat));
  ASSERT(whenExpr2->expr->expr2->isType(kExprColumnRef));
}

TEST(SelectCaseValueWhenWhenElse) {
  TEST_PARSE_SINGLE_SQL("SELECT CASE x WHEN 1 THEN 0 WHEN 2 THEN 3 WHEN 8 THEN 7 ELSE 4 END FROM test;", kStmtSelect,
                        SelectStatement, result, stmt);

  ASSERT_EQ(stmt->selectList->size(), 1);
  Expr* caseExpr = stmt->selectList->at(0);
  ASSERT_NOTNULL(caseExpr);
  ASSERT(caseExpr->isType(kExprOperator));
  ASSERT_EQ(caseExpr->opType, kOpCase);
  ASSERT_NOTNULL(caseExpr->expr);
  ASSERT_NOTNULL(caseExpr->exprList);
  ASSERT_NOTNULL(caseExpr->expr2);
  ASSERT_EQ(caseExpr->exprList->size(), 3);
  ASSERT(caseExpr->expr->isType(kExprColumnRef));

  Expr* whenExpr = caseExpr->exprList->at(2);
  ASSERT(whenExpr->expr->isType(kExprLiteralInt));
  ASSERT_EQ(whenExpr->expr2->ival, 7);
}

TEST(SelectJoin) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT City.name, Product.category, SUM(price) FROM fact\
      INNER JOIN City ON fact.city_id = City.id\
      OUTER JOIN Product ON fact.product_id = Product.id\
      GROUP BY City.name, Product.category;",
      kStmtSelect, SelectStatement, result, stmt);

  const TableRef* table = stmt->fromTable;
  const JoinDefinition* outer_join = table->join;
  ASSERT_EQ(table->type, kTableJoin);
  ASSERT_EQ(outer_join->type, kJoinFull);

  ASSERT_EQ(outer_join->right->type, kTableName);
  ASSERT_STREQ(outer_join->right->name, "Product");
  ASSERT_EQ(outer_join->condition->opType, kOpEquals);
  ASSERT_STREQ(outer_join->condition->expr->table, "fact");
  ASSERT_STREQ(outer_join->condition->expr->name, "product_id");
  ASSERT_STREQ(outer_join->condition->expr2->table, "Product");
  ASSERT_STREQ(outer_join->condition->expr2->name, "id");
  ASSERT_FALSE(outer_join->namedColumns);

  // Joins are are left associative.
  // So the second join should be on the left.
  ASSERT_EQ(outer_join->left->type, kTableJoin);

  const JoinDefinition* inner_join = outer_join->left->join;
  ASSERT_EQ(inner_join->type, kJoinInner);
  ASSERT_EQ(inner_join->left->type, kTableName);
  ASSERT_STREQ(inner_join->left->name, "fact");
  ASSERT_EQ(inner_join->right->type, kTableName);
  ASSERT_STREQ(inner_join->right->name, "City");
  ASSERT_FALSE(inner_join->namedColumns);

  ASSERT_EQ(inner_join->condition->opType, kOpEquals);
  ASSERT_STREQ(inner_join->condition->expr->table, "fact");
  ASSERT_STREQ(inner_join->condition->expr->name, "city_id");
  ASSERT_STREQ(inner_join->condition->expr2->table, "City");
  ASSERT_STREQ(inner_join->condition->expr2->name, "id");
}

TEST(SelectJoinUsing) {
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM foo INNER JOIN bar USING (a, b);"
      "SELECT a, b, c FROM foo LEFT JOIN bar USING (a);"
      "SELECT b FROM foo AS baz JOIN bar USING (a);",
      result, 3);

  auto stmt = (SelectStatement*)result.getStatement(0);
  // SELECT * ...
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->front()->type, kExprStar);

  // ... FROM foo INNER JOIN bar ...
  ASSERT_TRUE(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableJoin);
  ASSERT_TRUE(stmt->fromTable->join);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinInner);
  ASSERT_TRUE(stmt->fromTable->join->left);
  ASSERT_EQ(stmt->fromTable->join->left->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->left->name);
  ASSERT_STREQ(stmt->fromTable->join->left->name, "foo");
  ASSERT_TRUE(stmt->fromTable->join->right);
  ASSERT_EQ(stmt->fromTable->join->right->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->right->name);
  ASSERT_STREQ(stmt->fromTable->join->right->name, "bar");

  // ... USING a, b;
  ASSERT_FALSE(stmt->fromTable->join->condition);
  ASSERT_TRUE(stmt->fromTable->join->namedColumns);
  ASSERT_EQ(stmt->fromTable->join->namedColumns->size(), 2);
  ASSERT_STREQ(stmt->fromTable->join->namedColumns->at(0), "a");
  ASSERT_STREQ(stmt->fromTable->join->namedColumns->at(1), "b");

  stmt = (SelectStatement*)result.getStatement(1);
  // SELECT a, b, c ...
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 3);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_TRUE(stmt->selectList->at(0)->name);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "a");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_TRUE(stmt->selectList->at(1)->name);
  ASSERT_STREQ(stmt->selectList->at(1)->name, "b");
  ASSERT_EQ(stmt->selectList->at(2)->type, kExprColumnRef);
  ASSERT_TRUE(stmt->selectList->at(2)->name);
  ASSERT_STREQ(stmt->selectList->at(2)->name, "c");

  // ... FROM foo LEFT JOIN bar ...
  ASSERT_TRUE(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableJoin);
  ASSERT_TRUE(stmt->fromTable->join);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinLeft);
  ASSERT_TRUE(stmt->fromTable->join->left);
  ASSERT_EQ(stmt->fromTable->join->left->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->left->name);
  ASSERT_STREQ(stmt->fromTable->join->left->name, "foo");
  ASSERT_TRUE(stmt->fromTable->join->right);
  ASSERT_EQ(stmt->fromTable->join->right->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->right->name);
  ASSERT_STREQ(stmt->fromTable->join->right->name, "bar");

  // ... USING a;
  ASSERT_FALSE(stmt->fromTable->join->condition);
  ASSERT_TRUE(stmt->fromTable->join->namedColumns);
  ASSERT_EQ(stmt->fromTable->join->namedColumns->size(), 1);
  ASSERT_STREQ(stmt->fromTable->join->namedColumns->at(0), "a");

  stmt = (SelectStatement*)result.getStatement(2);
  // SELECT b ...
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_TRUE(stmt->selectList->at(0)->name);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "b");

  // ... FROM foo as baz JOIN bar ...
  ASSERT_TRUE(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableJoin);
  ASSERT_TRUE(stmt->fromTable->join);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinInner);
  ASSERT_TRUE(stmt->fromTable->join->left);
  ASSERT_EQ(stmt->fromTable->join->left->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->left->name);
  ASSERT_STREQ(stmt->fromTable->join->left->name, "foo");
  ASSERT_TRUE(stmt->fromTable->join->left->alias);
  ASSERT_TRUE(stmt->fromTable->join->left->alias->name);
  ASSERT_STREQ(stmt->fromTable->join->left->alias->name, "baz");
  ASSERT_TRUE(stmt->fromTable->join->right);
  ASSERT_EQ(stmt->fromTable->join->right->type, kTableName);
  ASSERT_TRUE(stmt->fromTable->join->right->name);
  ASSERT_STREQ(stmt->fromTable->join->right->name, "bar");

  // ... USING a;
  ASSERT_FALSE(stmt->fromTable->join->condition);
  ASSERT_TRUE(stmt->fromTable->join->namedColumns);
  ASSERT_EQ(stmt->fromTable->join->namedColumns->size(), 1);
  ASSERT_STREQ(stmt->fromTable->join->namedColumns->at(0), "a");
}

TEST(SelectColumnOrder) {
  TEST_PARSE_SINGLE_SQL(
      "SELECT *\
    FROM a,\
         (SELECT a AS b FROM a) b,\
         (SELECT a AS c FROM a) c,\
         (SELECT a AS d FROM a) d;",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_EQ(stmt->fromTable->list->size(), 4);

  // Make sure the order of the table list is corrects
  ASSERT_STREQ(stmt->fromTable->list->at(0)->name, "a");
  ASSERT_STREQ(stmt->fromTable->list->at(1)->alias->name, "b");
  ASSERT_STREQ(stmt->fromTable->list->at(2)->alias->name, "c");
  ASSERT_STREQ(stmt->fromTable->list->at(3)->alias->name, "d");
}

TEST(SelectAliasAbsent) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NULL(stmt->fromTable->alias);
}

TEST(SelectAliasSimple) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students AS s1;", kStmtSelect, SelectStatement, result, stmt);

  Alias* alias = stmt->fromTable->alias;
  ASSERT_NOTNULL(alias);
  ASSERT_STREQ(alias->name, "s1");
  ASSERT_NULL(alias->columns);
}

TEST(SelectAliasWithColumns) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM students AS s1(id, city);", kStmtSelect, SelectStatement, result, stmt);

  Alias* alias = stmt->fromTable->alias;
  ASSERT_NOTNULL(alias);

  ASSERT_NOTNULL(alias->name);
  ASSERT_STREQ(alias->name, "s1");

  ASSERT_NOTNULL(alias->columns);
  ASSERT_EQ(alias->columns->size(), 2);
  ASSERT_STREQ(alias->columns->at(0), "id");
  ASSERT_STREQ(alias->columns->at(1), "city");
}

TEST(SelectExpressionAlias) {
  TEST_PARSE_SINGLE_SQL("SELECT AVG(grade) avg_grade FROM students;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_NULL(stmt->fromTable->alias);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_TRUE(stmt->selectList->at(0)->isType(kExprFunctionRef));
  ASSERT_STREQ(stmt->selectList->at(0)->name, "AVG");
  ASSERT_TRUE(stmt->selectList->at(0)->hasAlias());
  ASSERT_STREQ(stmt->selectList->at(0)->alias, "avg_grade");
}

TEST(Operators) {
  SelectStatement* stmt;
  SQLParserResult result;

  SQLParser::parse(
      "SELECT * FROM foo where a =  1; \
		    SELECT * FROM foo where a == 2; \
		    SELECT * FROM foo where a != 1; \
		    SELECT * FROM foo where a <> 1; \
		    SELECT * FROM foo where a >  1; \
		    SELECT * FROM foo where a <  1; \
		    SELECT * FROM foo where a >= 1; \
		    SELECT * FROM foo where a <= 1; \
        SELECT * FROM foo where a = TRUE; \
        SELECT * FROM foo where a = false;",
      &result);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->ival, 1);
  ASSERT_EQ(stmt->whereClause->expr2->isBoolLiteral, false);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->ival, 2);

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->whereClause->opType, kOpNotEquals);

  stmt = (SelectStatement*)result.getStatement(3);
  ASSERT_EQ(stmt->whereClause->opType, kOpNotEquals);

  stmt = (SelectStatement*)result.getStatement(4);
  ASSERT_EQ(stmt->whereClause->opType, kOpGreater);

  stmt = (SelectStatement*)result.getStatement(5);
  ASSERT_EQ(stmt->whereClause->opType, kOpLess);

  stmt = (SelectStatement*)result.getStatement(6);
  ASSERT_EQ(stmt->whereClause->opType, kOpGreaterEq);

  stmt = (SelectStatement*)result.getStatement(7);
  ASSERT_EQ(stmt->whereClause->opType, kOpLessEq);

  stmt = (SelectStatement*)result.getStatement(8);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->ival, 1);
  ASSERT_EQ(stmt->whereClause->expr2->isBoolLiteral, true);

  stmt = (SelectStatement*)result.getStatement(9);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->ival, 0);
  ASSERT_EQ(stmt->whereClause->expr2->isBoolLiteral, true);
}

TEST(JoinTypes) {
  SelectStatement* stmt;
  SQLParserResult result;

  SQLParser::parse(
      "SELECT * FROM x join y on a=b; \
		    SELECT * FROM x inner join y on a=b; \
		    SELECT * FROM x left join y on a=b; \
		    SELECT * FROM x left outer join y on a=b; \
		    SELECT * FROM x right join y on a=b; \
		    SELECT * FROM x right outer join y on a=b; \
		    SELECT * FROM x full join y on a=b; \
		    SELECT * FROM x outer join y on a=b; \
		    SELECT * FROM x full outer join y on a=b; \
		    SELECT * FROM x natural join y; \
		    SELECT * FROM x cross join y on a=b; \
		    SELECT * FROM x, y where a = b;",
      &result);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinInner);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinInner);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinLeft);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(3);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinLeft);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(4);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinRight);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(5);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinRight);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(6);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinFull);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(7);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinFull);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(8);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinFull);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(9);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinNatural);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(10);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinCross);
  ASSERT_FALSE(stmt->fromTable->join->namedColumns);

  stmt = (SelectStatement*)result.getStatement(11);
  ASSERT_NULL(stmt->fromTable->join);
}

TEST(SetLimitOffset) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "select a from t1 limit 1; \
                    select a from t1 limit 1 + 2; \
                    select a from t1 offset 1; \
                    select a from t1 offset 1 + 2; \
                    select a from t1 limit 1 offset 1; \
                    select a from t1 limit 1 + 2 offset 1 + 2; \
                    select a from t1 limit 1 offset NULL; \
                    select a from t1 limit ALL; \
                    select a from t1 limit NULL; \
                    select a from t1 limit ALL offset 1; \
                    select a from t1 limit NULL offset 1; \
                    select top 10 a from t1; \
                    select top 20 a from t1 limit 10; \
                    select a from t1 limit (SELECT MAX(b) FROM t1) offset (SELECT MIN(b) FROM t1);",
      result, 14);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 1);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->limit->limit->type, kExprOperator);
  ASSERT_EQ(stmt->limit->limit->opType, kOpPlus);
  ASSERT_EQ(stmt->limit->limit->expr->ival, 1);
  ASSERT_EQ(stmt->limit->limit->expr2->ival, 2);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_NULL(stmt->limit->limit);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->offset->ival, 1);

  stmt = (SelectStatement*)result.getStatement(3);
  ASSERT_NULL(stmt->limit->limit);
  ASSERT_EQ(stmt->limit->offset->type, kExprOperator);
  ASSERT_EQ(stmt->limit->offset->opType, kOpPlus);
  ASSERT_EQ(stmt->limit->offset->expr->ival, 1);
  ASSERT_EQ(stmt->limit->offset->expr2->ival, 2);

  stmt = (SelectStatement*)result.getStatement(4);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 1);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->offset->ival, 1);

  stmt = (SelectStatement*)result.getStatement(5);
  ASSERT_EQ(stmt->limit->limit->type, kExprOperator);
  ASSERT_EQ(stmt->limit->limit->opType, kOpPlus);
  ASSERT_EQ(stmt->limit->limit->expr->ival, 1);
  ASSERT_EQ(stmt->limit->limit->expr2->ival, 2);
  ASSERT_EQ(stmt->limit->offset->type, kExprOperator);
  ASSERT_EQ(stmt->limit->offset->opType, kOpPlus);
  ASSERT_EQ(stmt->limit->offset->expr->ival, 1);
  ASSERT_EQ(stmt->limit->offset->expr2->ival, 2);

  stmt = (SelectStatement*)result.getStatement(6);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 1);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralNull);

  stmt = (SelectStatement*)result.getStatement(7);
  ASSERT_NULL(stmt->limit->limit);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(8);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralNull);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(9);
  ASSERT_NULL(stmt->limit->limit);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->offset->ival, 1);

  stmt = (SelectStatement*)result.getStatement(10);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralNull);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->offset->ival, 1);

  stmt = (SelectStatement*)result.getStatement(11);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 10);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(12);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 10);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(13);
  ASSERT_EQ(stmt->limit->limit->type, kExprSelect);
  ASSERT_EQ(stmt->limit->offset->type, kExprSelect);
}

// T-SQL dialect support (Poco fork extension).

TEST(SelectTopWithOffsetOrLimitAllTest) {
  // OFFSET alone and LIMIT ALL give no row count, so TOP keeps its own; a LIMIT
  // with a row count replaces it.
  TEST_PARSE_SQL_QUERY(
      "SELECT TOP 5 a FROM t ORDER BY a OFFSET 10;"
      "SELECT TOP 5 a FROM t LIMIT ALL;"
      "SELECT TOP 5 a FROM t LIMIT 3;",
      result, 3);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->ival, 5);
  ASSERT_EQ(stmt->limit->offset->ival, 10);
  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->limit->limit->ival, 5);
  ASSERT_NULL(stmt->limit->offset);
  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->limit->limit->ival, 3);
}

TEST(SelectTopParenthesesTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "SELECT TOP (10) a FROM t1; \
                    SELECT TOP 10 a FROM t1;",
      result, 2);

  // TOP (10) - parenthesized form must yield the same LimitDescription as the
  // bare form below; the parentheses are syntax only, not a nested expression.
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 10);
  ASSERT_NULL(stmt->limit->offset);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 10);
  ASSERT_NULL(stmt->limit->offset);
}

TEST(SelectOffsetFetchNextTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "SELECT a FROM t1 ORDER BY a OFFSET 0 ROWS FETCH NEXT 10 ROWS ONLY; \
                    SELECT a FROM t1 ORDER BY a OFFSET 20 ROWS FETCH NEXT 5 ROWS ONLY;",
      result, 2);

  // The FETCH NEXT count is the limit and the OFFSET count is the offset -
  // asymmetric values below so a swap of the two would fail here.
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->limit->ival, 10);
  ASSERT_EQ(stmt->limit->offset->type, kExprLiteralInt);
  ASSERT_EQ(stmt->limit->offset->ival, 0);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->ival, 5);
  ASSERT_EQ(stmt->limit->offset->ival, 20);
}

TEST(SelectBracketedIdentifierTest) {
  TEST_PARSE_SINGLE_SQL("SELECT [my col] FROM [some schema].[my table];", kStmtSelect, SelectStatement, result, stmt);

  // Brackets are stripped, and the contents (including embedded spaces) become
  // an ordinary identifier - schema qualification still applies.
  ASSERT(stmt->fromTable);
  ASSERT_EQ(std::string(stmt->fromTable->schema), "some schema");
  ASSERT_EQ(std::string(stmt->fromTable->name), "my table");
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(std::string(stmt->selectList->at(0)->name), "my col");
}

TEST(SelectThreePartTableNameTest) {
  TEST_PARSE_SINGLE_SQL("SELECT grade FROM mydb.some_schema.students;", kStmtSelect, SelectStatement, result, stmt);

  // TableName has no separate database slot, so database and schema are folded
  // into schema as "database.schema".
  ASSERT(stmt->fromTable);
  ASSERT_EQ(std::string(stmt->fromTable->schema), "mydb.some_schema");
  ASSERT_EQ(std::string(stmt->fromTable->name), "students");
}

TEST(SelectArrayNotShadowedByBracketedIdentifierTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "SELECT ARRAY[foo] FROM t1; \
                    SELECT ARRAY[1, 2, 3] FROM t1; \
                    SELECT a[0] FROM t1;",
      result, 3);

  // ARRAY[foo] - a single bare-identifier element. The bracketed-identifier
  // rule must not swallow "[foo]" here, which would leave array_expr without
  // its '[' / ']' tokens.
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprArray);
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 1);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprArray);
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 3);

  // Array indexing shares the '[' ']' tokens and must stay intact.
  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprArrayIndex);
}

TEST(Extract) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "select extract(year from dc) FROM t;"
      "select x, extract(month from dc) AS t FROM t;"
      "select x FROM t WHERE extract(minute from dc) > 2011;",
      result, 3);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1u);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprExtract);
  ASSERT_EQ(stmt->selectList->at(0)->datetimeField, kDatetimeYear);
  ASSERT_TRUE(stmt->selectList->at(0)->expr);
  ASSERT_EQ(stmt->selectList->at(0)->expr->type, kExprColumnRef);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 2u);
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprExtract);
  ASSERT_EQ(stmt->selectList->at(1)->datetimeField, kDatetimeMonth);
  ASSERT_TRUE(stmt->selectList->at(1)->expr);
  ASSERT_EQ(stmt->selectList->at(1)->expr->type, kExprColumnRef);
  ASSERT_TRUE(stmt->selectList->at(1)->alias);
  ASSERT_EQ(stmt->selectList->at(1)->alias, std::string("t"));

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_TRUE(stmt->whereClause);
  ASSERT_TRUE(stmt->whereClause->expr);
  ASSERT_EQ(stmt->whereClause->expr->type, kExprExtract);
  ASSERT_EQ(stmt->whereClause->expr->datetimeField, kDatetimeMinute);
}

TEST(CastExpression) {
  TEST_PARSE_SINGLE_SQL("SELECT CAST(10 AS INT);", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(stmt->selectList);
  ASSERT_FALSE(stmt->fromTable);
  ASSERT_FALSE(stmt->whereClause);
  ASSERT_FALSE(stmt->groupBy);

  ASSERT_EQ(stmt->selectList->size(), 1u);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprCast);
  ASSERT_EQ(stmt->selectList->at(0)->columnType, ColumnType(DataType::INT));
  ASSERT_EQ(stmt->selectList->at(0)->expr->type, kExprLiteralInt);
}

TEST(NoFromClause) {
  TEST_PARSE_SINGLE_SQL("SELECT 1 + 2;", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(stmt->selectList);
  ASSERT_FALSE(stmt->fromTable);
  ASSERT_FALSE(stmt->whereClause);
  ASSERT_FALSE(stmt->groupBy);

  ASSERT_EQ(stmt->selectList->size(), 1u);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(0)->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(0)->expr2->type, kExprLiteralInt);
}

TEST(WithClauseSingle) {
  TEST_PARSE_SINGLE_SQL(
      "WITH "
      "a AS (SELECT name FROM peopleA)"
      "SELECT name FROM a;",
      kStmtSelect, SelectStatement, result, stmt);

  // with_description_list - count
  ASSERT_EQ(stmt->withDescriptions->size(), 1);

  // with_description - alias
  ASSERT_STREQ(stmt->withDescriptions->at(0)->alias, "a");

  // with_description - select stmt
  ASSERT_EQ(stmt->withDescriptions->at(0)->select->selectList->size(), 1);
  ASSERT_STREQ(stmt->withDescriptions->at(0)->select->selectList->at(0)->name, std::string("name"));
  ASSERT_STREQ(stmt->withDescriptions->at(0)->select->fromTable->name, std::string("peopleA"));

  // main select
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "name");
  ASSERT_STREQ(stmt->fromTable->name, "a");
}

TEST(WithClauseDouble) {
  TEST_PARSE_SINGLE_SQL(
      "WITH "
      "a AS (SELECT nameA FROM peopleA), "
      "b AS (SELECT nameB, cityB FROM peopleB) "
      "SELECT nameA FROM a;",
      kStmtSelect, SelectStatement, result, stmt);

  // with_description_list - count
  ASSERT_EQ(stmt->withDescriptions->size(), 2);

  // with_description - aliases
  ASSERT_STREQ(stmt->withDescriptions->at(0)->alias, "a");
  ASSERT_STREQ(stmt->withDescriptions->at(1)->alias, "b");

  // with_description - select stmts
  ASSERT_EQ(stmt->withDescriptions->at(0)->select->selectList->size(), 1);
  ASSERT_STREQ(stmt->withDescriptions->at(0)->select->fromTable->name, "peopleA");
  ASSERT_EQ(stmt->withDescriptions->at(1)->select->selectList->size(), 2);
  ASSERT_STREQ(stmt->withDescriptions->at(1)->select->fromTable->name, "peopleB");

  // main select
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "nameA");
  ASSERT_STREQ(stmt->fromTable->name, "a");
}

TEST(CastAsDate) {
  TEST_PARSE_SINGLE_SQL("SELECT CAST(ID AS DATE) FROM TEST", kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(result.isValid());
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->front()->type, kExprCast);
  ASSERT_EQ(stmt->selectList->front()->columnType.data_type, DataType::DATE);
}

TEST(DateLiteral) {
  TEST_PARSE_SINGLE_SQL("SELECT * FROM t WHERE a = DATE '1996-12-31'", kStmtSelect, SelectStatement, result, stmt);
  ASSERT_TRUE(result.isValid());
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_STREQ(stmt->whereClause->expr2->name, "1996-12-31");
}

TEST(TimeLiteral) {
  // The string is not validated: fractional seconds and time zones vary.
  TEST_PARSE_SINGLE_SQL("SELECT * FROM t WHERE a = TIME '12:11:10.5+02:00'", kStmtSelect, SelectStatement, result,
                        stmt);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralTime);
  ASSERT_STREQ(stmt->whereClause->expr2->name, "12:11:10.5+02:00");
  ASSERT_FALSE(stmt->whereClause->expr2->isCurrentDatetime);
  ASSERT_TRUE(stmt->whereClause->expr2->isLiteral());
}

TEST(TimestampLiteral) {
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t WHERE a = TIMESTAMP '1996-12-31 12:11:10';"
      "SELECT timestamp FROM t;",
      result, 2);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralTimestamp);
  ASSERT_STREQ(stmt->whereClause->expr2->name, "1996-12-31 12:11:10");
  ASSERT_FALSE(stmt->whereClause->expr2->isCurrentDatetime);
  ASSERT_TRUE(stmt->whereClause->expr2->isLiteral());

  // Only a string after it makes TIMESTAMP a literal; on its own it stays a name.
  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "TIMESTAMP");
}

TEST(IntervalLiteral) {
  SelectStatement* stmt;
  Expr* interval_literal;
  TEST_PARSE_SQL_QUERY(
      "SELECT a + 1 year FROM t;"
      "SELECT * FROM t where a = cast ('2000-01-01' AS DATE) - 30 days;",
      result, 2);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1u);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprOperator);
  ASSERT_TRUE(stmt->selectList->at(0)->expr2);
  interval_literal = stmt->selectList->at(0)->expr2;
  ASSERT_EQ(interval_literal->datetimeField, kDatetimeYear);
  ASSERT_EQ(interval_literal->ival, 1);
  ASSERT_EQ(interval_literal->type, kExprLiteralInterval);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_TRUE(stmt->whereClause);
  ASSERT_TRUE(stmt->whereClause->expr);
  ASSERT_TRUE(stmt->whereClause->type = kExprOperator);
  ASSERT_TRUE(stmt->whereClause->opType = kOpEquals);
  ASSERT_TRUE(stmt->whereClause->expr2);
  ASSERT_TRUE(stmt->whereClause->expr2->type = kExprOperator);
  ASSERT_TRUE(stmt->whereClause->expr2->opType = kOpPlus);
  ASSERT_TRUE(stmt->whereClause->expr2->expr2);
  interval_literal = stmt->whereClause->expr2->expr2;
  ASSERT_EQ(interval_literal->datetimeField, kDatetimeDay);
  ASSERT_EQ(interval_literal->ival, 30);
  ASSERT_EQ(interval_literal->type, kExprLiteralInterval);

  const auto interval_units = std::map<DatetimeField, std::string>{
      {kDatetimeSecond, "second"}, {kDatetimeMinute, "minute"}, {kDatetimeHour, "hour"},
      {kDatetimeDay, "day"},       {kDatetimeMonth, "month"},   {kDatetimeYear, "year"}};

  for (const auto& it : interval_units) {
    const auto& unit_string = it.second;
    const auto unit_string_plural = unit_string + "s";
    TEST_PARSE_SQL_QUERY("SELECT * FROM t WHERE a = 1 + 5 " + unit_string +
                             ";"
                             "SELECT * FROM t WHERE a = 1 + 5 " +
                             unit_string_plural +
                             ";"
                             "SELECT * FROM t WHERE a = 1 + INTERVAL '5'" +
                             unit_string +
                             ";"
                             "SELECT * FROM t WHERE a = 1 + INTERVAL '5 " +
                             unit_string +
                             "';"
                             "SELECT * FROM t WHERE a = 1 + INTERVAL '5 " +
                             unit_string_plural + "';",
                         result, 5);

    for (const auto& statement : result.getStatements()) {
      stmt = (SelectStatement*)statement;
      interval_literal = stmt->whereClause->expr2->expr2;
      ASSERT_EQ(interval_literal->datetimeField, it.first);
      ASSERT_EQ(interval_literal->ival, 5);
      ASSERT_EQ(interval_literal->type, kExprLiteralInterval);
    }
  }
}

TEST(IntervalTypes) {
  TEST_PARSE_SINGLE_SQL(
      "select "
      "cast('12' as interval year), "
      "cast('12' as interval month), "
      "cast('12' as interval day), "
      "cast('12' as interval hour), "
      "cast('12' as interval minute), "
      "cast('12' as interval second), "
      "cast('12' as interval);",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 7);
  const DatetimeField expectedFields[] = {kDatetimeYear,   kDatetimeMonth,  kDatetimeDay, kDatetimeHour,
                                          kDatetimeMinute, kDatetimeSecond, kDatetimeNone};
  for (size_t i = 0; i < 7; ++i) {
    ASSERT_EQ(stmt->selectList->at(i)->type, kExprCast);
    ASSERT_EQ(stmt->selectList->at(i)->columnType.data_type, DataType::INTERVAL);
    ASSERT_EQ(stmt->selectList->at(i)->columnType.datetime_field, expectedFields[i]);
    ASSERT_STREQ(stmt->selectList->at(i)->expr->name, "12");
  }
}

TEST(IntervalToIntervalTypes) {
  TEST_PARSE_SINGLE_SQL(
      "select "
      "cast('1-2' as interval year to month), "
      "cast('2 1' as interval day to hour), "
      "cast('2 04:30' as interval day to minute), "
      "cast('2 21:46:20.123' as interval day to second), "
      "cast('10:30' as interval hour to minute), "
      "cast('21:46:20' as interval hour to second), "
      "cast('5:30.123' as interval minute to second);",
      kStmtSelect, SelectStatement, result, stmt);

  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 7);
  const DatetimeField expectedFields[] = {kIntervalYearToMonth,   kIntervalDayToHour,    kIntervalDayToMinute,
                                          kIntervalDayToSecond,   kIntervalHourToMinute, kIntervalHourToSecond,
                                          kIntervalMinuteToSecond};
  const char* expectedValues[] = {"1-2", "2 1", "2 04:30", "2 21:46:20.123", "10:30", "21:46:20", "5:30.123"};
  for (size_t i = 0; i < 7; ++i) {
    ASSERT_EQ(stmt->selectList->at(i)->type, kExprCast);
    ASSERT_EQ(stmt->selectList->at(i)->columnType.data_type, DataType::INTERVAL);
    ASSERT_EQ(stmt->selectList->at(i)->columnType.datetime_field, expectedFields[i]);
    ASSERT_STREQ(stmt->selectList->at(i)->expr->name, expectedValues[i]);
  }

  // Only the seven ranges of the standard are accepted, as a type and as the
  // field of a literal.
  const char* rejected[] = {"SELECT CAST('1' AS INTERVAL YEAR TO DAY);",
                            "CREATE TABLE t (i INTERVAL SECOND TO MINUTE);", "SELECT INTERVAL '1' YEAR TO DAY;",
                            "SELECT INTERVAL '1' DAY TO DAY;"};
  for (const char* query : rejected) {
    SQLParserResult rejectedResult;
    SQLParser::parse(query, &rejectedResult);
    ASSERT_FALSE(rejectedResult.isValid());
  }
}

TEST(IntervalRangeLiteral) {
  TEST_PARSE_SQL_QUERY(
      "SELECT INTERVAL '1-2' YEAR TO MONTH, INTERVAL '2 04:30' DAY TO MINUTE, INTERVAL '1-2' YEAR FROM t;"
      "SELECT * FROM t WHERE a = DATE '2000-01-01' - INTERVAL '10:30' HOUR TO MINUTE;",
      result, 2);

  // A field range keeps the formatted value as the string it is; ival stays 0.
  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 3);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprLiteralInterval);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "1-2");
  ASSERT_EQ(stmt->selectList->at(0)->ival, 0);
  ASSERT_EQ(stmt->selectList->at(0)->datetimeField, kIntervalYearToMonth);
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprLiteralInterval);
  ASSERT_STREQ(stmt->selectList->at(1)->name, "2 04:30");
  ASSERT_EQ(stmt->selectList->at(1)->datetimeField, kIntervalDayToMinute);

  const Expr* singleField = stmt->selectList->at(2);
  ASSERT_EQ(singleField->type, kExprLiteralInterval);
  ASSERT_NOTNULL(singleField->name);
  ASSERT_STREQ(singleField->name, "1-2");
  ASSERT_EQ(singleField->ival, 0);
  ASSERT_EQ(singleField->datetimeField, kDatetimeYear);

  stmt = (SelectStatement*)result.getStatement(1);
  Expr* interval_literal = stmt->whereClause->expr2->expr2;
  ASSERT_EQ(interval_literal->type, kExprLiteralInterval);
  ASSERT_STREQ(interval_literal->name, "10:30");
  ASSERT_EQ(interval_literal->datetimeField, kIntervalHourToMinute);
  ASSERT_TRUE(interval_literal->isLiteral());
}

TEST(LockingClauseWithoutWaitPolicy) {
  SelectStatement* stmt;
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t WHERE a = 10 FOR UPDATE;"
      "SELECT * FROM t WHERE a = 10 FOR SHARE;"
      "SELECT * FROM t WHERE a = 10 FOR NO KEY UPDATE FOR KEY SHARE;",
      result, 3);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->lockings->size(), 2);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_FALSE(stmt->lockings->at(1)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_EQ(stmt->lockings->at(1)->rowLockMode, RowLockMode::ForKeyShare);
  ASSERT_EQ(stmt->lockings->at(1)->rowLockWaitPolicy, RowLockWaitPolicy::None);
}

TEST(LockingClauseWithWaitPolicy) {
  SelectStatement* stmt;
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t WHERE a = 10 FOR UPDATE NOWAIT;"
      "SELECT * FROM t WHERE a = 10 FOR SHARE NOWAIT;"
      "SELECT * FROM t WHERE a = 10 FOR NO KEY UPDATE NOWAIT;"
      "SELECT * FROM t WHERE a = 10 FOR KEY SHARE NOWAIT;"
      "SELECT * FROM t WHERE a = 10 FOR UPDATE SKIP LOCKED;"
      "SELECT * FROM t WHERE a = 10 FOR SHARE SKIP LOCKED;"
      "SELECT * FROM t WHERE a = 10 FOR NO KEY UPDATE SKIP LOCKED;"
      "SELECT * FROM t WHERE a = 10 FOR KEY SHARE SKIP LOCKED;",
      result, 8);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);

  stmt = (SelectStatement*)result.getStatement(3);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForKeyShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);

  stmt = (SelectStatement*)result.getStatement(4);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);

  stmt = (SelectStatement*)result.getStatement(5);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);

  stmt = (SelectStatement*)result.getStatement(6);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);

  stmt = (SelectStatement*)result.getStatement(7);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForKeyShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);
}

TEST(LockingClauseWithTableReference) {
  SelectStatement* stmt;
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t WHERE a = 10 FOR UPDATE OF t;"
      "SELECT * FROM t, c WHERE t.a = 10 FOR SHARE OF t,c;"
      "SELECT * FROM t, c WHERE t.a = 10 FOR NO KEY UPDATE OF t,c NOWAIT;",
      result, 3);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(0), "t");

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 2);
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(0), "t");
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(1), "c");

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 2);
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(0), "t");
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(1), "c");
}

TEST(MultipleLockingClause) {
  SelectStatement* stmt;
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t, c WHERE t.a = 10 FOR NO KEY UPDATE OF t FOR KEY SHARE OF c;"
      "SELECT * FROM t, c WHERE t.a = 10 FOR SHARE OF t SKIP LOCKED FOR UPDATE OF c NOWAIT;"
      "SELECT * FROM t, c, s WHERE t.a = 10 FOR NO KEY UPDATE FOR SHARE OF t SKIP LOCKED FOR UPDATE OF c, s NOWAIT;",
      result, 3);

  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->lockings->size(), 2);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(0), "t");
  ASSERT_EQ(stmt->lockings->at(1)->rowLockMode, RowLockMode::ForKeyShare);
  ASSERT_EQ(stmt->lockings->at(1)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_EQ(stmt->lockings->at(1)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(1)->tables->at(0), "c");

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->lockings->size(), 2);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(0)->tables->at(0), "t");
  ASSERT_EQ(stmt->lockings->at(1)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(1)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);
  ASSERT_EQ(stmt->lockings->at(0)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(1)->tables->at(0), "c");

  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->lockings->size(), 3);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForNoKeyUpdate);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockWaitPolicy, RowLockWaitPolicy::None);
  ASSERT_FALSE(stmt->lockings->at(0)->tables);

  ASSERT_EQ(stmt->lockings->at(1)->rowLockMode, RowLockMode::ForShare);
  ASSERT_EQ(stmt->lockings->at(1)->rowLockWaitPolicy, RowLockWaitPolicy::SkipLocked);
  ASSERT_EQ(stmt->lockings->at(1)->tables->size(), 1);
  ASSERT_STREQ(stmt->lockings->at(1)->tables->at(0), "t");

  ASSERT_EQ(stmt->lockings->at(2)->rowLockMode, RowLockMode::ForUpdate);
  ASSERT_EQ(stmt->lockings->at(2)->rowLockWaitPolicy, RowLockWaitPolicy::NoWait);
  ASSERT_EQ(stmt->lockings->at(2)->tables->size(), 2);
  ASSERT_STREQ(stmt->lockings->at(2)->tables->at(0), "c");
  ASSERT_STREQ(stmt->lockings->at(2)->tables->at(1), "s");
}

TEST(WindowFunctions) {
  TEST_PARSE_SQL_QUERY(
      "SELECT t2, 1 / avg(t1) OVER(), rank() OVER(ORDER BY t1 DESC) rnk FROM t;"
      "SELECT avg(t1) OVER(PARTITION BY t2, t3 ORDER BY t4, t5 ROWS UNBOUNDED PRECEDING) FROM t;"
      "SELECT rank() OVER(PARTITION BY t1 ORDER BY t2 ROWS BETWEEN 25 PRECEDING AND 2 FOLLOWING) FROM t;"
      "SELECT rank() OVER(PARTITION BY t1 ORDER BY t2 RANGE BETWEEN UNBOUNDED PRECEDING AND UNBOUNDED FOLLOWING) FROM "
      "t;"
      "SELECT rank() OVER(PARTITION BY t1 ORDER BY t2 GROUPS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) FROM t;",
      result, 5);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 3);
  ASSERT_TRUE(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableName);
  ASSERT_STREQ(stmt->fromTable->name, "t");

  ASSERT_EQ(stmt->selectList->at(1)->type, kExprOperator);
  ASSERT_EQ(stmt->selectList->at(1)->opType, kOpSlash);
  ASSERT_TRUE(stmt->selectList->at(1)->expr);
  ASSERT_EQ(stmt->selectList->at(1)->expr->type, kExprLiteralInt);
  ASSERT_EQ(stmt->selectList->at(1)->expr->ival, 1);

  ASSERT_TRUE(stmt->selectList->at(1)->expr2);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(1)->expr2->name, "avg");
  ASSERT_TRUE(stmt->selectList->at(1)->expr2->exprList);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->exprList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->exprList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->expr2->exprList->at(0)->name, "t1");

  ASSERT_TRUE(stmt->selectList->at(1)->expr2->windowDescription);
  ASSERT_FALSE(stmt->selectList->at(1)->expr2->windowDescription->partitionList);
  ASSERT_FALSE(stmt->selectList->at(1)->expr2->windowDescription->orderList);
  ASSERT_TRUE(stmt->selectList->at(1)->expr2->windowDescription->frameDescription);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->type, kRange);
  ASSERT_TRUE(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->start);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->start->offset, 0);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->start->type, kPreceding);
  ASSERT_TRUE(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->start->unbounded);
  ASSERT_TRUE(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->end);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->end->offset, 0);
  ASSERT_EQ(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->end->type, kCurrentRow);
  ASSERT_FALSE(stmt->selectList->at(1)->expr2->windowDescription->frameDescription->end->unbounded);

  ASSERT_TRUE(stmt->selectList->at(2));
  ASSERT_EQ(stmt->selectList->at(2)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(2)->name, "rank");
  ASSERT_TRUE(stmt->selectList->at(2)->alias);
  ASSERT_STREQ(stmt->selectList->at(2)->alias, "rnk");
  ASSERT_TRUE(stmt->selectList->at(2)->exprList);
  ASSERT_TRUE(stmt->selectList->at(2)->exprList->empty());

  ASSERT_TRUE(stmt->selectList->at(2)->windowDescription);
  ASSERT_FALSE(stmt->selectList->at(2)->windowDescription->partitionList);
  ASSERT_TRUE(stmt->selectList->at(2)->windowDescription->orderList);
  ASSERT_EQ(stmt->selectList->at(2)->windowDescription->orderList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(2)->windowDescription->orderList->at(0)->type, kOrderDesc);
  ASSERT_TRUE(stmt->selectList->at(2)->windowDescription->orderList->at(0)->expr);
  ASSERT_EQ(stmt->selectList->at(2)->windowDescription->orderList->at(0)->expr->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(2)->windowDescription->orderList->at(0)->expr->name, "t1");
  ASSERT_TRUE(stmt->selectList->at(2)->windowDescription->frameDescription);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_TRUE(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableName);
  ASSERT_STREQ(stmt->fromTable->name, "t");

  ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "avg");
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->exprList->at(0)->name, "t1");

  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription);
  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->partitionList);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->partitionList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->partitionList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->partitionList->at(0)->name, "t2");
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->partitionList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->partitionList->at(1)->name, "t3");

  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->orderList);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->type, kOrderAsc);
  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr->name, "t4");
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->at(1)->expr->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->orderList->at(1)->expr->name, "t5");

  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->type, kRows);
  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription->start);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->start->offset, 0);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->start->type, kPreceding);
  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription->start->unbounded);
  ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription->end);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->end->offset, 0);
  ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->end->type, kCurrentRow);
  ASSERT_FALSE(stmt->selectList->at(0)->windowDescription->frameDescription->end->unbounded);

  const auto frame_starts =
      std::vector<FrameBound>{{25, kPreceding, false}, {0, kPreceding, true}, {0, kPreceding, true}};
  const auto frame_ends =
      std::vector<FrameBound>{{2, kFollowing, false}, {0, kFollowing, true}, {0, kCurrentRow, false}};

  for (auto bound_index = size_t{0}; bound_index < frame_starts.size(); ++bound_index) {
    stmt = (SelectStatement*)result.getStatement(2 + bound_index);
    const auto& expected_start = frame_starts[bound_index];
    const auto& expected_end = frame_ends[bound_index];

    ASSERT_TRUE(stmt->selectList);
    ASSERT_EQ(stmt->selectList->size(), 1);
    ASSERT_TRUE(stmt->fromTable);
    ASSERT_EQ(stmt->fromTable->type, kTableName);
    ASSERT_STREQ(stmt->fromTable->name, "t");

    ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
    ASSERT_STREQ(stmt->selectList->at(0)->name, "rank");
    ASSERT_TRUE(stmt->selectList->at(0)->exprList->empty());

    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription);
    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->partitionList);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->partitionList->size(), 1);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->partitionList->at(0)->type, kExprColumnRef);
    ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->partitionList->at(0)->name, "t1");

    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->orderList);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->size(), 1);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->type, kOrderAsc);
    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr->type, kExprColumnRef);
    ASSERT_STREQ(stmt->selectList->at(0)->windowDescription->orderList->at(0)->expr->name, "t2");
    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription);
    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription->start);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->start->offset, expected_start.offset);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->start->type, expected_start.type);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->start->unbounded, expected_start.unbounded);
    ASSERT_TRUE(stmt->selectList->at(0)->windowDescription->frameDescription->end);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->end->offset, expected_end.offset);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->end->type, expected_end.type);
    ASSERT_EQ(stmt->selectList->at(0)->windowDescription->frameDescription->end->unbounded, expected_end.unbounded);
  }
}

TEST(FunctionSchema) {
  TEST_PARSE_SQL_QUERY(
      "SELECT sys.uuid();"
      "SELECT json.isarray('[1, 2, 3]');",
      result, 2);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "sys");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "uuid");
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 0);

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_TRUE(stmt->selectList);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "json");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "isarray");
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->exprList->at(0)->name, "[1, 2, 3]");
}

TEST(SelectNonReservedKeywordTest) {
  SelectStatement* stmt;

  // Date part keywords as function arguments, spelled out or abbreviated.
  TEST_PARSE_SQL_QUERY("SELECT DATEADD(MINUTE, -10, GETDATE()) FROM t;", dateAddResult, 1);
  stmt = (SelectStatement*)dateAddResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "DATEADD");
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 3);
  ASSERT_EQ(stmt->selectList->at(0)->exprList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->exprList->at(0)->name, "MINUTE");

  // Keywords as function names.
  TEST_PARSE_SQL_QUERY("SELECT ISNULL(a, 0), CHAR(10), FORMAT(x, '00') FROM t;", funcResult, 1);
  stmt = (SelectStatement*)funcResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 3);
  const char* expectedNames[] = {"ISNULL", "CHAR", "FORMAT"};
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_EQ(stmt->selectList->at(i)->type, kExprFunctionRef);
    ASSERT_STREQ(stmt->selectList->at(i)->name, expectedNames[i]);
  }

  // Keywords as column names.
  TEST_PARSE_SQL_QUERY("SELECT YEAR, MONTH FROM t;", columnResult, 1);
  stmt = (SelectStatement*)columnResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "YEAR");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->name, "MONTH");

  // The keyword uses these tokens still have: EXTRACT's datetime_field, the
  // ISNULL postfix operator, CAST's column_type and the INTERVAL qualifier.
  TEST_PARSE_SQL_QUERY(
      "SELECT EXTRACT(MINUTE FROM d) FROM t;"
      "SELECT a FROM t WHERE b ISNULL;"
      "SELECT CAST(a AS INT) FROM t;"
      "SELECT INTERVAL '1' MINUTE FROM t;",
      keptResult, 4);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(0))->selectList->at(0)->type, kExprExtract);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(1))->whereClause->opType, kOpIsNull);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(2))->selectList->at(0)->type, kExprCast);
}

TEST(SelectCarriageReturnTest) {
  SelectStatement* stmt;

  // A statement written with CRLF line endings parses like the same statement
  // written with LF. Carriage return is whitespace, so it never reaches the
  // catch-all rule, which ends the token stream.
  TEST_PARSE_SQL_QUERY("SELECT a,\r\n       b\r\nFROM t\r\nWHERE c = 1;", crlfResult, 1);
  stmt = (SelectStatement*)crlfResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_NOTNULL(stmt->fromTable);
  ASSERT_NOTNULL(stmt->whereClause);

  TEST_PARSE_SQL_QUERY("SELECT a,\n       b\nFROM t\nWHERE c = 1;", lfResult, 1);
  stmt = (SelectStatement*)lfResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_NOTNULL(stmt->fromTable);
  ASSERT_NOTNULL(stmt->whereClause);

  // A carriage return inside a string literal is content, not whitespace, and
  // has to survive untouched.
  TEST_PARSE_SQL_QUERY("SELECT 'first\r\nsecond' AS s FROM t;", stringResult, 1);
  stmt = (SelectStatement*)stringResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprLiteralString);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "first\r\nsecond");
}

TEST(SelectNextValueForTest) {
  SelectStatement* stmt;

  // T-SQL sequence expression. It yields a value like a function call does, so
  // it is kept as one, with the sequence as its single argument.
  TEST_PARSE_SQL_QUERY("SELECT NEXT VALUE FOR mydb.dbo.seq AS nextId;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "NEXT VALUE FOR");
  ASSERT_EQ(stmt->selectList->at(0)->exprList->size(), 1);
  ASSERT_STREQ(stmt->selectList->at(0)->exprList->at(0)->name, "mydb.dbo.seq");
  ASSERT_STREQ(stmt->selectList->at(0)->alias, "nextId");

  // NEXT VALUE FOR is lexed as one token, so "value" keeps working as a plain
  // column name and as a bare alias, and FETCH NEXT is unaffected.
  TEST_PARSE_SQL_QUERY(
      "SELECT id, value FROM t WHERE value = 1;"
      "SELECT COALESCE(MAX(seq_value) + 1, 1) value FROM t;"
      "SELECT a FROM t ORDER BY a OFFSET 0 ROWS FETCH NEXT 10 ROWS ONLY;",
      keptResult, 3);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->name, "value");
  stmt = (SelectStatement*)keptResult.getStatement(1);
  ASSERT_STREQ(stmt->selectList->at(0)->alias, "value");
  stmt = (SelectStatement*)keptResult.getStatement(2);
  ASSERT_NOTNULL(stmt->limit);
}

TEST(SelectOdbcOuterJoinEscapeTest) {
  SelectStatement* stmt;

  // ODBC outer join escape, e.g. FROM {oj T LEFT OUTER JOIN U ON ...}. The
  // escape only marks the join for the driver, so the join itself is what ends
  // up in the tree.
  TEST_PARSE_SQL_QUERY("SELECT * FROM {oj t LEFT OUTER JOIN u ON t.id = u.id};", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableJoin);
  ASSERT_EQ(stmt->fromTable->join->type, kJoinLeft);
  ASSERT_NOTNULL(stmt->fromTable->join->condition);

  // "oj" outside the escape is still an ordinary identifier.
  TEST_PARSE_SQL_QUERY("SELECT oj FROM t oj;", identResult, 1);
  stmt = (SelectStatement*)identResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "oj");
  ASSERT_STREQ(stmt->fromTable->getName(), "oj");
}

TEST(SelectTopExpressionTest) {
  SelectStatement* stmt;

  // T-SQL requires the parentheses exactly when TOP takes an expression rather
  // than a constant, so TOP (?) and TOP (:limit) are the documented forms for a
  // parameterised row count - the bare form stays literal-only because "TOP a"
  // would be ambiguous with the select list.
  TEST_PARSE_SQL_QUERY(
      "SELECT TOP (?) a FROM t;"
      "SELECT TOP (:limit) a FROM t;"
      "SELECT TOP ($1) a FROM t;",
      result, 3);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->limit);
  ASSERT_EQ(stmt->limit->limit->type, kExprParameter);
  ASSERT_NULL(stmt->limit->offset);
  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_EQ(stmt->limit->limit->type, kExprParameterNamed);
  stmt = (SelectStatement*)result.getStatement(2);
  ASSERT_EQ(stmt->limit->limit->type, kExprParameterDollar);

  // An arithmetic expression and a column reference are accepted too.
  TEST_PARSE_SQL_QUERY("SELECT TOP (n + 1) a FROM t;", exprResult, 1);
  stmt = (SelectStatement*)exprResult.getStatement(0);
  ASSERT_EQ(stmt->limit->limit->type, kExprOperator);
  ASSERT_EQ(stmt->limit->limit->opType, kOpPlus);

  // Both literal forms keep yielding the same LimitDescription as before.
  TEST_PARSE_SQL_QUERY(
      "SELECT TOP (10) a FROM t;"
      "SELECT TOP 10 a FROM t;",
      literalResult, 2);
  for (size_t i = 0; i < 2; ++i) {
    stmt = (SelectStatement*)literalResult.getStatement(i);
    ASSERT_NOTNULL(stmt->limit);
    ASSERT_EQ(stmt->limit->limit->type, kExprLiteralInt);
    ASSERT_EQ(stmt->limit->limit->ival, 10);
    ASSERT_NULL(stmt->limit->offset);
  }
}

TEST(SelectHierarchicalQueryTest) {
  SelectStatement* stmt;

  // CONNECT BY on its own, with the LEVEL pseudo column. LEVEL is not a
  // keyword, so it stays an ordinary column reference.
  TEST_PARSE_SQL_QUERY("SELECT LEVEL FROM dual CONNECT BY LEVEL <= 5;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->connectBy);
  ASSERT_EQ(stmt->connectBy->opType, kOpLessEq);
  ASSERT_EQ(stmt->connectBy->expr->type, kExprColumnRef);
  ASSERT_STREQ(stmt->connectBy->expr->name, "LEVEL");
  ASSERT_NULL(stmt->startWith);

  // START WITH plus CONNECT BY PRIOR - PRIOR binds to the operand that follows
  // it, so the condition stays a comparison of PRIOR id against parent_id.
  TEST_PARSE_SQL_QUERY("SELECT id FROM t START WITH id = 1 CONNECT BY PRIOR id = parent_id;", hierResult, 1);
  stmt = (SelectStatement*)hierResult.getStatement(0);
  ASSERT_NOTNULL(stmt->startWith);
  ASSERT_EQ(stmt->startWith->opType, kOpEquals);
  ASSERT_NOTNULL(stmt->connectBy);
  ASSERT_EQ(stmt->connectBy->opType, kOpEquals);
  ASSERT_EQ(stmt->connectBy->expr->type, kExprOperator);
  ASSERT_EQ(stmt->connectBy->expr->opType, kOpPrior);
  ASSERT_STREQ(stmt->connectBy->expr->expr->name, "id");

  // CONNECT and START stay usable as ordinary names, and a statement without
  // the clauses leaves both null.
  TEST_PARSE_SQL_QUERY(
      "SELECT connect, start FROM t WHERE connect = 1;"
      "SELECT a FROM t WHERE b = 1 GROUP BY a ORDER BY a;",
      keptResult, 2);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  stmt = (SelectStatement*)keptResult.getStatement(1);
  ASSERT_NULL(stmt->startWith);
  ASSERT_NULL(stmt->connectBy);
}

TEST(SelectWithinGroupTest) {
  SelectStatement* stmt;

  // LISTAGG(x, ', ') WITHIN GROUP (ORDER BY y) - the sort order belongs to the
  // aggregate, so it is kept in withinGroupOrder and not in a window
  // description, which only an OVER clause produces.
  TEST_PARSE_SQL_QUERY("SELECT LISTAGG(a, ', ') WITHIN GROUP (ORDER BY b) FROM t;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 1);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(0)->name, "LISTAGG");
  ASSERT_NOTNULL(stmt->selectList->at(0)->withinGroupOrder);
  ASSERT_EQ(stmt->selectList->at(0)->withinGroupOrder->size(), 1);
  ASSERT_NULL(stmt->selectList->at(0)->windowDescription);

  // Several sort keys with direction, plus an alias on the aggregate.
  TEST_PARSE_SQL_QUERY("SELECT LISTAGG(a, ', ') WITHIN GROUP (ORDER BY b DESC, c ASC) AS lst FROM t;", multiResult, 1);
  stmt = (SelectStatement*)multiResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->at(0)->withinGroupOrder->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->withinGroupOrder->at(0)->type, kOrderDesc);
  ASSERT_STREQ(stmt->selectList->at(0)->alias, "lst");

  // Plain aggregates, OVER windows, GROUP BY and ORDER BY are unaffected.
  TEST_PARSE_SQL_QUERY(
      "SELECT COUNT(a) FROM t;"
      "SELECT COUNT(*) OVER (PARTITION BY a ORDER BY b) FROM t;"
      "SELECT a FROM t GROUP BY a ORDER BY a;",
      keptResult, 3);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_NULL(stmt->selectList->at(0)->withinGroupOrder);
  stmt = (SelectStatement*)keptResult.getStatement(1);
  ASSERT_NOTNULL(stmt->selectList->at(0)->windowDescription);
  ASSERT_NULL(stmt->selectList->at(0)->withinGroupOrder);
}

TEST(SelectOracleOuterJoinTest) {
  SelectStatement* stmt;

  // WHERE t.id (+) = u.id - the marker stays in the tree as a unary operator
  // on the column it follows, so the null-extended side remains visible.
  TEST_PARSE_SQL_QUERY("SELECT a FROM t, u WHERE t.id (+) = u.id;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpEquals);
  ASSERT_EQ(stmt->whereClause->expr->type, kExprOperator);
  ASSERT_EQ(stmt->whereClause->expr->opType, kOpOuterJoin);
  ASSERT_EQ(stmt->whereClause->expr->expr->type, kExprColumnRef);
  ASSERT_STREQ(stmt->whereClause->expr->expr->name, "id");
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprColumnRef);

  // Marker on the right-hand side, without spaces, and with spaces inside.
  TEST_PARSE_SQL_QUERY(
      "SELECT a FROM t, u WHERE t.id = u.id (+);"
      "SELECT a FROM t, u WHERE t.id(+)=u.id;"
      "SELECT a FROM t, u WHERE t.id ( + ) = u.id;",
      moreResult, 3);
  stmt = (SelectStatement*)moreResult.getStatement(0);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpOuterJoin);
  stmt = (SelectStatement*)moreResult.getStatement(1);
  ASSERT_EQ(stmt->whereClause->expr->opType, kOpOuterJoin);

  // Arithmetic and parenthesized expressions are unaffected: only a lone '+'
  // between parentheses is the marker.
  TEST_PARSE_SQL_QUERY(
      "SELECT a + 1 FROM t;"
      "SELECT (a + b) FROM t;"
      "SELECT a FROM t WHERE x = (1 + 2);",
      keptResult, 3);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->at(0)->opType, kOpPlus);
  stmt = (SelectStatement*)keptResult.getStatement(2);
  ASSERT_EQ(stmt->whereClause->expr2->opType, kOpPlus);
}

TEST(SelectTableValueConstructorTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY("SELECT * FROM (VALUES (0, 'Any'), (1, 'One')) AS v(id, name);", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableValues);
  ASSERT_NOTNULL(stmt->fromTable->values);
  ASSERT_EQ(stmt->fromTable->values->size(), 2);

  // Every row is an array expression holding that row's values.
  ASSERT_EQ(stmt->fromTable->values->at(0)->type, kExprArray);
  ASSERT_EQ(stmt->fromTable->values->at(0)->exprList->size(), 2);
  ASSERT_EQ(stmt->fromTable->values->at(1)->exprList->at(0)->type, kExprLiteralInt);

  // The column names come from the alias.
  ASSERT_NOTNULL(stmt->fromTable->alias);
  ASSERT_STREQ(stmt->fromTable->alias->name, "v");
  ASSERT_NOTNULL(stmt->fromTable->alias->columns);
  ASSERT_EQ(stmt->fromTable->alias->columns->size(), 2);

  // A single row, a subquery in FROM and INSERT ... VALUES are unaffected.
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM (VALUES (1)) AS v(x);"
      "SELECT a FROM (SELECT 1 AS a) x;"
      "INSERT INTO t VALUES (1, 'a');",
      keptResult, 3);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(0))->fromTable->type, kTableValues);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(1))->fromTable->type, kTableSelect);
  ASSERT_EQ(keptResult.getStatement(2)->type(), kStmtInsert);
}

TEST(SelectTableValuedFunctionTest) {
  SelectStatement* stmt;

  // FROM STRING_SPLIT(s, ',') - the table reference is the function call
  // itself; name mirrors the function name so getName() keeps working.
  TEST_PARSE_SQL_QUERY("SELECT value FROM STRING_SPLIT('a,b', ',');", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->fromTable);
  ASSERT_EQ(stmt->fromTable->type, kTableFunc);
  ASSERT_NOTNULL(stmt->fromTable->func);
  ASSERT_EQ(stmt->fromTable->func->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->fromTable->func->name, "STRING_SPLIT");
  ASSERT_EQ(stmt->fromTable->func->exprList->size(), 2);
  ASSERT_STREQ(stmt->fromTable->getName(), "STRING_SPLIT");

  // With an alias, schema qualified, and nested in a subquery.
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM STRING_SPLIT('a,b', ',') AS s;"
      "SELECT * FROM dbo.fn_split('a', ',') f;"
      "SELECT a FROM t WHERE id IN (SELECT CAST(value AS INT) FROM STRING_SPLIT('1,2', ','));",
      moreResult, 3);
  stmt = (SelectStatement*)moreResult.getStatement(0);
  ASSERT_EQ(stmt->fromTable->type, kTableFunc);
  ASSERT_STREQ(stmt->fromTable->getName(), "s");

  // A window function and an ordered-set aggregate are not table references,
  // so only a plain call is accepted here - they stay valid in a select list.
  {
    SQLParserResult windowResult;
    SQLParser::parse("SELECT * FROM COUNT(*) OVER (PARTITION BY a);", &windowResult);
    ASSERT_FALSE(windowResult.isValid());

    SQLParserResult aggregateResult;
    SQLParser::parse("SELECT * FROM LISTAGG(a, ', ') WITHIN GROUP (ORDER BY b);", &aggregateResult);
    ASSERT_FALSE(aggregateResult.isValid());
  }

  // Plain table references, subqueries in FROM and the same expressions used in
  // a select list are unchanged.
  TEST_PARSE_SQL_QUERY(
      "SELECT * FROM t a, u b WHERE a.id = b.id;"
      "SELECT * FROM (SELECT 1) x;"
      "SELECT COUNT(*) OVER (PARTITION BY a) FROM t;",
      keptResult, 3);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(0))->fromTable->type, kTableCrossProduct);
  ASSERT_EQ(((SelectStatement*)keptResult.getStatement(1))->fromTable->type, kTableSelect);
}

TEST(SelectRowConstructorInTest) {
  SelectStatement* stmt;

  // (a, b) IN (SELECT x, y FROM u) - the tuple is kept as an array expression,
  // so every element stays in the tree.
  TEST_PARSE_SQL_QUERY("SELECT c FROM t WHERE (a, b) IN (SELECT x, y FROM u);", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->opType, kOpIn);
  ASSERT_EQ(stmt->whereClause->expr->type, kExprArray);
  ASSERT_EQ(stmt->whereClause->expr->exprList->size(), 2);
  ASSERT_NOTNULL(stmt->whereClause->select);

  TEST_PARSE_SQL_QUERY("SELECT c FROM t WHERE (a, b, c) NOT IN (SELECT x, y, z FROM u);", notInResult, 1);
  stmt = (SelectStatement*)notInResult.getStatement(0);
  ASSERT_EQ(stmt->whereClause->opType, kOpNot);
  ASSERT_EQ(stmt->whereClause->expr->opType, kOpIn);
  ASSERT_EQ(stmt->whereClause->expr->expr->exprList->size(), 3);

  // A single parenthesized expression is still a plain operand, not a
  // one-element row, and the value-list form of IN is unchanged.
  TEST_PARSE_SQL_QUERY(
      "SELECT c FROM t WHERE (a) IN (SELECT x FROM u);"
      "SELECT c FROM t WHERE a IN (1, 2, 3);",
      keptResult, 2);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_EQ(stmt->whereClause->expr->type, kExprColumnRef);
  stmt = (SelectStatement*)keptResult.getStatement(1);
  ASSERT_EQ(stmt->whereClause->opType, kOpIn);
  ASSERT_EQ(stmt->whereClause->exprList->size(), 3);
}

TEST(SelectMultiPartColumnNameTest) {
  SelectStatement* stmt;

  // Three- and four-part column references. The part before the table fills
  // the schema; a four-part name folds database and schema into it, mirroring
  // table_name.
  TEST_PARSE_SQL_QUERY("SELECT dbo.T.C, mydb.dbo.T.C2 FROM mydb.dbo.T;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "T");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "C");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->schema, "mydb.dbo");
  ASSERT_STREQ(stmt->selectList->at(1)->table, "T");
  ASSERT_STREQ(stmt->selectList->at(1)->name, "C2");

  // Star qualified by the same multi-part names.
  TEST_PARSE_SQL_QUERY("SELECT dbo.T.*, mydb.dbo.T.* FROM mydb.dbo.T;", starResult, 1);
  stmt = (SelectStatement*)starResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprStar);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "T");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprStar);
  ASSERT_STREQ(stmt->selectList->at(1)->schema, "mydb.dbo");
  ASSERT_STREQ(stmt->selectList->at(1)->table, "T");

  // A keyword in the column position splits the same way.
  TEST_PARSE_SQL_QUERY("SELECT dbo.T.MONTH, mydb.dbo.T.YEAR FROM mydb.dbo.T;", keywordResult, 1);
  stmt = (SelectStatement*)keywordResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(0)->schema, "dbo");
  ASSERT_STREQ(stmt->selectList->at(0)->table, "T");
  ASSERT_STREQ(stmt->selectList->at(0)->name, "MONTH");
  ASSERT_EQ(stmt->selectList->at(1)->type, kExprColumnRef);
  ASSERT_STREQ(stmt->selectList->at(1)->schema, "mydb.dbo");
  ASSERT_STREQ(stmt->selectList->at(1)->table, "T");
  ASSERT_STREQ(stmt->selectList->at(1)->name, "YEAR");

  // One- and two-part references and schema-qualified function calls are
  // unchanged - they share the leading IDENTIFIER '.' IDENTIFIER prefix.
  TEST_PARSE_SQL_QUERY("SELECT c, a.b, a.*, sys.uuid() FROM x a;", keptResult, 1);
  stmt = (SelectStatement*)keptResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 4);
  ASSERT_NULL(stmt->selectList->at(0)->table);
  ASSERT_NULL(stmt->selectList->at(0)->schema);
  ASSERT_STREQ(stmt->selectList->at(1)->table, "a");
  ASSERT_NULL(stmt->selectList->at(1)->schema);
  ASSERT_EQ(stmt->selectList->at(2)->type, kExprStar);
  ASSERT_STREQ(stmt->selectList->at(2)->table, "a");
  ASSERT_NULL(stmt->selectList->at(2)->schema);
  ASSERT_EQ(stmt->selectList->at(3)->type, kExprFunctionRef);
  ASSERT_STREQ(stmt->selectList->at(3)->schema, "sys");
}

TEST(SelectStringAliasTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY("SELECT a AS 'Coil Id', b AS 'X' FROM t;", result, 1);
  stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_STREQ(stmt->selectList->at(0)->alias, "Coil Id");
  ASSERT_STREQ(stmt->selectList->at(1)->alias, "X");

  // Only the AS form is accepted, so a bare string in the select list is still
  // a string literal and not an alias for the expression before it.
  TEST_PARSE_SQL_QUERY("SELECT 'literal', a AS b FROM t;", literalResult, 1);
  stmt = (SelectStatement*)literalResult.getStatement(0);
  ASSERT_EQ(stmt->selectList->size(), 2);
  ASSERT_EQ(stmt->selectList->at(0)->type, kExprLiteralString);
  ASSERT_NULL(stmt->selectList->at(0)->alias);
  ASSERT_STREQ(stmt->selectList->at(1)->alias, "b");
}

TEST(SelectScientificNotationTest) {
  SelectStatement* stmt;

  TEST_PARSE_SQL_QUERY(
      "SELECT 1.5e3 FROM t;"
      "SELECT 1.5E+3 FROM t;"
      "SELECT 5e-1 FROM t;"
      "SELECT .5e1 FROM t;"
      "SELECT 2e10 FROM t;",
      result, 5);

  // One float literal per statement, no alias. Without an exponent rule in the
  // lexer the mantissa is scanned as a number and the exponent as an
  // identifier, so "SELECT 1.5e3" parses as "SELECT 1.5 AS e3" - a valid parse
  // of a different statement rather than an error.
  const double expected[] = {1500.0, 1500.0, 0.5, 5.0, 2e10};
  for (size_t i = 0; i < 5; ++i) {
    stmt = (SelectStatement*)result.getStatement(i);
    ASSERT_NOTNULL(stmt->selectList);
    ASSERT_EQ(stmt->selectList->size(), 1);
    ASSERT_EQ(stmt->selectList->at(0)->type, kExprLiteralFloat);
    ASSERT_EQ(stmt->selectList->at(0)->fval, expected[i]);
    ASSERT_NULL(stmt->selectList->at(0)->alias);
  }

  // Outside a select list there is no alias to absorb the exponent.
  TEST_PARSE_SQL_QUERY("SELECT a FROM t WHERE x = 0.5e-2;", whereResult, 1);
  stmt = (SelectStatement*)whereResult.getStatement(0);
  ASSERT_NOTNULL(stmt->whereClause);
  ASSERT_EQ(stmt->whereClause->expr2->type, kExprLiteralFloat);
  ASSERT_EQ(stmt->whereClause->expr2->fval, 0.005);
}

TEST(SelectParenthesizedSetOperationMemberTest) {
  // A parenthesized member at any nesting depth is the member itself; the
  // parentheses leave no trace in the tree.
  TEST_PARSE_SQL_QUERY(
      "((SELECT a FROM t)) UNION (((SELECT b FROM u)));"
      "(((SELECT a FROM t) UNION (SELECT b FROM u)));"
      "SELECT a FROM t UNION ((SELECT b FROM u));",
      result, 3);
  for (size_t i = 0; i < 3; ++i) {
    const SelectStatement* stmt = (const SelectStatement*)result.getStatement(i);
    ASSERT_EQ(stmt->type(), kStmtSelect);
    ASSERT_STREQ(stmt->fromTable->name, "t");
    ASSERT_NOTNULL(stmt->setOperations);
    ASSERT_EQ(stmt->setOperations->size(), 1);
    ASSERT_EQ(stmt->setOperations->at(0)->setType, kSetUnion);
    ASSERT_STREQ(stmt->setOperations->at(0)->nestedSelectStatement->fromTable->name, "u");
    ASSERT_NULL(stmt->setOperations->at(0)->nestedSelectStatement->setOperations);
    ASSERT_NULL(stmt->setOperations->at(0)->resultOrder);
    ASSERT_NULL(stmt->setOperations->at(0)->resultLimit);
  }
}

TEST(SelectSetOperationChainWithParenthesizedMembersTest) {
  // INTERSECT binds tighter than UNION and EXCEPT, a parenthesized member is
  // one unit, and the set operations apply from left to right:
  // (t UNION ((u EXCEPT v) INTERSECT w)) UNION x.
  TEST_PARSE_SINGLE_SQL(
      "SELECT a FROM t UNION (SELECT b FROM u EXCEPT SELECT c FROM v) INTERSECT SELECT d FROM w UNION SELECT e FROM x;",
      kStmtSelect, SelectStatement, result, stmt);
  ASSERT_STREQ(stmt->fromTable->name, "t");
  ASSERT_EQ(stmt->setOperations->size(), 2);
  ASSERT_EQ(stmt->setOperations->at(0)->setType, kSetUnion);
  const SelectStatement* term = stmt->setOperations->at(0)->nestedSelectStatement;
  ASSERT_STREQ(term->fromTable->name, "u");
  ASSERT_EQ(term->setOperations->size(), 2);
  ASSERT_EQ(term->setOperations->at(0)->setType, kSetExcept);
  ASSERT_STREQ(term->setOperations->at(0)->nestedSelectStatement->fromTable->name, "v");
  ASSERT_NULL(term->setOperations->at(0)->nestedSelectStatement->setOperations);
  ASSERT_EQ(term->setOperations->at(1)->setType, kSetIntersect);
  ASSERT_STREQ(term->setOperations->at(1)->nestedSelectStatement->fromTable->name, "w");
  ASSERT_EQ(stmt->setOperations->at(1)->setType, kSetUnion);
  ASSERT_STREQ(stmt->setOperations->at(1)->nestedSelectStatement->fromTable->name, "x");
  ASSERT_NULL(stmt->setOperations->at(1)->nestedSelectStatement->setOperations);

  // A parenthesized group on the left keeps its set operations, and the ones
  // after it follow them: (t UNION u) EXCEPT (v INTERSECT w).
  TEST_PARSE_SINGLE_SQL("(SELECT a FROM t UNION SELECT b FROM u) EXCEPT (SELECT c FROM v) INTERSECT SELECT d FROM w;",
                        kStmtSelect, SelectStatement, leftResult, left);
  ASSERT_EQ(left->setOperations->size(), 2);
  ASSERT_EQ(left->setOperations->at(0)->setType, kSetUnion);
  ASSERT_STREQ(left->setOperations->at(0)->nestedSelectStatement->fromTable->name, "u");
  ASSERT_NULL(left->setOperations->at(0)->nestedSelectStatement->setOperations);
  ASSERT_EQ(left->setOperations->at(1)->setType, kSetExcept);
  const SelectStatement* intersected = left->setOperations->at(1)->nestedSelectStatement;
  ASSERT_STREQ(intersected->fromTable->name, "v");
  ASSERT_EQ(intersected->setOperations->size(), 1);
  ASSERT_EQ(intersected->setOperations->at(0)->setType, kSetIntersect);
  ASSERT_STREQ(intersected->setOperations->at(0)->nestedSelectStatement->fromTable->name, "w");
}

// Renders a set operation tree the way it evaluates: the set operations of a
// select apply from left to right to the result so far, a nested select first.
// A member shows the integer its select list starts with.
static std::string setOperationTree(const SelectStatement* stmt) {
  std::string tree = std::to_string(stmt->selectList->at(0)->ival);
  if (stmt->setOperations) {
    for (const SetOperation* op : *stmt->setOperations) {
      const char* name = op->setType == kSetUnion ? "UNION" : op->setType == kSetIntersect ? "INTERSECT" : "EXCEPT";
      tree = "(" + tree + " " + name + " " + setOperationTree(op->nestedSelectStatement) + ")";
    }
  }
  return tree;
}

TEST(SetOperationPrecedenceTest) {
  // INTERSECT binds tighter than UNION and EXCEPT, set operations of the same
  // level apply from left to right, and parentheses around a single SELECT
  // change nothing.
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"SELECT 1 UNION SELECT 2 INTERSECT SELECT 3", "(1 UNION (2 INTERSECT 3))"},
      {"SELECT 1 UNION (SELECT 2) INTERSECT SELECT 3", "(1 UNION (2 INTERSECT 3))"},
      {"SELECT 1 INTERSECT SELECT 2 UNION SELECT 3", "((1 INTERSECT 2) UNION 3)"},
      {"SELECT 1 INTERSECT (SELECT 2) UNION SELECT 3", "((1 INTERSECT 2) UNION 3)"},
      {"SELECT 1 EXCEPT SELECT 2 EXCEPT SELECT 3", "((1 EXCEPT 2) EXCEPT 3)"},
      {"SELECT 1 EXCEPT (SELECT 2) EXCEPT SELECT 3", "((1 EXCEPT 2) EXCEPT 3)"},
      {"SELECT 1 UNION SELECT 2 EXCEPT SELECT 3", "((1 UNION 2) EXCEPT 3)"},
      {"(SELECT 1 UNION SELECT 2) INTERSECT SELECT 3", "((1 UNION 2) INTERSECT 3)"},
      {"SELECT 1 UNION (SELECT 2 EXCEPT SELECT 3) INTERSECT SELECT 4", "(1 UNION ((2 EXCEPT 3) INTERSECT 4))"},
      {"SELECT 1 INTERSECT SELECT 2 INTERSECT SELECT 3 UNION SELECT 4 INTERSECT SELECT 5",
       "(((1 INTERSECT 2) INTERSECT 3) UNION (4 INTERSECT 5))"}};
  for (const auto& c : cases) {
    TEST_PARSE_SINGLE_SQL(c.first, kStmtSelect, SelectStatement, result, stmt);
    ASSERT_EQ(setOperationTree(stmt), c.second);
  }
}

TEST(SelectClausesAfterParenthesizedSetOperationTest) {
  // ORDER BY and LIMIT after a parenthesized set operation describe the
  // combined result and go to the last set operation; the locking clause goes
  // to the leading select. The members keep their own ORDER BY and LIMIT.
  TEST_PARSE_SINGLE_SQL(
      "((SELECT a FROM t ORDER BY a LIMIT 1) UNION (SELECT b FROM u ORDER BY b LIMIT 2)) ORDER BY 1 DESC LIMIT 3 "
      "OFFSET 4 FOR UPDATE;",
      kStmtSelect, SelectStatement, result, stmt);
  ASSERT_STREQ(stmt->order->at(0)->expr->name, "a");
  ASSERT_EQ(stmt->limit->limit->ival, 1);
  ASSERT_EQ(stmt->setOperations->size(), 1);
  const SelectStatement* member = stmt->setOperations->at(0)->nestedSelectStatement;
  ASSERT_STREQ(member->order->at(0)->expr->name, "b");
  ASSERT_EQ(member->limit->limit->ival, 2);
  ASSERT_NULL(member->lockings);
  ASSERT_EQ(stmt->setOperations->at(0)->resultOrder->at(0)->type, kOrderDesc);
  ASSERT_EQ(stmt->setOperations->at(0)->resultOrder->at(0)->expr->ival, 1);
  ASSERT_EQ(stmt->setOperations->at(0)->resultLimit->limit->ival, 3);
  ASSERT_EQ(stmt->setOperations->at(0)->resultLimit->offset->ival, 4);
  ASSERT_EQ(stmt->lockings->size(), 1);
  ASSERT_EQ(stmt->lockings->at(0)->rowLockMode, RowLockMode::ForUpdate);

  // ORDER BY and LIMIT inside the parentheses stay with the set operation they
  // close, before the member that follows; the LIMIT of the whole statement
  // goes to the last set operation.
  TEST_PARSE_SINGLE_SQL("(SELECT a FROM t UNION SELECT b FROM u ORDER BY a LIMIT 1) UNION SELECT c FROM v LIMIT 5;",
                        kStmtSelect, SelectStatement, groupResult, group);
  ASSERT_EQ(group->setOperations->size(), 2);
  ASSERT_STREQ(group->setOperations->at(0)->resultOrder->at(0)->expr->name, "a");
  ASSERT_EQ(group->setOperations->at(0)->resultLimit->limit->ival, 1);
  ASSERT_NULL(group->setOperations->at(1)->resultOrder);
  ASSERT_EQ(group->setOperations->at(1)->resultLimit->limit->ival, 5);
  ASSERT_NULL(group->order);
  ASSERT_NULL(group->limit);

  // A plain parenthesized query takes the clauses after it as its own, but not
  // a clause it already has.
  TEST_PARSE_SINGLE_SQL("((SELECT a FROM t)) ORDER BY a LIMIT 2 FOR SHARE;", kStmtSelect, SelectStatement, plainResult,
                        plain);
  ASSERT_NULL(plain->setOperations);
  ASSERT_STREQ(plain->order->at(0)->expr->name, "a");
  ASSERT_EQ(plain->limit->limit->ival, 2);
  ASSERT_EQ(plain->lockings->at(0)->rowLockMode, RowLockMode::ForShare);
  const char* rejected[] = {"(SELECT a FROM t ORDER BY a) ORDER BY a;", "(SELECT a FROM t LIMIT 1) LIMIT 2;",
                            "(SELECT a FROM t FOR UPDATE) FOR UPDATE;",
                            "(SELECT a FROM t UNION SELECT b FROM u ORDER BY 1) ORDER BY 2;"};
  for (const char* query : rejected) {
    SQLParserResult rejectedResult;
    SQLParser::parse(query, &rejectedResult);
    ASSERT_FALSE(rejectedResult.isValid());
  }
}

TEST(SelectScalarSubqueryWithSetOperationTest) {
  // A scalar subquery is a full query expression: set operations with
  // parenthesized members, ORDER BY and LIMIT.
  TEST_PARSE_SINGLE_SQL("SELECT ((SELECT a FROM t) UNION (SELECT b FROM u) ORDER BY 1 LIMIT 1) AS v, (((SELECT 2)));",
                        kStmtSelect, SelectStatement, result, stmt);
  ASSERT_EQ(stmt->selectList->size(), 2);
  const Expr* scalar = stmt->selectList->at(0);
  ASSERT_EQ(scalar->type, kExprSelect);
  ASSERT_STREQ(scalar->alias, "v");
  ASSERT_STREQ(scalar->select->fromTable->name, "t");
  ASSERT_EQ(scalar->select->setOperations->size(), 1);
  ASSERT_STREQ(scalar->select->setOperations->at(0)->nestedSelectStatement->fromTable->name, "u");
  ASSERT_EQ(scalar->select->setOperations->at(0)->resultOrder->at(0)->expr->ival, 1);
  ASSERT_EQ(scalar->select->setOperations->at(0)->resultLimit->limit->ival, 1);
  const Expr* nested = stmt->selectList->at(1);
  ASSERT_EQ(nested->type, kExprSelect);
  ASSERT_EQ(nested->select->selectList->at(0)->ival, 2);
  ASSERT_NULL(nested->select->setOperations);
}

TEST(SelectInParenthesizedSetOperationTest) {
  // IN and EXISTS take a full query expression, also a parenthesized one.
  TEST_PARSE_SINGLE_SQL(
      "SELECT * FROM t WHERE a IN ((SELECT x FROM u) UNION (SELECT y FROM v)) AND EXISTS ((SELECT 1 FROM w) EXCEPT "
      "(SELECT 1 FROM z));",
      kStmtSelect, SelectStatement, result, stmt);
  ASSERT_EQ(stmt->whereClause->opType, kOpAnd);
  const Expr* in = stmt->whereClause->expr;
  ASSERT_EQ(in->opType, kOpIn);
  ASSERT_STREQ(in->expr->name, "a");
  ASSERT_NULL(in->exprList);
  ASSERT_STREQ(in->select->fromTable->name, "u");
  ASSERT_EQ(in->select->setOperations->at(0)->setType, kSetUnion);
  ASSERT_STREQ(in->select->setOperations->at(0)->nestedSelectStatement->fromTable->name, "v");
  const Expr* exists = stmt->whereClause->expr2;
  ASSERT_EQ(exists->opType, kOpExists);
  ASSERT_STREQ(exists->select->fromTable->name, "w");
  ASSERT_EQ(exists->select->setOperations->at(0)->setType, kSetExcept);
  ASSERT_STREQ(exists->select->setOperations->at(0)->nestedSelectStatement->fromTable->name, "z");

  // A doubly parenthesized query on the right of IN is the subquery itself, as
  // PostgreSQL reads it, not an IN list holding one scalar subquery.
  TEST_PARSE_SINGLE_SQL("SELECT * FROM t WHERE a IN ((SELECT x FROM u));", kStmtSelect, SelectStatement, doubledResult,
                        doubled);
  ASSERT_EQ(doubled->whereClause->opType, kOpIn);
  ASSERT_NULL(doubled->whereClause->exprList);
  ASSERT_STREQ(doubled->whereClause->select->fromTable->name, "u");
}

TEST(InsertParenthesizedSetOperationTest) {
  // INSERT takes a query expression, with or without a column list.
  TEST_PARSE_SQL_QUERY(
      "INSERT INTO t (SELECT a FROM u) UNION (SELECT b FROM v);"
      "INSERT INTO t (a, b) (SELECT a, b FROM u) UNION ALL (SELECT a, b FROM v) ORDER BY 1;",
      result, 2);
  const InsertStatement* plain = (const InsertStatement*)result.getStatement(0);
  ASSERT_EQ(plain->type, kInsertSelect);
  ASSERT_STREQ(plain->tableName, "t");
  ASSERT_NULL(plain->columns);
  ASSERT_STREQ(plain->select->fromTable->name, "u");
  ASSERT_EQ(plain->select->setOperations->at(0)->setType, kSetUnion);
  ASSERT_STREQ(plain->select->setOperations->at(0)->nestedSelectStatement->fromTable->name, "v");
  const InsertStatement* listed = (const InsertStatement*)result.getStatement(1);
  ASSERT_EQ(listed->type, kInsertSelect);
  ASSERT_EQ(listed->columns->size(), 2);
  ASSERT_STREQ(listed->columns->at(0), "a");
  ASSERT_STREQ(listed->columns->at(1), "b");
  ASSERT_TRUE(listed->select->setOperations->at(0)->isAll);
  ASSERT_EQ(listed->select->setOperations->at(0)->resultOrder->at(0)->expr->ival, 1);
}

TEST(NestedWithClauseScopeTest) {
  // A WITH clause inside a nested query expression stays with it: on a later
  // set operation member and on the right of IN.
  TEST_PARSE_SQL_QUERY(
      "SELECT 1 UNION (WITH c AS (SELECT 2) SELECT * FROM c);"
      "SELECT * FROM t WHERE a IN (WITH c AS (SELECT 1) SELECT * FROM c);",
      result, 2);

  auto stmt = (SelectStatement*)result.getStatement(0);
  ASSERT_NULL(stmt->withDescriptions);
  ASSERT_EQ(stmt->setOperations->size(), 1);
  const SelectStatement* member = stmt->setOperations->at(0)->nestedSelectStatement;
  ASSERT_NOTNULL(member->withDescriptions);
  ASSERT_EQ(member->withDescriptions->size(), 1);
  ASSERT_STREQ(member->withDescriptions->at(0)->alias, "c");

  stmt = (SelectStatement*)result.getStatement(1);
  ASSERT_NULL(stmt->withDescriptions);
  ASSERT_EQ(stmt->whereClause->opType, kOpIn);
  ASSERT_NOTNULL(stmt->whereClause->select->withDescriptions);
  ASSERT_STREQ(stmt->whereClause->select->withDescriptions->at(0)->alias, "c");
}

}  // namespace hsql
