//
// ArchiveStrategy.h
//
// Library: Data
// Package: Logging
// Module:  ArchiveStrategy
//
// Definition of the ArchiveStrategy class and subclasses.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_ArchiveStrategy_INCLUDED
#define Data_ArchiveStrategy_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Session.h"
#include "Poco/DateTime.h"
#include "Poco/Timespan.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/SharedPtr.h"


namespace Poco::Data {


class Data_API ArchiveStrategy
	/// The ArchiveStrategy is used by SQLChannel to archive log rows.
{
public:
	static const std::string DEFAULT_ARCHIVE_DESTINATION;

	ArchiveStrategy(const std::string& connector,
		const std::string& connect,
		const std::string& source,
		const std::string& destination = DEFAULT_ARCHIVE_DESTINATION);
		/// Creates archive strategy.

	ArchiveStrategy(const ArchiveStrategy&) = delete;
	ArchiveStrategy& operator = (const ArchiveStrategy&) = delete;

	virtual ~ArchiveStrategy();
		/// Destroys archive strategy.

	void open();
		/// Opens the session.
		/// Releases the statements of the previous session; a derived strategy creates them
		/// again when it next archives (see hasStatements()).

	virtual void archive() = 0;
		/// Archives the rows.

	[[nodiscard]] const std::string& getSource() const;
		/// Returns the name of the source table containing rows to be archived.

	void setSource(const std::string& source);
		/// Sets the name of the source table.

	[[nodiscard]] const std::string& getDestination() const;
		/// Returns the name of the destination table for rows to be archived.

	void setDestination(const std::string& destination);
		/// Sets the name of the destination table.

	[[nodiscard]] virtual const std::string& getThreshold() const = 0;
		/// Returns the archive threshold.

	virtual void setThreshold(const std::string& threshold) = 0;
		/// Sets the archive threshold.

protected:
	using SessionPtr = Poco::SharedPtr<Session>;
	using StatementPtr = Poco::SharedPtr<Statement>;

	[[nodiscard]] Session& session();

	void setCopyStatement();
	void setDeleteStatement();
	void setCountStatement();

	[[nodiscard]] Statement& getCopyStatement();
	[[nodiscard]] Statement& getDeleteStatement();
	[[nodiscard]] Statement& getCountStatement();

	[[nodiscard]] bool hasStatements() const;
		/// Returns true if the copy, delete and count statements exist;
		/// open() releases them.

private:
	std::string  _connector;
	std::string  _connect;
	SessionPtr   _pSession;
	StatementPtr _pCopyStatement;
	StatementPtr _pDeleteStatement;
	StatementPtr _pCountStatement;
	std::string  _source;
	std::string  _destination;
};


//
// inlines
//

inline const std::string& ArchiveStrategy::getSource() const
{
	return _source;
}


inline void ArchiveStrategy::setSource(const std::string& source)
{
	_source = source;
}


inline void ArchiveStrategy::setDestination(const std::string& destination)
{
	_destination = destination;
}


inline const std::string& ArchiveStrategy::getDestination() const
{
	return _destination;
}


inline Session& ArchiveStrategy::session()
{
	return *_pSession;
}


inline void ArchiveStrategy::setCopyStatement()
{
	_pCopyStatement = new Statement(*_pSession);
}


inline void ArchiveStrategy::setDeleteStatement()
{
	_pDeleteStatement = new Statement(*_pSession);
}


inline void ArchiveStrategy::setCountStatement()
{
	_pCountStatement = new Statement(*_pSession);
}


inline Statement& ArchiveStrategy::getCopyStatement()
{
	return *_pCopyStatement;
}


inline Statement& ArchiveStrategy::getDeleteStatement()
{
	return *_pDeleteStatement;
}


inline Statement& ArchiveStrategy::getCountStatement()
{
	return *_pCountStatement;
}


inline bool ArchiveStrategy::hasStatements() const
{
	return _pCountStatement != nullptr && _pCopyStatement != nullptr && _pDeleteStatement != nullptr;
}



//
// ArchiveByAgeStrategy
//
class Data_API ArchiveByAgeStrategy: public ArchiveStrategy
	/// Archives rows scheduled for archiving.
{
public:
	ArchiveByAgeStrategy(const std::string& connector,
		const std::string& connect,
		const std::string& sourceTable,
		const std::string& destinationTable = DEFAULT_ARCHIVE_DESTINATION,
		const std::string& age = "");

	ArchiveByAgeStrategy(const ArchiveByAgeStrategy&) = delete;
	ArchiveByAgeStrategy& operator = (const ArchiveByAgeStrategy&) = delete;

	~ArchiveByAgeStrategy() override;

	void archive() override;

	[[nodiscard]] const std::string& getThreshold() const override;
		/// Returns the archive threshold.

	void setThreshold(const std::string& threshold) override;
		/// Sets the archive threshold.

private:
	void initStatements();

	Timespan     _maxAge;
	std::string  _ageString;
	DateTime     _archiveDateTime;
	Poco::Dynamic::Var _archiveCount;
};


//
// inlines
//

inline const std::string& ArchiveByAgeStrategy::getThreshold() const
{
	return _ageString;
}


} // namespace Poco::Data


#endif // Data_ArchiveStrategy_INCLUDED
