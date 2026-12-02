#
# Makefile
#
# Makefile for Poco MongoDB testsuite
#

include $(POCO_BASE)/build/rules/global

objects = Driver BSONTest MongoDBTest MongoDBTestOpMsg MongoDBTestServer MongoDBTestSuite ReplicaSetConnectionTest ReplicaSetTest

target         = testrunner
target_version = 1
target_libs    = PocoMongoDB PocoBSON PocoFoundation PocoNet CppUnit

include $(POCO_BASE)/build/rules/exec
