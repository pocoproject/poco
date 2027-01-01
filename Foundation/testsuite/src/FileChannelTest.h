//
// FileChannelTest.h
//
// Definition of the FileChannelTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FileChannelTest_INCLUDED
#define FileChannelTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FileChannelTest: public CppUnit::TestCase
{
public:
	enum class TimeRotation
	{
		DAY_HOUR_MIN = 0,
		HOUR_MIN,
		MIN
	};

	using enum TimeRotation;

	explicit FileChannelTest(const std::string& name);
	~FileChannelTest() override;

	void testRotateNever();
	void testFlushing();
	void testOpenCalledByLog();
	void testPurgeStrategyReplacedDuringPurge();
	void testConcurrentOpenClose();
	void testPathWhileSetPath();
	void testRotateBySize();
	void testRotateBySizeUnits();
	void testRotationOverflow();
	void testRotateByAge();
	void testRotateAtTimeDayUTC();
	void testRotateAtTimeDayLocal();
	void testRotateAtTimeHourUTC();
	void testRotateAtTimeHourLocal();
	void testRotateAtTimeMinUTC();
	void testRotateAtTimeMinLocal();
	void testRotateAtTimeDaily();
		/// Checks both sides of a daily deadline.
	void testRotateAtTimeAfterClockJump();
		/// Checks that missed deadlines cause a single rotation.
	void testRotateAtTimeAfterClockJumpBack();
		/// Checks that the clock going back does not stop the rotation.
	void testRotateAtTimeAcrossOffsetChange();
		/// Checks local rotation times across a change of the UTC offset.
	void testRotateByAgeAfterClockJumpBack();
		/// Checks that a file with a future creation date is rotated at once.
	void testPurgeByAgeAfterClockJumpBack();
		/// Checks that a future modification time does not stop the purge.
	void testRotateByAgeCreationDate();
		/// Checks the four-digit year of the creation date and reading both formats.
	void testPurgeByCountAfterClockJumpBack();
		/// Checks that purge by count keeps the newest number archives after the clock goes back.
	void testPurgeByCountByTimestampAfterClockJumpBack();
		/// Checks that purge by count keeps the newest timestamp archives after the clock goes back.
	void testPurgeByCountSameTime();
		/// Checks that of files with the same time the highest numbers are purged.
	void testRotateAtTimeInvalid();
	void testRotateAtTimeTypes();
		/// Checks which time and clock types the strategy takes.
	void testRotateByStrategy();
	void testArchive();
	void testArchiveByStrategy();
	void testArchiveByTimestampSameTime();
		/// Checks that the log file is archived when an archive with its timestamp exists.
	void testCompress();
	void testCompressedRotation();
	void testPurgeAge();
	void testPurgeCount();
	void testWrongPurgeOption();
	void testPurgeByStrategy();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
		template <class DT> void checkRotateAtTimeAfterClockJump();
		template <class DT> void checkRotateAtTimeAfterClockJumpBack();
		template <class D> std::string rotation(TimeRotation rtype) const;
		void remove(const std::string& baseName);
		std::string filename() const;

		void purgeAge(const std::string& purgeAge);
		void noPurgeAge(const std::string& purgeAge);
		void purgeCount(const std::string& pc);
		void noPurgeCount(const std::string& pc);
};


#endif // FileChannelTest_INCLUDED
