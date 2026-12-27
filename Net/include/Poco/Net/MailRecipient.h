//
// MailRecipient.h
//
// Library: Net
// Package: Mail
// Module:  MailRecipient
//
// Definition of the MailRecipient class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_MailRecipient_INCLUDED
#define Net_MailRecipient_INCLUDED


#include "Poco/Net/Net.h"


namespace Poco::Net {


class Net_API MailRecipient
	/// The recipient of an e-mail message.
	///
	/// A recipient has a type (primary recipient,
	/// carbon-copy recipient, blind-carbon-copy
	/// recipient), an e-mail address and an optional
	/// real name.
{
public:
	enum class RecipientType
	{
		PRIMARY_RECIPIENT,
		CC_RECIPIENT,
		BCC_RECIPIENT
	};

	using enum RecipientType;

	MailRecipient();
		/// Creates an empty MailRecipient.

	MailRecipient(const MailRecipient& recipient);
		/// Creates a MailRecipient by copying another one.

	MailRecipient(MailRecipient&& recipient) noexcept = default;
		/// Creates a MailRecipient by moving another one.

	MailRecipient(RecipientType type, const std::string& address);
		/// Creates a MailRecipient of the given type.

	MailRecipient(RecipientType type, const std::string& address, const std::string& realName);
		/// Creates a MailRecipient of the given type.

	~MailRecipient();
		/// Destroys the MailRecipient.

	MailRecipient& operator = (const MailRecipient& recipient);
		/// Assigns another recipient.

	MailRecipient& operator = (MailRecipient&& recipient) noexcept = default;
		/// Moves another recipient.

	void swap(MailRecipient& recipient) noexcept;
		/// Exchanges the content of two recipients.

	[[nodiscard]] RecipientType getType() const;
		/// Returns the type of the recipient.

	void setType(RecipientType type);
		/// Sets the type of the recipient.

	[[nodiscard]] const std::string& getAddress() const;
		/// Returns the address of the recipient.

	void setAddress(const std::string& address);
		/// Sets the address of the recipient.

	[[nodiscard]] const std::string& getRealName() const;
		/// Returns the real name of the recipient.

	void setRealName(const std::string& realName);
		/// Sets the real name of the recipient.

private:
	std::string   _address;
	std::string   _realName;
	RecipientType _type;
};


//
// inlines
//
inline MailRecipient::RecipientType MailRecipient::getType() const
{
	return _type;
}


inline const std::string& MailRecipient::getAddress() const
{
	return _address;
}


inline const std::string& MailRecipient::getRealName() const
{
	return _realName;
}


inline void swap(MailRecipient& r1, MailRecipient& r2) noexcept
{
	r1.swap(r2);
}


} // namespace Poco::Net


#endif // Net_MailRecipient_INCLUDED
