#
# Makefile
#
# Makefile for Poco RemotingNG TCP Transport testsuite
#

include $(POCO_BASE)/build/rules/global

objects = \
	Driver \
	RemotingTest \
	ConnectionTest \
	TCPTestSuite \
	Tester \
	ITester \
	TesterClientHelper \
	TesterEventDispatcher \
	TesterEventSubscriber \
	TesterProxy \
	TesterProxyFactory \
	TesterRemoteObject \
	TesterServerHelper \
	TesterSkeleton \
	LocalEventTester \
	ILocalEventTester \
	LocalEventTesterClientHelper \
	LocalEventTesterProxy \
	LocalEventTesterProxyFactory \
	LocalEventTesterRemoteObject \
	LocalEventTesterServerHelper \
	LocalEventTesterSkeleton \
	IDerivedLocalEventTester \
	DerivedLocalEventTesterClientHelper \
	DerivedLocalEventTesterEventDispatcher \
	DerivedLocalEventTesterEventSubscriber \
	DerivedLocalEventTesterProxy \
	DerivedLocalEventTesterProxyFactory \
	DerivedLocalEventTesterRemoteObject \
	DerivedLocalEventTesterServerHelper \
	DerivedLocalEventTesterSkeleton

target         = testrunner
target_version = 1
target_libs    = PocoRemotingNGTCP PocoRemotingNG PocoNet PocoFoundation CppUnit

include $(POCO_BASE)/build/rules/exec
