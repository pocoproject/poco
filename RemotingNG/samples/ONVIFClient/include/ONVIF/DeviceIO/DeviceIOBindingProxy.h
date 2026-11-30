//
// DeviceIOBindingProxy.h
//
// Package: Generated
// Module:  DeviceIOBindingProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DeviceIOBindingProxy_INCLUDED
#define DeviceIOBindingProxy_INCLUDED


#include "ONVIF/DeviceIO/IDeviceIOBinding.h"
#include "Poco/RemotingNG/Proxy.h"


namespace ONVIF {
namespace DeviceIO {


class DeviceIOBindingProxy: public ONVIF::DeviceIO::IDeviceIOBinding, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<DeviceIOBindingProxy>;

	explicit DeviceIOBindingProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a DeviceIOBindingProxy.

	~DeviceIOBindingProxy() override;
		/// Destroys the DeviceIOBindingProxy.

	void getAudioOutputConfiguration(const std::string& audioOutputToken, ONVIF::AudioOutputConfiguration& audioOutputConfiguration) override;

	void getAudioOutputConfigurationOptions(const std::string& audioOutputToken, ONVIF::AudioOutputConfigurationOptions& audioOutputOptions) override;

	void getAudioOutputs(std::vector<std::string>& token) override;

	void getAudioSourceConfiguration(const std::string& audioSourceToken, ONVIF::AudioSourceConfiguration& audioSourceConfiguration) override;

	void getAudioSourceConfigurationOptions(const std::string& audioSourceToken, ONVIF::AudioSourceConfigurationOptions& audioSourceOptions) override;

	void getAudioSources(std::vector<std::string>& token) override;

	void getDigitalInputConfigurationOptions(const Poco::Optional<std::string>& token, ONVIF::DeviceIO::DigitalInputConfigurationOptions& digitalInputOptions) override;

	void getDigitalInputs(std::vector<ONVIF::DigitalInput>& digitalInputs) override;

	void getRelayOutputOptions(const Poco::Optional<std::string>& relayOutputToken, std::vector<ONVIF::DeviceIO::RelayOutputOptions>& relayOutputOptions) override;

	void getRelayOutputs(std::vector<ONVIF::RelayOutput>& relayOutputs) override;

	void getSerialPortConfiguration(const std::string& serialPortToken, ONVIF::DeviceIO::SerialPortConfiguration& serialPortConfiguration) override;

	void getSerialPortConfigurationOptions(const std::string& serialPortToken, ONVIF::DeviceIO::SerialPortConfigurationOptions& serialPortOptions) override;

	void getSerialPorts(std::vector<ONVIF::DeviceIO::SerialPort>& serialPort) override;

	void getServiceCapabilities(ONVIF::DeviceIO::Capabilities& capabilities) override;

	void getVideoOutputConfiguration(const std::string& videoOutputToken, ONVIF::VideoOutputConfiguration& videoOutputConfiguration) override;

	void getVideoOutputConfigurationOptions(const std::string& videoOutputToken, ONVIF::VideoOutputConfigurationOptions& videoOutputConfigurationOptions) override;

	void getVideoOutputs(std::vector<ONVIF::VideoOutput>& videoOutputs) override;

	void getVideoSourceConfiguration(const std::string& videoSourceToken, ONVIF::VideoSourceConfiguration& videoSourceConfiguration) override;

	void getVideoSourceConfigurationOptions(const std::string& videoSourceToken, ONVIF::VideoSourceConfigurationOptions& videoSourceConfigurationOptions) override;

	void getVideoSources(std::vector<std::string>& token) override;

	const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	void sendReceiveSerialCommand(const Poco::Optional<std::string>& token, const Poco::SharedPtr<ONVIF::DeviceIO::SerialData>& serialData, const Poco::Optional<std::string>& timeOut, Poco::Optional<int> dataLength, const Poco::Optional<std::string>& delimiter, Poco::SharedPtr<ONVIF::DeviceIO::SerialData>& serialData2) override;

	void setAudioOutputConfiguration(const ONVIF::AudioOutputConfiguration& configuration, bool forcePersistence) override;

	void setAudioSourceConfiguration(const ONVIF::AudioSourceConfiguration& configuration, bool forcePersistence) override;

	void setDigitalInputConfigurations(const std::vector<ONVIF::DigitalInput>& digitalInputs) override;

	void setRelayOutputSettings(const ONVIF::RelayOutput& relayOutput) override;

	void setRelayOutputState(const std::string& relayOutputToken, const std::string& logicalState) override;

	void setSerialPortConfiguration(const ONVIF::DeviceIO::SerialPortConfiguration& serialPortConfiguration, bool forcePersistance) override;

	void setVideoOutputConfiguration(const ONVIF::VideoOutputConfiguration& configuration, bool forcePersistence) override;

	void setVideoSourceConfiguration(const ONVIF::VideoSourceConfiguration& configuration, bool forcePersistence) override;

private:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DeviceIOBindingProxy::remoting__typeId() const
{
	return IDeviceIOBinding::remoting__typeId();
}


} // namespace DeviceIO
} // namespace ONVIF


#endif // DeviceIOBindingProxy_INCLUDED

