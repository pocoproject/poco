//
// DirectoryWatcherTest.h
//
// Definition of the DirectoryWatcherTest class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DirectoryWatcherTest_INCLUDED
#define DirectoryWatcherTest_INCLUDED


#include "Poco/Foundation.h"


#ifndef POCO_NO_INOTIFY


#include "Poco/DirectoryWatcher.h"
#include "Poco/Path.h"
#include "Poco/Mutex.h"
#include "Poco/Event.h"
#include "CppUnit/TestCase.h"


class DirectoryWatcherTest: public CppUnit::TestCase
{
public:
	explicit DirectoryWatcherTest(const std::string& name);
	~DirectoryWatcherTest() override;

	void testAdded();
	void testRemoved();
	void testModified();
	void testMoved();
	void testSuspend();
	void testResume();
	void testSuspendMultipleTimes();
	void testDerivedConstructor();
	void testReportsAfterFilesDeletedDuringScan();
	void testForceScan();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	void onItemAdded(const Poco::DirectoryWatcher::DirectoryEvent& ev);
	void onItemRemoved(const Poco::DirectoryWatcher::DirectoryEvent& ev);
	void onItemModified(const Poco::DirectoryWatcher::DirectoryEvent& ev);
	void onItemMovedFrom(const Poco::DirectoryWatcher::DirectoryEvent& ev);
	void onItemMovedTo(const Poco::DirectoryWatcher::DirectoryEvent& ev);
	void onError(const Poco::Exception& exc);

	Poco::Path path() const;
	[[nodiscard]] bool reportsAddedFile(const std::string& prefix);
		/// Creates files named prefix0, prefix1, ... until the watcher reports
		/// one of them as added. A native watcher misses the files created
		/// before it has been set up, so one file is not enough.

private:
	struct DirEvent
	{
		Poco::DirectoryWatcher::DirectoryEventType type;
		std::string callback;
		std::string path;
	};
	std::vector<DirEvent> _events;
	bool _error = false;
	Poco::Mutex _mutex;
	Poco::Event _itemAdded;
};


#endif // POCO_NO_INOTIFY


#endif // DirectoryWatcherTest_INCLUDED


