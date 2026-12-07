#
# Makefile
#
# Makefile for Poco Net testsuite
#

include $(POCO_BASE)/build/rules/global

objects = \
	DNSTest HTTPServerTestSuite MulticastSocketTest SocketStreamTest \
	DatagramSocketTest HTTPStreamFactoryTest MultipartReaderTest SocketTest \
	Driver HTTPTestServer MultipartWriterTest SocketsTestSuite \
	EchoServer HTTPTestSuite NameValueCollectionTest TCPServerTest \
	HTTPClientSessionTest HTTPClientSessionPoolTest IPAddressTest NetCoreTestSuite TCPServerTestSuite \
	HTTPRequestTest MessageHeaderTest NetTestSuite UDPEchoServer \
	HTTPResponseTest MessagesTestSuite NetworkInterfaceTest \
	HTTPServerTest MulticastEchoServer SocketAddressTest \
	HTTPReactorServerSessionTest HTTPReactorServerTest HTTPReactorServerTestSuite \
	TCPReactorServerTest \
	HTTPCookieTest HTTPCredentialsTest HTTPChunkedStreamTest HTMLFormTest HTMLTestSuite EscapeHTMLStreamTest \
	MediaTypeTest QuotedPrintableTest DialogSocketTest \
	HTTPClientTestSuite FTPClientTestSuite FTPClientSessionTest \
	FTPStreamFactoryTest DialogServer \
	SocketReactorTest SocketConnectorTest ReactorTestSuite \
	SocketProactorTest \
	MailTestSuite MailMessageTest MailRecipientTest MailStreamTest RandomStreamReader \
	SMTPClientSessionTest POP3ClientSessionTest \
	RawSocketTest ICMPClientTest ICMPSocketTest ICMPClientTestSuite \
	NTPClientTest NTPClientTestSuite \
	WebSocketTest WebSocketTestSuite \
	SyslogTest \
	OAuth10CredentialsTest OAuth20CredentialsTest OAuthTestSuite \
	PollSetTest UDPServerTest UDPServerTestSuite \
	NTLMCredentialsTest

target         = testrunner
target_version = 1
target_libs    = PocoNet PocoFoundation CppUnit

include $(POCO_BASE)/build/rules/exec

ifdef POCO_UNBUNDLED
        SYSLIBS += -lz
endif
