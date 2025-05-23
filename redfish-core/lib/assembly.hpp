// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors
#pragma once

#include "app.hpp"
#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "generated/enums/resource.hpp"
#include "http_request.hpp"
#include "http_response.hpp"
#include "led.hpp"
#include "logging.hpp"
#include "query.hpp"
#include "registries/privilege_registry.hpp"
#include "utils/assembly_utils.hpp"
#include "utils/asset_utils.hpp"
#include "utils/chassis_utils.hpp"
#include "utils/dbus_utils.hpp"
#include "utils/json_utils.hpp"
#include "utils/name_utils.hpp"
#include "utils/resource_utils.hpp"

#include <boost/beast/http/verb.hpp>
#include <boost/system/error_code.hpp>
#include <boost/url/format.hpp>
#include <nlohmann/json.hpp>
#include <sdbusplus/asio/property.hpp>
#include <sdbusplus/unpack_properties.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace redfish
{

/**
 * @brief Get Location code for the given assembly.
 * @param[in] asyncResp - Shared pointer for asynchronous calls.
 * @param[in] serviceName - Service in which the assembly is hosted.
 * @param[in] assembly - Assembly object.
 * @param[in] assemblyJsonPtr - json-keyname on the assembly list output.
 * @return None.
 */
inline void afterGetAssemblyLocationCode(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& assembly,
    const nlohmann::json::json_pointer& assemblyJsonPtr,
    const boost::system::error_code& ec, const std::string& value)
{
    if (ec)
    {
        if (ec.value() != EBADR)
        {
            BMCWEB_LOG_ERROR("DBUS response error: {} for assembly {}",
                             ec.value(), assembly);
            messages::internalError(asyncResp->res);
        }
        return;
    }

    asyncResp->res.jsonValue[assemblyJsonPtr]["Location"]["PartLocation"]
                            ["ServiceLabel"] = value;
}

inline void getAssemblyLocationCode(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& serviceName, const std::string& assembly,
    const nlohmann::json::json_pointer& assemblyJsonPtr)
{
    sdbusplus::asio::getProperty<std::string>(
        *crow::connections::systemBus, serviceName, assembly,
        "xyz.openbmc_project.Inventory.Decorator.LocationCode", "LocationCode",
        std::bind_front(afterGetAssemblyLocationCode, asyncResp, assembly,
                        assemblyJsonPtr));
}

inline void afterGetDbusObject(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& assembly,
    const nlohmann::json::json_pointer& assemblyJsonPtr,
    const boost::system::error_code& ec,
    const dbus::utility::MapperGetObject& object)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("DBUS response error : {} for assembly {}", ec.value(),
                         assembly);
        messages::internalError(asyncResp->res);
        return;
    }

    for (const auto& [serviceName, interfaceList] : object)
    {
        for (const auto& interface : interfaceList)
        {
            if (interface == "xyz.openbmc_project.Inventory.Decorator.Asset")
            {
                asset_utils::getAssetInfo(asyncResp, serviceName, assembly,
                                          assemblyJsonPtr, true, false);
            }
            else if (interface ==
                     "xyz.openbmc_project.Inventory.Decorator.LocationCode")
            {
                getAssemblyLocationCode(asyncResp, serviceName, assembly,
                                        assemblyJsonPtr);
            }
            else if (interface == "xyz.openbmc_project.Inventory.Item")
            {
                resource_utils::getResourceState(asyncResp, serviceName,
                                                 assembly, assemblyJsonPtr);
                name_utils::getPrettyName(
                    asyncResp, object, assembly,
                    sdbusplus::object_path(assembly).filename(),
                    assemblyJsonPtr);
            }
            else if (interface ==
                     "xyz.openbmc_project.State.Decorator.OperationalStatus")
            {
                resource_utils::getResourceHealth(asyncResp, serviceName,
                                                  assembly, assemblyJsonPtr);
            }
        }
    }
}

/**
 * @brief Get properties for the assemblies associated to given chassis
 * @param[in] asyncResp - Shared pointer for asynchronous calls.
 * @param[in] chassisId - Chassis the assemblies are associated with.
 * @param[in] assemblies - list of all the assemblies associated with the
 * chassis.
 * @return None.
 */
inline void getAssemblyProperties(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisId, const std::vector<std::string>& assemblies)
{
    BMCWEB_LOG_DEBUG("Get properties for assembly associated");

    std::size_t assemblyIndex = 0;
    for (const std::string& assembly : assemblies)
    {
        nlohmann::json::object_t item;
        item["@odata.type"] = "#Assembly.v1_6_0.AssemblyData";
        item["@odata.id"] = boost::urls::format(
            "/redfish/v1/Chassis/{}/Assembly#/Assemblies/{}", chassisId,
            std::to_string(assemblyIndex));
        item["MemberId"] = std::to_string(assemblyIndex);

        asyncResp->res.jsonValue["Assemblies"].emplace_back(item);

        nlohmann::json::json_pointer assemblyJsonPtr(
            "/Assemblies/" + std::to_string(assemblyIndex));

        dbus::utility::getDbusObject(
            assembly, assemblyInterfaces,
            std::bind_front(afterGetDbusObject, asyncResp, assembly,
                            assemblyJsonPtr));

        getLocationIndicatorActive(
            asyncResp, assembly, [asyncResp, assemblyJsonPtr](bool asserted) {
                asyncResp->res
                    .jsonValue[assemblyJsonPtr]["LocationIndicatorActive"] =
                    asserted;
            });

        nlohmann::json& assemblyArray = asyncResp->res.jsonValue["Assemblies"];
        asyncResp->res.jsonValue["Assemblies@odata.count"] =
            assemblyArray.size();

        assemblyIndex++;
    }
}

inline void afterHandleChassisAssemblyGet(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID, const boost::system::error_code& ec,
    const std::vector<std::string>& assemblyList)
{
    if (ec)
    {
        BMCWEB_LOG_WARNING("Chassis {} not found, ec={}", chassisID, ec);
        messages::resourceNotFound(asyncResp->res, "Chassis", chassisID);
        return;
    }

    asyncResp->res.addHeader(
        boost::beast::http::field::link,
        "</redfish/v1/JsonSchemas/Assembly/Assembly.json>; rel=describedby");

    asyncResp->res.jsonValue["@odata.type"] = "#Assembly.v1_6_0.Assembly";
    asyncResp->res.jsonValue["@odata.id"] =
        boost::urls::format("/redfish/v1/Chassis/{}/Assembly", chassisID);
    asyncResp->res.jsonValue["Name"] = "Assembly Collection";
    asyncResp->res.jsonValue["Id"] = "Assembly";

    asyncResp->res.jsonValue["Assemblies"] = nlohmann::json::array();
    asyncResp->res.jsonValue["Assemblies@odata.count"] = 0;

    if (!assemblyList.empty())
    {
        getAssemblyProperties(asyncResp, chassisID, assemblyList);
    }
}

/**
 * @param[in] asyncResp - Shared pointer for asynchronous calls.
 * @param[in] chassisID - Chassis to which the assemblies are
 * associated.
 *
 * @return None.
 */
inline void handleChassisAssemblyGet(
    App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    BMCWEB_LOG_DEBUG("Get chassis Assembly");
    assembly_utils::getChassisAssembly(
        asyncResp, chassisID,
        std::bind_front(afterHandleChassisAssemblyGet, asyncResp, chassisID));
}

inline void afterHandleChassisAssemblyHead(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID, const boost::system::error_code& ec,
    const std::vector<std::string>& /*assemblyList*/)
{
    if (ec)
    {
        BMCWEB_LOG_WARNING("Chassis {} not found, ec={}", chassisID, ec);
        messages::resourceNotFound(asyncResp->res, "Chassis", chassisID);
        return;
    }
    asyncResp->res.addHeader(
        boost::beast::http::field::link,
        "</redfish/v1/JsonSchemas/Assembly.json>; rel=describedby");
}

inline void handleChassisAssemblyHead(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    assembly_utils::getChassisAssembly(
        asyncResp, chassisID,
        std::bind_front(afterHandleChassisAssemblyHead, asyncResp, chassisID));
}

inline void afterHandleChassisAssemblyPatch(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID,
    std::vector<nlohmann::json::object_t>& assemblyData,
    const boost::system::error_code& ec,
    const std::vector<std::string>& assemblyList)
{
    if (ec)
    {
        BMCWEB_LOG_WARNING("Chassis {} not found, ec={}", chassisID, ec);
        messages::resourceNotFound(asyncResp->res, "Chassis", chassisID);
        return;
    }

    if (assemblyData.size() > assemblyList.size())
    {
        BMCWEB_LOG_WARNING(
            "The number of the input Assemblies is larger than the actual number of Assemblies");
        messages::arraySizeTooLong(asyncResp->res, "Assemblies",
                                   assemblyList.size());
        return;
    }
    if (assemblyData.size() < assemblyList.size())
    {
        BMCWEB_LOG_WARNING(
            "The number of the input Assemblies is smaller than the actual number of Assemblies");
        messages::arraySizeTooShort(asyncResp->res, "Assemblies",
                                    assemblyList.size());
        return;
    }

    std::size_t assemblyIndex = 0;
    for (nlohmann::json::object_t& item : assemblyData)
    {
        std::optional<bool> locationIndicatorActive;
        if (json_util::readJsonObject(item, asyncResp->res,
                                      "LocationIndicatorActive",
                                      locationIndicatorActive))
        {
            if (locationIndicatorActive.has_value())
            {
                const auto& assembly = assemblyList[assemblyIndex];
                setLocationIndicatorActive(asyncResp, assembly,
                                           *locationIndicatorActive);
            }
        }
        assemblyIndex++;
    }
}

inline void handleChassisAssemblyPatch(
    App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& chassisID)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    std::vector<nlohmann::json::object_t> assemblyData;
    if (!redfish::json_util::readJsonPatch(req, asyncResp->res, "Assemblies",
                                           assemblyData))
    {
        return;
    }

    assembly_utils::getChassisAssembly(
        asyncResp, chassisID,
        std::bind_front(afterHandleChassisAssemblyPatch, asyncResp, chassisID,
                        assemblyData));
}

namespace assembly
{
inline void afterGetAssembliesToFillId(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const nlohmann::json::json_pointer& assemblyUriPropPath,
    const sdbusplus::message::object_path& assemblyParentObjPath,
    const sdbusplus::message::object_path& assembledObjPath,
    const std::string& assembledUriVal, const boost::system::error_code& ec,
    const std::vector<std::string>& sortedAssemblyList)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR(
            "DBUS response error [{} : {}] when tried to get the assemblies of the [{}] to fill Assembly id of the assembled object [{}]",
            ec.value(), ec.message(), assemblyParentObjPath.str,
            assembledObjPath.str);
        messages::internalError(asyncResp->res);
        return;
    }

    // The assemblies are sorted as per bmcweb design to match with
    // Assembly GET and PATCH handler.
    auto assembledObjectIt =
        std::ranges::find(sortedAssemblyList, assembledObjPath.str);

    if (assembledObjectIt == sortedAssemblyList.end())
    {
        BMCWEB_LOG_ERROR(
            "The assembled object [{}] in the object [{}] is not implemented so unable to fill assembled object id in the URI property",
            assembledObjPath.str, assemblyParentObjPath.str);
        messages::internalError(asyncResp->res);
        return;
    }

    auto assembledObjectId =
        std::distance(sortedAssemblyList.begin(), assembledObjectIt);

    std::string::size_type assembledObjectNamePos =
        assembledUriVal.rfind(assembledObjPath.filename());

    if (assembledObjectNamePos == std::string::npos)
    {
        BMCWEB_LOG_ERROR(
            "The assembled object name [{}] is not found in the redfish property value [{}] to replace with assembled object id [{}]",
            assembledObjPath.filename(), assembledUriVal, assembledObjectId);
        messages::internalError(asyncResp->res);
        return;
    }
    std::string uriValwithId(assembledUriVal);
    uriValwithId.replace(assembledObjectNamePos,
                         assembledObjPath.filename().length(),
                         std::to_string(assembledObjectId));

    asyncResp->res.jsonValue[assemblyUriPropPath] = uriValwithId;
}

/**
 * @brief API used to fill the Assembly id of the assembled object that
 *        assembled in the given assembly parent object path.
 *
 *        bmcweb using the sequential numeric value by sorting the
 *        assembled objects instead of the assembled object dbus id
 *        for the Redfish Assembly implementation.
 *
 * @param[in] asyncResp - The redfish response to return.
 * @param[in] assemblyParentObjPath - The assembly parent dbus object path.
 * @param[in] assemblyParentIface - The assembly parent dbus interface name
 *                                  to valid the supports in the bmcweb.
 * @param[in] assemblyUriPropPath - The redfish property path to fill with id.
 * @param[in] assembledObjPath - The assembled object that need to fill with
 *                               its id.
 * @param[in] assembledUriVal - The assembled object redfish uri value that
 *                              need to replace with its id.
 *
 * @return The redfish response with assembled object id in the given
 *         redfish property path if success else returns the error.
 */
inline void fillWithAssemblyId(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& /*assemblyParentServ*/,
    const sdbusplus::message::object_path& assemblyParentObjPath,
    const std::string& assemblyParentIface,
    const nlohmann::json::json_pointer& assemblyUriPropPath,
    const sdbusplus::message::object_path& assembledObjPath,
    const std::string& assembledUriVal)
{
    if (assemblyParentIface != "xyz.openbmc_project.Inventory.Item.Chassis")
    {
        // Currently, bmcweb supporting only chassis assembly uri so return
        // error if unsupported assembly uri interface was given
        BMCWEB_LOG_ERROR(
            "Unsupported interface [{}] was given to fill assembly id. Please add support in the bmcweb",
            assemblyParentIface);
        messages::internalError(asyncResp->res);
        return;
    }

    assembly_utils::getChassisAssembly(
        asyncResp, assemblyParentObjPath.filename(),
        std::bind_front(afterGetAssembliesToFillId, asyncResp,
                        assemblyUriPropPath, assemblyParentObjPath,
                        assembledObjPath, assembledUriVal));
}

} // namespace assembly

inline void requestRoutesAssembly(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Chassis/<str>/Assembly/")
        .privileges(redfish::privileges::headAssembly)
        .methods(boost::beast::http::verb::head)(
            std::bind_front(handleChassisAssemblyHead, std::ref(app)));

    BMCWEB_ROUTE(app, "/redfish/v1/Chassis/<str>/Assembly/")
        .privileges(redfish::privileges::getAssembly)
        .methods(boost::beast::http::verb::get)(
            std::bind_front(handleChassisAssemblyGet, std::ref(app)));

    BMCWEB_ROUTE(app, "/redfish/v1/Chassis/<str>/Assembly/")
        .privileges(redfish::privileges::patchAssembly)
        .methods(boost::beast::http::verb::patch)(
            std::bind_front(handleChassisAssemblyPatch, std::ref(app)));
}

} // namespace redfish
