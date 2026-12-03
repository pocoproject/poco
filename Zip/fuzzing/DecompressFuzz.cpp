//
// DecompressFuzz.cpp
//
// Feeds a Zip archive to Decompress, extracting into a private directory.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DirectoryIterator.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Zip/Decompress.h"
#include "Poco/Zip/ZipException.h"

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>


using namespace Poco;
using namespace Poco::Zip;


namespace
{
	constexpr std::size_t MAX_INPUT_SIZE = 4u * 1024u;
	constexpr const char* REAL_DIR = "real"; // the directory that the output directory links to


	template <typename F>
	void attempt(F f)
		/// Runs f and passes over what Zip and Path throw for bad archives
		/// or over-long names. Anything else is a finding.
	{
		try
		{
			f();
		}
		catch (const ZipException&)
		{
		}
		catch (const IOException&)
		{
		}
		catch (const DataFormatException&)
		{
		}
		catch (const PathSyntaxException&)
		{
		}
	}


	const std::string& processRoot()
		/// One private directory for this process, removed on exit.
	{
		static const std::string root = []()
		{
			const std::string path = TemporaryFile::tempName();
			TemporaryFile::registerForDeletion(path);
			File(path).createDirectories();
			return path;
		}();
		return root;
	}


	void assertChildren(const std::string& dir, const std::set<std::string>& expected)
		/// Aborts if the children of dir are not exactly the names in expected.
	{
		std::set<std::string> found;
		DirectoryIterator it(dir);
		DirectoryIterator end;
		for (; it != end; ++it)
		{
			found.insert(it.name());
		}
		if (found != expected)
		{
			std::cerr << "unexpected entries in " << dir << ":";
			for (const auto& name: found)
			{
				std::cerr << " \"" << name << "\"";
			}
			std::cerr << std::endl;
			std::abort();
		}
	}


	Path prepareExtractDir(const std::string& runDir, bool linked)
		/// Builds <runDir>/a/b/out and returns out. If linked is true, out is a symbolic link to the
		/// sibling directory <runDir>/a/b/real. Parents must stay clean.
	{
		Path parent(runDir);
		parent.makeDirectory();
		parent.pushDirectory("a");
		parent.pushDirectory("b");
		Path out(parent);
		out.pushDirectory("out");
		if (linked)
		{
			Path real(parent);
			real.pushDirectory(REAL_DIR);
			File(real).createDirectories();
			File(REAL_DIR).linkTo(Path(parent, "out").toString());
		}
		else
		{
			File(out).createDirectories();
		}
		return out;
	}


	void verifyParents(const std::string& runDir, bool linked)
	{
		assertChildren(runDir, {"a"});

		Path a(runDir);
		a.makeDirectory();
		a.pushDirectory("a");
		assertChildren(a.toString(), {"b"});

		Path b(a);
		b.pushDirectory("b");
		if (linked)
			assertChildren(b.toString(), {"out", REAL_DIR});
		else
			assertChildren(b.toString(), {"out"});
	}


	void verifyOutputLink(const Path& outDir)
		/// Aborts if outDir is no longer a symbolic link to the sibling directory REAL_DIR.
	{
		Path link(outDir);
		link.makeFile(); // without the trailing '/', which would follow the link
		char buffer[PATH_MAX];
		const ssize_t length = ::readlink(link.toString().c_str(), buffer, sizeof(buffer));
		if (length < 0 || std::string(buffer, static_cast<std::size_t>(length)) != REAL_DIR)
		{
			std::cerr << "the output directory " << link.toString() << " is no longer a link to " << REAL_DIR << std::endl;
			std::abort();
		}
	}


	std::optional<std::string> realPath(const std::string& path)
		/// Returns the physical path of path, or nullopt with errno set.
	{
		char resolved[PATH_MAX];
		if (::realpath(path.c_str(), resolved) == nullptr)
			return std::nullopt;
		return std::string(resolved);
	}


	std::optional<std::string> resolveMissing(const std::string& path)
		/// Returns the physical path that path resolves to, where final components that do not exist are
		/// appended as they are; nullopt if path cannot resolve (a loop, a file as a directory, or "." or
		/// ".." after a missing component).
	{
		std::string prefix = path;
		std::vector<std::string> missing;
		for (;;)
		{
			if (const auto resolved = realPath(prefix))
			{
				std::string result = *resolved;
				for (auto it = missing.rbegin(); it != missing.rend(); ++it)
				{
					if (*it == "." || *it == "..")
						return std::nullopt;
					if (!it->empty())
						result += "/" + *it;
				}
				return result;
			}
			if (errno != ENOENT)
				return std::nullopt;
			const auto slash = prefix.rfind('/');
			if (slash == std::string::npos)
				return std::nullopt;
			missing.push_back(prefix.substr(slash + 1));
			prefix.erase(slash == 0 ? 1 : slash);
		}
	}


	void verifyLinksBelow(const std::string& dir, const std::optional<std::string>& root)
		/// Aborts if a symbolic link below dir resolves outside root, which ends with '/', or if
		/// root is empty and there is a symbolic link below dir.
	{
		DirectoryIterator it(dir);
		DirectoryIterator end;
		for (; it != end; ++it)
		{
			const std::string path = it.path().toString();
			const File entry(path);
			if (entry.isLink())
			{
				if (!root.has_value())
				{
					std::cerr << "symbolic link " << path << " created in the mode AS_FILE" << std::endl;
					std::abort();
				}
				// The target is resolved as far as it exists, so that dangling links are checked too.
				std::optional<std::string> resolved;
				char buffer[PATH_MAX];
				const ssize_t length = ::readlink(path.c_str(), buffer, sizeof(buffer));
				if (length >= 0)
				{
					const std::string target(buffer, static_cast<std::size_t>(length));
					resolved = resolveMissing(target.starts_with('/') ? target : Path(path).parent().toString() + target);
				}
				if (resolved.has_value() && !(*resolved + "/").starts_with(*root))
				{
					std::cerr << "symbolic link " << path << " resolves outside the output directory: " << *resolved << std::endl;
					std::abort();
				}
			}
			else if (entry.isDirectory())
			{
				verifyLinksBelow(path, root);
			}
		}
	}


	void verifyLinksInside(const Path& outDir)
		/// Aborts if a symbolic link below outDir resolves outside realpath(outDir).
	{
		const auto root = realPath(outDir.toString());
		if (!root)
		{
			std::cerr << "cannot resolve " << outDir.toString() << std::endl;
			std::abort();
		}
		verifyLinksBelow(outDir.toString(), *root + "/");
	}


	void extractOnce(const std::string& bytes, const Path& outDir, bool flattenDirs, Decompress::SymbolicLinkMode mode)
	{
		std::istringstream in(bytes);
		Decompress dec(in, outDir, flattenDirs, false);
		dec.setSymbolicLinkMode(mode);
		(void) dec.decompressAllFiles(true);
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string input(reinterpret_cast<const char*>(data), size);

	// One fixed subdirectory per input, so no run depends on state that
	// earlier runs left behind.
	Path runPath(processRoot());
	runPath.makeDirectory();
	runPath.pushDirectory("run");
	const std::string runDir = runPath.toString();

	for (const bool flattenDirs : {false, true})
	{
		File prior(runDir);
		if (prior.exists()) prior.remove(true);
		const Path outDir = prepareExtractDir(runDir, false);
		// Only the extraction is wrapped: the parent checks run after every
		// extraction, also when it threw.
		attempt([&] { extractOnce(input, outDir, flattenDirs, Decompress::SymbolicLinkMode::AS_FILE); });
		verifyParents(runDir, false);
		verifyLinksBelow(outDir.toString(), std::nullopt);

		// The output directory is a link, which no entry may replace. The second
		// extraction finds the links that the first one created.
		File(runDir).remove(true);
		const Path linkOutDir = prepareExtractDir(runDir, true);
		for (int i = 0; i < 2; ++i)
		{
			attempt([&] { extractOnce(input, linkOutDir, flattenDirs, Decompress::SymbolicLinkMode::CONTAINED); });
		}
		verifyParents(runDir, true);
		verifyOutputLink(linkOutDir);
		verifyLinksInside(linkOutDir);
	}

	// A removal that fails should end the run, so no catch here.
	File leftover(runDir);
	if (leftover.exists()) leftover.remove(true);

	return 0;
}
