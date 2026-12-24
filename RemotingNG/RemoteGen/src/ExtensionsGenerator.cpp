//
// ExtensionsGenerator.cpp
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ExtensionsGenerator.h"


ExtensionsGenerator::ExtensionsGenerator(std::ostream& out): 
	_out(out)
{
}


ExtensionsGenerator::~ExtensionsGenerator() = default;


void ExtensionsGenerator::generate(const std::vector<BundleActivatorGenerator::BundleService>& bundleServices)
{
	_out << "<extensions>" << std::endl;
	_out << "\t<!--<extension point=\"com.appinf.osp.remoting.service\" serviceName=\"<OSP service name>\" ";
	_out <<	"serviceLocation=\"<protocol>://<host>:<port>/[soap|binary]/<classname>/<objectid>\">-->" << std::endl;

	for (const auto& service: bundleServices)
	{
		if (service.clientCode)
		{
			_out << "\t<extension point=\"com.appinf.osp.remoting.service\" serviceName=\"";
			_out <<	"com.sample." << "The" << service.pStruct->name() << "\" ";
			_out <<	"serviceLocation=\"http://localhost:22080/soap/";
			_out << service.pStruct->name();
			_out << "/The" << service.pStruct->name() << "\"/>" << std::endl;
		}
	}
	_out << "</extensions>" << std::endl;
}
