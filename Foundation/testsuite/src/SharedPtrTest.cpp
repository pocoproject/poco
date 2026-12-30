//
// SharedPtrTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SharedPtrTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/SharedPtr.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/RefCountedObject.h"
#include <compare>
#include <concepts>
#include <functional>
#include <memory>
#include <set>
#include <type_traits>
#include <utility>


using Poco::AutoPtr;
using Poco::SharedPtr;
using Poco::ReferenceCounter;
using Poco::ReleaseArrayPolicy;
using Poco::NullPointerException;


namespace
{
	class TestObject
	{
	public:
		explicit TestObject(const std::string& data): _data(data)
		{
			++_count;
		}

		virtual ~TestObject()
		{
			--_count;
		}

		const std::string& data()
		{
			return _data;
		}

		static int count()
		{
			return _count;
		}

	private:
		std::string _data;
		static int _count;
	};

	int TestObject::_count = 0;

	class DerivedObject: public TestObject
	{
	public:
		DerivedObject(const std::string& s, int i): TestObject(s), _number(i)
		{
		}

		int number() const
		{
			return _number;
		}

	private:
		int _number;
	};

	class Node
		/// Owns the next node and counts the live nodes.
	{
	public:
		Node();
		Node(const Node&) = delete;
		Node(Node&&) = delete;
		~Node();

		Node& operator = (const Node&) = delete;
		Node& operator = (Node&&) = delete;

		void setNext(const SharedPtr<Node>& pNext);
		[[nodiscard]] const Node* next() const;

		static void moveToNext(SharedPtr<Node>& pHead);
			/// Move-assigns the next node of pHead to pHead.

		static int count();

	private:
		SharedPtr<Node> _pNext;
		static int _count;
	};

	int Node::_count = 0;


	Node::Node()
	{
		++_count;
	}


	Node::~Node()
	{
		--_count;
	}


	void Node::setNext(const SharedPtr<Node>& pNext)
	{
		_pNext = pNext;
	}


	const Node* Node::next() const
	{
		return _pNext.get();
	}


	void Node::moveToNext(SharedPtr<Node>& pHead)
	{
		pHead = std::move(pHead->_pNext);
	}


	int Node::count()
	{
		return _count;
	}

	class OtherBase
	{
	public:
		virtual ~OtherBase() = default;
	};

	class DerivedFromTwo: public OtherBase, public TestObject
		/// Its TestObject does not begin at the address of the object.
	{
	public:
		DerivedFromTwo();
	};


	DerivedFromTwo::DerivedFromTwo(): TestObject("two bases")
	{
	}


	class PrivatelyDerived: private TestObject
	{
	};

	class Unrelated
	{
	};

	class CountingReleasePolicy
		/// Deletes the object and counts the released objects.
	{
	public:
		static void release(TestObject* pObject) noexcept;

		[[nodiscard]] static int count();

	private:
		static int _count;
	};

	int CountingReleasePolicy::_count = 0;


	void CountingReleasePolicy::release(TestObject* pObject) noexcept
	{
		delete pObject;
		++_count;
	}


	int CountingReleasePolicy::count()
	{
		return _count;
	}


	class ForwardDeclared;

	class ForwardOwner
		/// Has a member that points to a class that is not defined yet.
	{
	public:
		ForwardOwner();
		ForwardOwner(const ForwardOwner&) = delete;
		ForwardOwner(ForwardOwner&&) = delete;
		~ForwardOwner();

		ForwardOwner& operator = (const ForwardOwner&) = delete;
		ForwardOwner& operator = (ForwardOwner&&) = delete;

		[[nodiscard]] const SharedPtr<ForwardDeclared>& object() const;

	private:
		SharedPtr<ForwardDeclared> _pObject;
	};

	class ForwardDeclared: public TestObject
	{
	public:
		ForwardDeclared();
	};


	ForwardDeclared::ForwardDeclared(): TestObject("forward declared")
	{
	}


	ForwardOwner::ForwardOwner(): _pObject(new ForwardDeclared)
	{
	}


	ForwardOwner::~ForwardOwner() = default;


	const SharedPtr<ForwardDeclared>& ForwardOwner::object() const
	{
		return _pObject;
	}


	template <typename P, typename Q>
	concept AcceptsInAssign = requires (P& target, const Q& source) { target.assign(source); };
		/// The member function assign() of P accepts a Q.

	template <typename P, typename Q>
	concept AcceptsInReset = requires (P& target, const Q& source) { target.reset(source); };
		/// The member function reset() of P accepts a Q.

	template <typename P>
	concept HasElementAccess = requires (P& ptr) { ptr[0]; };
		/// P has the subscript operator.

	template <typename P, typename Q>
	concept IsComparable = requires (const P& left, const Q& right) { left == right; left < right; };
		/// P and Q have the relational operators.


	class RefCounted: public Poco::RefCountedObject
	{
	};


	[[nodiscard]] bool selectsRawPointer(RefCounted*)
	{
		return true;
	}


	[[nodiscard]] bool selectsRawPointer(SharedPtr<RefCounted>)
	{
		return false;
	}


	[[nodiscard]] bool selectsBase(SharedPtr<TestObject>)
	{
		return true;
	}


	[[nodiscard]] bool selectsBase(SharedPtr<Unrelated>)
	{
		return false;
	}
}


SharedPtrTest::SharedPtrTest(const std::string& name): CppUnit::TestCase(name)
{
}


SharedPtrTest::~SharedPtrTest() = default;


void SharedPtrTest::testSharedPtr()
{
	SharedPtr<TestObject> ptr1;
	assertNull(ptr1.get());
	assertTrue (ptr1 == nullptr);

	TestObject* pTO1 = new TestObject("one");

	TestObject* pTO2 = new TestObject("two");
	if (pTO2 < pTO1)
	{
		TestObject* pTmp = pTO1;
		pTO1 = pTO2;
		pTO2 = pTmp;
	}
	assertTrue (pTO1 < pTO2);
	ptr1 = pTO1;
	assertTrue (ptr1 != nullptr);

	assertTrue (ptr1.referenceCount() == 1);
	SharedPtr<TestObject> ptr2 = pTO2;
	SharedPtr<TestObject> ptr3 = ptr1;
	assertTrue (ptr1.referenceCount() == 2);
	SharedPtr<TestObject> ptr4;
	assertTrue (ptr1.get() == pTO1);
	assertTrue (ptr1 == pTO1);
	assertTrue (ptr2.get() == pTO2);
	assertTrue (ptr2 == pTO2);
	assertTrue (ptr3.get() == pTO1);
	assertTrue (ptr3 == pTO1);

	assertTrue (ptr1 == pTO1);
	assertTrue (ptr1 != pTO2);
	assertTrue (ptr1 < pTO2);
	assertTrue (ptr1 <= pTO2);
	assertTrue (ptr2 > pTO1);
	assertTrue (ptr2 >= pTO1);

	assertTrue (ptr1 == ptr3);
	assertTrue (ptr1 != ptr2);
	assertTrue (ptr1 < ptr2);
	assertTrue (ptr1 <= ptr2);
	assertTrue (ptr2 > ptr1);
	assertTrue (ptr2 >= ptr1);

	ptr1.swap(ptr2);
	assertTrue (ptr2 < ptr1);
	ptr2.swap(ptr1);

	assertTrue ((ptr1->data() == "one" && ptr2->data() == "two") || (ptr1->data() == "two" && ptr2->data() == "one"));

	try
	{
		assertTrue (ptr4->data() == "four");
		fail ("must throw NullPointerException");
	}
	catch (NullPointerException&)
	{
	}

	assertTrue (!(ptr4 == ptr1));
	assertTrue (!(ptr4 == ptr2));
	assertTrue (ptr4 != ptr1);
	assertTrue (ptr4 != ptr2);

	ptr4 = ptr2;
	assertTrue (ptr4 == ptr2);
	assertTrue (!(ptr4 != ptr2));

	assertTrue (TestObject::count() == 2);
	ptr1 = nullptr;
	ptr2 = nullptr;
	ptr3 = nullptr;
	ptr4 = nullptr;
	assertTrue (TestObject::count() == 0);

	{
		SharedPtr<TestObject> ptr = new TestObject("");
		assertTrue (TestObject::count() == 1);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testImplicitCast()
{
	{
		// null assign test
		SharedPtr<DerivedObject> ptr2;
		assertNull(ptr2.get());
		SharedPtr<TestObject> ptr1 = ptr2;
	}
	{
		SharedPtr<DerivedObject> ptr2(new DerivedObject("test", 666));
		assertTrue (TestObject::count() == 1);
		SharedPtr<TestObject> ptr1 = ptr2;
		assertTrue (TestObject::count() == 1);
	}
	assertTrue (TestObject::count() == 0);
	SharedPtr<TestObject> ptr1 = new DerivedObject("test", 666);
	assertTrue (TestObject::count() == 1);
	ptr1 = nullptr;
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testExplicitCast()
{
	SharedPtr<TestObject> ptr1 = new DerivedObject("test", 666);
	SharedPtr<DerivedObject> ptr2 = ptr1.cast<DerivedObject>();
	assertTrue (ptr2.get() != nullptr);

	// cast the other way round must fail
	ptr1 = new TestObject("test");
	assertTrue (TestObject::count() == 2);
	ptr2 = ptr1.cast<DerivedObject>();
	assertTrue (TestObject::count() == 1);
	assertTrue (ptr2.get() == nullptr);
}


void SharedPtrTest::testSelfMoveAssign()
{
	{
		SharedPtr<TestObject> ptr = new TestObject("self");
		TestObject* pObj = ptr.get();
		SharedPtr<TestObject>& self = ptr;
		ptr = std::move(self);
		assertTrue (ptr.get() == pObj);
		assertTrue (ptr.referenceCount() == 1);
		assertTrue (TestObject::count() == 1);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testMoveAssignFromOwnedPointer()
{
	{
		SharedPtr<Node> head = new Node;
		head->setNext(new Node);
		const Node* pSecond = head->next();
		Node::moveToNext(head);
		assertTrue (head.get() == pSecond);
		assertTrue (Node::count() == 1);
		assertTrue (head->next() == nullptr);
	}
	assertTrue (Node::count() == 0);
}


void SharedPtrTest::testConvertsFromDerivedOnly()
{
	using CountingPtr = SharedPtr<TestObject, ReferenceCounter, CountingReleasePolicy>;

	static_assert(std::convertible_to<SharedPtr<DerivedObject>, SharedPtr<TestObject>>);
	static_assert(std::convertible_to<SharedPtr<DerivedObject>, CountingPtr>);
	static_assert(std::convertible_to<SharedPtr<DerivedFromTwo>, SharedPtr<TestObject>>);
	static_assert(!std::convertible_to<SharedPtr<Unrelated>, SharedPtr<TestObject>>);
	static_assert(!std::convertible_to<SharedPtr<Unrelated>, CountingPtr>);
	static_assert(!std::convertible_to<SharedPtr<PrivatelyDerived>, SharedPtr<TestObject>>);
	static_assert(!std::convertible_to<SharedPtr<TestObject>, SharedPtr<DerivedObject>>);

	// std::assignable_from is false also without the constraint: it requires a common reference.
	static_assert(std::is_assignable_v<SharedPtr<TestObject>&, SharedPtr<DerivedObject>>);
	static_assert(!std::is_assignable_v<SharedPtr<TestObject>&, SharedPtr<Unrelated>>);
	static_assert(!std::is_assignable_v<SharedPtr<TestObject>&, SharedPtr<PrivatelyDerived>>);

	static_assert(AcceptsInAssign<SharedPtr<TestObject>, SharedPtr<DerivedObject>>);
	static_assert(!AcceptsInAssign<SharedPtr<TestObject>, SharedPtr<Unrelated>>);
	static_assert(!AcceptsInAssign<SharedPtr<TestObject>, SharedPtr<PrivatelyDerived>>);

	static_assert(AcceptsInReset<SharedPtr<TestObject>, SharedPtr<DerivedObject>>);
	static_assert(!AcceptsInReset<SharedPtr<TestObject>, SharedPtr<Unrelated>>);
	static_assert(!AcceptsInReset<SharedPtr<TestObject>, SharedPtr<PrivatelyDerived>>);

	assertTrue (selectsBase(SharedPtr<DerivedObject>(new DerivedObject("test", 1))));
	assertTrue (!selectsBase(SharedPtr<Unrelated>(new Unrelated)));
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testDerivedToBase()
{
	{
		const SharedPtr<DerivedObject> derived = new DerivedObject("derived", 1);
		const SharedPtr<TestObject> constructed = derived;
		assertTrue (constructed == derived.get());
		assertTrue (constructed != nullptr);
		assertTrue (derived.referenceCount() == 2);

		SharedPtr<TestObject> assigned = new TestObject("assigned");
		assigned = derived;
		assertTrue (assigned == constructed);
		assertTrue (derived.referenceCount() == 3);

		SharedPtr<TestObject> other = new TestObject("other");
		other.assign(derived);
		assertTrue (other == derived.get());
		assertTrue (derived.referenceCount() == 4);

		other = new TestObject("other");
		assertTrue (other != derived.get());
		assertTrue (other.referenceCount() == 1);
		assertTrue (derived.referenceCount() == 3);

		other.reset(derived);
		assertTrue (other == derived.get());
		assertTrue (derived.referenceCount() == 4);
		assertTrue (TestObject::count() == 1);

		other = nullptr;
		assertTrue (other.isNull());
		assertTrue (derived.referenceCount() == 3);

		other = SharedPtr<DerivedObject>(new DerivedObject("other", 2));
		assertTrue (other.referenceCount() == 1);
		assertTrue (TestObject::count() == 2);

		const SharedPtr<TestObject> fromTemporary = SharedPtr<DerivedObject>(new DerivedObject("temporary", 3));
		assertTrue (fromTemporary.referenceCount() == 1);

		const SharedPtr<TestObject> fromEmpty = SharedPtr<DerivedObject>();
		assertTrue (fromEmpty.isNull());
		assertTrue (fromEmpty.referenceCount() == 0);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testDerivedToSecondBase()
{
	{
		SharedPtr<DerivedFromTwo> derived = new DerivedFromTwo;
		const SharedPtr<TestObject> constructed = derived;
		SharedPtr<TestObject> assigned;
		assigned = derived;
		assertTrue (static_cast<const void*>(constructed.get()) != static_cast<const void*>(derived.get()));
		assertTrue (constructed == derived.get());
		assertTrue (assigned == derived.get());
		assertTrue (constructed.referenceCount() == 3);

		derived = nullptr;
		assigned = nullptr;
		assertTrue (constructed.referenceCount() == 1);
		assertTrue (TestObject::count() == 1);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testOtherReleasePolicy()
{
	using CountingPtr = SharedPtr<TestObject, ReferenceCounter, CountingReleasePolicy>;

	const int released = CountingReleasePolicy::count();
	{
		SharedPtr<DerivedObject> derived = new DerivedObject("derived", 1);
		const CountingPtr constructed = derived;
		CountingPtr assigned = new TestObject("assigned");
		assigned = derived;
		assertTrue (CountingReleasePolicy::count() == released + 1);
		assertTrue (constructed == derived.get());
		assertTrue (assigned == derived.get());
		assertTrue (derived.referenceCount() == 3);

		derived = nullptr;
		assertTrue (constructed.referenceCount() == 2);
		assertTrue (TestObject::count() == 1);
	}
	assertTrue (CountingReleasePolicy::count() == released + 2);
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testCastReferenceCount()
{
	{
		SharedPtr<TestObject> base = new DerivedObject("derived", 1);
		const SharedPtr<DerivedObject> derived = base.cast<DerivedObject>();
		assertTrue (base == derived.get());
		assertTrue (base.referenceCount() == 2);

		const SharedPtr<DerivedObject> unsafe = base.unsafeCast<DerivedObject>();
		assertTrue (base == unsafe.get());
		assertTrue (base.referenceCount() == 3);

		base = new TestObject("base");
		assertTrue (base.cast<DerivedObject>().isNull());
		assertTrue (base.referenceCount() == 1);
		assertTrue (derived.referenceCount() == 2);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testForwardDeclared()
{
	{
		const ForwardOwner owner;
		assertTrue (owner.object().referenceCount() == 1);
		const SharedPtr<TestObject> base = owner.object();
		assertTrue (base.referenceCount() == 2);
	}
	assertTrue (TestObject::count() == 0);
}


void SharedPtrTest::testConvertsToBoolOnlyExplicitly()
{
	static_assert(!std::constructible_from<TestObject*, SharedPtr<TestObject>&>);
	static_assert(!std::constructible_from<const TestObject*, SharedPtr<TestObject>&>);
	static_assert(!std::constructible_from<const TestObject*, const SharedPtr<TestObject>&>);
	static_assert(!std::constructible_from<std::unique_ptr<TestObject>, SharedPtr<TestObject>&>);
	static_assert(!std::convertible_to<SharedPtr<TestObject>, bool>);
	static_assert(std::constructible_from<bool, SharedPtr<TestObject>>);

	const SharedPtr<TestObject> ptr = new TestObject("test");
	const SharedPtr<TestObject> empty;

	assertTrue (static_cast<bool>(ptr));
	assertTrue (!empty);
	assertTrue (!(ptr && empty));
	assertTrue (ptr || empty);
}


void SharedPtrTest::testRejectsAutoPtr()
{
	static_assert(!std::constructible_from<SharedPtr<RefCounted>, AutoPtr<RefCounted>&>);
	static_assert(!std::is_assignable_v<SharedPtr<RefCounted>&, AutoPtr<RefCounted>&>);
	static_assert(!AcceptsInAssign<SharedPtr<RefCounted>, AutoPtr<RefCounted>&>);
	static_assert(!AcceptsInReset<SharedPtr<RefCounted>, AutoPtr<RefCounted>&>);
	static_assert(!std::constructible_from<AutoPtr<RefCounted>, SharedPtr<RefCounted>&>);
	static_assert(!std::is_assignable_v<AutoPtr<RefCounted>&, SharedPtr<RefCounted>&>);

	AutoPtr<RefCounted> autoPtr = new RefCounted;
	const SharedPtr<RefCounted> sharedPtr = new RefCounted;
	assertTrue (selectsRawPointer(autoPtr));
	assertTrue (!selectsRawPointer(sharedPtr));
	assertTrue (autoPtr != sharedPtr);
	assertTrue (sharedPtr != autoPtr);
	assertTrue (autoPtr->referenceCount() == 1);
	assertTrue (sharedPtr.referenceCount() == 1);
}


void SharedPtrTest::testComparisonOperands()
{
	const SharedPtr<DerivedObject> derived = new DerivedObject("derived", 1);
	const SharedPtr<TestObject> base = derived;
	const SharedPtr<const TestObject> constBase = base;
	const SharedPtr<TestObject> other = new TestObject("other");
	const TestObject* pBase = base.get();
	const DerivedObject* pDerived = derived.get();

	static_assert(!IsComparable<SharedPtr<TestObject>, SharedPtr<RefCounted>>);
	static_assert(IsComparable<SharedPtr<TestObject>, SharedPtr<const DerivedObject>>);

	assertTrue (nullptr != base);
	assertTrue (nullptr == SharedPtr<TestObject>());
	assertTrue (pBase == base);
	assertTrue (pBase != other);
	assertTrue (pDerived == base);
	assertTrue (pDerived != other);
	assertTrue (derived == base);
	assertTrue (base == derived);
	assertTrue (derived != other);
	assertTrue (other != derived);
	assertTrue (constBase == base);
	assertTrue (base == constBase);

	const bool isLess = std::less<>()(pBase, other.get());
	assertTrue ((pBase < other) == isLess);
	assertTrue ((other > pBase) == isLess);
	assertTrue ((pDerived < other) == isLess);
	assertTrue ((derived < other) == isLess);
	assertTrue ((other > derived) == isLess);
	assertTrue ((constBase < other) == isLess);
	assertTrue ((other > constBase) == isLess);
	assertTrue (pBase <= base);
	assertTrue (pBase >= base);
	assertTrue (std::is_eq(derived <=> base));

	// A temporary SharedPtr would make the comparison potentially throwing.
	static_assert(noexcept(derived == base) && noexcept(derived < other));
	static_assert(noexcept(pDerived == base) && noexcept(pDerived < other));
	assertTrue (derived.referenceCount() == 3);
	assertTrue (other.referenceCount() == 1);
}


void SharedPtrTest::testOrderedSetLookup()
{
	const SharedPtr<DerivedObject> derived = new DerivedObject("derived", 1);
	const SharedPtr<TestObject> other = new TestObject("other");
	const TestObject absent("absent");

	const std::set<SharedPtr<TestObject>, std::less<>> objects{derived, other, derived};
	assertTrue (objects.size() == 2);
	assertTrue (objects.contains(derived));
	assertTrue (objects.contains(derived.get()));
	assertTrue (objects.contains(other.get()));
	assertTrue (!objects.contains(&absent));
	assertTrue (derived.referenceCount() == 2);
}


void SharedPtrTest::testArrayAccess()
{
	using IntArray = SharedPtr<int, ReferenceCounter, ReleaseArrayPolicy<int>>;

	static_assert(HasElementAccess<IntArray>);
	static_assert(!HasElementAccess<SharedPtr<int>>);
	static_assert(std::same_as<decltype(std::declval<const IntArray&>()[0]), const int&>);

	IntArray numbers = Poco::makeSharedArray<int>(3);
	numbers[0] = 1;
	numbers[2] = 9;
	const IntArray constNumbers = numbers;
	assertTrue (constNumbers[0] == 1);
	assertTrue (constNumbers[2] == 9);
	assertTrue (&numbers[2] == numbers.get() + 2);

	numbers = nullptr;
	try
	{
		numbers[0] = 1;
		fail ("must throw NullPointerException");
	}
	catch (NullPointerException&)
	{
	}

	const IntArray empty;
	try
	{
		assertTrue (empty[0] == 0);
		fail ("must throw NullPointerException");
	}
	catch (NullPointerException&)
	{
	}
}


void SharedPtrTest::setUp()
{
}


void SharedPtrTest::tearDown()
{
}


CppUnit::Test* SharedPtrTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SharedPtrTest");

	CppUnit_addTest(pSuite, SharedPtrTest, testSharedPtr);
	CppUnit_addTest(pSuite, SharedPtrTest, testImplicitCast);
	CppUnit_addTest(pSuite, SharedPtrTest, testExplicitCast);
	CppUnit_addTest(pSuite, SharedPtrTest, testSelfMoveAssign);
	CppUnit_addTest(pSuite, SharedPtrTest, testMoveAssignFromOwnedPointer);
	CppUnit_addTest(pSuite, SharedPtrTest, testConvertsFromDerivedOnly);
	CppUnit_addTest(pSuite, SharedPtrTest, testDerivedToBase);
	CppUnit_addTest(pSuite, SharedPtrTest, testDerivedToSecondBase);
	CppUnit_addTest(pSuite, SharedPtrTest, testOtherReleasePolicy);
	CppUnit_addTest(pSuite, SharedPtrTest, testCastReferenceCount);
	CppUnit_addTest(pSuite, SharedPtrTest, testForwardDeclared);
	CppUnit_addTest(pSuite, SharedPtrTest, testConvertsToBoolOnlyExplicitly);
	CppUnit_addTest(pSuite, SharedPtrTest, testRejectsAutoPtr);
	CppUnit_addTest(pSuite, SharedPtrTest, testComparisonOperands);
	CppUnit_addTest(pSuite, SharedPtrTest, testOrderedSetLookup);
	CppUnit_addTest(pSuite, SharedPtrTest, testArrayAccess);

	return pSuite;
}
