#
# Makefile
#
# Makefile for Poco MongoDB
#

include $(POCO_BASE)/build/rules/global

INCLUDE += -I $(POCO_BASE)/MongoDB/include/Poco/MongoDB

objects = Array Connection Database \
	Document Element \
	Message MessageHeader \
	OpMsgCursor OpMsgMessage \
	PooledConnection PooledReplicaSetConnection \
	ReadPreference \
	ReplicaSet ReplicaSetConnection ReplicaSetURI \
	ServerDescription TopologyDescription

target         = PocoMongoDB
target_version = $(LIBVERSION)
target_libs    = PocoFoundation PocoBSON PocoNet

include $(POCO_BASE)/build/rules/lib
