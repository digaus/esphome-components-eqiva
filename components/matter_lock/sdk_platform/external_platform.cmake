# Lets matter_lock use the official SDK (espressif/esp_matter) as it is. Its CMakeLists.txt includes this file because of
# CONFIG_CHIP_ENABLE_EXTERNAL_PLATFORM and takes the files of the platform layer from the three EXPLANT_ lists.
#
# This is the platform layer of the SDK for the ESP32, not a copy of it, plus one file from outside of it. Differences:
# - NetworkCommissioningDriver_Ethernet.cpp is left out. It does not compile for chips without EMAC, like the ESP32-S3,
#   and is not needed: ESPHome runs the Ethernet hardware.
# - ESP32DnssdImpl.cpp is also built without Wi-Fi.
# - ESP32DnssdImpl.cpp and ConnectivityManagerImpl_WiFi.cpp are patched, because ESPHome has already set up mDNS and
#   Wi-Fi when Matter starts (commits 08ce97f, 9a1ebd0, 29188d1 and 3d1a14c).
# - Discovery_ImplPlatform.cpp in lib/dnssd is patched, so that a failed search for a node (app or hub) is reported for
#   that node. Otherwise it only ends after 45 s, and there is no new search for the node before (commit 492f5fd; its
#   author has marked it as not tested on a device). The commit adds members to the class in the header. Here they are
#   variables in the .cpp, because the header of the SDK must stay the only one. There is only one object of the class,
#   so that is the same.
# The patches are from https://github.com/DavidvtWout/connectedhomeip (Apache License 2.0, see LICENSE-APACHE-2.0 in the
# folder above).
#
# For every new version of the SDK:
# - Compare the list of excluded files with the "else()" of "if(CONFIG_CHIP_ENABLE_EXTERNAL_PLATFORM)" in its
#   CMakeLists.txt.
# - A patch that no longer fits stops the build. Look whether the SDK has the fix by now, otherwise adapt the patch.
# - compile_commands.json in the build folder must have each patched file once, from PATCHED_DIR.

set(ESP32_PLATFORM_DIR "${MATTER_SDK_PATH}/src/platform/ESP32")
set(PATCHED_DIR "${CMAKE_CURRENT_BINARY_DIR}/matter_lock_platform")

if(CONFIG_ENABLE_CHIPOBLE OR CONFIG_ENABLE_MATTER_OVER_THREAD OR CONFIG_CHIP_USE_OT_ENDPOINT OR CONFIG_USE_MINIMAL_MDNS)
    message(FATAL_ERROR "matter_lock only supports Matter over Wi-Fi or Ethernet, with the mDNS component of ESPHome and "
                        "without commissioning over Bluetooth")
endif()

# matter_lock_patch(<file> <old> <new> [<old> <new>...]): writes a copy of a file of the SDK (path from src/) with each
# <old> replaced to PATCHED_DIR. Every <old> must be in the file exactly once. The original must be excluded below.
function(matter_lock_patch file)
    file(READ "${MATTER_SDK_PATH}/src/${file}" content)
    math(EXPR last "${ARGC} - 1")
    foreach(i RANGE 1 ${last} 2)
        math(EXPR j "${i} + 1")
        string(FIND "${content}" "${ARGV${i}}" first_match)
        string(FIND "${content}" "${ARGV${i}}" last_match REVERSE)
        if(first_match EQUAL -1 OR NOT first_match EQUAL last_match)
            message(FATAL_ERROR "matter_lock: a patch does not fit ${file} of this SDK version:\n${ARGV${i}}")
        endif()
        string(REPLACE "${ARGV${i}}" "${ARGV${j}}" content "${content}")
    endforeach()
    get_filename_component(name "${file}" NAME)
    set(output "${PATCHED_DIR}/${name}")
    set(old_content "")
    if(EXISTS "${output}")
        file(READ "${output}" old_content)
    endif()
    if(NOT "${old_content}" STREQUAL "${content}")
        file(WRITE "${output}" "${content}")
    endif()
endfunction()

matter_lock_patch(platform/ESP32/ESP32DnssdImpl.cpp
[==[
static constexpr size_t kMaxResults     = 20;
]==]
[==[
static constexpr size_t kMaxResults     = 20;
// A query only completes before its timeout when it has the maximum number of results. When resolving a specific instance,
// the first answer is enough. All IP addresses in that answer belong to the same result.
static constexpr size_t kMaxResolveResults = 1;
]==]
[==[
CHIP_ERROR EspDnssdInit(DnssdAsyncReturnCallback initCallback, DnssdAsyncReturnCallback errorCallback, void * context)
{
    CHIP_ERROR error = CHIP_NO_ERROR;
    esp_err_t espError;

    espError = mdns_init();
    VerifyOrExit(espError == ESP_OK, error = CHIP_ERROR_INTERNAL);

exit:
    if (espError != ESP_OK)
    {
        ChipLogError(DeviceLayer, "esp mdns internal error: %s", esp_err_to_name(espError));
    }
    initCallback(context, error);

]==]
[==[
// Set while EspDnssdInit() is waiting for the first IPv6 address.
static DnssdAsyncReturnCallback sPendingInitCallback = nullptr;
static void * sPendingInitContext                    = nullptr;

static bool HasIPv6Address()
{
    using DeviceLayer::Internal::ESP32Utils;
    return ESP32Utils::HasIPv6LinkLocalAddress(ESP32Utils::kDefaultWiFiStationNetifKey) ||
        ESP32Utils::HasIPv6LinkLocalAddress(ESP32Utils::kDefaultEthernetNetifKey);
}

static void CompleteInitOnIPv6Address(const DeviceLayer::ChipDeviceEvent * event, intptr_t arg)
{
    VerifyOrReturn(event->Type == DeviceLayer::DeviceEventType::kInterfaceIpAddressChanged &&
                   event->InterfaceIpAddressChanged.Type == DeviceLayer::InterfaceIpChangeType::kIpV6_Assigned);

    DeviceLayer::PlatformMgr().RemoveEventHandler(CompleteInitOnIPv6Address, arg);

    DnssdAsyncReturnCallback initCallback = sPendingInitCallback;
    void * context                        = sPendingInitContext;
    sPendingInitCallback                  = nullptr;
    sPendingInitContext                   = nullptr;

    VerifyOrReturn(initCallback != nullptr);
    initCallback(context, CHIP_NO_ERROR);
}

CHIP_ERROR EspDnssdInit(DnssdAsyncReturnCallback initCallback, DnssdAsyncReturnCallback errorCallback, void * context)
{
    CHIP_ERROR error   = CHIP_NO_ERROR;
    esp_err_t espError = mdns_init();

    if (espError != ESP_OK)
    {
        ChipLogError(DeviceLayer, "esp mdns internal error: %s", esp_err_to_name(espError));
        error = CHIP_ERROR_INTERNAL;
    }
    else if (!HasIPv6Address())
    {
        // Completing the initialization tells the application that it can communicate with other nodes, e.g. to resume
        // persisted subscriptions. Queries that are sent before there is a network just time out, so wait for an IPv6
        // address first, like minimal mDNS does.
        error = DeviceLayer::PlatformMgr().AddEventHandler(CompleteInitOnIPv6Address, 0);
        if (error == CHIP_NO_ERROR)
        {
            ChipLogProgress(DeviceLayer, "Waiting for an IPv6 address to complete the DNS-SD initialization");
            sPendingInitCallback = initCallback;
            sPendingInitContext  = context;
            return CHIP_NO_ERROR;
        }
    }

    initCallback(context, error);
]==]
[==[

    if (strcmp(service->mHostName, "") != 0)
]==]
[==[
    char currentHostName[MDNS_NAME_BUF_LEN] = "";

    // The mDNS component only has one host name of its own. If the application has already set it, add the services to that
    // host instead of renaming it.
    const bool hasHostName = mdns_hostname_get(currentHostName) == ESP_OK && currentHostName[0] != '\0';
    if (!hasHostName && strcmp(service->mHostName, "") != 0)
]==]
[==[
        mdns_service_subtype_add_for_host(service->mName, service->mType, GetProtocolString(service->mProtocol), service->mHostName,
]==]
[==[
        // Don't look up the service by service->mHostName, because the application may have set another host name.
        mdns_service_subtype_add_for_host(service->mName, service->mType, GetProtocolString(service->mProtocol), nullptr,
]==]
[==[
                                                                        kMaxResults, MdnsQueryNotifier);
]==]
[==[
                                                                        kMaxResolveResults, MdnsQueryNotifier);
]==]
[==[
                                                         MDNS_TYPE_SRV, kTimeoutMilli, kMaxResults, MdnsQueryNotifier);
    VerifyOrReturnError(querySrv, CHIP_ERROR_NO_MEMORY);
    mdns_search_once_t * queryTxt = mdns_query_async_new(service->mName, service->mType, GetProtocolString(service->mProtocol),
                                                         MDNS_TYPE_TXT, kTimeoutMilli, kMaxResults, MdnsQueryNotifier);
]==]
[==[
                                                         MDNS_TYPE_SRV, kTimeoutMilli, kMaxResolveResults, MdnsQueryNotifier);
    VerifyOrReturnError(querySrv, CHIP_ERROR_NO_MEMORY);
    mdns_search_once_t * queryTxt = mdns_query_async_new(service->mName, service->mType, GetProtocolString(service->mProtocol),
                                                         MDNS_TYPE_TXT, kTimeoutMilli, kMaxResolveResults, MdnsQueryNotifier);
]==])

matter_lock_patch(lib/dnssd/Discovery_ImplPlatform.cpp
[==[
} // namespace

void DiscoveryImplPlatform::HandleNodeIdResolve(void * context, DnssdService * result, const Span<Inet::IPAddress> & addresses,
                                                CHIP_ERROR error)
{
    DiscoveryImplPlatform * impl = static_cast<DiscoveryImplPlatform *>(context);
]==]
[==[
// The platform doesn't report which node it failed to resolve, so remember the node of every active request.
struct NodeIdRequest
{
    uintptr_t id = 0; // 0 if unused
    PeerId peerId;
};
constexpr size_t kMaxNodeIdRequests = 8;

NodeIdRequest sNodeIdRequests[kMaxNodeIdRequests];
uintptr_t sLastNodeIdRequestId = 0;

// Returns the context to pass to the platform. This is an ID instead of a pointer, so that it's safe if the platform calls
// the callback more than once, or after the request has been dropped.
void * AddNodeIdRequest(const PeerId & peerId)
{
    // Unused requests have the lowest ID. If all of them are in use, replace the oldest one. A failure of that request is then no
    // longer reported.
    NodeIdRequest * request = &sNodeIdRequests[0];
    for (NodeIdRequest & candidate : sNodeIdRequests)
    {
        if (candidate.id < request->id)
        {
            request = &candidate;
        }
    }

    if (++sLastNodeIdRequestId == 0)
    {
        ++sLastNodeIdRequestId;
    }
    request->id     = sLastNodeIdRequestId;
    request->peerId = peerId;
    return reinterpret_cast<void *>(request->id);
}

// Returns an empty PeerId if the request is unknown.
PeerId TakeNodeIdRequest(void * context)
{
    const uintptr_t id = reinterpret_cast<uintptr_t>(context);
    VerifyOrReturnValue(id != 0, PeerId());

    for (NodeIdRequest & request : sNodeIdRequests)
    {
        if (request.id == id)
        {
            const PeerId peerId = request.peerId;
            request             = NodeIdRequest();
            return peerId;
        }
    }
    return PeerId();
}

} // namespace

void DiscoveryImplPlatform::HandleNodeIdResolve(void * context, DnssdService * result, const Span<Inet::IPAddress> & addresses,
                                                CHIP_ERROR error)
{
    DiscoveryImplPlatform * impl = &GetInstance();
    const PeerId requestedPeerId = TakeNodeIdRequest(context);
]==]
[==[
    if (CHIP_NO_ERROR != error)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(PeerId(), error);
        return;
    }

    if (result == nullptr)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(PeerId(), CHIP_ERROR_UNKNOWN_RESOURCE_ID);
        return;
    }

    PeerId peerId;
    error = ExtractIdFromInstanceName(result->mName, &peerId);
    if (CHIP_NO_ERROR != error)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(PeerId(), error);
        return;
    }
]==]
[==[
    if (CHIP_NO_ERROR != error)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(requestedPeerId, error);
        return;
    }

    if (result == nullptr)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(requestedPeerId, CHIP_ERROR_UNKNOWN_RESOURCE_ID);
        return;
    }

    PeerId peerId;
    error = ExtractIdFromInstanceName(result->mName, &peerId);
    if (CHIP_NO_ERROR != error)
    {
        impl->mOperationalDelegate->OnOperationalNodeResolutionFailed(requestedPeerId, error);
        return;
    }
]==]
[==[
    return ChipDnssdResolve(&service, Inet::InterfaceId::Null(), HandleNodeIdResolve, this);
]==]
[==[
    void * requestContext = AddNodeIdRequest(peerId);
    CHIP_ERROR error      = ChipDnssdResolve(&service, Inet::InterfaceId::Null(), HandleNodeIdResolve, requestContext);
    if (error != CHIP_NO_ERROR)
    {
        (void) TakeNodeIdRequest(requestContext);
    }
    return error;
]==]
[==[
void DiscoveryImplPlatform::NodeIdResolutionNoLongerNeeded(const PeerId & peerId)
{
]==]
[==[
void DiscoveryImplPlatform::NodeIdResolutionNoLongerNeeded(const PeerId & peerId)
{
    for (NodeIdRequest & request : sNodeIdRequests)
    {
        if (request.id != 0 && request.peerId == peerId)
        {
            request = NodeIdRequest();
        }
    }

]==])

if(CONFIG_ENABLE_WIFI_STATION)
matter_lock_patch(platform/ESP32/ConnectivityManagerImpl_WiFi.cpp
[==[
    mLastStationConnectFailTime   = System::Clock::kZero;
    mWiFiStationMode              = kWiFiStationMode_Disabled;
    mWiFiStationState             = kWiFiStationState_NotConnected;
    mWiFiStationReconnectInterval = System::Clock::Milliseconds32(CHIP_DEVICE_CONFIG_WIFI_STATION_RECONNECT_INTERVAL);

    mFlags.SetRaw(0);
]==]
[==[
    // The application can take control of the station interface before the Matter stack is initialized.
    const bool isApplicationControlled = (mWiFiStationMode == kWiFiStationMode_ApplicationControlled);

    mLastStationConnectFailTime   = System::Clock::kZero;
    mWiFiStationMode              = isApplicationControlled ? kWiFiStationMode_ApplicationControlled : kWiFiStationMode_Disabled;
    mWiFiStationState             = kWiFiStationState_NotConnected;
    mWiFiStationReconnectInterval = System::Clock::Milliseconds32(CHIP_DEVICE_CONFIG_WIFI_STATION_RECONNECT_INTERVAL);

    mFlags.SetRaw(0);

    if (isApplicationControlled)
    {
        // Leave the WiFi mode and configuration alone and only track the state of the station interface.
        return DeviceLayer::SystemLayer().ScheduleWork(DriveStationState, NULL);
    }
]==])
else()
    file(REMOVE "${PATCHED_DIR}/ConnectivityManagerImpl_WiFi.cpp")  # of an earlier build with Wi-Fi
endif()

set(EXPLANT_SRC_DIRS_LIST "${ESP32_PLATFORM_DIR}"
                          "${ESP32_PLATFORM_DIR}/route_hook"
                          "${PATCHED_DIR}")

set(EXPLANT_INCLUDE_DIRS_LIST "${ESP32_PLATFORM_DIR}"
                              "${ESP32_PLATFORM_DIR}/bluedroid"
                              "${ESP32_PLATFORM_DIR}/nimble"
                              "${ESP32_PLATFORM_DIR}/route_hook")

# The first two are built from PATCHED_DIR, like Discovery_ImplPlatform.cpp below
set(excluded ESP32DnssdImpl.cpp
             ConnectivityManagerImpl_WiFi.cpp
             NetworkCommissioningDriver_Ethernet.cpp
             OpenthreadLauncher.cpp
             OpenthreadLauncher_LwIP.cpp
             OpenthreadLauncher_NoLwIP.cpp
             ThreadStackManagerImpl.cpp
             DiagnosticDataProviderImpl_OT.cpp
             ESP32Utils_NoLwIP.cpp
             PlatformManagerImpl_NoLwIP.cpp)

if(NOT CONFIG_ENABLE_WIFI_STATION AND NOT CONFIG_ENABLE_WIFI_AP)
    list(APPEND excluded NetworkCommissioningDriver.cpp)
endif()
if(NOT CONFIG_ENABLE_ROUTE_HOOK OR (NOT CONFIG_ENABLE_WIFI_STATION AND NOT CONFIG_ENABLE_WIFI_AP))
    list(APPEND excluded route_hook/ESP32RouteHook.c route_hook/ESP32RouteTable.c)
endif()
if(NOT CONFIG_ENABLE_ETHERNET_TELEMETRY)
    list(APPEND excluded ConnectivityManagerImpl_Ethernet.cpp)
endif()
if(NOT CONFIG_ENABLE_OTA_REQUESTOR)
    list(APPEND excluded OTAImageProcessorImpl.cpp)
endif()
if(NOT CONFIG_ENABLE_ESP32_FACTORY_DATA_PROVIDER)
    list(APPEND excluded ESP32FactoryDataProvider.cpp)
endif()
if(NOT CONFIG_ENABLE_ESP32_DEVICE_INFO_PROVIDER)
    list(APPEND excluded ESP32DeviceInfoProvider.cpp StaticESP32DeviceInfoProvider.cpp)
endif()
if(NOT CONFIG_SEC_CERT_DAC_PROVIDER)
    list(APPEND excluded ESP32SecureCertDataProvider.cpp ESP32SecureCertDACProvider.cpp)
endif()
if(NOT CONFIG_USE_ESP32_ECDSA_PERIPHERAL)
    list(APPEND excluded ESP32CHIPCryptoPAL.cpp)
endif()
foreach(mode Internal External Default)
    string(TOUPPER ${mode} mode_upper)
    if(NOT CONFIG_CHIP_MEM_ALLOC_MODE_${mode_upper})
        list(APPEND excluded CHIPMem-Platform${mode}.cpp)
    endif()
endforeach()

set(EXPLANT_EXCLUDE_SRCS_LIST "${MATTER_SDK_PATH}/src/lib/dnssd/Discovery_ImplPlatform.cpp")
foreach(file ${excluded})
    list(APPEND EXPLANT_EXCLUDE_SRCS_LIST "${ESP32_PLATFORM_DIR}/${file}")
endforeach()

# The headers are still those in platform/ESP32. So let the SDK generate its usual CHIPDeviceBuildConfig.h ...
set(CONFIG_CHIP_ENABLE_EXTERNAL_PLATFORM "")
# ... and define what the generated headers leave out because of the option in sdkconfig.h, and what the esp_matter
# component then expects (EXTERNAL_...). This runs at the end of the CMakeLists.txt of the SDK, when its target exists.
# PUBLIC: also for the files of ESPHome.
cmake_language(DEFER CALL target_compile_options "${COMPONENT_LIB}" PUBLIC
    "-DCHIP_DEVICE_LAYER_TARGET=ESP32"
    "-DCHIP_DEVICE_PLATFORM_CONFIG_INCLUDE=<platform/ESP32/CHIPDevicePlatformConfig.h>"
    "-DCHIP_PLATFORM_CONFIG_INCLUDE=<platform/ESP32/CHIPPlatformConfig.h>"
    "-DSYSTEM_PLATFORM_CONFIG_INCLUDE=<platform/ESP32/SystemPlatformConfig.h>"
    "-DINET_PLATFORM_CONFIG_INCLUDE=<platform/ESP32/InetPlatformConfig.h>"
    "-DBLE_PLATFORM_CONFIG_INCLUDE=<platform/ESP32/BlePlatformConfig.h>"
    "-DEXTERNAL_ESP32UTILS_HEADER=<platform/ESP32/ESP32Utils.h>"
    "-DEXTERNAL_ESP32OTAIMAGEPROCESSORIMPL_HEADER=<platform/ESP32/OTAImageProcessorImpl.h>"
    "-DEXTERNAL_ESP32DEVICEINFOPROVIDER_HEADER=<platform/ESP32/ESP32DeviceInfoProvider.h>"
    "-DEXTERNAL_ESP32FACTORYDATAPROVIDER_HEADER=<platform/ESP32/ESP32FactoryDataProvider.h>"
    "-DEXTERNAL_ESP32SECURECERTDACPROVIDER_HEADER=<platform/ESP32/ESP32SecureCertDACProvider.h>"
    "-DEXTERNAL_ESP32SECURECERTDATAPROVIDER_HEADER=<platform/ESP32/ESP32SecureCertDataProvider.h>")
