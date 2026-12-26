//
// MailMessage.h
//
// Library: Net
// Package: Mail
// Module:  MailMessage
//
// Definition of the MailMessage class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_MailMessage_INCLUDED
#define Net_MailMessage_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/MailRecipient.h"
#include "Poco/Net/PartStore.h"
#include "Poco/SharedPtr.h"
#include "Poco/Timestamp.h"
#include <sstream>
#include <vector>


namespace Poco::Net {


class MediaType;
class PartSource;
class PartHandler;
class MultipartWriter;
class MultipartSource;


class Net_API MailMessage: public MessageHeader
	/// This class represents an e-mail message for
	/// use with the SMTPClientSession and POPClientSession
	/// classes.
	///
	/// MailMessage supports both old-style plain text messages,
	/// as well as MIME multipart mail messages with attachments.
	///
	/// For multi-part messages, the following content transfer
	/// encodings are supported: 7bit, 8bit, quoted-printable
	/// and base64.
{
public:
	using Recipients = std::vector<MailRecipient>;

	enum class ContentDisposition
	{
		CONTENT_INLINE,
		CONTENT_ATTACHMENT
	};

	using enum ContentDisposition;

	enum class ContentTransferEncoding
	{
		ENCODING_7BIT,
		ENCODING_8BIT,
		ENCODING_QUOTED_PRINTABLE,
		ENCODING_BASE64
	};

	using enum ContentTransferEncoding;

	enum class WordEncoding
		/// The encoding of RFC 2047 encoded words.
	{
		Q,   /// "Q" encoding, similar to quoted-printable
		B,   /// "B" encoding, base64
		AUTO /// the encoding that gives the shorter result, "Q" if both are equal
	};

	struct Part
	{
		std::string             name;
		PartSource*             pSource;
		ContentDisposition      disposition;
		ContentTransferEncoding encoding;
	};

	using PartVec = std::vector<Part>;

	explicit MailMessage(PartStoreFactory* pStoreFactory = nullptr);
		/// Creates an empty MailMessage.
		///
		/// If pStoreFactory is not null, message attachments will be
		/// handled by the object created by the factory. Most
		/// common reason is to temporarily save attachments to
		/// the file system in order to avoid potential memory
		/// exhaustion when attachment files are very large.

	MailMessage(MailMessage&& message) noexcept;
		/// Creates a MailMessage by moving the header fields, recipients,
		/// content, parts and part store factory of another one, which
		/// is left without them.

	MailMessage(const MailMessage&) = delete;
	MailMessage& operator = (const MailMessage&) = delete;

	MailMessage& operator = (MailMessage&& message) noexcept;
		/// Deletes the parts of this message and moves the header fields,
		/// recipients, content, parts and part store factory of another
		/// one, which is left without them.

	~MailMessage() override;
		/// Destroys the MailMessage.

	void addRecipient(const MailRecipient& recipient);
		/// Adds a recipient for the message.

	void setRecipients(const Recipients& recipient);
		/// Clears existing and sets new recipient list for the message.

	[[nodiscard]] const Recipients& recipients() const;
		/// Returns the recipients of the message.
		///
		/// read() takes the recipients from the mailboxes in the To, CC and
		/// BCC header fields; a mailbox that cannot be parsed is skipped.
		/// RFC 2047 encoded words are decoded in the real names only.
		///
		/// write() keeps the To and CC header fields as read. After the
		/// recipients are changed, it writes a To or CC header field from
		/// the recipients if there is at least one recipient of that type;
		/// otherwise the field as read is kept.

	void setSubject(const std::string& subject);
		/// Sets the subject of the message.
		///
		/// Non-ASCII characters in the subject must be UTF-8;
		/// write() encodes them (see encodeWord()).

	[[nodiscard]] const std::string& getSubject() const;
		/// Returns the subject of the message.

	void setSender(const std::string& sender);
		/// Sets the sender of the message (which
		/// ends up in the From header field).
		///
		/// The sender must either be a valid email
		/// address, or a real name followed by
		/// an email address enclosed in < and >.
		///
		/// Non-ASCII characters in the real name must be
		/// UTF-8; write() encodes them (see encodeWord()).

	[[nodiscard]] const std::string& getSender() const;
		/// Returns the sender of the message (taken
		/// from the From header field).

	void setContent(const std::string& content, ContentTransferEncoding encoding = ENCODING_QUOTED_PRINTABLE);
		/// Sets the content of the mail message.
		///
		/// If the content transfer encoding is ENCODING_7BIT or
		/// ENCODING_8BIT, the content string must be formatted
		/// according to the rules of an internet email message.
		///
		/// The message will be sent as a single-part
		/// message.
		///
		/// Note that single CR or LF characters as line delimiters must
		/// not be used. Content lines always should be terminated with a
		/// proper CRLF sequence.

	[[nodiscard]] const std::string& getContent() const;
		/// Returns the content of the mail message.
		///
		/// A content will only be returned for single-part
		/// messages. The content of multi-part mail messages
		/// will be reported through the registered PartHandler.

	void setContentType(const std::string& mediaType);
		/// Sets the content type for the message.

	void setContentType(const MediaType& mediaType);
		/// Sets the content type for the message.

	[[nodiscard]] const std::string& getContentType() const;
		/// Returns the content type for the message.

	void setDate(const Poco::Timestamp& dateTime);
		/// Sets the Date header to the given date/time value.

	[[nodiscard]] Poco::Timestamp getDate() const;
		/// Returns the value of the Date header.

	[[nodiscard]] bool isMultipart() const;
		/// Returns true iff the message is a multipart message.

	void addPart(const std::string& name,
		PartSource* pSource,
		ContentDisposition disposition,
		ContentTransferEncoding encoding);
		/// Adds a part/attachment to the mail message.
		///
		/// The MailMessage takes ownership of the PartSource and deletes it
		/// when it is no longer needed.
		///
		/// The MailMessage will be converted to a multipart message
		/// if it is not already one.
		///
		/// The part name, and the filename specified in the part source
		/// must not contain any non-ASCII characters.
		/// To include non-ASCII characters in the part name or filename,
		/// use RFC 2047 word encoding (see encodeWord()).

	void addContent(PartSource* pSource,
		ContentTransferEncoding encoding = ENCODING_QUOTED_PRINTABLE);
		/// Adds a part to the mail message by calling
		/// addPart("", pSource, CONTENT_INLINE, encoding);
		///
		/// The part name, and the filename specified in the part source
		/// must not contain any non-ASCII characters.
		/// To include non-ASCII characters in the part name or filename,
		/// use RFC 2047 word encoding (see encodeWord()).

	void addAttachment(const std::string& name,
		PartSource* pSource,
		ContentTransferEncoding encoding = ENCODING_BASE64);
		/// Adds an attachment to the mail message by calling
		/// addPart(name, pSource, CONTENT_ATTACHMENT, encoding);
		///
		/// The part name, and the filename specified in the part source
		/// must not contain any non-ASCII characters.
		/// To include non-ASCII characters in the part name or filename,
		/// use RFC 2047 word encoding (see encodeWord()).

	[[nodiscard]] PartSource* createPartStore(const std::string& content,
		const std::string& mediaType,
		const std::string& filename = "");
		/// Returns either default StringPartSource part store or,
		/// if the part store factory was provided during construction,
		/// the one created by PartStoreFactory.
		/// Returned part store is allocated on the heap; it is caller's
		/// responsibility to delete it after use. Typical use is handler
		/// passing it back to MailMessage, which takes care of the cleanup.

	[[nodiscard]] const PartVec& parts() const;
		/// Returns const reference to the vector containing part stores.

	void read(std::istream& istr, PartHandler& handler);
		/// Reads the MailMessage from the given input stream.
		///
		/// If the message has multiple parts, the parts
		/// are reported to the PartHandler. If the message
		/// is not a multi-part message, the content is stored
		/// in a string available by calling getContent().

	void read(std::istream& istr) override;
		/// Reads the MailMessage from the given input stream.
		///
		/// The raw message (including all MIME parts) is stored
		/// in a string and available by calling getContent().

	void write(std::ostream& ostr) const override;
		/// Writes the mail message to the given output stream.
		///
		/// BCC recipients and Bcc header fields are never written.
		///
		/// Non-ASCII text in the header fields, which must be UTF-8, is
		/// written as RFC 2047 encoded words (see encodeWord() with
		/// WordEncoding::AUTO): the whole value of an unstructured field
		/// such as Subject, and the display names in an address field such
		/// as From or in the To and CC fields written from the recipients.
		/// Structured fields such as Content-Type, fields as read()
		/// received them, and text that is not valid UTF-8 are
		/// written unchanged.

	void validateHeaders() const;
		/// Throws a MessageException if write() would reject a field of the
		/// message header or of a part header (see MessageHeader::write()).
		///
		/// Part content is not read, so the headers of the parts inside
		/// a MultipartSource are checked only when the message is written.

	[[nodiscard]] static std::string encodeWord(const std::string& text, const std::string& charset = "UTF-8", WordEncoding encoding = WordEncoding::Q);
		/// If the given string contains non-ASCII characters,
		/// encodes the given string using RFC 2047 word encoding
		/// with the given encoding.
		///
		/// The given text must already be encoded in the character set
		/// given in charset (default is UTF-8).
		///
		/// An encoded word is at most 75 characters long; the encoded
		/// words are separated by a CR LF and a space. With the charset
		/// UTF-8, a character is not split between two encoded words.
		///
		/// Returns the encoded string, or the original string if it
		/// consists only of ASCII characters.

	static const std::string HEADER_SUBJECT;
	static const std::string HEADER_FROM;
	static const std::string HEADER_TO;
	static const std::string HEADER_CC;
	static const std::string HEADER_BCC;
	static const std::string HEADER_DATE;
	static const std::string HEADER_CONTENT_TYPE;
	static const std::string HEADER_CONTENT_TRANSFER_ENCODING;
	static const std::string HEADER_CONTENT_DISPOSITION;
	static const std::string HEADER_CONTENT_ID;
	static const std::string HEADER_MIME_VERSION;
	static const std::string EMPTY_HEADER;
	static const std::string TEXT_PLAIN;
	static constexpr int MAX_PARTS = 100000;
		/// Maximum number of MIME parts allowed when reading
		/// a multipart message. Exceeding this limit throws
		/// a MultipartException.
	static const std::string CTE_7BIT;
	static const std::string CTE_8BIT;
	static const std::string CTE_QUOTED_PRINTABLE;
	static const std::string CTE_BASE64;

protected:
	void makeMultipart();
	void writeHeader(const MessageHeader& header, std::ostream& ostr) const;
	void writeMultipart(MessageHeader& header, std::ostream& ostr) const;
	static void writePart(MultipartWriter& writer, const Part& part);
	[[nodiscard]] static MessageHeader createPartHeader(const Part& part);
	static void writeEncoded(std::istream& istr, std::ostream& ostr, ContentTransferEncoding encoding);
	void setRecipientHeaders(MessageHeader& headers) const;
	void encodeFields(MessageHeader& header) const;
		/// Encodes the non-ASCII text in the fields that write() encodes.
	void readHeader(std::istream& istr);
	void readMultipart(std::istream& istr, PartHandler& handler);
	void readPart(std::istream& istr, const MessageHeader& header, PartHandler& handler);
	void handlePart(std::istream& istr, const MessageHeader& header, PartHandler& handler);
	[[nodiscard]] static const std::string& contentTransferEncodingToString(ContentTransferEncoding encoding);
	[[nodiscard]] static int lineLength(const std::string& str);
	static void appendRecipient(const MailRecipient& recipient, std::string& str);

private:
	Recipients              _recipients;
	PartVec                 _parts;
	std::string             _content;
	ContentTransferEncoding _encoding = ENCODING_7BIT;
	mutable std::string     _boundary;
	PartStoreFactory*       _pStoreFactory;
	bool                    _isMultipart = false;
	bool                    _recipientsChanged = false;

	friend class MultipartSource;
};


class Net_API MultipartSource: public PartSource
	/// This is a PartSource for constructing complex
	/// mail messages consisting of multiple nested parts.
{
public:
	explicit MultipartSource(const std::string& contentType = "multipart/alternative");
		/// Creates an empty MultipartSource.
		///
		/// At least one part must be added with addPart().

	~MultipartSource() override;
		/// Destroys the MultipartSource.

	void addPart(const std::string& name,
		PartSource* pSource,
		MailMessage::ContentDisposition disposition,
		MailMessage::ContentTransferEncoding encoding);
		/// Adds a part/attachment to the MultipartSource.
		///
		/// The MultipartSource takes ownership of the PartSource and deletes it
		/// when it is no longer needed.
		///
		/// The part name, and the filename specified in the part source
		/// must not contain any non-ASCII characters.
		/// To include non-ASCII characters in the part name or filename,
		/// use RFC 2047 word encoding (see encodeWord()).

	// PartSource
	[[nodiscard]] std::istream& stream() override;

protected:
	static std::string contentTypeWithBoundary(const std::string& contentType);

private:
	std::vector<MailMessage::Part> _parts;
	std::stringstream _content;
};


//
// inlines
//
inline const MailMessage::Recipients& MailMessage::recipients() const
{
	return _recipients;
}


inline const std::string& MailMessage::getContent() const
{
	return _content;
}


inline const MailMessage::PartVec& MailMessage::parts() const
{
	return _parts;
}


} // namespace Poco::Net


#endif // Net_MailMessage_INCLUDED
