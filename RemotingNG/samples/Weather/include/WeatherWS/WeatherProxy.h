//
// WeatherProxy.h
//
// Package: Generated
// Module:  WeatherProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef WeatherProxy_INCLUDED
#define WeatherProxy_INCLUDED


#include "Poco/RemotingNG/Proxy.h"
#include "WeatherWS/IWeather.h"


namespace WeatherWS {


class WeatherProxy: public WeatherWS::IWeather, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<WeatherProxy>;

	explicit WeatherProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a WeatherProxy.

	~WeatherProxy() override = default;
		/// Destroys the WeatherProxy.

	void getCityForecastByZIP(const Poco::Optional<std::string>& zIP, Poco::Optional<WeatherWS::ForecastReturn>& getCityForecastByZIPResult) override;

	void getCityWeatherByZIP(const Poco::Optional<std::string>& zIP, WeatherWS::WeatherReturn& getCityWeatherByZIPResult) override;

	void getWeatherInformation(Poco::Optional<WeatherWS::ArrayOfWeatherDescription>& getWeatherInformationResult) override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& WeatherProxy::remoting__typeId() const
{
	return IWeather::remoting__typeId();
}


} // namespace WeatherWS


#endif // WeatherProxy_INCLUDED

