//
// DeviceBindingProxy.h
//
// Package: Generated
// Module:  DeviceBindingProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DeviceBindingProxy_INCLUDED
#define DeviceBindingProxy_INCLUDED


#include "ONVIF/Device/IDeviceBinding.h"
#include "Poco/RemotingNG/Proxy.h"


namespace ONVIF {
namespace Device {


class DeviceBindingProxy: public ONVIF::Device::IDeviceBinding, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<DeviceBindingProxy>;

	explicit DeviceBindingProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a DeviceBindingProxy.

	~DeviceBindingProxy() override;
		/// Destroys the DeviceBindingProxy.

	void addIPAddressFilter(const ONVIF::IPAddressFilter& iPAddressFilter) override;

	void addScopes(const std::vector<Poco::URI>& scopeItem) override;

	void createCertificate(const Poco::Optional<std::string>& certificateID, const Poco::Optional<std::string>& subject, const Poco::Optional<Poco::DateTime>& validNotBefore, const Poco::Optional<Poco::DateTime>& validNotAfter, ONVIF::Certificate& nvtCertificate) override;

	void createDot1XConfiguration(const ONVIF::Dot1XConfiguration& dot1XConfiguration) override;

	void createStorageConfiguration(const ONVIF::Device::StorageConfigurationData& storageConfiguration, std::string& token) override;

	void createUsers(const std::vector<ONVIF::User>& user) override;

	void deleteCertificates(const std::vector<std::string>& certificateID) override;

	void deleteDot1XConfiguration(const std::vector<std::string>& dot1XConfigurationToken) override;

	void deleteGeoLocation(const std::vector<ONVIF::LocationEntity>& location) override;

	void deleteStorageConfiguration(const std::string& token) override;

	void deleteUsers(const std::vector<std::string>& username) override;

	void getAccessPolicy(ONVIF::BinaryData& policyFile) override;

	void getAuthFailureWarningConfiguration(bool& enabled, int& monitorPeriod, int& maxAuthFailures) override;

	void getAuthFailureWarningOptions(ONVIF::IntRange& monitorPeriodRange, ONVIF::IntRange& authFailureRange) override;

	void getCACertificates(std::vector<ONVIF::Certificate>& cACertificate) override;

	void getCapabilities(const std::vector<std::string>& category, ONVIF::Capabilities& capabilities) override;

	void getCertificateInformation(const std::string& certificateID, ONVIF::CertificateInformation& certificateInformation) override;

	void getCertificates(std::vector<ONVIF::Certificate>& nvtCertificate) override;

	void getCertificatesStatus(std::vector<ONVIF::CertificateStatus>& certificateStatus) override;

	void getClientCertificateMode(bool& enabled) override;

	void getDNS(ONVIF::DNSInformation& dNSInformation) override;

	void getDPAddresses(std::vector<ONVIF::NetworkHost>& dPAddress) override;

	void getDeviceInformation(std::string& manufacturer, std::string& model, std::string& firmwareVersion, std::string& serialNumber, std::string& hardwareId) override;

	void getDiscoveryMode(std::string& discoveryMode) override;

	void getDot11Capabilities(ONVIF::Dot11Capabilities& capabilities) override;

	void getDot11Status(const std::string& interfaceToken, ONVIF::Dot11Status& status) override;

	void getDot1XConfiguration(const std::string& dot1XConfigurationToken, ONVIF::Dot1XConfiguration& dot1XConfiguration) override;

	void getDot1XConfigurations(std::vector<ONVIF::Dot1XConfiguration>& dot1XConfiguration) override;

	void getDynamicDNS(ONVIF::DynamicDNSInformation& dynamicDNSInformation) override;

	void getEndpointReference(std::string& gUID) override;

	void getGeoLocation(std::vector<ONVIF::LocationEntity>& location) override;

	void getHostname(ONVIF::HostnameInformation& hostnameInformation) override;

	void getIPAddressFilter(ONVIF::IPAddressFilter& iPAddressFilter) override;

	void getNTP(ONVIF::NTPInformation& nTPInformation) override;

	void getNetworkDefaultGateway(ONVIF::NetworkGateway& networkGateway) override;

	void getNetworkInterfaces(std::vector<ONVIF::NetworkInterface>& networkInterfaces) override;

	void getNetworkProtocols(std::vector<ONVIF::NetworkProtocol>& networkProtocols) override;

	void getPasswordComplexityConfiguration(Poco::Optional<int>& minLen, Poco::Optional<int>& uppercase, Poco::Optional<int>& number, Poco::Optional<int>& specialChars, Poco::Optional<bool>& blockUsernameOccurrence, Poco::Optional<bool>& policyConfigurationLocked) override;

	void getPasswordComplexityOptions(Poco::SharedPtr<ONVIF::IntRange>& minLenRange, Poco::SharedPtr<ONVIF::IntRange>& uppercaseRange, Poco::SharedPtr<ONVIF::IntRange>& numberRange, Poco::SharedPtr<ONVIF::IntRange>& specialCharsRange, Poco::Optional<bool>& blockUsernameOccurrenceSupported, Poco::Optional<bool>& policyConfigurationLockSupported) override;

	void getPasswordHistoryConfiguration(bool& enabled, int& length) override;

	void getPkcs10Request(const std::string& certificateID, const Poco::Optional<std::string>& subject, const Poco::SharedPtr<ONVIF::BinaryData>& attributes, ONVIF::BinaryData& pkcs10Request) override;

	void getRelayOutputs(std::vector<ONVIF::RelayOutput>& relayOutputs) override;

	void getRemoteDiscoveryMode(std::string& remoteDiscoveryMode) override;

	void getRemoteUser(Poco::SharedPtr<ONVIF::RemoteUser>& remoteUser) override;

	void getScopes(std::vector<ONVIF::Scope>& scopes) override;

	void getServiceCapabilities(ONVIF::Device::DeviceServiceCapabilities& capabilities) override;

	void getServices(bool includeCapability, std::vector<ONVIF::Device::Service>& service) override;

	void getStorageConfiguration(const std::string& token, ONVIF::Device::StorageConfiguration& storageConfiguration) override;

	void getStorageConfigurations(std::vector<ONVIF::Device::StorageConfiguration>& storageConfigurations) override;

	void getSystemBackup(std::vector<ONVIF::BackupFile>& backupFiles) override;

	void getSystemDateAndTime(ONVIF::SystemDateTime& systemDateAndTime) override;

	void getSystemLog(const ONVIF::SystemLog& logType, ONVIF::SystemLog& systemLog) override;

	void getSystemSupportInformation(ONVIF::SupportInformation& supportInformation) override;

	void getSystemUris(Poco::SharedPtr<ONVIF::SystemLogUriList>& systemLogUris, Poco::Optional<Poco::URI>& supportInfoUri, Poco::Optional<Poco::URI>& systemBackupUri, Poco::SharedPtr<ONVIF::Device::Extension>& extension) override;

	void getUsers(std::vector<ONVIF::User>& user) override;

	void getWsdlUrl(Poco::URI& wsdlUrl) override;

	void getZeroConfiguration(ONVIF::NetworkZeroConfiguration& zeroConfiguration) override;

	void loadCACertificates(const std::vector<ONVIF::Certificate>& cACertificate) override;

	void loadCertificateWithPrivateKey(const std::vector<ONVIF::CertificateWithPrivateKey>& certificateWithPrivateKey) override;

	void loadCertificates(const std::vector<ONVIF::Certificate>& nVTCertificate) override;

	const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	void removeIPAddressFilter(const ONVIF::IPAddressFilter& iPAddressFilter) override;

	void removeScopes(const std::vector<Poco::URI>& scopeItem, std::vector<Poco::URI>& scopeItem2) override;

	void restoreSystem(const std::vector<ONVIF::BackupFile>& backupFiles) override;

	void scanAvailableDot11Networks(const std::string& interfaceToken, std::vector<ONVIF::Dot11AvailableNetworks>& networks) override;

	void sendAuxiliaryCommand(const std::string& auxiliaryCommand, Poco::Optional<std::string>& auxiliaryCommandResponse) override;

	void setAccessPolicy(const ONVIF::BinaryData& policyFile) override;

	void setAuthFailureWarningConfiguration(bool enabled, int monitorPeriod, int maxAuthFailures) override;

	void setCertificatesStatus(const std::vector<ONVIF::CertificateStatus>& certificateStatus) override;

	void setClientCertificateMode(bool enabled) override;

	void setDNS(bool fromDHCP, const std::vector<std::string>& searchDomain, const std::vector<ONVIF::IPAddress>& dNSManual) override;

	void setDPAddresses(const std::vector<ONVIF::NetworkHost>& dPAddress) override;

	void setDiscoveryMode(const std::string& discoveryMode) override;

	void setDot1XConfiguration(const ONVIF::Dot1XConfiguration& dot1XConfiguration) override;

	void setDynamicDNS(const std::string& type, const Poco::Optional<std::string>& name, const Poco::Optional<std::string>& tTL) override;

	void setGeoLocation(const std::vector<ONVIF::LocationEntity>& location) override;

	void setHashingAlgorithm(const std::vector<std::string>& algorithm) override;

	void setHostname(const std::string& name) override;

	void setHostnameFromDHCP(bool fromDHCP, bool& rebootNeeded) override;

	void setIPAddressFilter(const ONVIF::IPAddressFilter& iPAddressFilter) override;

	void setNTP(bool fromDHCP, const std::vector<ONVIF::NetworkHost>& nTPManual) override;

	void setNetworkDefaultGateway(const std::vector<std::string>& iPv4Address, const std::vector<std::string>& iPv6Address) override;

	void setNetworkInterfaces(const std::string& interfaceToken, const ONVIF::NetworkInterfaceSetConfiguration& networkInterface, bool& rebootNeeded) override;

	void setNetworkProtocols(const std::vector<ONVIF::NetworkProtocol>& networkProtocols) override;

	void setPasswordComplexityConfiguration(Poco::Optional<int> minLen, Poco::Optional<int> uppercase, Poco::Optional<int> number, Poco::Optional<int> specialChars, Poco::Optional<bool> blockUsernameOccurrence, Poco::Optional<bool> policyConfigurationLocked) override;

	void setPasswordHistoryConfiguration(bool enabled, int length) override;

	void setRelayOutputSettings(const std::string& relayOutputToken, const ONVIF::RelayOutputSettings& properties) override;

	void setRelayOutputState(const std::string& relayOutputToken, const std::string& logicalState) override;

	void setRemoteDiscoveryMode(const std::string& remoteDiscoveryMode) override;

	void setRemoteUser(const Poco::SharedPtr<ONVIF::RemoteUser>& remoteUser) override;

	void setScopes(const std::vector<Poco::URI>& scopes) override;

	void setStorageConfiguration(const ONVIF::Device::StorageConfiguration& storageConfiguration) override;

	void setSystemDateAndTime(const std::string& dateTimeType, bool daylightSavings, const Poco::SharedPtr<ONVIF::TimeZone>& timeZone, const Poco::SharedPtr<ONVIF::DateTime>& uTCDateTime) override;

	void setSystemFactoryDefault(const std::string& factoryDefault) override;

	void setUser(const std::vector<ONVIF::User>& user) override;

	void setZeroConfiguration(const std::string& interfaceToken, bool enabled) override;

	void startFirmwareUpgrade(Poco::URI& uploadUri, std::string& uploadDelay, std::string& expectedDownTime) override;

	void startSystemRestore(Poco::URI& uploadUri, std::string& expectedDownTime) override;

	void systemReboot(std::string& message) override;

	void upgradeSystemFirmware(const ONVIF::AttachmentData& firmware, Poco::Optional<std::string>& message) override;

private:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DeviceBindingProxy::remoting__typeId() const
{
	return IDeviceBinding::remoting__typeId();
}


} // namespace Device
} // namespace ONVIF


#endif // DeviceBindingProxy_INCLUDED

