#
# Makefile
#
# Makefile for Poco Util
#

include $(POCO_BASE)/build/rules/global

objects = AbstractConfiguration Application ConfigurationMapper \
	ConfigurationView HelpFormatter IniFileConfiguration LayeredConfiguration \
	LocalConfigurationView LoggingConfigurator LoggingSubsystem MapConfiguration \
	Option OptionException OptionProcessor OptionSet \
	PropertyFileConfiguration Subsystem SystemConfiguration \
	FilesystemConfiguration ServerApplication \
	Validator IntValidator RegExpValidator OptionCallback \
	Timer TimerTask

ifeq ($(findstring MinGW, $(POCO_CONFIG)), MinGW)
	objects += WinService WinRegistryKey WinRegistryConfiguration
endif

target         = PocoUtil
target_version = $(LIBVERSION)
target_libs    = PocoFoundation

ifndef POCO_UTIL_NO_XMLCONFIGURATION
objects     += XMLConfiguration
target_libs += PocoXML
else
COMMONFLAGS += -DPOCO_UTIL_NO_XMLCONFIGURATION
endif

ifndef POCO_UTIL_NO_JSONCONFIGURATION
objects     += JSONConfiguration
target_libs += PocoJSON
endif

# FastLoggerConfigurator requires FastLogger - enabled by default
# Set POCO_NO_FASTLOGGER=1 to disable
ifdef POCO_NO_FASTLOGGER
COMMONFLAGS += -DPOCO_NO_FASTLOGGER
else
objects += FastLoggerConfigurator
endif

include $(POCO_BASE)/build/rules/lib
