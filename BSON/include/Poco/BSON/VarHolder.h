//
// VarHolder.h
//
// Library: BSON
// Package: BSON
// Module:  VarHolder
//
// Definition of the VarHolderImpl specializations of the BSON value classes.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_VarHolder_INCLUDED
#define BSON_VarHolder_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/Dynamic/VarHolder.h"
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>


//
// VarHolderImpl<Binary>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::Binary>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$binary": { "base64": "<Base64>", "subType": "<2 lowercase hexadecimal digits>" } },
	/// with the Base64 padded and without line breaks, also for a UUID.
{
public:
	explicit VarHolderImpl(const Poco::BSON::Binary& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::Binary>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::Binary&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::Binary>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::Binary& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) override
		// Moving the value can throw, so a Var keeps this holder on the heap.
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::Binary _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<BSONTimestamp>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::BSONTimestamp>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$timestamp": { "t": <seconds>, "i": <increment> } }.
	/// Throws the Poco::RangeException of encodeTimestamp() for a time out of its range.
{
public:
	explicit VarHolderImpl(const Poco::BSON::BSONTimestamp& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::BSONTimestamp>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::BSONTimestamp&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::BSONTimestamp>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::BSONTimestamp& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::BSONTimestamp>, "the move constructor of BSONTimestamp must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::BSONTimestamp _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<Decimal128>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::Decimal128>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$numberDecimal": "<toString()>" }.
{
public:
	explicit VarHolderImpl(const Poco::BSON::Decimal128& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::Decimal128>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::Decimal128&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::Decimal128>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::Decimal128& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::Decimal128>, "the move constructor of Decimal128 must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::Decimal128 _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<JavaScriptCode>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::JavaScriptCode>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$code": "<code>" }.
{
public:
	explicit VarHolderImpl(const Poco::BSON::JavaScriptCode& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::JavaScriptCode>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::JavaScriptCode&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::JavaScriptCode>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::JavaScriptCode& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) override
		// Moving the value can throw, so a Var keeps this holder on the heap.
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::JavaScriptCode _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<MaxKey>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::MaxKey>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$maxKey": 1 }.
{
public:
	explicit VarHolderImpl(const Poco::BSON::MaxKey& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::MaxKey>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::MaxKey&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::MaxKey>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::MaxKey& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::MaxKey>, "the move constructor of MaxKey must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::MaxKey _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<MinKey>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::MinKey>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$minKey": 1 }.
{
public:
	explicit VarHolderImpl(const Poco::BSON::MinKey& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::MinKey>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::MinKey&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::MinKey>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::MinKey& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::MinKey>, "the move constructor of MinKey must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::MinKey _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<ObjectId>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::ObjectId>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$oid": "<24 lowercase hexadecimal digits>" }.
{
public:
	explicit VarHolderImpl(const Poco::BSON::ObjectId& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::ObjectId>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::ObjectId&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::ObjectId>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::ObjectId& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::ObjectId>, "the move constructor of ObjectId must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::ObjectId _val;
};


} // namespace Poco::Dynamic


//
// VarHolderImpl<RegularExpression>
//


namespace Poco::Dynamic {


template <>
class PocoBSON_API VarHolderImpl<Poco::BSON::RegularExpression>: public VarHolder
	/// Converts to the canonical Extended JSON v2 text of the value:
	/// { "$regularExpression": { "pattern": "<pattern>", "options": "<options>" } },
	/// with the options in alphabetical order, as the Writer writes them.
{
public:
	explicit VarHolderImpl(const Poco::BSON::RegularExpression& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::BSON::RegularExpression>): _val(val)
	{
	}

	explicit VarHolderImpl(Poco::BSON::RegularExpression&& val) noexcept(std::is_nothrow_move_constructible_v<Poco::BSON::RegularExpression>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;
	VarHolderImpl(VarHolderImpl&&) = delete;
	VarHolderImpl& operator=(VarHolderImpl&&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::BSON::RegularExpression& value() const
	{
		return _val;
	}

protected:
	static_assert(std::is_nothrow_move_constructible_v<Poco::BSON::RegularExpression>, "the move constructor of RegularExpression must not throw");

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::BSON::RegularExpression _val;
};


} // namespace Poco::Dynamic


#endif // BSON_VarHolder_INCLUDED
