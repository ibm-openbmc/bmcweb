// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors
#pragma once

#include "bmcweb_config.h"

#include "app.hpp"
#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "http_request.hpp"
#include "http_response.hpp"
#include "logging.hpp"
#include "query.hpp"
#include "registries/privilege_registry.hpp"
#include "utils/bios_utils.hpp"
#include "utils/json_utils.hpp"
#include "utils/sw_utils.hpp"

#include <sys/types.h>

#include <boost/beast/http/verb.hpp>
#include <boost/container/flat_map.hpp>
#include <boost/url/format.hpp>
#include <sdbusplus/asio/property.hpp>

#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace redfish
{
/**
 * BiosService class supports handle get method for bios.
 */
using BiosBaseTableType = boost::container::flat_map<
    std::string,
    std::tuple<
        std::string, bool, std::string, std::string, std::string,
        std::variant<int64_t, std::string>, std::variant<int64_t, std::string>,
        std::vector<
            std::tuple<std::string, std::variant<int64_t, std::string>>>>>;
using BiosBaseTableItemType = std::pair<
    std::string,
    std::tuple<
        std::string, bool, std::string, std::string, std::string,
        std::variant<int64_t, std::string>, std::variant<int64_t, std::string>,
        std::vector<
            std::tuple<std::string, std::variant<int64_t, std::string>>>>>;
using OptionsItemType =
    std::tuple<std::string, std::variant<int64_t, std::string>>;

enum PendingAttributesIndex
{
    pendingAttrType = 0,
    pendingAttrValue
};

enum BiosBaseTableIndex
{
    biosBaseAttrType = 0,
    biosBaseReadonlyStatus,
    biosBaseDisplayName,
    biosBaseDescription,
    biosBaseMenuPath,
    biosBaseCurrValue,
    biosBaseDefaultValue,
    biosBaseOptions
};

using PendingAttributesType = boost::container::flat_map<
    std::string, std::tuple<std::string, std::variant<int64_t, std::string>>>;
using PendingAttributesItemType =
    std::pair<std::string,
              std::tuple<std::string, std::variant<int64_t, std::string>>>;

enum OptionsItemIndex
{
    optItemType = 0,
    optItemValue
};

inline std::string mapAttrTypeToRedfish(const std::string_view typeDbus)
{
    std::string type;
    if (typeDbus ==
        "xyz.openbmc_project.BIOSConfig.Manager.AttributeType.Enumeration")
    {
        type = "Enumeration";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.AttributeType.String")
    {
        type = "String";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.AttributeType.Password")
    {
        type = "Password";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.AttributeType.Integer")
    {
        type = "Integer";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.AttributeType.Boolean")
    {
        type = "Boolean";
    }
    else
    {
        type = "UNKNOWN";
    }

    return type;
}

inline std::string mapBoundTypeToRedfish(const std::string_view typeDbus)
{
    std::string type;
    if (typeDbus ==
        "xyz.openbmc_project.BIOSConfig.Manager.BoundType.LowerBound")
    {
        type = "LowerBound";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.BoundType.UpperBound")
    {
        type = "UpperBound";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.BoundType.ScalarIncrement")
    {
        type = "ScalarIncrement";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.BoundType.MinStringLength")
    {
        type = "MinLength";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.BoundType.MaxStringLength")
    {
        type = "MaxLength";
    }
    else if (typeDbus ==
             "xyz.openbmc_project.BIOSConfig.Manager.BoundType.OneOf")
    {
        type = "OneOf";
    }
    else
    {
        type = "UNKNOWN";
    }

    return type;
}

using BaseTableItem = std::pair<
    std::string,
    std::tuple<
        std::string, bool, std::string, std::string, std::string,
        dbus::utility::DbusVariantType, dbus::utility::DbusVariantType,
        std::vector<std::tuple<std::string, dbus::utility::DbusVariantType>>>>;

using BaseTable = boost::container::flat_map<
    std::string,
    std::tuple<
        std::string, bool, std::string, std::string, std::string,
        dbus::utility::DbusVariantType, dbus::utility::DbusVariantType,
        std::vector<std::tuple<std::string, dbus::utility::DbusVariantType>>>>;

enum class BaseTableAttributeIndex
{
    Type = 0,
    ReadOnly,
    Name,
    Description,
    Path,
    CurrentValue,
    DefaultValue,
    Options
};

inline void populateRedfishFromBaseTable(crow::Response& response,
                                         const BaseTable& baseTable)
{
    nlohmann::json& attributes = response.jsonValue["Attributes"];
    attributes = nlohmann::json::object();
    for (const auto& item : baseTable)
    {
        bios_utils::addAttribute(
            attributes, item.first,
            std::get<static_cast<std::size_t>(BaseTableAttributeIndex::Type)>(
                item.second),
            std::get<static_cast<std::size_t>(
                BaseTableAttributeIndex::CurrentValue)>(item.second));
    }
}

inline void handleBiosManagerObjectForGetBiosAttributes(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& service)
{
    bios_utils::getBIOSManagerProperty<BaseTable>(
        asyncResp, "BaseBIOSTable", service,
        [asyncResp](const BaseTable& baseTable) {
            populateRedfishFromBaseTable(asyncResp->res, baseTable);
        });
}

inline void getBiosAttributes(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    bios_utils::getBIOSManagerObject(
        asyncResp, [asyncResp](const std::string& service) {
            handleBiosManagerObjectForGetBiosAttributes(asyncResp, service);
        });
}

inline void handleBiosServiceGet(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& systemName)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    if constexpr (BMCWEB_EXPERIMENTAL_REDFISH_MULTI_COMPUTER_SYSTEM)
    {
        // Option currently returns no systems.  TBD
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    if (systemName != BMCWEB_REDFISH_SYSTEM_URI_NAME)
    {
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    asyncResp->res.jsonValue["@odata.id"] = boost::urls::format(
        "/redfish/v1/Systems/{}/Bios", BMCWEB_REDFISH_SYSTEM_URI_NAME);
    asyncResp->res.jsonValue["@odata.type"] = "#Bios.v1_1_0.Bios";
    asyncResp->res.jsonValue["Name"] = "BIOS Configuration";
    asyncResp->res.jsonValue["Description"] = "BIOS Configuration Service";
    asyncResp->res.jsonValue["Id"] = "BIOS";
    asyncResp->res.jsonValue["Actions"]["#Bios.ResetBios"]["target"] =
        boost::urls::format(
            "/redfish/v1/Systems/{}/Bios/Actions/Bios.ResetBios",
            BMCWEB_REDFISH_SYSTEM_URI_NAME);
    asyncResp->res.jsonValue["@Redfish.Settings"]["@odata.type"] =
        "#Settings.v1_3_0.Settings";
    asyncResp->res
        .jsonValue["@Redfish.Settings"]["SettingsObject"]["@odata.id"] =
        boost::urls::format("/redfish/v1/Systems/{}/Bios/Settings",
                            BMCWEB_REDFISH_SYSTEM_URI_NAME);
    dbus::utility::checkDbusPathExists(
        std::string(bios_utils::biosConfigManagerPath),
        [asyncResp](bool exists) {
            if (exists)
            {
                getBiosAttributes(asyncResp);
            }
        });
    // Get the ActiveSoftwareImage and SoftwareImages
    sw_util::populateSoftwareInformation(asyncResp, sw_util::biosPurpose, "",
                                         true);
}

inline void afterGetBiosBaseTableRegistry(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const boost::system::error_code& ec, const BiosBaseTableType& baseBiosTable)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("getProperty failed: {}", ec.message());
        messages::resourceNotFound(asyncResp->res, "Registries/Bios", "Bios");
        return;
    }

    nlohmann::json& attributeArray =
        asyncResp->res.jsonValue["RegistryEntries"]["Attributes"];

    for (const BiosBaseTableItemType& item : baseBiosTable)
    {
        nlohmann::json attributeItem;
        nlohmann::json optionsArray = nlohmann::json::array();

        const std::string& itemType = std::get<biosBaseAttrType>(item.second);
        std::string attrType = mapAttrTypeToRedfish(itemType);
        if (attrType == "UNKNOWN")
        {
            BMCWEB_LOG_ERROR("attrType == UNKNOWN");
            messages::internalError(asyncResp->res);
            return;
        }

        attributeItem["AttributeName"] = item.first;
        attributeItem["Type"] = attrType;
        attributeItem["ReadOnly"] =
            std::get<biosBaseReadonlyStatus>(item.second);
        attributeItem["DisplayName"] =
            std::get<biosBaseDisplayName>(item.second);
        attributeItem["HelpText"] = std::get<biosBaseDescription>(item.second);

        if (!std::get<biosBaseMenuPath>(item.second).empty())
        {
            attributeItem["MenuPath"] = std::get<biosBaseMenuPath>(item.second);
        }

        if (attrType == "String" || attrType == "Enumeration")
        {
            const std::string* currValue = std::get_if<std::string>(
                &std::get<biosBaseCurrValue>(item.second));
            const std::string* defValue = std::get_if<std::string>(
                &std::get<biosBaseDefaultValue>(item.second));

            if ((currValue != nullptr) && !currValue->empty())
            {
                attributeItem["CurrentValue"] = *currValue;
            }
            if ((defValue != nullptr) && !defValue->empty())
            {
                attributeItem["DefaultValue"] = *defValue;
            }
        }
        else if (attrType == "Integer")
        {
            const int64_t* currValue =
                std::get_if<int64_t>(&std::get<biosBaseCurrValue>(item.second));
            const int64_t* defValue = std::get_if<int64_t>(
                &std::get<biosBaseDefaultValue>(item.second));

            attributeItem["CurrentValue"] =
                (currValue != nullptr) ? *currValue : 0;
            attributeItem["DefaultValue"] =
                (defValue != nullptr) ? *defValue : 0;
        }
        else if (attrType == "Boolean")
        {
            // Booleans are carried as int64_t over D-Bus
            const int64_t* currValue =
                std::get_if<int64_t>(&std::get<biosBaseCurrValue>(item.second));
            const int64_t* defValue = std::get_if<int64_t>(
                &std::get<biosBaseDefaultValue>(item.second));

            attributeItem["CurrentValue"] =
                ((currValue != nullptr) && (*currValue != 0));
            attributeItem["DefaultValue"] =
                ((defValue != nullptr) && (*defValue != 0));
        }
        else
        {
            BMCWEB_LOG_ERROR("Unsupported attribute type.");
            messages::internalError(asyncResp->res);
            return;
        }

        const std::vector<OptionsItemType>& optionsVector =
            std::get<biosBaseOptions>(item.second);
        for (const OptionsItemType& optItem : optionsVector)
        {
            nlohmann::json optItemJson;
            const std::string& strOptItemType = std::get<optItemType>(optItem);
            std::string optItemTypeRedfish =
                mapBoundTypeToRedfish(strOptItemType);
            if (optItemTypeRedfish == "UNKNOWN")
            {
                BMCWEB_LOG_ERROR("optItemTypeRedfish == UNKNOWN");
                messages::internalError(asyncResp->res);
                return;
            }

            if (optItemTypeRedfish == "OneOf")
            {
                const std::string* currValue =
                    std::get_if<std::string>(&std::get<optItemValue>(optItem));
                if (currValue != nullptr)
                {
                    optItemJson["ValueName"] = *currValue;
                    optionsArray.push_back(optItemJson);
                }
            }
            else
            {
                const int64_t* currValue =
                    std::get_if<int64_t>(&std::get<optItemValue>(optItem));
                if (currValue != nullptr)
                {
                    attributeItem[optItemTypeRedfish] = *currValue;
                }
            }
        }

        if (!optionsArray.empty())
        {
            attributeItem["Value"] = optionsArray;
        }

        attributeArray.push_back(attributeItem);
    }
}

inline void handleBiosAttributeRegistryGet(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }
    asyncResp->res.jsonValue["@odata.id"] =
        "/redfish/v1/Registries/BiosAttributeRegistry/BiosAttributeRegistry";
    asyncResp->res.jsonValue["@odata.type"] =
        "#AttributeRegistry.v1_3_2.AttributeRegistry";
    asyncResp->res.jsonValue["Name"] = "Bios Attribute Registry";
    asyncResp->res.jsonValue["Id"] = "BiosAttributeRegistry";
    asyncResp->res.jsonValue["RegistryVersion"] = "1.0.0";
    asyncResp->res.jsonValue["Language"] = "en";
    asyncResp->res.jsonValue["OwningEntity"] = "OpenBMC";
    asyncResp->res.jsonValue["RegistryEntries"]["Attributes"] =
        nlohmann::json::array();

    dbus::utility::getProperty<BiosBaseTableType>(
        std::string(bios_utils::biosConfigManagerService),
        std::string(bios_utils::biosConfigManagerPath),
        std::string(bios_utils::biosConfigManagerInterface), "BaseBIOSTable",
        [asyncResp](const boost::system::error_code& ec,
                    const BiosBaseTableType& baseBiosTable) {
            afterGetBiosBaseTableRegistry(asyncResp, ec, baseBiosTable);
        });
}

inline void afterGetPendingAttributes(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const boost::system::error_code& ec,
    const PendingAttributesType& pendingAttributes)
{
    if (ec)
    {
        BMCWEB_LOG_WARNING("getBiosSettings DBUS error: {}", ec);
        messages::resourceNotFound(asyncResp->res, "Systems/system/Bios",
                                   "Settings");
        return;
    }
    nlohmann::json& attributesJson = asyncResp->res.jsonValue["Attributes"];
    for (const PendingAttributesItemType& item : pendingAttributes)
    {
        const std::string& key = item.first;
        const std::string& itemType = std::get<pendingAttrType>(item.second);
        std::string attrType = mapAttrTypeToRedfish(itemType);
        if (attrType == "String" || attrType == "Enumeration")
        {
            const std::string* currValue = std::get_if<std::string>(
                &std::get<pendingAttrValue>(item.second));
            attributesJson.emplace(key, currValue != nullptr ? *currValue : "");
        }
        else if (attrType == "Integer")
        {
            const int64_t* currValue =
                std::get_if<int64_t>(&std::get<pendingAttrValue>(item.second));
            attributesJson.emplace(key, currValue != nullptr ? *currValue : 0);
        }
        else if (attrType == "Boolean")
        {
            // Booleans are carried as int64_t over D-Bus
            const int64_t* currValue =
                std::get_if<int64_t>(&std::get<pendingAttrValue>(item.second));
            attributesJson.emplace(key, ((currValue != nullptr) &&
                                         (*currValue != 0)));
        }
        else
        {
            BMCWEB_LOG_ERROR("Unsupported attribute type.");
            messages::internalError(asyncResp->res);
        }
    }
}

inline void handleBiosSettingsGet(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& systemName)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    if constexpr (BMCWEB_EXPERIMENTAL_REDFISH_MULTI_COMPUTER_SYSTEM)
    {
        // Option currently returns no systems.  TBD
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    if (systemName != BMCWEB_REDFISH_SYSTEM_URI_NAME)
    {
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }
    asyncResp->res.jsonValue["@odata.id"] = boost::urls::format(
        "/redfish/v1/Systems/{}/Bios/Settings", BMCWEB_REDFISH_SYSTEM_URI_NAME);
    asyncResp->res.jsonValue["@odata.type"] = "#Bios.v1_1_0.Bios";
    asyncResp->res.jsonValue["Name"] = "Bios Settings";
    asyncResp->res.jsonValue["Id"] = "BiosSettings";
    asyncResp->res.jsonValue["AttributeRegistry"] = "BiosAttributeRegistry";
    nlohmann::json attributes(nlohmann::json::value_t::object);
    asyncResp->res.jsonValue["Attributes"] = attributes;

    dbus::utility::getProperty<PendingAttributesType>(
        std::string(bios_utils::biosConfigManagerService),
        std::string(bios_utils::biosConfigManagerPath),
        std::string(bios_utils::biosConfigManagerInterface),
        "PendingAttributes",
        [asyncResp](const boost::system::error_code& ec,
                    const PendingAttributesType& pendingAttributes) {
            afterGetPendingAttributes(asyncResp, ec, pendingAttributes);
        });
}

inline void afterSetPendingAttributes(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const PendingAttributesType& pendingAttributes,
    const boost::system::error_code& ec1, const sdbusplus::message_t& msg)
{
    if (ec1)
    {
        const sd_bus_error* dbusError = msg.get_error();
        if (dbusError != nullptr)
        {
            std::string_view errorName(dbusError->name);

            if (errorName == "xyz.openbmc_project.Common.Error.InvalidArgument")
            {
                BMCWEB_LOG_WARNING("DBUS response error: {}", ec1);
                nlohmann::json pendingAttributesJson = nlohmann::json::array();
                for (const auto& attr : pendingAttributes)
                {
                    nlohmann::json attrJson;
                    attrJson["Name"] = attr.first;
                    attrJson["Type"] = std::get<0>(attr.second);

                    pendingAttributesJson.push_back(attrJson);
                }
                messages::propertyValueIncorrect(asyncResp->res, "Attributes",
                                                 pendingAttributesJson);
                return;
            }
        }
        BMCWEB_LOG_ERROR("BUS response error: {}", ec1);
        messages::internalError(asyncResp->res);
        return;
    }
}

inline void afterGetBiosBaseTablePatch(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const nlohmann::json::object_t& attrsJsonObj,
    const boost::system::error_code& ec, const BiosBaseTableType& baseBiosTable)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("getBiosAttributes DBUS error: {}", ec);
        messages::internalError(asyncResp->res);
        return;
    }

    boost::container::flat_map<
        std::string,
        std::tuple<bool, std::string,
                   boost::container::flat_map<
                       std::string, std::variant<int64_t, std::string>>>>
        biosAttrsType;

    for (const BiosBaseTableItemType& item : baseBiosTable)
    {
        const std::vector<OptionsItemType>& optionsVector =
            std::get<biosBaseOptions>(item.second);

        boost::container::flat_map<std::string,
                                   std::variant<int64_t, std::string>>
            attrBaseOptions;

        for (const OptionsItemType& optItem : optionsVector)
        {
            const std::string& strOptItemType = std::get<optItemType>(optItem);

            const std::string& optItemTypeRedfish =
                mapBoundTypeToRedfish(strOptItemType);

            if (optItemTypeRedfish == "UNKNOWN")
            {
                BMCWEB_LOG_ERROR("optItemTypeRedfish == UNKNOWN");
                messages::internalError(asyncResp->res);
                return;
            }
            if (optItemTypeRedfish == "OneOf")
            {
                const std::string* currValue =
                    std::get_if<std::string>(&std::get<optItemValue>(optItem));
                if (currValue != nullptr)
                {
                    attrBaseOptions.try_emplace(optItemTypeRedfish, *currValue);
                }
            }
            else
            {
                const int64_t* currValue =
                    std::get_if<int64_t>(&std::get<optItemValue>(optItem));
                if (currValue != nullptr)
                {
                    attrBaseOptions.try_emplace(optItemTypeRedfish, *currValue);
                }
            }
        }
        biosAttrsType.try_emplace(
            item.first,
            std::make_tuple(std::get<biosBaseReadonlyStatus>(item.second),
                            std::get<biosBaseAttrType>(item.second),
                            attrBaseOptions));
    }

    PendingAttributesType pendingAttributes;

    for (const auto& attrItr : attrsJsonObj)
    {
        const std::string& attrName = attrItr.first;

        if (attrName.empty())
        {
            messages::invalidObject(
                asyncResp->res,
                boost::urls::format("/redfish/v1/Systems/{}/Bios/Settings",
                                    BMCWEB_REDFISH_SYSTEM_URI_NAME));
            return;
        }
        auto it = biosAttrsType.find(attrName);
        if (it == biosAttrsType.end())
        {
            messages::propertyUnknown(asyncResp->res, attrName);
            return;
        }

        const bool& biosAttrReadOnlyStatus = std::get<0>((*it).second);
        if (biosAttrReadOnlyStatus)
        {
            BMCWEB_LOG_WARNING("Attribute Type is ReadOnly. Patch failed!");
            messages::propertyNotWritable(asyncResp->res, attrName);
            return;
        }

        const std::string& biosAttrType = std::get<1>((*it).second);
        if (biosAttrType.empty())
        {
            BMCWEB_LOG_ERROR("Attribute type not found in BIOS Table");
            messages::internalError(asyncResp->res);
            return;
        }

        const std::string& biosRedfishAttrType =
            mapAttrTypeToRedfish(biosAttrType);
        if (biosRedfishAttrType == "Integer")
        {
            // JSON stores non-negative integers as unsigned and negative
            // ones as signed, so accept both representations.
            int64_t attrValue = 0;
            const int64_t* signedValue =
                attrItr.second.get_ptr<const int64_t*>();
            const uint64_t* unsignedValue =
                attrItr.second.get_ptr<const uint64_t*>();
            if (signedValue != nullptr)
            {
                attrValue = *signedValue;
            }
            else if (unsignedValue != nullptr)
            {
                if (*unsignedValue >
                    static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
                {
                    BMCWEB_LOG_ERROR("Attribute value is out of range");
                    messages::propertyValueOutOfRange(asyncResp->res,
                                                      attrItr.second, attrName);
                    return;
                }
                attrValue = static_cast<int64_t>(*unsignedValue);
            }
            else
            {
                BMCWEB_LOG_WARNING("The value must be of type int");
                messages::propertyValueTypeError(asyncResp->res, attrItr.second,
                                                 attrName);
                return;
            }

            boost::container::flat_map<std::string,
                                       std::variant<int64_t, std::string>>
                attrBaseOptionsMap = std::get<2>((*it).second);

            int64_t lowerBoundVal = 0;
            int64_t upperBoundVal = 0;

            // Get Lower Bound value
            auto iter = attrBaseOptionsMap.find("LowerBound");
            if (iter != attrBaseOptionsMap.end())
            {
                lowerBoundVal = std::get<int64_t>((*iter).second);
            }

            // Get Upper Bound value
            iter = attrBaseOptionsMap.find("UpperBound");
            if (iter != attrBaseOptionsMap.end())
            {
                upperBoundVal = std::get<int64_t>((*iter).second);
            }

            if (attrValue < lowerBoundVal || attrValue > upperBoundVal)
            {
                BMCWEB_LOG_ERROR("Attribute value is out of range");
                messages::propertyValueOutOfRange(asyncResp->res,
                                                  attrItr.second, attrName);
                return;
            }

            pendingAttributes.emplace(attrName,
                                      std::make_tuple(biosAttrType, attrValue));
        }
        else if (biosRedfishAttrType == "String")
        {
            const std::string* attrValue =
                attrItr.second.get_ptr<const std::string*>();
            if (attrValue == nullptr)
            {
                BMCWEB_LOG_ERROR("The value must be of type String");
                messages::propertyValueTypeError(asyncResp->res, attrItr.second,
                                                 attrName);
                return;
            }
            boost::container::flat_map<std::string,
                                       std::variant<int64_t, std::string>>
                attrBaseOptionsMap = std::get<2>((*it).second);

            int64_t minStringLength = 0;
            int64_t maxStringLength = 0;

            // Get Minimum String Length
            auto iter = attrBaseOptionsMap.find("MinLength");
            if (iter != attrBaseOptionsMap.end())
            {
                minStringLength = std::get<int64_t>((*iter).second);
            }

            // Get Maximum String Length
            iter = attrBaseOptionsMap.find("MaxLength");
            if (iter != attrBaseOptionsMap.end())
            {
                maxStringLength = std::get<int64_t>((*iter).second);
            }
            const int64_t attrValueLength =
                static_cast<int64_t>(attrValue->length());
            if (attrValueLength < minStringLength ||
                attrValueLength > maxStringLength)
            {
                BMCWEB_LOG_ERROR("Attribute value length is "
                                 "incorrect for {}",
                                 attrName);
                messages::propertyValueIncorrect(asyncResp->res, attrName,
                                                 *attrValue);
                return;
            }
            pendingAttributes.emplace(
                attrName, std::make_tuple(biosAttrType, *attrValue));
        }
        else if (biosRedfishAttrType == "Enumeration" ||
                 biosRedfishAttrType == "Password")
        {
            const std::string* attrValue =
                attrItr.second.get_ptr<const std::string*>();
            if (attrValue == nullptr)
            {
                BMCWEB_LOG_WARNING("The value must be of type string");
                messages::propertyValueTypeError(asyncResp->res, attrItr.second,
                                                 attrName);
                return;
            }
            pendingAttributes.emplace(
                attrName, std::make_tuple(biosAttrType, *attrValue));
        }
        else if (biosRedfishAttrType == "Boolean")
        {
            const bool* attrValue = attrItr.second.get_ptr<const bool*>();
            if (attrValue == nullptr)
            {
                BMCWEB_LOG_WARNING("The value must be of type bool");
                messages::propertyValueTypeError(asyncResp->res, attrItr.second,
                                                 attrName);
                return;
            }
            pendingAttributes.emplace(
                attrName, std::make_tuple(biosAttrType, *attrValue));
        }
        else
        {
            BMCWEB_LOG_ERROR("Attribute Type in BiosTable is Unknown");
            messages::internalError(asyncResp->res);
            return;
        }
    }

    sdbusplus::asio::setProperty(
        *crow::connections::systemBus,
        std::string(bios_utils::biosConfigManagerService),
        std::string(bios_utils::biosConfigManagerPath),
        std::string(bios_utils::biosConfigManagerInterface),
        "PendingAttributes", pendingAttributes,
        [asyncResp, pendingAttributes](const boost::system::error_code& ec1,
                                       const sdbusplus::message_t& msg) {
            afterSetPendingAttributes(asyncResp, pendingAttributes, ec1, msg);
        });
}

inline void handleBiosSettingsPatch(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& systemName)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    if constexpr (BMCWEB_EXPERIMENTAL_REDFISH_MULTI_COMPUTER_SYSTEM)
    {
        // Option currently returns no systems.  TBD
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    if (systemName != BMCWEB_REDFISH_SYSTEM_URI_NAME)
    {
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }
    nlohmann::json::object_t attrsJsonObj;

    if (!redfish::json_util::readJsonPatch(req, asyncResp->res, "Attributes",
                                           attrsJsonObj))
    {
        return;
    }

    dbus::utility::getProperty<BiosBaseTableType>(
        std::string(bios_utils::biosConfigManagerService),
        std::string(bios_utils::biosConfigManagerPath),
        std::string(bios_utils::biosConfigManagerInterface), "BaseBIOSTable",
        [asyncResp, attrsJsonObj = std::move(attrsJsonObj)](
            const boost::system::error_code& ec,
            const BiosBaseTableType& baseBiosTable) {
            afterGetBiosBaseTablePatch(asyncResp, attrsJsonObj, ec,
                                       baseBiosTable);
        });
}

inline void requestRoutesBiosService(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/Bios/")
        .privileges(redfish::privileges::getBios)
        .methods(boost::beast::http::verb::get)(
            std::bind_front(handleBiosServiceGet, std::ref(app)));
}

inline void requestRoutesBiosSettings(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/Bios/Settings/")
        .privileges(redfish::privileges::getBios)
        .methods(boost::beast::http::verb::get)(
            std::bind_front(handleBiosSettingsGet, std::ref(app)));

    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/Bios/Settings/")
        .privileges(redfish::privileges::patchBios)
        .methods(boost::beast::http::verb::patch)(
            std::bind_front(handleBiosSettingsPatch, std::ref(app)));
}

/**
 * BiosReset class supports handle POST method for Reset bios.
 * The class retrieves and sends data directly to D-Bus.
 *
 * Function handles POST method request.
 * Analyzes POST body message before sends Reset request data to D-Bus.
 */
inline void handleBiosResetPost(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& systemName)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    if constexpr (BMCWEB_EXPERIMENTAL_REDFISH_MULTI_COMPUTER_SYSTEM)
    {
        // Option currently returns no systems.  TBD
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    if (systemName != BMCWEB_REDFISH_SYSTEM_URI_NAME)
    {
        messages::resourceNotFound(asyncResp->res, "ComputerSystem",
                                   systemName);
        return;
    }

    BMCWEB_LOG_DEBUG("Post ResetBios.");

    dbus::utility::async_method_call(
        [asyncResp](const boost::system::error_code& ec) {
            if (ec)
            {
                BMCWEB_LOG_ERROR("Failed to Reset Bios: {}", ec);
                messages::internalError(asyncResp->res);
                return;
            }
            messages::success(asyncResp->res);
        },
        std::string(bios_utils::biosConfigManagerService),
        std::string(bios_utils::biosConfigManagerPath),
        std::string(bios_utils::biosConfigManagerInterface), "ResetBios");
}

inline void requestRoutesBiosReset(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/Bios/Actions/Bios.ResetBios/")
        .privileges(redfish::privileges::postBios)
        .methods(boost::beast::http::verb::post)(
            std::bind_front(handleBiosResetPost, std::ref(app)));
}

} // namespace redfish
