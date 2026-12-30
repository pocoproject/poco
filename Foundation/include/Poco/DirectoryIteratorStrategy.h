//
// RecursiveDirectoryIteratorStategies.h
//
// Library: Foundation
// Package: Filesystem
// Module:  RecursiveDirectoryIterator
//
// Definitions of the RecursiveDirectoryIterator strategy classes.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_RecursiveDirectoryIteratorStrategy_INCLUDED
#define Foundation_RecursiveDirectoryIteratorStrategy_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/DirectoryIterator.h"
#include "Poco/BasicEvent.h"
#include <stack>
#include <queue>
#include <functional>


namespace Poco {


class Foundation_API TraverseBase
{
public:
	using Stack = std::stack<DirectoryIterator>;
	using DepthFun = std::function<UInt16(const Stack&)>;

	static constexpr int D_INFINITE = 0; /// Special value for infinite traverse depth.

	Poco::BasicEvent<const std::string> traverseError;
		/// Fired with the path of a subdirectory that cannot be read.
		/// The traversal skips the subdirectory and continues.
		/// A handler must not throw: an exception leaves the traversal
		/// at the subdirectory that cannot be read.

	explicit TraverseBase(DepthFun depthDeterminer, UInt16 maxDepth = D_INFINITE);

	TraverseBase(const TraverseBase&) = delete;
	TraverseBase& operator = (const TraverseBase&) = delete;

protected:
	[[nodiscard]] bool isFiniteDepth();
	[[nodiscard]] bool isDirectory(Poco::File& file);

	DepthFun _depthDeterminer;
	UInt16 _maxDepth;
	DirectoryIterator _itEnd;
};


class Foundation_API ChildrenFirstTraverse: public TraverseBase
{
public:
	explicit ChildrenFirstTraverse(DepthFun depthDeterminer, UInt16 maxDepth = D_INFINITE);

	ChildrenFirstTraverse(const ChildrenFirstTraverse&) = delete;
	ChildrenFirstTraverse& operator = (const ChildrenFirstTraverse&) = delete;

	[[nodiscard]] const std::string next(Stack* itStack, bool* isFinished);
};


class Foundation_API SiblingsFirstTraverse: public TraverseBase
{
public:
	explicit SiblingsFirstTraverse(DepthFun depthDeterminer, UInt16 maxDepth = D_INFINITE);

	SiblingsFirstTraverse(const SiblingsFirstTraverse&) = delete;
	SiblingsFirstTraverse& operator = (const SiblingsFirstTraverse&) = delete;

	[[nodiscard]] const std::string next(Stack* itStack, bool* isFinished);

private:
	std::stack<std::queue<std::string>> _dirsStack;
};


} // namespace Poco


#endif // Foundation_RecursiveDirectoryIteratorStrategy_INCLUDED
