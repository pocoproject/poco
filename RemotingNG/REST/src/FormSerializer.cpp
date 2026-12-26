//
// FormSerializer.cpp
//
// Library: RemotingNG/REST
// Package: REST
// Module:  FormSerializer
//
// Copyright (c) 2010-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/REST/FormSerializer.h"
#include "Poco/Net/PartSource.h"
#include "Poco/MemoryStream.h"
#include <sstream>


namespace Poco::RemotingNG::REST {


class CharVectorPartSource: public Poco::Net::PartSource
{
public:
	CharVectorPartSource(const std::vector<char>& data, const std::string& filename, const std::string& contentType):
		Poco::Net::PartSource(contentType),
		_data(data),
		_filename(filename),
		_contentType(contentType),
		_stream(&data[0], data.size())
	{
	}

	~CharVectorPartSource() override = default;

	[[nodiscard]] std::istream& stream() override
	{
		return _stream;
	}

	[[nodiscard]] const std::string& filename() const override
	{
		return _filename;
	}

	[[nodiscard]] std::streamsize getContentLength() const override
	{
		return _data.size();
	}

private:
	const std::vector<char>& _data;
	std::string _filename;
	std::string _contentType;
	Poco::MemoryInputStream _stream;
};


FormSerializer::FormSerializer(Poco::Net::HTTPRequest& request):
	_pRequest(&request),
	_pResponse(nullptr),
	_pStream(nullptr)
{
}


FormSerializer::FormSerializer(Poco::Net::HTTPRequest& request, std::ostream& stream):
	_pRequest(&request),
	_pResponse(nullptr),
	_pStream(&stream)
{
	if (_pRequest->getContentType() == Poco::Net::HTMLForm::ENCODING_MULTIPART)
	{
		_form.setEncoding(Poco::Net::HTMLForm::ENCODING_MULTIPART);
	}
}


FormSerializer::FormSerializer(Poco::Net::HTTPResponse& response, std::ostream& stream):
	_pRequest(nullptr),
	_pResponse(&response),
	_pStream(&stream)
{
	if (_pResponse->getContentType() == Poco::Net::HTMLForm::ENCODING_MULTIPART)
	{
		_form.setEncoding(Poco::Net::HTMLForm::ENCODING_MULTIPART);
	}
}


FormSerializer::~FormSerializer() = default;


void FormSerializer::close()
{
	if (_pRequest != nullptr)
	{
		if (_pStream != nullptr)
		{
			_form.prepareSubmit(*_pRequest);
			_form.write(*_pStream);
		}
		else
		{
			std::ostringstream str;
			str << _pRequest->getURI() << '?';
			_form.write(str);
			_pRequest->setURI(str.str());
		}
	}
	else if (_pResponse != nullptr)
	{
		if (_pStream != nullptr)
		{
			_pResponse->setContentType(_form.getEncoding());
			_form.write(*_pStream);
		}
	}
}


void FormSerializer::serializeData(const std::string& name, const std::string& val)
{
	_form.set(name, val);
}


void FormSerializer::serializeBuffer(const std::string& name, const std::vector<char>& val)
{
	if (_form.getEncoding() == Poco::Net::HTMLForm::ENCODING_MULTIPART)
	{
		std::string contentType = getProperty(PROP_CONTENT_TYPE, APPLICATION_OCTET_STREAM);
		_form.addPart(name, new CharVectorPartSource(val, name, contentType));
	}
	else
	{
		ScalarSerializer::serializeBuffer(name, val);
	}
}


const std::string FormSerializer::APPLICATION_OCTET_STREAM("application/octet-stream");


} // namespace Poco::RemotingNG::REST
