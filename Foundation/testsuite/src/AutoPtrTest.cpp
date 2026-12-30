//
// AutoPtrTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "AutoPtrTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Exception.h"
#include <atomic>
#include <concepts>
#include <type_traits>
#include <utility>


using Poco::AutoPtr;
using Poco::makeAuto;
using Poco::NullPointerException;


namespace
{
	class TestObj
	{
	public:
		TestObj(): _rc(1)
		{
			++_count;
		}

		explicit TestObj(int value): _rc(1)
		{
		}

		TestObj(int value1, const std::string& value2): _rc(1)
		{
		}

		void duplicate()
		{
			++_rc;
		}

		void release()
		{
			if (--_rc == 0)
				delete this;
		}

		int rc() const
		{
			return _rc;
		}

		static int count()
		{
			return _count;
		}

	protected:
		~TestObj()
		{
			--_count;
		}

	private:
		std::atomic<int> _rc;
		static int _count;
	};

	int TestObj::_count = 0;

	class Node: public Poco::RefCountedObject
		/// Owns the next node and counts the live nodes.
	{
	public:
		Node();

		void setNext(const AutoPtr<Node>& pNext);
		[[nodiscard]] const Node* next() const;

		static void moveToNext(AutoPtr<Node>& pHead);
			/// Move-assigns the next node of pHead to pHead.

		static int count();

	protected:
		~Node() override;

	private:
		AutoPtr<Node> _pNext;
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


	void Node::setNext(const AutoPtr<Node>& pNext)
	{
		_pNext = pNext;
	}


	const Node* Node::next() const
	{
		return _pNext.get();
	}


	void Node::moveToNext(AutoPtr<Node>& pHead)
	{
		pHead = std::move(pHead->_pNext);
	}


	int Node::count()
	{
		return _count;
	}

	class Base: public Poco::RefCountedObject
		/// Counts the live objects.
	{
	public:
		Base();

		[[nodiscard]] static int count();

	protected:
		~Base() override;

	private:
		static int _count;
	};

	int Base::_count = 0;


	Base::Base()
	{
		++_count;
	}


	Base::~Base()
	{
		--_count;
	}


	int Base::count()
	{
		return _count;
	}


	class Derived: public Base
	{
	};

	class OtherBase
	{
	public:
		virtual ~OtherBase() = default;
	};

	class DerivedFromTwo: public OtherBase, public Base
		/// Its Base does not begin at the address of the object.
	{
	};

	class PrivatelyDerived: private Base
	{
	};

	class Unrelated: public Poco::RefCountedObject
	{
	};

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

		[[nodiscard]] const AutoPtr<ForwardDeclared>& object() const;

	private:
		AutoPtr<ForwardDeclared> _pObject;
	};

	class ForwardDeclared: public Base
	{
	};


	ForwardOwner::ForwardOwner(): _pObject(new ForwardDeclared)
	{
	}


	ForwardOwner::~ForwardOwner() = default;


	const AutoPtr<ForwardDeclared>& ForwardOwner::object() const
	{
		return _pObject;
	}


	template <typename P, typename Q>
	concept AcceptsInAssign = requires (P& target, const Q& source) { target.assign(source); };
		/// The member function assign() of P accepts a Q.

	template <typename P, typename Q>
	concept AcceptsInReset = requires (P& target, const Q& source) { target.reset(source); };
		/// The member function reset() of P accepts a Q.


	[[nodiscard]] bool selectsBase(AutoPtr<Base>)
	{
		return true;
	}


	[[nodiscard]] bool selectsBase(AutoPtr<Unrelated>)
	{
		return false;
	}
}


AutoPtrTest::AutoPtrTest(const std::string& name): CppUnit::TestCase(name)
{
}


AutoPtrTest::~AutoPtrTest() = default;


void AutoPtrTest::testAutoPtr()
{
	{
		AutoPtr<TestObj> ptr = new TestObj;
		assertTrue (ptr->rc() == 1);
		AutoPtr<TestObj> ptr2 = ptr;
		assertTrue (ptr->rc() == 2);
		ptr2 = new TestObj;
		assertTrue (ptr->rc() == 1);
		AutoPtr<TestObj> ptr3;
		ptr3 = ptr2;
		assertTrue (ptr2->rc() == 2);
		ptr3 = new TestObj;
		assertTrue (ptr2->rc() == 1);
		ptr3 = ptr2;
		assertTrue (ptr2->rc() == 2);
		assertTrue (TestObj::count() > 0);

		AutoPtr<TestObj> ptr4 = std::move(ptr);
		assertTrue (ptr4->rc() == 1);
		assertTrue (ptr.isNull());

		ptr3 = std::move(ptr4);
		assertTrue (ptr4.isNull());
		assertTrue (ptr3->rc() == 1);
	}
	assertTrue (TestObj::count() == 0);
}


void AutoPtrTest::testOps()
{
	AutoPtr<TestObj> ptr1;
	assertNull(ptr1.get());
	TestObj* pTO1 = new TestObj;
	TestObj* pTO2 = new TestObj;
	if (pTO2 < pTO1)
	{
		TestObj* pTmp = pTO1;
		pTO1 = pTO2;
		pTO2 = pTmp;
	}
	assertTrue (pTO1 < pTO2);
	ptr1 = pTO1;
	AutoPtr<TestObj> ptr2 = pTO2;
	AutoPtr<TestObj> ptr3 = ptr1;
	AutoPtr<TestObj> ptr4;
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

	ptr1 = pTO1;
	ptr2 = pTO2;
	ptr1.swap(ptr2);
	assertTrue (ptr2.get() == pTO1);
	assertTrue (ptr1.get() == pTO2);

	try
	{
		assertTrue (ptr4->rc() > 0);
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

	assertTrue (!(ptr1 == nullptr));
	assertTrue (!(!ptr1));	// operator !
	ptr1 = nullptr;
	assertTrue (ptr1 == nullptr);
	assertTrue (!ptr1);	// operator !

	assertTrue (ptr1 == nullptr);
	assertTrue (ptr2 != nullptr);
}


void AutoPtrTest::testMakeAuto()
{
	AutoPtr<TestObj> ptr = makeAuto<TestObj>();
	assertTrue (ptr->rc() == 1);

	ptr = makeAuto<TestObj>(42);
	assertTrue (ptr->rc() == 1);

	ptr = makeAuto<TestObj>(42, "fortytwo");
	assertTrue (ptr->rc() == 1);
}


void AutoPtrTest::testSelfMoveAssign()
{
	const int count = TestObj::count();
	{
		AutoPtr<TestObj> ptr = new TestObj;
		TestObj* pObj = ptr.get();
		AutoPtr<TestObj>& self = ptr;
		ptr = std::move(self);
		assertTrue (ptr.get() == pObj);
		assertTrue (ptr->rc() == 1);
		assertTrue (TestObj::count() == count + 1);
	}
	assertTrue (TestObj::count() == count);
}


void AutoPtrTest::testMoveAssignFromOwnedPointer()
{
	{
		AutoPtr<Node> head = new Node;
		head->setNext(new Node);
		const Node* pSecond = head->next();
		Node::moveToNext(head);
		assertTrue (head.get() == pSecond);
		assertTrue (Node::count() == 1);
		assertTrue (head->next() == nullptr);
	}
	assertTrue (Node::count() == 0);
}


void AutoPtrTest::testConvertsFromDerivedOnly()
{
	static_assert(std::convertible_to<AutoPtr<Derived>, AutoPtr<Base>>);
	static_assert(std::convertible_to<AutoPtr<DerivedFromTwo>, AutoPtr<Base>>);
	static_assert(!std::convertible_to<AutoPtr<Unrelated>, AutoPtr<Base>>);
	static_assert(!std::convertible_to<AutoPtr<PrivatelyDerived>, AutoPtr<Base>>);
	static_assert(!std::convertible_to<AutoPtr<Base>, AutoPtr<Derived>>);

	// std::assignable_from is false also without the constraint: it requires a common reference.
	static_assert(std::is_assignable_v<AutoPtr<Base>&, AutoPtr<Derived>>);
	static_assert(!std::is_assignable_v<AutoPtr<Base>&, AutoPtr<Unrelated>>);
	static_assert(!std::is_assignable_v<AutoPtr<Base>&, AutoPtr<PrivatelyDerived>>);

	static_assert(AcceptsInAssign<AutoPtr<Base>, AutoPtr<Derived>>);
	static_assert(!AcceptsInAssign<AutoPtr<Base>, AutoPtr<Unrelated>>);
	static_assert(!AcceptsInAssign<AutoPtr<Base>, AutoPtr<PrivatelyDerived>>);

	static_assert(AcceptsInReset<AutoPtr<Base>, AutoPtr<Derived>>);
	static_assert(!AcceptsInReset<AutoPtr<Base>, AutoPtr<Unrelated>>);
	static_assert(!AcceptsInReset<AutoPtr<Base>, AutoPtr<PrivatelyDerived>>);

	assertTrue (selectsBase(AutoPtr<Derived>(new Derived)));
	assertTrue (!selectsBase(AutoPtr<Unrelated>(new Unrelated)));
	assertTrue (Base::count() == 0);
}


void AutoPtrTest::testDerivedToBase()
{
	{
		const AutoPtr<Derived> derived = new Derived;
		const AutoPtr<Base> constructed = derived;
		assertTrue (constructed == derived.get());
		assertTrue (constructed != nullptr);
		assertTrue (derived->referenceCount() == 2);

		AutoPtr<Base> assigned = new Base;
		assigned = derived;
		assertTrue (assigned == constructed);
		assertTrue (derived->referenceCount() == 3);

		AutoPtr<Base> other = new Base;
		other.assign(derived);
		assertTrue (other == derived.get());
		assertTrue (derived->referenceCount() == 4);

		other = new Base;
		assertTrue (other != derived.get());
		assertTrue (other->referenceCount() == 1);
		assertTrue (derived->referenceCount() == 3);

		other.reset(derived);
		assertTrue (other == derived.get());
		assertTrue (derived->referenceCount() == 4);
		assertTrue (Base::count() == 1);

		other = nullptr;
		assertTrue (other.isNull());
		assertTrue (derived->referenceCount() == 3);

		other = AutoPtr<Derived>(new Derived);
		assertTrue (other->referenceCount() == 1);
		assertTrue (Base::count() == 2);

		const AutoPtr<Base> fromTemporary = AutoPtr<Derived>(new Derived);
		assertTrue (fromTemporary->referenceCount() == 1);

		const AutoPtr<Base> fromEmpty = AutoPtr<Derived>();
		assertTrue (fromEmpty.isNull());
	}
	assertTrue (Base::count() == 0);
}


void AutoPtrTest::testDerivedToSecondBase()
{
	{
		AutoPtr<DerivedFromTwo> derived = new DerivedFromTwo;
		const AutoPtr<Base> constructed = derived;
		AutoPtr<Base> assigned;
		assigned = derived;
		assertTrue (static_cast<const void*>(constructed.get()) != static_cast<const void*>(derived.get()));
		assertTrue (constructed == derived.get());
		assertTrue (assigned == derived.get());
		assertTrue (constructed->referenceCount() == 3);

		derived = nullptr;
		assigned = nullptr;
		assertTrue (constructed->referenceCount() == 1);
		assertTrue (Base::count() == 1);
	}
	assertTrue (Base::count() == 0);
}


void AutoPtrTest::testCast()
{
	{
		AutoPtr<Base> base = new Derived;
		const AutoPtr<Derived> derived = base.cast<Derived>();
		assertTrue (base == derived.get());
		assertTrue (base->referenceCount() == 2);

		const AutoPtr<Derived> unsafe = base.unsafeCast<Derived>();
		assertTrue (base == unsafe.get());
		assertTrue (base->referenceCount() == 3);

		base = new Base;
		assertTrue (base.cast<Derived>().isNull());
		assertTrue (base->referenceCount() == 1);
		assertTrue (derived->referenceCount() == 2);
	}
	assertTrue (Base::count() == 0);
}


void AutoPtrTest::testForwardDeclared()
{
	{
		const ForwardOwner owner;
		assertTrue (owner.object()->referenceCount() == 1);
		const AutoPtr<Base> base = owner.object();
		assertTrue (base->referenceCount() == 2);
	}
	assertTrue (Base::count() == 0);
}


void AutoPtrTest::setUp()
{
}


void AutoPtrTest::tearDown()
{
}


CppUnit::Test* AutoPtrTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("AutoPtrTest");

	CppUnit_addTest(pSuite, AutoPtrTest, testAutoPtr);
	CppUnit_addTest(pSuite, AutoPtrTest, testOps);
	CppUnit_addTest(pSuite, AutoPtrTest, testMakeAuto);
	CppUnit_addTest(pSuite, AutoPtrTest, testSelfMoveAssign);
	CppUnit_addTest(pSuite, AutoPtrTest, testMoveAssignFromOwnedPointer);
	CppUnit_addTest(pSuite, AutoPtrTest, testConvertsFromDerivedOnly);
	CppUnit_addTest(pSuite, AutoPtrTest, testDerivedToBase);
	CppUnit_addTest(pSuite, AutoPtrTest, testDerivedToSecondBase);
	CppUnit_addTest(pSuite, AutoPtrTest, testCast);
	CppUnit_addTest(pSuite, AutoPtrTest, testForwardDeclared);

	return pSuite;
}
