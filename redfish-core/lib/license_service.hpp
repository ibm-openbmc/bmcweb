#pragma once

#include "app.hpp"
#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "http_request.hpp"
#include "http_response.hpp"
#include "license_messages.hpp"
#include "logging.hpp"
#include "registries/privilege_registry.hpp"
#include "utils/dbus_utils.hpp"
#include "utils/json_utils.hpp"
#include "utils/time_utils.hpp"

#include <boost/asio/error.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/http/verb.hpp>
#include <boost/container/flat_map.hpp>
#include <boost/url/format.hpp>
#include <sdbusplus/bus/match.hpp>
#include <sdbusplus/message.hpp>
#include <sdbusplus/message/native_types.hpp>
#include <sdbusplus/unpack_properties.hpp>

#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
namespace redfish
{

static std::unique_ptr<sdbusplus::match>& getLicenseActivationStatusMatch()
{
    static std::unique_ptr<sdbusplus::match> licenseActivationStatusMatch;
    return licenseActivationStatusMatch;
}

inline void getLicenseEntryCollection(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    sdbusplus::message::object_path path("/xyz/openbmc_project/license");
    dbus::utility::getManagedObjects(
        "xyz.openbmc_project.PLDM", path,
        // ast-grep-ignore: long-lambda
        [asyncResp](const boost::system::error_code& ec,
                    const dbus::utility::ManagedObjectType& resp) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("LicenseEntry resp_handler got error {}", ec);
                // continue here to show zero members
                asyncResp->res.jsonValue["Members"] = nlohmann::json::array();
                asyncResp->res.jsonValue["Members@odata.count"] = 0;
                return;
            }

            nlohmann::json& entriesArray = asyncResp->res.jsonValue["Members"];
            entriesArray = nlohmann::json::array();

            for (const auto& object : resp)
            {
                std::string entryID = object.first.filename();
                if (entryID.empty())
                {
                    continue;
                }
                entriesArray.push_back({});
                nlohmann::json& thisEntry = entriesArray.back();
                thisEntry["@odata.id"] = boost::urls::format(
                    "/redfish/v1/LicenseService/Licenses/{}", entryID);
            }
            asyncResp->res.jsonValue["Members@odata.count"] =
                entriesArray.size();
        });
}

inline void requestRoutesLicenseService(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/LicenseService/")
        .privileges(redfish::privileges::getLicenseService)
        .methods(boost::beast::http::verb::get)(
            // ast-grep-ignore: long-lambda
            [](const crow::Request&,
               const std::shared_ptr<bmcweb::AsyncResp>& asyncResp) {
                asyncResp->res.jsonValue["@odata.id"] =
                    "/redfish/v1/LicenseService";
                asyncResp->res.jsonValue["@odata.type"] =
                    "#LicenseService.v1_0_0.LicenseService";
                asyncResp->res.jsonValue["Name"] = "License Service";
                asyncResp->res.jsonValue["Id"] = "LicenseService";

                asyncResp->res.jsonValue["Licenses"]["@odata.id"] =
                    "/redfish/v1/LicenseService/Licenses";
            });
}

static void resetLicenseActivationStatus(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    std::string value{"com.ibm.License.LicenseManager.Status.Pending"};
    crow::connections::systemBus->async_method_call(
        // ast-grep-ignore: long-lambda
        [asyncResp](const boost::system::error_code& ec) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("DBUS response error: Unable to set "
                                 "the LicenseString property {}",
                                 ec);
                messages::internalError(asyncResp->res);
                return;
            }
            getLicenseActivationStatusMatch().reset();
        },
        "com.ibm.License.Manager", "/com/ibm/license",
        "org.freedesktop.DBus.Properties", "Set",
        "com.ibm.License.LicenseManager", "LicenseActivationStatus",
        std::variant<std::string>(value));
}

static void resetLicenseString(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    std::string value;
    crow::connections::systemBus->async_method_call(
        // ast-grep-ignore: long-lambda
        [asyncResp](const boost::system::error_code& ec) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("DBUS response error: Unable to set "
                                 "the LicenseString property {}",
                                 ec);
                messages::internalError(asyncResp->res);
                return;
            }
            resetLicenseActivationStatus(asyncResp);
        },
        "com.ibm.License.Manager", "/com/ibm/license",
        "org.freedesktop.DBus.Properties", "Set",
        "com.ibm.License.LicenseManager", "LicenseString",
        std::variant<std::string>(value));
}

inline void getLicenseActivationAck(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& status, const std::string& licenseString)
{
    if (status == "com.ibm.License.LicenseManager.Status.ActivationFailed")
    {
        BMCWEB_LOG_WARNING("LicenseActivationStatus: ActivationFailed");
        messages::installFailed(asyncResp->res,
                                std::string_view("ActivationFailed"));
    }
    else if (status == "com.ibm.License.LicenseManager.Status.InvalidLicense")
    {
        BMCWEB_LOG_WARNING("LicenseActivationStatus: InvalidLicense");
        messages::invalidLicense(asyncResp->res);
    }
    else if (status == "com.ibm.License.LicenseManager.Status.IncorrectSystem")
    {
        BMCWEB_LOG_WARNING("LicenseActivationStatus: IncorrectSystem");
        messages::notApplicableToTarget(asyncResp->res);
    }
    else if (status ==
             "com.ibm.License.LicenseManager.Status.IncorrectSequence")
    {
        BMCWEB_LOG_WARNING("LicenseActivationStatus: IncorrectSequence");
        messages::notApplicableToTarget(asyncResp->res);
    }
    else if (status == "com.ibm.License.LicenseManager.Status.InvalidHostState")
    {
        BMCWEB_LOG_WARNING("LicenseActivationStatus: InvalidHostState");
        messages::installFailed(asyncResp->res,
                                std::string_view("InvalidHostState"));
    }
    else if (status == "com.ibm.License.LicenseManager.Status.Activated")
    {
        BMCWEB_LOG_INFO("License Activated");
        messages::licenseInstalled(asyncResp->res, licenseString);
    }
    else
    {
        auto ires = asyncResp->res.resultInt();
        BMCWEB_LOG_ERROR("License Activation Failed: {}", ires);
        messages::internalError(asyncResp->res);
    }
    // Reset LicenseString D-bus property to empty string
    // after request status populated by pldmd.
    resetLicenseString(asyncResp);
}

static void handleLicensePost(
    const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    std::string licenseString;
    if (!json_util::readJsonAction(req, asyncResp->res, "LicenseString",
                                   licenseString))
    {
        return;
    }

    if (licenseString.empty())
    {
        messages::propertyMissing(asyncResp->res, "LicenseString");
        return;
    }

    // Only allow one License install at a time
    if (getLicenseActivationStatusMatch() != nullptr)
    {
        messages::resourceInUse(asyncResp->res);
        return;
    }

    std::shared_ptr<boost::asio::steady_timer> timeout =
        std::make_shared<boost::asio::steady_timer>(
            crow::connections::systemBus->get_io_context());
    timeout->expires_after(std::chrono::seconds(20));
    crow::connections::systemBus->async_method_call(
        // ast-grep-ignore: long-lambda
        [timeout, asyncResp,
         licenseString](const boost::system::error_code& ec) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("LicenseString resp_handler got error {}", ec);
                messages::internalError(asyncResp->res);
                return;
            }

            auto timeoutHandler =
                // ast-grep-ignore: long-lambda
                [asyncResp, timeout](const boost::system::error_code& errCode) {
                    if (errCode)
                    {
                        if (errCode != boost::asio::error::operation_aborted)
                        {
                            BMCWEB_LOG_ERROR("Async_wait failed {}", errCode);
                            messages::internalError(asyncResp->res);
                            return;
                        }
                    }
                    else
                    {
                        resetLicenseString(asyncResp);
                        BMCWEB_LOG_WARNING(
                            "Timed out waiting for HostInterface to "
                            "serve license upload request");
                        messages::serviceTemporarilyUnavailable(asyncResp->res,
                                                                "60");
                        return;
                    }
                };

            timeout->async_wait(timeoutHandler);

            // ast-grep-ignore: long-lambda
            auto callback = [asyncResp, timeout,
                             licenseString](sdbusplus::message_t& m) {
                BMCWEB_LOG_DEBUG("Response Matched ");
                boost::container::flat_map<std::string,
                                           std::variant<std::string>>
                    values;
                std::string iface;
                m.read(iface, values);
                if (iface == "com.ibm.License.LicenseManager")
                {
                    auto findStatus = values.find("LicenseActivationStatus");
                    if (findStatus != values.end())
                    {
                        BMCWEB_LOG_INFO("Found Status property change");
                        std::string* status =
                            std::get_if<std::string>(&(findStatus->second));
                        if (status == nullptr)
                        {
                            messages::internalError(asyncResp->res);
                            return;
                        }
                        // Ignore D-bus propertyChanged signal for
                        // status value "Pending"
                        if (*status ==
                            "com.ibm.License.LicenseManager.Status.Pending")
                        {
                            return;
                        }
                        getLicenseActivationAck(asyncResp, *status,
                                                licenseString);
                        timeout->cancel();
                    }
                }
            };

            getLicenseActivationStatusMatch() =
                std::make_unique<sdbusplus::match>(
                    *crow::connections::systemBus,
                    "interface='org.freedesktop.DBus.Properties',type='"
                    "signal',"
                    "member='PropertiesChanged',path='/com/ibm/license'",
                    callback);
        },
        "com.ibm.License.Manager", "/com/ibm/license",
        "org.freedesktop.DBus.Properties", "Set",
        "com.ibm.License.LicenseManager", "LicenseString",
        std::variant<std::string>(licenseString));
}
inline void requestRoutesLicenseEntryCollection(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/LicenseService/Licenses/")
        .privileges(redfish::privileges::getLicenseCollection)
        .methods(boost::beast::http::verb::get)(
            [](const crow::Request&,
               const std::shared_ptr<bmcweb::AsyncResp>& asyncResp) {
                asyncResp->res.jsonValue["@odata.type"] =
                    "#LicenseCollection.LicenseCollection";
                asyncResp->res.jsonValue["@odata.id"] =
                    "/redfish/v1/LicenseService/Licenses";
                asyncResp->res.jsonValue["Name"] = "License Collection";

                getLicenseEntryCollection(asyncResp);
            });

    BMCWEB_ROUTE(app, "/redfish/v1/LicenseService/Licenses/")
        .privileges(redfish::privileges::postLicenseCollection)
        .methods(boost::beast::http::verb::post)(handleLicensePost);
}

inline void translateLicenseTypeDbusToRedfish(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& licenseType)
{
    if (licenseType == "com.ibm.License.Entry.LicenseEntry.Type.Purchased")
    {
        asyncResp->res.jsonValue["LicenseType"] = "Production";
    }
    else if (licenseType == "com.ibm.License.Entry.LicenseEntry.Type.Prototype")
    {
        asyncResp->res.jsonValue["LicenseType"] = "Prototype";
    }
    else if (licenseType == "com.ibm.License.Entry.LicenseEntry.Type.Trial")
    {
        asyncResp->res.jsonValue["LicenseType"] = "Trial";
    }
    else
    {
        // Any other values would be invalid
        BMCWEB_LOG_ERROR("LicenseType value was not valid: {}", licenseType);
        messages::internalError(asyncResp->res);
    }
}

inline void translateAuthorizationTypeDbusToRedfish(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& authorizationType)
{
    if (authorizationType ==
        "com.ibm.License.Entry.LicenseEntry.AuthorizationType.Unlimited")
    {
        asyncResp->res.jsonValue["AuthorizationScope"] = "Service";
    }
    else if (authorizationType ==
             "com.ibm.License.Entry.LicenseEntry.AuthorizationType.Device")
    {
        asyncResp->res.jsonValue["AuthorizationScope"] = "Device";
    }
    else if (authorizationType ==
             "com.ibm.License.Entry.LicenseEntry.AuthorizationType.Capacity")
    {
        asyncResp->res.jsonValue["AuthorizationScope"] = "Capacity";
    }
    else
    {
        // Any other values would be invalid
        BMCWEB_LOG_ERROR("AuthorizationType value is not valid: {}",
                         authorizationType);
        messages::internalError(asyncResp->res);
    }
}

inline void getLicenseEntryById(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& licenseEntryID)
{
    sdbusplus::message::object_path path("/xyz/openbmc_project/license");
    dbus::utility::getManagedObjects(
        "xyz.openbmc_project.PLDM", path,
        // ast-grep-ignore: long-lambda
        [asyncResp,
         licenseEntryID](const boost::system::error_code& ec,
                         const dbus::utility::ManagedObjectType& resp) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("LicenseEntry resp_handler got error {}",
                                 ec.value());
                messages::internalError(asyncResp->res);
                return;
            }

            std::string licenseEntryPath =
                "/xyz/openbmc_project/license/entry/" + licenseEntryID;

            for (const auto& objectPath : resp)
            {
                if (objectPath.first.str == licenseEntryPath)
                {
                    std::string name;
                    std::string type;
                    std::string authType;
                    std::string serial;
                    uint32_t authDeviceNum = 0;
                    uint64_t expirationTime = 0;
                    bool available = false;
                    bool state = false;

                    for (const auto& interfaceMap : objectPath.second)
                    {
                        if (interfaceMap.first ==
                            "com.ibm.License.Entry.LicenseEntry")
                        {
                            const bool success =
                                sdbusplus::unpackPropertiesNoThrow(
                                    dbus_utils::UnpackErrorPrinter(),
                                    interfaceMap.second, "Name", name, "Type",
                                    type, "AuthorizationType", authType,
                                    "AuthDeviceNumber", authDeviceNum,
                                    "ExpirationTime", expirationTime,
                                    "SerialNumber", serial);
                            if (!success)
                            {
                                messages::internalError(asyncResp->res);
                                return;
                            }
                        }
                        else if (
                            interfaceMap.first ==
                            "xyz.openbmc_project.State.Decorator.Availability")
                        {
                            for (const auto& propertyMap : interfaceMap.second)
                            {
                                if (propertyMap.first == "Available")
                                {
                                    const bool* availablePtr =
                                        std::get_if<bool>(&propertyMap.second);
                                    if (availablePtr == nullptr)
                                    {
                                        messages::internalError(asyncResp->res);
                                        break;
                                    }
                                    available = *availablePtr;
                                }
                            }
                        }
                        if (interfaceMap.first ==
                            "xyz.openbmc_project.State.Decorator."
                            "OperationalStatus")
                        {
                            for (const auto& propertyMap : interfaceMap.second)
                            {
                                if (propertyMap.first == "Functional")
                                {
                                    const bool* functionalPtr =
                                        std::get_if<bool>(&propertyMap.second);
                                    if (functionalPtr == nullptr)
                                    {
                                        messages::internalError(asyncResp->res);
                                        break;
                                    }
                                    state = *functionalPtr;
                                }
                            }
                        }
                    }
                    asyncResp->res.jsonValue["@odata.type"] =
                        "#License.v1_0_0.License";
                    asyncResp->res.jsonValue["@odata.id"] = boost::urls::format(
                        "/redfish/v1/LicenseService/Licenses/{}",
                        licenseEntryID);
                    asyncResp->res.jsonValue["Id"] = licenseEntryID;
                    asyncResp->res.jsonValue["SerialNumber"] = serial;
                    asyncResp->res.jsonValue["Name"] = name;
                    // An expiration time of 0 is a permanent license
                    if (expirationTime == 0)
                    {
                        asyncResp->res.jsonValue["ExpirationDate"] = nullptr;
                    }
                    else
                    {
                        asyncResp->res.jsonValue["ExpirationDate"] =
                            redfish::time_utils::getDateTimeUint(
                                expirationTime);
                    }
                    translateLicenseTypeDbusToRedfish(asyncResp, type);
                    translateAuthorizationTypeDbusToRedfish(asyncResp,
                                                            authType);
                    asyncResp->res.jsonValue["MaxAuthorizedDevices"] =
                        authDeviceNum;

                    if (available)
                    {
                        asyncResp->res.jsonValue["Status"]["Health"] = "OK";
                        if (state)
                        {
                            asyncResp->res.jsonValue["Status"]["State"] =
                                "Enabled";
                        }
                        else
                        {
                            asyncResp->res.jsonValue["Status"]["State"] =
                                "Disabled";
                        }
                    }
                    else
                    {
                        asyncResp->res.jsonValue["Status"]["Health"] =
                            "Critical";
                        asyncResp->res.jsonValue["Status"]["State"] =
                            "UnavailableOffline";
                    }
                    return;
                }
            }
            BMCWEB_LOG_WARNING("LicenseEntry not found");
            messages::resourceNotFound(asyncResp->res, "LicenseEntry",
                                       licenseEntryID);
        });
}

inline void requestRoutesLicenseEntry(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/LicenseService/Licenses/<str>/")
        .privileges(redfish::privileges::getLicense)
        .methods(boost::beast::http::verb::get)(
            [](const crow::Request&,
               const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
               const std::string& param) {
                getLicenseEntryById(asyncResp, param);
            });
}
} // namespace redfish
