//
// BSONTest.h
//
// Definition of the BSONTest class.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSONTest_INCLUDED
#define BSONTest_INCLUDED


#include "CppUnit/TestCase.h"


class BSONTest: public CppUnit::TestCase
{
public:
	explicit BSONTest(const std::string& name);
	~BSONTest() override;

	void setUp() override;
	void tearDown() override;

	// Document tests
	void testDocumentAddGet();
	void testDocumentExists();
	void testDocumentRemove();
	void testDocumentClear();
	void testDocumentSize();
	void testDocumentElementNames();
	void testNestedDocuments();
	void testDuplicateDocumentMembers();
	void testDocumentAddElementMerge();
	void testLargeDocumentAddElement();

	// Array tests
	void testArray();
	void testArrayIndexAccess();
	void testArrayGetInteger();
	void testArrayNested();

	// Type tests
	void testDouble();
	void testString();
	void testBool();
	void testInt32();
	void testInt64();
	void testGetIntegerDoubleRange();
	void testTimestamp();
	void testNull();
	void testBSONTimestamp();
	void testBSONTimestampSerializeDocument();

	// Binary tests
	void testBinaryGeneric();
	void testBinaryUUID();
	void testBinarySubtypes();
	void testBinaryUUIDRepresentations();
	void testBinaryUUIDRepresentationMismatch();
	void testBinaryUUIDLegacySerializeDocument();

	// ObjectId tests
	void testObjectID();
	void testObjectIDTimestamp();

	// RegularExpression tests
	void testRegularExpression();

	// JavaScriptCode tests
	void testJavaScriptCode();

	// Decimal128 / MinKey / MaxKey tests
	void testDecimal128Specials();
	void testDecimal128FromString();
	void testDecimal128RoundTrip();
	void testDecimal128SerializeDocument();
	void testMinKeyMaxKeySerializeDocument();

	// Authentication constants and SASLprep guard
	void testAuthMechanismConstants();
	void testAuthSCRAM256RejectsNonAscii();

	// Connection URI parsing: tls alias
	void testConnectionURITlsAlias();

	// Serialization/Deserialization tests
	void testDocumentSerialization();
	void testDocumentDeserialization();
	void testArraySerialization();
	void testComplexDocumentSerialization();
	void testDocumentSameBytesAsWriter();

	// toString tests
	void testSimpleDocumentToString();
	void testNestedDocumentToString();
	void testDocumentWithArrayToString();
	void testComplexDocumentToString();
	void testToStringIndentation();
	void testArrayToString();
	void testToStringEscapesNames();
	void testToStringNonFiniteDouble();
	void testToStringEscapesNullCharacter();

	// Failure/Error tests
	void testGetNonExistent();
	void testBadCast();
	void testInvalidObjectID();
	void testEmptyDocument();

	// Large and malformed server replies
	void testOpMsgReadBodyAbove16MB();
	void testOpMsgReadDocumentAbove16MB();
	void testOpMsgReadSectionOrderAndChecksum();
	void testDocumentReadLargeStandalone();
	void testOpMsgReadRejectsMalformedLengths();
	void testOpMsgReadRejectsBadFraming();
	void testOpMsgReadClearsMessage();
	void testDocumentReadStandaloneBounds();
	void testDocumentReadFailureKeepsIndexConsistent();
	void testDocumentRemoveDuplicateName();
	void testDocumentReadDepth();
	void testDocumentReadWithTextEncoding();
	void testDateTimeOutsideTimestampRange();
	void testRegularExpressionAndJavaScriptRoundTrip();

	// Requests
	void testDocumentWriteRejectsInvalidStructure();
	void testDocumentWriteFailureKeepsWriter();
	void testBinaryOldSubtypeWrite();
	void testRegularExpressionOptionsWrittenSorted();
	void testConnectionClosedAfterUnreadableReply();
	void testConnectionKeptAfterUnsupportedType();
	void testSendAfterDisconnectThrows();
	void testResponseClearedBeforeSend();
	void testOpMsgSendReadRoundTrip();
	void testOpMsgSendRejectsChecksumFlag();
	void testLargeDocumentRemoveAndAdd();

	// Raw requests and reply views
	void testOpMsgRawRequestSameBytes();
	void testOpMsgSetCommandNameClearsRawBody();
	void testOpMsgSetCommandNameClearsSequenceOfOtherCommand();
	void testOpMsgCursorGetMoreWithoutRawBody();
	void testOpMsgClearResetsEverything();
	void testOpMsgAddDocumentRejectsOversized();
	void testOpMsgSendRejectsOversizedRawMessage();
	void testOpMsgSendRejectsSequenceWithoutIdentifier();
	void testOpMsgSendChecksUnacknowledgedWriteConcern();
	void testOpMsgSetCommandNameResetsAcknowledgement();
	void testOpMsgReplyViews();
	void testOpMsgReplyViewsIgnoreOtherCursorTypes();
	void testOpMsgBodyViewOfSentRequest();
	void testOpMsgReadTruncatedReply();
	void testOpMsgReadDefersNestedElementChecks();
	void testOpMsgMutateReceivedMessage();
	void testOpMsgCopySharesReceivedBytes();
	void testOpMsgCopySendsSameBytes();
	void testOpMsgMoveRequest();
	void testOpMsgMoveReceived();
	void testOpMsgMoveKeepsDocuments();
	void testOpMsgSelfAssignment();
	void testOpMsgReceivedBytesOutliveMessage();
	void testOpMsgReadReusesUnsharedBuffer();
	void testOpMsgReceivedBytesNullWithoutMessage();
	void testOpMsgSocketReadStopsAtMessageEnd();
	void testConnectionRejectsOneWayCommand();
	void testConnectionSendsOneWayRequestWithMoreToCome();
	void testConnectionRejectsOneWayRequestWithResponse();
	void testCursorRepeatsElementsBeforeUnreadableElement();

	// Documents read from BSON
	void testDocumentReadWriteSameBytes();
	void testDocumentReadAccessorsMatchBuilt();
	void testDocumentReadChangeThroughPointer();
	void testArrayReadPositions();
	void testDocumentReadWriteDepth();
	void testDocumentOwnBytes();
	void testOpMsgKeptDocumentsSurviveNextRead();
	void testDocumentReadCorruptNestedDocument();
	void testDocumentReadCopiesIndependent();
	void testDocumentCopyAfterChange();
	void testDocumentReadAppends();
	void testOpMsgDocumentsHoldReceivedBytes();
	void testDocumentMoveLeavesEmpty();
	void testArrayMoveLeavesEmpty();
	void testTagsDoNotHoldReply();
	void testDocumentGetStringView();
	void testDocumentReadHandedOutChangeKept();
	void testDocumentReadHandOutBesideMalformedSibling();
	void testDocumentReadHandsOutSameObject();
	void testDocumentReadHandOutReverseOrder();
	void testDocumentGetDuplicateNameFirst();
	void testDocumentStringViewKeptAfterHandOut();
	void testDocumentOwnBytesHandedOut();
	void testDocumentOwnBytesSharedWithHandedOut();
	void testDocumentOwnBytesOfReplacedDocument();
	void testDynamicDocuments();
	void testOpMsgAddDocumentSources();
	void testOpMsgAddDocumentRejectsInvalidView();
	void testOpMsgAddDocuments();
	void testOpMsgAddDocumentsRejectsInvalidBytes();
	void testOpMsgAppendBodySources();

	static CppUnit::Test* suite();
};


#endif // BSONTest_INCLUDED
