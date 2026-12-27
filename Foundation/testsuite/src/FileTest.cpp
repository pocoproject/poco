//
// FileTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "FileTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Path.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/Environment.h"
#include "Poco/Event.h"
#include <fstream>
#include <iterator>
#include <set>
#include <atomic>
#include <vector>
#include <thread>
#include <chrono>
#include <concepts>
#if defined(POCO_OS_FAMILY_UNIX)
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#if !defined(POCO_VXWORKS)
#include <dirent.h>
#include <sys/statvfs.h>
#endif
#if POCO_OS == POCO_OS_LINUX
#include <sys/xattr.h>
#elif POCO_OS == POCO_OS_MAC_OS_X
#include <sys/acl.h>
#endif
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
#include <direct.h>
#endif

using Poco::File;
using Poco::TemporaryFile;
using Poco::Path;
using Poco::Exception;
using Poco::PathSyntaxException;
using Poco::Timestamp;
using Poco::Thread;


namespace
{
	template <typename F>
	bool throwsPathSyntaxException(const F& func)
		/// Returns true if calling func throws a PathSyntaxException.
	{
		try
		{
			func();
		}
		catch (PathSyntaxException&)
		{
			return true;
		}
		return false;
	}
}


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
namespace {


bool kernelGrants(const std::string& path, int what)
	/// Asks the kernel the question canRead()/canWrite()/canExecute() answer.
	/// faccessat(AT_EACCESS) checks the effective IDs like the implementation;
	/// plain access(2) would check the real IDs instead.
{
#if defined(AT_EACCESS)
	return ::faccessat(AT_FDCWD, path.c_str(), what, AT_EACCESS) == 0;
#else
	return ::access(path.c_str(), what) == 0;
#endif
}


bool hasExtendedAcl(const std::string& path)
	/// The kernel honors ACLs, the mode-bit model cannot, so ACL-carrying files
	/// are unusable as comparison fixtures.
{
#if POCO_OS == POCO_OS_LINUX
	return ::getxattr(path.c_str(), "system.posix_acl_access", nullptr, 0) >= 0;
#elif POCO_OS == POCO_OS_MAC_OS_X
	acl_t acl = ::acl_get_file(path.c_str(), ACL_TYPE_EXTENDED);
	if (acl != nullptr)
	{
		::acl_free(acl);
		return true;
	}
	return false;
#else
	return false;
#endif
}


bool comparableFixture(const std::string& path, struct stat& st)
	/// A fixture usable for kernel comparison: a regular, ACL-free file owned by
	/// another user. Only such a file reaches the non-owner branches of the
	/// permission checks -- for a file the caller owns, the owner branch answers
	/// first, and a test cannot create a file owned by someone else without
	/// privilege.
{
	if (::lstat(path.c_str(), &st) != 0) return false;
	if (!S_ISREG(st.st_mode)) return false;
	if (st.st_uid == ::geteuid()) return false;
	return !hasExtendedAcl(path);
}


gid_t findSupplementaryGroup()
	/// Returns a supplementary group of the effective user other than the
	/// effective GID, or 0 when there is none (0 doubles as the not-found
	/// sentinel, which is safe: testing membership of gid 0 is uninteresting).
{
	int count = ::getgroups(0, nullptr);
	if (count <= 0) return 0;

	std::vector<gid_t> groups(count);
	count = ::getgroups(count, groups.data());

	for (int i = 0; i < count; ++i)
	{
		if (groups[i] != ::getegid() && groups[i] != 0) return groups[i];
	}
	return 0;
}


std::string findUnownedFileInGroup(gid_t group)
	/// Best-effort search for a comparison fixture whose group is group and whose
	/// group bits differ from its other bits for read or write: only such a mode
	/// makes the permission checks consult group membership at all (equal bits
	/// short-circuit). Returns an empty string when the machine has none.
{
	static const char* dirs[] = { "/var/log", "/usr/bin", "/usr/sbin", "/etc", "/usr/lib" };

	for (const char* dirName: dirs)
	{
		DIR* dir = ::opendir(dirName);
		if (dir == nullptr) continue;

		int examined = 0;
		struct dirent* entry;
		while ((entry = ::readdir(dir)) != nullptr && examined < 512)
		{
			++examined;
			const std::string path = std::string(dirName) + "/" + entry->d_name;

			struct stat st;
			if (!comparableFixture(path, st)) continue;
			if (st.st_gid != group) continue;
			const bool rAsym = ((st.st_mode & S_IRGRP) != 0) != ((st.st_mode & S_IROTH) != 0);
			const bool wAsym = ((st.st_mode & S_IWGRP) != 0) != ((st.st_mode & S_IWOTH) != 0);
			if (!rAsym && !wAsym) continue;

			::closedir(dir);
			return path;
		}
		::closedir(dir);
	}
	return std::string();
}


} // namespace
#endif


FileTest::FileTest(const std::string& name): CppUnit::TestCase(name)
{
}


FileTest::~FileTest() = default;


void FileTest::testFileAttributes1()
{
	File f("testfile.dat");
	assertTrue (!f.exists());

	assertFalse (f.canRead());
	assertFalse (f.canWrite());
	assertFalse (f.isFile());
	assertFalse (f.isDirectory());
	assertFalse (f.isLink());
	assertFalse (f.isDevice());
	assertFalse (f.isHidden());

	try
	{
		static_cast<void>(f.created());
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		static_cast<void>(f.getLastModified());
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		Timestamp ts;
		f.setLastModified(ts);
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		static_cast<void>(f.getSize());
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.setSize(0);
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.setWriteable();
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.setReadOnly();
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.copyTo("copy.dat");
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.moveTo("copy.dat");
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.renameTo("copy.dat");
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}

	try
	{
		f.remove();
		failmsg("file does not exist - must throw exception");
	}
	catch (Exception&)
	{
	}
}


void FileTest::testCreateFile()
{
	File f("testfile.dat");
	bool created = f.createFile();
	assertTrue (created);
	assertTrue (!f.isHidden());
	created = f.createFile();
	assertTrue (!created);
}


void FileTest::testCreateFileOwnerOnly()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The umask of the process is cleared, because it would hide the
	// permissions the file is created with.
	struct ClearedUMask
	{
		ClearedUMask(): _saved(::umask(0)) {}
		~ClearedUMask() { ::umask(_saved); }
		mode_t _saved;
	};

	const ClearedUMask clearedUMask;
	File f("testfile-owner-only.dat");
	if (f.exists()) f.remove();
	assertTrue (f.createFile(true));
	struct stat st {};
	assertTrue (::stat(f.path().c_str(), &st) == 0);
	assertTrue ((st.st_mode & 07777) == (S_IRUSR | S_IWUSR));
	assertTrue (!f.createFile(true));
	f.remove();
#endif
}


void FileTest::testExists()
{
	assertFalse (File("").exists());
	{
		File f("testfile.dat");
		assertTrue (f.createFile());
		assertTrue (f.exists());
		assertFalse (f.canExecute());
	}

	{
		File f("/testfile.dat");
		assertFalse (f.exists());
		assertFalse (f.canExecute());
	}

	{
#if defined(POCO_OS_FAMILY_UNIX)
		File f("echo");
		File f2("/dev/null");
#elif defined(POCO_OS_FAMILY_WINDOWS)
		std::string buffer(MAX_PATH, 0);
		UINT r = GetSystemDirectoryA(buffer.data(), static_cast<UINT>(buffer.size()));
		if (r)
		{
			buffer.resize(r);
			Path p(buffer);
			p.makeDirectory().makeAbsolute().makeParent();
			buffer = p.toString();
			buffer.append("win.ini");
		}
		else
		{
			buffer = R"(c:\windows\win.ini)";
		}
		File f("cmd.exe");
		File f2(buffer);

		File f3("cmd");
		assertTrue (f3.canExecute());
		File f4("cmd-nonexistent");
		assertFalse (f4.canExecute());
#endif
		assertFalse (f.exists());
		assertFalse (f.getExecutablePath().empty());
		assertTrue (f.canExecute());

		assertTrue (f2.exists());
		assertFalse (f2.canExecute());
	}
}


void FileTest::testFileAttributes2()
{
	TemporaryFile f;
	bool created = f.createFile();
	Timestamp ts;
	assertTrue (created);

	assertTrue (f.exists());
	assertTrue (f.canRead());
	assertTrue (f.canWrite());
	assertTrue (f.isFile());
	assertTrue (!f.isDirectory());
	Timestamp tsc = f.created();
	Timestamp tsm = f.getLastModified();
	assertTrue (tsc - ts >= -2000000 && tsc - ts <= 2000000);
	assertTrue (tsm - ts >= -2000000 && tsm - ts <= 2000000);

	f.setWriteable(false);
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	// Root writes regardless of the mode bits, so the read-only expectation
	// only holds for ordinary users.
	if (::geteuid() != 0)
		assertTrue (!f.canWrite());
#else
	assertTrue (!f.canWrite());
#endif
	assertTrue (f.canRead());

	f.setReadOnly(false);
	assertTrue (f.canWrite());
	assertTrue (f.canRead());

	ts = Timestamp::fromEpochTime(1000000);
	f.setLastModified(ts);
	assertTrue (f.getLastModified() == ts);
}


void FileTest::testFileAttributes3()
{
#if defined(POCO_OS_FAMILY_UNIX)
#if POCO_OS==POCO_OS_CYGWIN
	File f("/dev/tty");
#else
	File f("/dev/null");
#endif
#elif defined(POCO_OS_FAMILY_WINDOWS)
	File f("CON");
#endif

	assertTrue (f.isDevice());
	assertTrue (!f.isFile());
	assertTrue (!f.isDirectory());
}


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
void FileTest::testPermissionsMatchAccess()
{
	// faccessat(AT_EACCESS) is the kernel answering exactly the question
	// canRead(), canWrite() and canExecute() ask, so the test compares each
	// result against it. Every mode below is asserted in whichever direction the
	// kernel decides, so both a wrongly granted and a wrongly denied permission
	// fail here.
	//
	// Root is excluded from the whole test: the mode model cannot see capability
	// restrictions (containers without CAP_DAC_OVERRIDE), fakeroot fakes
	// geteuid() without fooling the kernel, and root X_OK semantics are
	// platform-defined.
	if (::geteuid() == 0) return;

	TemporaryFile tf;
	assertTrue (tf.createFile());
	const std::string path = tf.path();

	// On a noexec mount the kernel denies X_OK regardless of the mode bits,
	// so the X_OK comparison is only meaningful when the kernel can grant it.
	assertTrue (::chmod(path.c_str(), 0700) == 0);
	const bool execComparable = kernelGrants(path, X_OK);

	static const mode_t modes[] =
	{
		0000, 0400, 0200, 0100, 0040, 0020, 0010, 0004, 0002, 0001,
		0600, 0060, 0006, 0604, 0640, 0064, 0046, 0620, 0602, 0700, 0644, 0755
	};

	for (mode_t mode: modes)
	{
		assertTrue (::chmod(path.c_str(), mode) == 0);

		File f(path);
		loop_1_assert (mode, kernelGrants(path, R_OK) == f.canRead());
		loop_1_assert (mode, kernelGrants(path, W_OK) == f.canWrite());
		if (execComparable)
			loop_1_assert (mode, kernelGrants(path, X_OK) == f.canExecute());
	}

	// Restore something deletable for TemporaryFile's cleanup.
	::chmod(path.c_str(), 0600);

	// Non-owned fixtures reach the non-owner branches. Well-known system files
	// cover the group/other classes deterministically where they exist; the
	// search below additionally looks for a file with asymmetric group/other
	// bits whose group the caller holds, which drives the membership query
	// itself. Whatever the machine cannot supply is skipped rather than faked.
	static const char* wellKnown[] =
	{
		"/etc/passwd", "/etc/sudoers", "/etc/shadow", "/etc/master.passwd", "/var/log/syslog"
	};

	for (std::size_t i = 0; i < std::size(wellKnown); ++i)
	{
		const std::string p(wellKnown[i]);
		struct stat st;
		if (!comparableFixture(p, st)) continue;

		File f(p);
		loop_1_assert (static_cast<int>(i), kernelGrants(p, R_OK) == f.canRead());
		loop_1_assert (static_cast<int>(i), kernelGrants(p, W_OK) == f.canWrite());
	}

	const gid_t group = findSupplementaryGroup();
	if (group == 0) return;

	const std::string unowned = findUnownedFileInGroup(group);
	if (unowned.empty()) return;

	File f(unowned);
	assertTrue (kernelGrants(unowned, R_OK) == f.canRead());
	assertTrue (kernelGrants(unowned, W_OK) == f.canWrite());
}
#endif


void FileTest::testCompare()
{
	File f1("abc.txt");
	File f2("def.txt");
	File f3("abc.txt");

	assertTrue (f1 == f3);
	assertTrue (!(f1 == f2));
	assertTrue (f1 != f2);
	assertTrue (!(f1 != f3));
	assertTrue (!(f1 == f2));
	assertTrue (f1 < f2);
	assertTrue (f1 <= f2);
	assertTrue (!(f2 < f1));
	assertTrue (!(f2 <= f1));
	assertTrue (f2 > f1);
	assertTrue (f2 >= f1);
	assertTrue (!(f1 > f2));
	assertTrue (!(f1 >= f2));

	assertTrue (f1 <= f3);
	assertTrue (f1 >= f3);
}


void FileTest::testRootDir()
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	File f1("/");
	File f2("c:/");
	File f3("c:\\");
	File f4("\\");
	File f5("c:");
	File f6("\\\\?\\c:");
	File f7("\\\\?\\c:\\");

	assertTrue (f1.exists());
	assertTrue (f2.exists());
	assertTrue (f3.exists());
	assertTrue (f4.exists());
	assertTrue (f5.exists());
	assertTrue (f6.exists());
	assertTrue (f7.exists());
#else
	File f1("/");
	assertTrue (f1.exists());
#endif
}


void FileTest::testSwap()
{
	File f1("abc.txt");
	File f2("def.txt");
	f1.swap(f2);
	assertTrue (f1.path() == "def.txt");
	assertTrue (f2.path() == "abc.txt");
}


void FileTest::testSize()
{
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();
	File f("testfile.dat");
	assertTrue (f.getSize() > 0);
	f.setSize(0);
	assertTrue (f.getSize() == 0);
}


void FileTest::testTotalSpace()
{
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	const std::string path = Path::temp();
	struct statvfs stats{};
	assertTrue (::statvfs(path.c_str(), &stats) == 0);
	const File::FileSize expected = static_cast<File::FileSize>(stats.f_blocks) * stats.f_frsize;
	const File::FileSize total = File(path).totalSpace();
	// The size of a ZFS data set changes while other data sets of the pool are written.
	assertTrue (total >= expected - expected / 100 && total <= expected + expected / 100);
#endif
}


void FileTest::testDirectory()
{
	File d("testdir");
	try
	{
		d.remove(true);
	}
	catch (...)
	{
	}
	TemporaryFile::registerForDeletion("testdir");

	bool created = d.createDirectory();
	assertTrue (created);
	assertTrue (d.isDirectory());
	assertTrue (!d.isFile());
	std::vector<std::string> files;
	d.list(files);
	assertTrue (files.empty());

	File f(Path("testdir/file1", Path::PATH_UNIX));
	assertTrue (f.createFile());
	f = Path("testdir/file2", Path::PATH_UNIX);
	assertTrue (f.createFile());
	f = Path("testdir/file3", Path::PATH_UNIX);
	assertTrue (f.createFile());

	d.list(files);
	assertTrue (files.size() == 3);

	std::set<std::string> fs;
	fs.insert(files.begin(), files.end());
	assertTrue (fs.contains("file1"));
	assertTrue (fs.contains("file2"));
	assertTrue (fs.contains("file3"));

	File dd(Path("testdir/testdir2/testdir3", Path::PATH_UNIX));
	dd.createDirectories();
	assertTrue (dd.exists());
	assertTrue (dd.isDirectory());

	File ddd(Path("testdir/testdirB/testdirC/testdirD", Path::PATH_UNIX));
	ddd.createDirectories();
	assertTrue (ddd.exists());
	assertTrue (ddd.isDirectory());

	d.remove(true);
}


void FileTest::testCreateDirectoryExisting()
{
	File d("testcreatedir");
	if (d.exists()) d.remove(true);
	TemporaryFile::registerForDeletion(d.path());

	assertTrue (d.createDirectory());
	assertFalse (d.createDirectory());

	File f(Path(Path(d.path()), "file"));
	assertTrue (f.createFile());
	try
	{
		static_cast<void>(f.createDirectory());
		failmsg("a regular file at the path - must throw FileExistsException");
	}
	catch (Poco::FileExistsException&)
	{
	}

	d.remove(true);
}


void FileTest::testCreateDirectoryConcurrent()
{
	// The defect shows only when the threads run in parallel on several CPUs;
	// on one CPU the test can pass without the fix.
	constexpr int THREAD_COUNT = 8;
	constexpr int DIRECTORY_COUNT = 200;

	File root("testcreatedirconcurrent");
	if (root.exists()) root.remove(true);
	TemporaryFile::registerForDeletion(root.path());
	root.createDirectories();

	std::vector<std::string> paths;
	paths.reserve(DIRECTORY_COUNT);
	for (int i = 0; i < DIRECTORY_COUNT; ++i)
	{
		paths.push_back(Path(Path(root.path()), "dir" + std::to_string(i)).toString());
	}

	// Every thread creates the same directories in the same order, so that the
	// threads compete for each one.
	std::vector<std::atomic<int>> createdCount(DIRECTORY_COUNT);
	std::vector<std::string> errors(THREAD_COUNT);
	Poco::Event start(Poco::Event::EVENT_MANUALRESET);
	std::vector<std::thread> threads;
	threads.reserve(THREAD_COUNT);
	for (int t = 0; t < THREAD_COUNT; ++t)
	{
		threads.emplace_back([&, t]()
		{
			try
			{
				start.wait();
				for (int i = 0; i < DIRECTORY_COUNT; ++i)
				{
					if (File(paths[i]).createDirectory())
						++createdCount[i];
				}
			}
			catch (const Exception& exc)
			{
				errors[t] = exc.displayText();
			}
		});
	}
	start.set();
	for (auto& thread: threads)
	{
		thread.join();
	}

	for (const auto& error: errors)
	{
		if (!error.empty()) failmsg(error);
	}
	for (int i = 0; i < DIRECTORY_COUNT; ++i)
	{
		assertEqual (1, createdCount[i].load());
		assertTrue (File(paths[i]).isDirectory());
	}

	root.remove(true);
}


void FileTest::testCreateDirectoriesDeep()
{
	constexpr int DEPTH = 3000;

	// The first level below a regular file cannot be created.
	TemporaryFile file;
	assertTrue (file.createFile());
	Path p(file.path());
	p.makeDirectory();
	for (int i = 0; i < DEPTH; ++i)
	{
		p.pushDirectory("d");
	}

	// A recursion per level would exceed this stack.
	bool thrown = false;
	Thread thread;
	thread.setStackSize(128 * 1024);
	thread.startFunc([&p, &thrown]()
	{
		try
		{
			File(p).createDirectories();
		}
		catch (const Poco::FileException&)
		{
			thrown = true;
		}
	});
	thread.join();
	assertTrue (thrown);
}


void FileTest::testCreateDirectoriesExtendedPath()
{
#if defined(_WIN32)
	// Only the levels below the deepest existing one are accessed: the first levels of an extended-length
	// UNC path ("\\?\UNC", "\\?\UNC\localhost") cannot be checked as directories.
	TemporaryFile root;
	root.createDirectories();
	Path p(root.path());
	p.makeAbsolute();
	const std::string local = p.toString();
	const std::string share = "\\\\localhost\\" + local.substr(0, 1) + "$";
	bool shareAvailable = false;
	try
	{
		shareAvailable = File(share).exists();
	}
	catch (const Exception&)
	{
	}
	// The test needs the administrative share of the drive.
	if (shareAvailable)
	{
		const std::string path = "\\\\?\\UNC\\localhost\\" + local.substr(0, 1) + "$" + local.substr(2) + "\\a\\b";
		File(path).createDirectories();
		assertTrue (File(path).isDirectory());
	}
#endif
}


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
void FileTest::testCreateDirectorySymlinkLoop()
{
	// tmpDir removes the links when it goes out of scope, also after a failed assertion.
	TemporaryFile tmpDir;
	tmpDir.createDirectories();
	const std::string a = Path(Path(tmpDir.path()), "a").toString();
	const std::string b = Path(Path(tmpDir.path()), "b").toString();
	File(b).linkTo(a);
	File(a).linkTo(b);

	// stat() fails on the loop, so the EEXIST error of mkdir() is reported.
	try
	{
		static_cast<void>(File(a).createDirectory());
		failmsg("a symbolic link loop at the path - must throw FileExistsException");
	}
	catch (Poco::FileExistsException&)
	{
	}
}
#endif


void FileTest::testCopy()
{
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	TemporaryFile f2;
	f1.setReadOnly().copyTo(f2.path());
	assertTrue (f2.exists());
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	// Root writes regardless of the mode bits, so the read-only expectation
	// only holds for ordinary users.
	if (::geteuid() != 0)
		assertTrue (!f2.canWrite());
#else
	assertTrue (!f2.canWrite());
#endif
	assertTrue (f1.getSize() == f2.getSize());
	f1.setWriteable().remove();
}


void FileTest::testCopyFailIfDestinationFileExists()
{
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	TemporaryFile f2;
	assertTrue (f2.createFile());
	try {
		f1.setReadOnly().copyTo(f2.path(), File::OPT_FAIL_ON_OVERWRITE);
		failmsg("file exist - must throw exception");
	} catch (Exception&) {
	}
	f1.setWriteable().remove();
}


void FileTest::testMove()
{
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	File::FileSize sz = f1.getSize();
	TemporaryFile f2;
	f1.moveTo(f2.path());
	assertTrue (f2.exists());
	assertTrue (f2.getSize() == sz);
	assertTrue (f1.exists());
	assertTrue (f1 == f2);
}


void FileTest::testMoveFailIfDestinationFileExists() {
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	TemporaryFile f2;
	assertTrue (f2.createFile());
	try {
		f1.moveTo(f2.path(), File::OPT_FAIL_ON_OVERWRITE);
		failmsg("file exist - must throw exception");
	} catch (Exception&) {
	}
	f1.setWriteable().remove();
}


void FileTest::testCopyDirectory()
{
	Path pd1("testdir");
	File fd1(pd1);
	try
	{
		fd1.remove(true);
	}
	catch (...)
	{
	}
	fd1.createDirectories();
	Path pd2(pd1, "subdir");
	File fd2(pd2);
	fd2.createDirectories();
	Path pf1(pd1, "testfile1.dat");
	std::ofstream ostr1(pf1.toString().c_str());
	ostr1 << "Hello, world!" << std::endl;
	ostr1.close();
	Path pf2(pd1, "testfile2.dat");
	std::ofstream ostr2(pf2.toString().c_str());
	ostr2 << "Hello, world!" << std::endl;
	ostr2.close();
	Path pf3(pd2, "testfile3.dat");
	std::ofstream ostr3(pf3.toString().c_str());
	ostr3 << "Hello, world!" << std::endl;
	ostr3.close();

	File fd3("testdir2");

	try
	{
		fd3.remove(true);
	}
	catch (...)
	{
	}

	fd1.copyTo("testdir2");

	Path pd1t("testdir2");
	File fd1t(pd1t);
	assertTrue (fd1t.exists());
	assertTrue (fd1t.isDirectory());

	Path pd2t(pd1t, "subdir");
	File fd2t(pd2t);
	assertTrue (fd2t.exists());
	assertTrue (fd2t.isDirectory());

	Path pf1t(pd1t, "testfile1.dat");
	File ff1t(pf1t);
	assertTrue (ff1t.exists());
	assertTrue (ff1t.isFile());

	Path pf2t(pd1t, "testfile2.dat");
	File ff2t(pf2t);
	assertTrue (ff2t.exists());
	assertTrue (ff2t.isFile());

	Path pf3t(pd2t, "testfile3.dat");
	File ff3t(pf3t);
	assertTrue (ff3t.exists());
	assertTrue (ff3t.isFile());

	fd1.remove(true);
	fd3.remove(true);
}


void FileTest::testCopyDirectoryFailIfExists()
{
	Path pd1("testdir");
	File fd1(pd1);
	try {
		fd1.remove(true);
	} catch (...) {
	}
	fd1.createDirectories();
	Path pf1(pd1, "testfile1.dat");
	std::ofstream ostr1(pf1.toString().c_str());
	ostr1 << "Hello, world!" << std::endl;
	ostr1.close();
	Path pf2(pd1, "testfile2.dat");
	std::ofstream ostr2(pf2.toString().c_str());
	ostr2 << "Hello, world!" << std::endl;
	ostr2.close();

	Path pd2("destination");
	File fd2(pd2);
	try {
		fd2.remove(true);
	} catch (...) {
	}
	fd2.createDirectories();
	Path pd3(pd2, "testdir");
	File fd3(pd3);
	fd3.createDirectories();

	try {
		fd1.copyTo("testdir", File::OPT_FAIL_ON_OVERWRITE);
		failmsg("Destination Directory exists - must throw exception");
	} catch (Exception&) {
	}

	fd1.remove(true);
	fd2.remove(true);
}


void FileTest::testRename()
{
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	File f2("testfile2.dat");
	f1.renameTo(f2.path());

	assertTrue (f2.exists());
	assertTrue (f1.exists());
	assertTrue (f1 == f2);

	f2.remove();
}


void FileTest::testRenameFailIfExists() {
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();

	File f1("testfile.dat");
	File f2("testfile2.dat");
	try {
		f2.remove();
	} catch (...) {
	}
	assertTrue (f2.createFile());

	try {
		f1.renameTo(f2.path(), File::OPT_FAIL_ON_OVERWRITE);
		failmsg("file exists - must throw exception");
	} catch (Exception&) {
	}

	f1.renameTo(f2.path());

	assertTrue(f2.exists());
	assertTrue(f1.exists());
	assertTrue(f1 == f2);

	f2.remove();
}


void FileTest::testRejectEmbeddedNul()
{
	// The operating system sees a path only up to the first NUL character,
	// so "testfile2.dat\0.exe" would act on "testfile2.dat".
	const std::string withNul("testfile2.dat\0.exe", 18);
	std::ofstream ostr("testfile.dat");
	ostr << "Hello, world!" << std::endl;
	ostr.close();
	File f("testfile.dat");

	assertTrue (throwsPathSyntaxException([&]() { File g(withNul); }));
	assertTrue (throwsPathSyntaxException([&]() { File g; g = withNul; }));
	assertTrue (throwsPathSyntaxException([&]() { f.copyTo(withNul); }));
	assertTrue (throwsPathSyntaxException([&]() { f.moveTo(withNul); }));
	assertTrue (throwsPathSyntaxException([&]() { f.renameTo(withNul); }));
	assertTrue (throwsPathSyntaxException([&]() { f.linkTo(withNul); }));

	assertEqual ("testfile.dat", f.path());
	assertTrue (f.exists());
	assertTrue (!File("testfile2.dat").exists());
}


void FileTest::testConversionsAreExplicit()
{
	static_assert(std::constructible_from<File, const char*> && !std::convertible_to<const char*, File>);
	static_assert(std::constructible_from<File, std::string> && !std::convertible_to<std::string, File>);
	static_assert(std::constructible_from<File, Path> && !std::convertible_to<Path, File>);
}


void FileTest::testLongPath()
{
#if defined(_WIN32)
	Poco::Path p("longpathtest");
	p.makeAbsolute();
	std::string longpath(p.toString());
	while (longpath.size() < MAX_PATH*4)
	{
		longpath.append("\\");
		longpath.append(64, 'x');
	}

	Poco::File d(longpath);
	d.createDirectories();

	assertTrue (d.exists());
	assertTrue (d.isDirectory());

	Poco::File f(p.toString());
	f.remove(true);
#endif
}


void FileTest::testLongPathUNC()
{
#if defined(_WIN32)
	// The extended-length prefix must not change how a UNC path is
	// interpreted: a path below and a path above the limit fail the same way.
	const std::string prefix("\\\\nohost.invalid\\share\\");
	for (std::size_t len: {static_cast<std::size_t>(MAX_PATH - 12), static_cast<std::size_t>(MAX_PATH - 11)})
	{
		const std::string path = prefix + std::string(len - prefix.size(), 'a');
		try
		{
			static_cast<void>(Poco::File(path).exists());
		}
		catch (const Poco::PathSyntaxException&)
		{
			failmsg("UNC path converted to an invalid extended-length path");
		}
		catch (const Poco::Exception&)
		{
		}
	}
#endif
}


void FileTest::testLongPathDevice()
{
#if defined(_WIN32)
	// A device path ("\\.\") must give the same result below and above the
	// limit at which the extended-length prefix is added.
	const std::string prefix("\\\\.\\pipe\\");
	std::vector<std::string> results;
	for (std::size_t len: {static_cast<std::size_t>(MAX_PATH - 12), static_cast<std::size_t>(MAX_PATH - 11),
		static_cast<std::size_t>(MAX_PATH + 40)})
	{
		const std::string path = prefix + std::string(len - prefix.size(), 'a');
		try
		{
			results.push_back(Poco::File(path).exists() ? "exists" : "does not exist");
		}
		catch (const Poco::Exception& e)
		{
			results.push_back(e.name());
		}
	}
	assertEqual ("does not exist", results[0]);
	assertEqual (results[0], results[1]);
	assertEqual (results[0], results[2]);

	// A device path to an existing directory must be found below and above
	// the limit, and above MAX_PATH.
	const std::string device("\\\\.\\");
	Poco::Path p("longpathdevice");
	p.makeAbsolute();
	const std::string base(p.toString());
	if (base.size() > 2 && base[1] == ':' && device.size() + base.size() + 2 <= MAX_PATH - 12)
	{
		for (std::size_t len: {static_cast<std::size_t>(MAX_PATH - 12), static_cast<std::size_t>(MAX_PATH - 11),
			static_cast<std::size_t>(MAX_PATH + 40)})
		{
			// fill up to the wanted length with components that any file system accepts
			std::string path(base);
			while (device.size() + path.size() + 65 + 2 <= len)
			{
				path.append("\\");
				path.append(64, 'x');
			}
			path.append("\\");
			path.append(len - device.size() - path.size(), 'y');
			Poco::File(path).createDirectories();

			assertEqual (len, device.size() + path.size());
			Poco::File dir(device + path);
			assertTrue (dir.exists());
			assertTrue (dir.isDirectory());
		}
		Poco::File(base).remove(true);
	}
#endif
}


void FileTest::testLongPathRooted()
{
#if defined(_WIN32)
	// A rooted path without a drive letter ("\dir\...") to an existing
	// directory must be found below and above the limit, and above MAX_PATH.
	Poco::Path p("longpathrooted");
	p.makeAbsolute();
	const std::string base(p.toString());
	// needs a working directory with a drive letter, and room to pad
	if (base.size() < 3 || base[1] != ':' || base.size() > MAX_PATH - 12)
		return;

	const std::string drive(base.substr(0, 2));
	for (std::size_t len: {static_cast<std::size_t>(MAX_PATH - 12), static_cast<std::size_t>(MAX_PATH - 11),
		static_cast<std::size_t>(MAX_PATH + 40)})
	{
		// fill up to the wanted length with components that any file system accepts
		std::string rooted(base.substr(2));
		while (rooted.size() + 65 + 2 <= len)
		{
			rooted.append("\\");
			rooted.append(64, 'x');
		}
		rooted.append("\\");
		rooted.append(len - rooted.size(), 'y');
		Poco::File(drive + rooted).createDirectories();

		assertEqual (len, rooted.size());
		Poco::File dir(rooted);
		assertTrue (dir.exists());
		assertTrue (dir.isDirectory());
	}
	Poco::File(base).remove(true);
#endif
}


void FileTest::testCreateDirectoryAtPathLimit()
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	// CreateDirectory accepts MAX_PATH - 12 characters including the terminator
	// without the extended-length prefix, so a path of exactly that length needs it.
	Poco::Path p("longpathlimit");
	p.makeAbsolute();
	const std::string base(p.toString());
	// needs room to pad
	if (base.size() + 2 > MAX_PATH - 12)
		return;

	const std::size_t len = MAX_PATH - 12;
	// fill up to the wanted length with components that any file system accepts
	std::string path(base);
	while (path.size() + 65 + 2 <= len)
	{
		path.append("\\");
		path.append(64, 'x');
	}
	path.append("\\");
	path.append(len - path.size(), 'y');
	assertEqual (len, path.size());

	Poco::File dir(path);
	dir.createDirectories();
	assertTrue (dir.exists());
	assertTrue (dir.isDirectory());
	dir.remove();
	assertTrue (!dir.exists());
	Poco::File(base).remove(true);
#endif
}


void FileTest::testUnixFileExtension()
{
	std::string filePath1 = "/a/b/c/.notextension";
	Poco::Path path1(filePath1, Poco::Path::Style::PATH_UNIX);

	assertEqual(".notextension", path1.getBaseName());
	assertEqual("", path1.getExtension());

	std::string filePath2 = "/a/b/c/emptyextension.";
	Poco::Path path2(filePath2, Poco::Path::Style::PATH_UNIX);

	assertEqual("emptyextension", path2.getBaseName());
	assertEqual("", path2.getExtension());
}


void FileTest::testTemporaryFile()
{
	const int COUNT = 10000;
	std::set<std::string> paths;
	for (int i = 0; i < COUNT; i++)
	{
		Poco::TemporaryFile f;
		paths.insert(f.path());
	}
	assertTrue (paths.size() == COUNT);
}


void FileTest::testGetExecutablePathNonExistent()
{
	// Non-existent bare command returns empty
	File f("myexecutable_nonexistent_xyz");
	assertTrue (f.getExecutablePath().empty());

	// Non-existent absolute path returns empty
#if defined(POCO_OS_FAMILY_WINDOWS)
	File f2(R"(C:\path\to\myexecutable_nonexistent)");
#else
	File f2("/usr/bin/myexecutable_nonexistent_xyz");
#endif
	assertTrue (f2.getExecutablePath().empty());
}


void FileTest::testGetExecutablePathResolve()
{
	// Real executable bare name resolves to absolute path
#if defined(POCO_OS_FAMILY_WINDOWS)
	File f("hostname");
	std::string execPath = f.getExecutablePath();
	if (!execPath.empty())
	{
		Path p(execPath);
		assertTrue (p.isAbsolute());
		assertTrue (File(execPath).canExecute());
	}
#else
	File f("ls");
	std::string execPath = f.getExecutablePath();
	assertFalse (execPath.empty());
	// Should be an absolute path (e.g. /bin/ls or /usr/bin/ls)
	assertTrue (execPath[0] == '/');
	assertTrue (f.canExecute());
#endif
}


void FileTest::testGetExecutablePathAbsolute()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Real executable absolute path resolves to itself
	std::string lsPath = File("ls").getExecutablePath();
	assertFalse (lsPath.empty());
	File f(lsPath);
	std::string execPath = f.getExecutablePath();
	assertEqual (lsPath, execPath);
#endif
}


void FileTest::testGetExecutablePathNonExecutable()
{
	// Non-executable file returns empty
#if defined(POCO_OS_FAMILY_UNIX)
	TemporaryFile tmp;
	assertTrue (tmp.createFile());
	chmod(tmp.path().c_str(), 0644);
	File f(tmp.path());
	assertTrue (f.getExecutablePath().empty());
#elif defined(POCO_OS_FAMILY_WINDOWS)
	// A temp file without PATHEXT extension is not executable
	TemporaryFile tmp;
	assertTrue (tmp.createFile());
	File f(tmp.path());
	assertTrue (f.getExecutablePath().empty());
#endif
}


void FileTest::testGetExecutablePathEmpty()
{
	File f("");
	assertTrue (f.getExecutablePath().empty());
}


void FileTest::testGetExecutablePathDirectory()
{
	// Directory returns empty (not a regular file)
	File f(Path::temp());
	assertTrue (f.getExecutablePath().empty());
}


void FileTest::testGetExecutablePathDirectoryShadow()
{
	// A directory in CWD with the same name as an executable on PATH
	// must not shadow the real executable.
#if defined(POCO_OS_FAMILY_UNIX)
	std::string exeName("ls");
#else
	std::string exeName("hostname");
#endif

	std::string realPath = File(exeName).getExecutablePath();
	if (realPath.empty()) return; // skip if exe not found on this system

	std::string savedCwd = Path::current();
	std::string tmpDir = TemporaryFile::tempName() + Path::separator();
	File(tmpDir).createDirectories();
	// Create a directory named like the executable in CWD
	File(tmpDir + exeName).createDirectories();

	try
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		assertEqual (0, _chdir(tmpDir.c_str()));
#else
		assertEqual (0, chdir(tmpDir.c_str()));
#endif
		std::string resolved = File(exeName).getExecutablePath();
		assertFalse (resolved.empty());
		assertEqual (realPath, resolved);
	}
	catch (...)
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		assertEqual (0, _chdir(savedCwd.c_str()));
#else
		assertEqual (0, chdir(savedCwd.c_str()));
#endif
		File(tmpDir).remove(true);
		throw;
	}
#if defined(POCO_OS_FAMILY_WINDOWS)
	assertEqual (0, _chdir(savedCwd.c_str()));
#else
	assertEqual (0, chdir(savedCwd.c_str()));
#endif
	File(tmpDir).remove(true);
}


void FileTest::testGetExecutablePathRelative()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Relative path with separator resolves to absolute
	std::string lsPath = File("ls").getExecutablePath();
	assertFalse (lsPath.empty());
	TemporaryFile tmpDir;
	tmpDir.createDirectories();
	std::string linkPath = tmpDir.path() + "/myls";
	assertEqual (0, symlink(lsPath.c_str(), linkPath.c_str()));
	File f(linkPath);
	std::string execPath = f.getExecutablePath();
	assertFalse (execPath.empty());
	Path p(execPath);
	assertTrue (p.isAbsolute());
	assertTrue (File(execPath).canExecute());
#endif

	// Non-existent relative path with separator returns empty
#if defined(POCO_OS_FAMILY_UNIX)
	File f2("./nonexistent_xyz_12345");
	assertTrue (f2.getExecutablePath().empty());
#elif defined(POCO_OS_FAMILY_WINDOWS)
	File f2(R"(.\nonexistent_xyz_12345)");
	assertTrue (f2.getExecutablePath().empty());
#endif
}


void FileTest::testGetExecutablePathPATHEXT()
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	// Command without extension resolves via PATHEXT
	File f("cmd");
	std::string execPath = f.getExecutablePath();
	if (!execPath.empty())
	{
		Path p(execPath);
		assertTrue (p.isAbsolute());
		assertTrue (File(execPath).canExecute());
	}
#endif
}


void FileTest::setUp()
{
	File f("testfile.dat");
	try
	{
		f.remove();
	}
	catch (...)
	{
	}
}


void FileTest::tearDown()
{
	File f("testfile.dat");
	try
	{
		f.remove();
	}
	catch (...)
	{
	}
}


#if defined(POCO_OS_FAMILY_UNIX)
void FileTest::testGetExecutablePathThreadSafety()
{
	// Test thread safety of PATH caching implementation (POSIX only)
	// Four threads: 2 calling getExecutablePath(), 2 modifying PATH

	std::vector<std::thread> threads;
	std::atomic<int> errorCount(0);
	std::atomic<bool> stopFlag(false);

	// Save original PATH
	std::string originalPath = Poco::Environment::get("PATH", "");

	auto execThreadFunc = [&errorCount, &stopFlag]()
	{
		try
		{
			for (int i = 0; i < 500 && !stopFlag.load(); ++i)
			{
				// Test executable lookup in PATH
				File f("ls");
				std::string path = f.getExecutablePath();
				if (path.empty())
				{
					errorCount++;
					break;
				}

				// Verify it's absolute
				if (path[0] != '/')
				{
					errorCount++;
					break;
				}

				// Verify canExecute consistency
				if (!f.canExecute())
				{
					errorCount++;
					break;
				}

				// Test another executable
				File f2("sh");
				std::string path2 = f2.getExecutablePath();
				if (!path2.empty() && !f2.canExecute())
				{
					errorCount++;
					break;
				}
			}
		}
		catch (...)
		{
			errorCount++;
		}
	};

	auto pathModifyThreadFunc = [&errorCount, &stopFlag, &originalPath]()
	{
		try
		{
			for (int i = 0; i < 200 && !stopFlag.load(); ++i)
			{
				// Modify PATH to trigger cache invalidation
				if (i % 2 == 0)
					Poco::Environment::set("PATH", originalPath + ":/tmp");
				else
					Poco::Environment::set("PATH", originalPath);

				// Small delay to let other threads run
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}
		catch (...)
		{
			errorCount++;
		}
	};

	// Launch 2 threads that call getExecutablePath()
	for (int i = 0; i < 2; ++i)
	{
		threads.emplace_back(execThreadFunc);
	}

	// Launch 2 threads that modify PATH
	for (int i = 0; i < 2; ++i)
	{
		threads.emplace_back(pathModifyThreadFunc);
	}

	// Wait for all threads to complete
	for (auto& t : threads)
	{
		t.join();
	}

	// Restore original PATH
	Poco::Environment::set("PATH", originalPath);

	// Verify no errors occurred
	assertEqual(0, errorCount.load());
}
#endif


CppUnit::Test* FileTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("FileTest");

	CppUnit_addTest(pSuite, FileTest, testCreateFile);
	CppUnit_addTest(pSuite, FileTest, testCreateFileOwnerOnly);
	CppUnit_addTest(pSuite, FileTest, testExists);
	CppUnit_addTest(pSuite, FileTest, testFileAttributes1);
	CppUnit_addTest(pSuite, FileTest, testFileAttributes2);
	CppUnit_addTest(pSuite, FileTest, testFileAttributes3);
	CppUnit_addTest(pSuite, FileTest, testCompare);
	CppUnit_addTest(pSuite, FileTest, testSwap);
	CppUnit_addTest(pSuite, FileTest, testSize);
	CppUnit_addTest(pSuite, FileTest, testTotalSpace);
	CppUnit_addTest(pSuite, FileTest, testDirectory);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectoryExisting);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectoryConcurrent);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectoriesDeep);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectoriesExtendedPath);
	CppUnit_addTest(pSuite, FileTest, testCopy);
	CppUnit_addTest(pSuite, FileTest, testCopyFailIfDestinationFileExists);
	CppUnit_addTest(pSuite, FileTest, testMove);
	CppUnit_addTest(pSuite, FileTest, testMoveFailIfDestinationFileExists);
	CppUnit_addTest(pSuite, FileTest, testCopyDirectory);
	CppUnit_addTest(pSuite, FileTest, testCopyDirectoryFailIfExists);
	CppUnit_addTest(pSuite, FileTest, testRename);
	CppUnit_addTest(pSuite, FileTest, testRenameFailIfExists);
	CppUnit_addTest(pSuite, FileTest, testRejectEmbeddedNul);
	CppUnit_addTest(pSuite, FileTest, testConversionsAreExplicit);
	CppUnit_addTest(pSuite, FileTest, testRootDir);
	CppUnit_addTest(pSuite, FileTest, testLongPath);
	CppUnit_addTest(pSuite, FileTest, testLongPathUNC);
	CppUnit_addTest(pSuite, FileTest, testLongPathDevice);
	CppUnit_addTest(pSuite, FileTest, testLongPathRooted);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectoryAtPathLimit);
	CppUnit_addTest(pSuite, FileTest, testUnixFileExtension);
	CppUnit_addTest(pSuite, FileTest, testTemporaryFile);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathNonExistent);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathResolve);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathAbsolute);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathNonExecutable);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathEmpty);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathDirectory);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathDirectoryShadow);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathRelative);
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathPATHEXT);
#if defined(POCO_OS_FAMILY_UNIX)
#if !defined(POCO_VXWORKS)
	CppUnit_addTest(pSuite, FileTest, testPermissionsMatchAccess);
	CppUnit_addTest(pSuite, FileTest, testCreateDirectorySymlinkLoop);
#endif
	CppUnit_addTest(pSuite, FileTest, testGetExecutablePathThreadSafety);
#endif

	return pSuite;
}
