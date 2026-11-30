//
// MediaBindingProxy.h
//
// Package: Generated
// Module:  MediaBindingProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef MediaBindingProxy_INCLUDED
#define MediaBindingProxy_INCLUDED


#include "ONVIF/Media/IMediaBinding.h"
#include "Poco/RemotingNG/Proxy.h"


namespace ONVIF {
namespace Media {


class MediaBindingProxy: public ONVIF::Media::IMediaBinding, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<MediaBindingProxy>;

	explicit MediaBindingProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a MediaBindingProxy.

	~MediaBindingProxy() override;
		/// Destroys the MediaBindingProxy.

	void addAudioDecoderConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addAudioEncoderConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addAudioOutputConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addAudioSourceConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addMetadataConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addPTZConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addVideoAnalyticsConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addVideoEncoderConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void addVideoSourceConfiguration(const std::string& profileToken, const std::string& configurationToken) override;

	void createOSD(const ONVIF::OSDConfiguration& oSD, std::string& oSDToken) override;

	void createProfile(const std::string& name, const Poco::Optional<std::string>& token, ONVIF::Profile& profile) override;

	void deleteOSD(const std::string& oSDToken) override;

	void deleteProfile(const std::string& profileToken) override;

	void getAudioDecoderConfiguration(const std::string& configurationToken, ONVIF::AudioDecoderConfiguration& configuration) override;

	void getAudioDecoderConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::AudioDecoderConfigurationOptions& options) override;

	void getAudioDecoderConfigurations(std::vector<ONVIF::AudioDecoderConfiguration>& configurations) override;

	void getAudioEncoderConfiguration(const std::string& configurationToken, ONVIF::AudioEncoderConfiguration& configuration) override;

	void getAudioEncoderConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::AudioEncoderConfigurationOptions& options) override;

	void getAudioEncoderConfigurations(std::vector<ONVIF::AudioEncoderConfiguration>& configurations) override;

	void getAudioOutputConfiguration(const std::string& configurationToken, ONVIF::AudioOutputConfiguration& configuration) override;

	void getAudioOutputConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::AudioOutputConfigurationOptions& options) override;

	void getAudioOutputConfigurations(std::vector<ONVIF::AudioOutputConfiguration>& configurations) override;

	void getAudioOutputs(std::vector<ONVIF::AudioOutput>& audioOutputs) override;

	void getAudioSourceConfiguration(const std::string& configurationToken, ONVIF::AudioSourceConfiguration& configuration) override;

	void getAudioSourceConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::AudioSourceConfigurationOptions& options) override;

	void getAudioSourceConfigurations(std::vector<ONVIF::AudioSourceConfiguration>& configurations) override;

	void getAudioSources(std::vector<ONVIF::AudioSource>& audioSources) override;

	void getCompatibleAudioDecoderConfigurations(const std::string& profileToken, std::vector<ONVIF::AudioDecoderConfiguration>& configurations) override;

	void getCompatibleAudioEncoderConfigurations(const std::string& profileToken, std::vector<ONVIF::AudioEncoderConfiguration>& configurations) override;

	void getCompatibleAudioOutputConfigurations(const std::string& profileToken, std::vector<ONVIF::AudioOutputConfiguration>& configurations) override;

	void getCompatibleAudioSourceConfigurations(const std::string& profileToken, std::vector<ONVIF::AudioSourceConfiguration>& configurations) override;

	void getCompatibleMetadataConfigurations(const std::string& profileToken, std::vector<ONVIF::MetadataConfiguration>& configurations) override;

	void getCompatibleVideoAnalyticsConfigurations(const std::string& profileToken, std::vector<ONVIF::VideoAnalyticsConfiguration>& configurations) override;

	void getCompatibleVideoEncoderConfigurations(const std::string& profileToken, std::vector<ONVIF::VideoEncoderConfiguration>& configurations) override;

	void getCompatibleVideoSourceConfigurations(const std::string& profileToken, std::vector<ONVIF::VideoSourceConfiguration>& configurations) override;

	void getGuaranteedNumberOfVideoEncoderInstances(const std::string& configurationToken, int& totalNumber, Poco::Optional<int>& jPEG, Poco::Optional<int>& h264, Poco::Optional<int>& mPEG4) override;

	void getMetadataConfiguration(const std::string& configurationToken, ONVIF::MetadataConfiguration& configuration) override;

	void getMetadataConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::MetadataConfigurationOptions& options) override;

	void getMetadataConfigurations(std::vector<ONVIF::MetadataConfiguration>& configurations) override;

	void getOSD(const std::string& oSDToken, ONVIF::OSDConfiguration& oSD) override;

	void getOSDOptions(const std::string& configurationToken, ONVIF::OSDConfigurationOptions& oSDOptions) override;

	void getOSDs(const Poco::Optional<std::string>& configurationToken, std::vector<ONVIF::OSDConfiguration>& oSDs) override;

	void getProfile(const std::string& profileToken, ONVIF::Profile& profile) override;

	void getProfiles(std::vector<ONVIF::Profile>& profiles) override;

	void getServiceCapabilities(ONVIF::Media::Capabilities& capabilities) override;

	void getSnapshotUri(const std::string& profileToken, ONVIF::MediaUri& mediaUri) override;

	void getStreamUri(const ONVIF::StreamSetup& streamSetup, const std::string& profileToken, ONVIF::MediaUri& mediaUri) override;

	void getVideoAnalyticsConfiguration(const std::string& configurationToken, ONVIF::VideoAnalyticsConfiguration& configuration) override;

	void getVideoAnalyticsConfigurations(std::vector<ONVIF::VideoAnalyticsConfiguration>& configurations) override;

	void getVideoEncoderConfiguration(const std::string& configurationToken, ONVIF::VideoEncoderConfiguration& configuration) override;

	void getVideoEncoderConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::VideoEncoderConfigurationOptions& options) override;

	void getVideoEncoderConfigurations(std::vector<ONVIF::VideoEncoderConfiguration>& configurations) override;

	void getVideoSourceConfiguration(const std::string& configurationToken, ONVIF::VideoSourceConfiguration& configuration) override;

	void getVideoSourceConfigurationOptions(const Poco::Optional<std::string>& configurationToken, const Poco::Optional<std::string>& profileToken, ONVIF::VideoSourceConfigurationOptions& options) override;

	void getVideoSourceConfigurations(std::vector<ONVIF::VideoSourceConfiguration>& configurations) override;

	void getVideoSourceModes(const std::string& videoSourceToken, std::vector<ONVIF::Media::VideoSourceMode>& videoSourceModes) override;

	void getVideoSources(std::vector<ONVIF::VideoSource>& videoSources) override;

	const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	void removeAudioDecoderConfiguration(const std::string& profileToken) override;

	void removeAudioEncoderConfiguration(const std::string& profileToken) override;

	void removeAudioOutputConfiguration(const std::string& profileToken) override;

	void removeAudioSourceConfiguration(const std::string& profileToken) override;

	void removeMetadataConfiguration(const std::string& profileToken) override;

	void removePTZConfiguration(const std::string& profileToken) override;

	void removeVideoAnalyticsConfiguration(const std::string& profileToken) override;

	void removeVideoEncoderConfiguration(const std::string& profileToken) override;

	void removeVideoSourceConfiguration(const std::string& profileToken) override;

	void setAudioDecoderConfiguration(const ONVIF::AudioDecoderConfiguration& configuration, bool forcePersistence) override;

	void setAudioEncoderConfiguration(const ONVIF::AudioEncoderConfiguration& configuration, bool forcePersistence) override;

	void setAudioOutputConfiguration(const ONVIF::AudioOutputConfiguration& configuration, bool forcePersistence) override;

	void setAudioSourceConfiguration(const ONVIF::AudioSourceConfiguration& configuration, bool forcePersistence) override;

	void setMetadataConfiguration(const ONVIF::MetadataConfiguration& configuration, bool forcePersistence) override;

	void setOSD(const ONVIF::OSDConfiguration& oSD) override;

	void setSynchronizationPoint(const std::string& profileToken) override;

	void setVideoAnalyticsConfiguration(const ONVIF::VideoAnalyticsConfiguration& configuration, bool forcePersistence) override;

	void setVideoEncoderConfiguration(const ONVIF::VideoEncoderConfiguration& configuration, bool forcePersistence) override;

	void setVideoSourceConfiguration(const ONVIF::VideoSourceConfiguration& configuration, bool forcePersistence) override;

	void setVideoSourceMode(const std::string& videoSourceToken, const std::string& videoSourceModeToken, bool& reboot) override;

	void startMulticastStreaming(const std::string& profileToken) override;

	void stopMulticastStreaming(const std::string& profileToken) override;

private:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& MediaBindingProxy::remoting__typeId() const
{
	return IMediaBinding::remoting__typeId();
}


} // namespace Media
} // namespace ONVIF


#endif // MediaBindingProxy_INCLUDED

