//
// Placeholder.h
//
// Library: Foundation
// Package: Core
// Module:  Placeholder
//
// Definition of the Placeholder union, which stores the content of
// Poco::Any and Poco::Dynamic::Var, and of the traits it uses.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Placeholder_INCLUDED
#define Foundation_Placeholder_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Bugcheck.h"
#include "Poco/ValueTypeId.h"
#include <cstddef>
#include <new>
#include <string>
#include <type_traits>
#include <utility>


namespace Poco {


#ifndef POCO_DOC
template <class T, std::size_t S>
struct TypeSizeLE:
	std::integral_constant<bool, (sizeof(T) <= S)>{};
#endif


namespace Impl {


template <typename V>
inline constexpr bool IS_LEAF_VALUE = std::is_trivially_copyable_v<V>;
	/// True for a value type that cannot own a Poco::Any or a
	/// Poco::Dynamic::Var, so that neither can live inside such a value.


template <typename C, typename T, typename A>
inline constexpr bool IS_LEAF_VALUE<std::basic_string<C, T, A>> = true;


template <typename V>
inline constexpr bool IS_STRING = false;
	/// True for a std::basic_string.


template <typename C, typename T, typename A>
inline constexpr bool IS_STRING<std::basic_string<C, T, A>> = true;


template <typename M>
struct MemberClass;
	/// Provides as Type the class of the pointer to member type M,
	/// which is the class that declares the member.


template <typename R, typename C>
struct MemberClass<R C::*>
{
	using Type = C;
};


template <typename T>
class MoveToOf
	/// Provides pointer(), a pointer to the moveTo() of the final holder T,
	/// if T declares it public and does not overload it.
{
public:
	MoveToOf() = delete;

	[[nodiscard]] static consteval auto pointer() requires requires { &T::moveTo; }
	{
		return &T::moveTo;
	}
};


template <typename T>
	requires (!std::is_final_v<T>)
class MoveToOf<T>: public T
	/// Provides pointer(), a pointer to the moveTo() of the holder T, if T does
	/// not declare it private or overload it. Derived from T, it has access to
	/// a protected moveTo().
{
public:
	MoveToOf() = delete;

	[[nodiscard]] static consteval auto pointer() requires requires { &MoveToOf::moveTo; }
	{
		return &MoveToOf::moveTo;
	}
};


} // namespace Impl


template <typename PlaceholderT, unsigned int SizeV = POCO_SMALL_OBJECT_SIZE>
union Placeholder
	/// ValueHolder union (used by Poco::Any and Poco::Dynamic::Var for small
	/// object optimization, when enabled).
	///
	/// A holder that fits into POCO_SMALL_OBJECT_SIZE bytes, needs no stronger
	/// alignment than std::max_align_t and can be moved without an exception
	/// is stored locally, any other holder on the heap (see storesLocally()).
	/// Two bytes behind the local buffer hold the allocation with its flags
	/// and the type id.
	///
	/// Without small object optimization (POCO_NO_SOO) every content is on
	/// the heap, no type id is stored, and holdsLeaf() and hasNothrowClone()
	/// are true only for an empty placeholder.
{
public:
	struct Size
	{
		enum { value = SizeV };
	};

	Placeholder(const Placeholder&) = delete;
	Placeholder(Placeholder&&) = delete;
	Placeholder& operator=(const Placeholder&) = delete;
	Placeholder& operator=(Placeholder&&) = delete;

#ifndef POCO_NO_SOO

	Placeholder(): pHolder(nullptr)
	{
		setAllocation(Allocation::POCO_ANY_EMPTY);
	}

	~Placeholder()
	{
		erase();
	}

	void swap(Placeholder& other) noexcept
		/// Exchanges the contents; neither content may be part of the other.
	{
		if (this == &other) return;

		if (!isLocal() && !other.isLocal())
		{
			swapExternal(other);
		}
		else
		{
			Placeholder tmp;
			tmp.take(other);
			other.take(*this);
			take(tmp);
		}
	}

	void erase()
	{
		if ((holder[TAG_BYTE] & DESTRUCTION_FLAG) != 0)
			destroyContent();
		setAllocation(Allocation::POCO_ANY_EMPTY);
	}

	[[nodiscard]] bool isEmpty() const
	{
		return allocation() == Allocation::POCO_ANY_EMPTY;
	}

	[[nodiscard]] bool isLocal() const
	{
		return allocation() == Allocation::POCO_ANY_LOCAL;
	}

	[[nodiscard]] bool holdsLeaf() const noexcept
		/// Returns true if the placeholder is empty or holds a value for
		/// which Impl::IS_LEAF_VALUE is true, so that no Any or Var can
		/// live inside the content.
	{
		return isEmpty() || (holder[TAG_BYTE] & LEAF_FLAG) != 0;
	}

	[[nodiscard]] bool hasNothrowClone() const noexcept
		/// Returns true if the placeholder is empty or the content is stored
		/// locally and constructing its holder from a const reference to the
		/// value cannot throw, so that cloning the content cannot throw.
	{
		return isEmpty() || (holder[TAG_BYTE] & NOTHROW_CLONE_FLAG) != 0;
	}

	[[nodiscard]] bool canTakeCloneOf(const Placeholder& source) const noexcept
		/// Returns true if a clone of the content of source can replace
		/// the content without a temporary: source cannot live inside the
		/// content and the clone cannot throw.
	{
		return holdsLeaf() && source.hasNothrowClone();
	}

	[[nodiscard]] unsigned char typeId() const noexcept
		/// Returns the type id that emplace() stored with the content (see
		/// holderTypeId()), or Impl::TYPE_ID_OTHER if the placeholder is empty.
	{
		return holder[TYPE_ID_BYTE];
	}

	[[nodiscard]] bool holdsSameTypeAs(const Placeholder& other) const
		/// Returns true if both contents have the same type id other than
		/// Impl::TYPE_ID_OTHER, so that both are held by the same holder class
		/// of POCO. A holder without a type id may be derived from such a holder
		/// and keep a value of its own. If it returns true, neither placeholder is empty.
	{
		return typeId() != Impl::TYPE_ID_OTHER && typeId() == other.typeId();
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char holderTypeId() noexcept
		/// Returns the type id that emplace<T, V>() stores: PlaceholderT::holderTypeId<T, V>()
		/// if PlaceholderT declares it, otherwise Impl::TYPE_ID_OTHER.
	{
		if constexpr (requires { PlaceholderT::template holderTypeId<T, V>(); })
			return PlaceholderT::template holderTypeId<T, V>();
		else
			return Impl::TYPE_ID_OTHER;
	}

	template <typename T, typename V>
	PlaceholderT* assign(const V& value)
		/// Destroys the content and stores a holder of type T
		/// that holds a copy of value.
	{
		return emplace<T, V>(value);
	}

	template <typename T, typename V, typename... Args>
	PlaceholderT* emplace(Args&&... args)
		/// Destroys the content and stores a holder of type T for
		/// a value of type V, constructed from args. The holder is
		/// stored locally if storesLocally<T, V>() is true, otherwise
		/// on the heap. If the construction throws, the placeholder is empty.
	{
		erase();
		return create<T, V>(std::forward<Args>(args)...);
	}

	template <typename T, typename V, typename... Args>
	PlaceholderT* create(Args&&... args)
		/// Stores a holder of type T for a value of type V, constructed from args,
		/// in the placeholder, which must be empty (see emplace()).
	{
		poco_assert_dbg (isEmpty());
		if constexpr (storesLocally<T, V>())
		{
			PlaceholderT* pContent = new (holder) T(std::forward<Args>(args)...);
			setAllocation(Allocation::POCO_ANY_LOCAL, leafFlag<V>() | nothrowCloneFlag<T, V>() | destructionFlag<T, V>(), holderTypeId<T, V>());
			return pContent;
		}
		else
		{
			pHolder = new T(std::forward<Args>(args)...);
			setAllocation(Allocation::POCO_ANY_EXTERNAL, leafFlag<V>() | DESTRUCTION_FLAG, holderTypeId<T, V>());
			return pHolder;
		}
	}

	void moveFrom(Placeholder& other) noexcept
		/// Destroys the content and takes over the content of other,
		/// which is left empty. A locally stored content is moved
		/// with PlaceholderT::moveTo(), a content on the heap by its pointer.
	{
		erase();
		take(other);
	}

	void take(Placeholder& other) noexcept
		/// Takes over the content of other, which is left empty; the placeholder must be empty (see moveFrom()).
	{
		poco_assert_dbg (this != &other);
		poco_assert_dbg (isEmpty());
		if (other.isLocal())
		{
			other.content()->moveTo(this);
			other.erase();
		}
		else swapExternal(other);
	}

	[[nodiscard]] PlaceholderT* content() const
	{
		if (isLocal())
			return reinterpret_cast<PlaceholderT*>(holder);
		else if (isEmpty())
			return nullptr;
		else
			return pHolder;
	}

	[[nodiscard]] PlaceholderT& nonEmptyContent() const
		/// Returns the content, which must not be empty.
	{
		poco_assert_dbg (!isEmpty());
		return isLocal() ? *reinterpret_cast<PlaceholderT*>(holder) : *pHolder;
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr bool storesLocally()
		/// Returns true if a holder of type T for a value of type V is stored
		/// in the local buffer: it fits into the buffer, needs no stronger
		/// alignment than std::max_align_t, and moving it cannot throw, because
		/// T declares moveTo() itself as noexcept, or T keeps the default moveTo()
		/// of PlaceholderT, which constructs it through clone(), and constructing
		/// it from a const V& cannot throw (see constructsWithoutException()).
		/// A moveTo() that T inherits from another holder moves only the value of that
		/// holder, and one that T declares private or overloads cannot be checked.
		/// Any other holder is stored on the heap, where a move takes the pointer.
		/// A T not derived from PlaceholderT is stored locally if it fits and
		/// constructing it from a const V& cannot throw.
	{
		if constexpr (!TypeSizeLE<T, SizeV>::value || alignof(T) > alignof(AlignerType))
			return false;
		else if constexpr (!std::is_base_of_v<PlaceholderT, T> || std::is_same_v<T, PlaceholderT>)
			return constructsWithoutException<T, V, const V&>();
		else if constexpr (!requires { Impl::MoveToOf<T>::pointer(); })
			return false;
		else
		{
			using MoveToPointer = decltype(Impl::MoveToOf<T>::pointer());
			using DeclaringClass = typename Impl::MemberClass<MoveToPointer>::Type;
			if constexpr (std::is_same_v<DeclaringClass, T>)
				return std::is_nothrow_invocable_v<MoveToPointer, T&, Placeholder*>;
			else
				return std::is_same_v<DeclaringClass, PlaceholderT> && constructsWithoutException<T, V, const V&>();
		}
	}

private:
	using AlignerType = std::max_align_t;
#ifndef POCO_DOC
	static_assert(
		sizeof(AlignerType) < SizeV,
		"Aligner type is bigger than the actual storage, so SizeV should be made bigger otherwise you simply waste unused memory."
	);
#endif

	enum Allocation : unsigned char
	{
		POCO_ANY_EMPTY = 0,
		POCO_ANY_LOCAL = 1,
		POCO_ANY_EXTERNAL = 2
	};

	static constexpr unsigned int TAG_BYTE = SizeV;
		/// The index of the tag byte, which holds the Allocation and the flags,
		/// behind the local buffer.

	static constexpr unsigned int TYPE_ID_BYTE = SizeV + 1;
		/// The index of the byte that holds the type id of the content.

	static constexpr unsigned char LEAF_FLAG = 0x80;
		/// Set in the tag byte, next to the Allocation, if Impl::IS_LEAF_VALUE
		/// is true for the value.

	static constexpr unsigned char NOTHROW_CLONE_FLAG = 0x40;
		/// Set in the tag byte, next to the Allocation, if the content is
		/// stored locally and constructing its holder from a const reference to
		/// the value cannot throw (see constructsWithoutException()).

	static constexpr unsigned char DESTRUCTION_FLAG = 0x20;
		/// Set in the tag byte, next to the Allocation, if the content must
		/// be destroyed: always for a content on the heap, and for a locally
		/// stored one unless its destructor has no effect (see destructionFlag()).

	static constexpr unsigned char ALLOCATION_MASK = 0x1F;
		/// Selects the Allocation in the tag byte.

	static_assert((ALLOCATION_MASK & (LEAF_FLAG | NOTHROW_CLONE_FLAG | DESTRUCTION_FLAG)) == 0 &&
		(Allocation::POCO_ANY_EXTERNAL & ~ALLOCATION_MASK) == 0, "the flags and the Allocation overlap in the tag byte");

	template <typename V>
	[[nodiscard]] static constexpr unsigned char leafFlag()
	{
		return Impl::IS_LEAF_VALUE<V> ? LEAF_FLAG : 0;
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char nothrowCloneFlag()
	{
		return constructsWithoutException<T, V, const V&>() ? NOTHROW_CLONE_FLAG : 0;
	}

	template <typename T, typename V, typename Arg>
	[[nodiscard]] static constexpr bool constructsWithoutException()
		/// Returns true if constructing T from an Arg cannot throw: if V is nothrow
		/// constructible from Arg when T declares "using ConstructsOnlyValue = T;",
		/// whose constructors do nothing but construct the value, otherwise if T is.
	{
		if constexpr (requires { typename T::ConstructsOnlyValue; requires std::is_same_v<typename T::ConstructsOnlyValue, T>; })
			return std::is_nothrow_constructible_v<V, Arg>;
		else
			return std::is_nothrow_constructible_v<T, Arg>;
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char destructionFlag()
		/// Returns 0 if T declares "using DestroysOnlyValue = T;" and V is
		/// trivially destructible, otherwise DESTRUCTION_FLAG.
	{
		if constexpr (requires { typename T::DestroysOnlyValue; })
			return (std::is_same_v<typename T::DestroysOnlyValue, T> && std::is_trivially_destructible_v<V>) ? 0 : DESTRUCTION_FLAG;
		else
			return DESTRUCTION_FLAG;
	}

	[[nodiscard]] Allocation allocation() const
	{
		return static_cast<Allocation>(holder[TAG_BYTE] & ALLOCATION_MASK);
	}

	void setAllocation(Allocation alloc, unsigned char flags = 0, unsigned char typeId = Impl::TYPE_ID_OTHER)
	{
		holder[TAG_BYTE] = static_cast<unsigned char>(alloc | flags);
		holder[TYPE_ID_BYTE] = typeId;
	}

	void swapExternal(Placeholder& other) noexcept
		/// Exchanges the contents, which must not be stored locally.
	{
		poco_assert_dbg (!isLocal() && !other.isLocal());
		std::swap(pHolder, other.pHolder);
		std::swap(holder[TAG_BYTE], other.holder[TAG_BYTE]);
		std::swap(holder[TYPE_ID_BYTE], other.holder[TYPE_ID_BYTE]);
	}

	void destroyContent()
	{
		poco_assert_dbg (!isEmpty());
		if (isLocal())
		{
			reinterpret_cast<PlaceholderT*>(holder)->~PlaceholderT();
		}
		else
		{
			auto* h { pHolder };
			pHolder = nullptr;
			delete h;
		}
	}

	mutable unsigned char holder[TYPE_ID_BYTE + 1];
	AlignerType           aligner;

#else // POCO_NO_SOO

	Placeholder(): pHolder(nullptr)
	{
	}

	~Placeholder()
	{
		delete pHolder;
	}

	void swap(Placeholder& other) noexcept
	{
		std::swap(pHolder, other.pHolder);
	}

	void erase()
	{
		delete pHolder;
		pHolder = nullptr;
	}

	[[nodiscard]] bool isEmpty() const
	{
		return nullptr == pHolder;
	}

	[[nodiscard]] bool isLocal() const
	{
		return false;
	}

	[[nodiscard]] bool holdsLeaf() const noexcept
	{
		return isEmpty();
	}

	[[nodiscard]] bool hasNothrowClone() const noexcept
	{
		return isEmpty();
	}

	[[nodiscard]] bool canTakeCloneOf(const Placeholder& source) const noexcept
	{
		return holdsLeaf() && source.hasNothrowClone();
	}

	[[nodiscard]] unsigned char typeId() const noexcept
	{
		return Impl::TYPE_ID_OTHER;
	}

	[[nodiscard]] bool holdsSameTypeAs(const Placeholder& /*other*/) const
		/// Returns false, because no type id is stored.
	{
		return false;
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char holderTypeId() noexcept
	{
		return Impl::TYPE_ID_OTHER;
	}

	template <typename T, typename V>
	[[nodiscard]] static constexpr bool storesLocally()
	{
		return false;
	}

	template <typename T, typename V>
	PlaceholderT* assign(const V& value)
	{
		return emplace<T, V>(value);
	}

	template <typename T, typename V, typename... Args>
	PlaceholderT* emplace(Args&&... args)
	{
		erase();
		return create<T, V>(std::forward<Args>(args)...);
	}

	template <typename T, typename V, typename... Args>
	PlaceholderT* create(Args&&... args)
	{
		poco_assert_dbg (isEmpty());
		pHolder = new T(std::forward<Args>(args)...);
		return pHolder;
	}

	void moveFrom(Placeholder& other) noexcept
	{
		erase();
		take(other);
	}

	void take(Placeholder& other) noexcept
	{
		poco_assert_dbg (this != &other);
		poco_assert_dbg (isEmpty());
		pHolder = other.pHolder;
		other.pHolder = nullptr;
	}

	[[nodiscard]] PlaceholderT* content() const
	{
		return pHolder;
	}

	[[nodiscard]] PlaceholderT& nonEmptyContent() const
		/// Returns the content, which must not be empty.
	{
		poco_assert_dbg (pHolder != nullptr);
		return *pHolder;
	}

private:
#endif // POCO_NO_SOO
	PlaceholderT* pHolder;
};


} // namespace Poco


#endif // Foundation_Placeholder_INCLUDED
