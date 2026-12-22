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
#include "log_services.hpp"
#include "logging.hpp"
#include "query.hpp"
#include "registries/privilege_registry.hpp"
#include "systems_logservices_dbus_eventlog.hpp"
#include "utils/dbus_utils.hpp"
#include "utils/error_log_utils.hpp"
#include "utils/eventlog_utils.hpp"
#include "utils/json_utils.hpp"
#include "utils/time_utils.hpp"

#include <asm-generic/errno.h>
#include <systemd/sd-bus.h>

#include <boost/beast/http/status.hpp>
#include <boost/beast/http/verb.hpp>
#include <boost/url/format.hpp>
#include <boost/url/url.hpp>
#include <nlohmann/json.hpp>
#include <sdbusplus/message.hpp>
#include <sdbusplus/message/native_types.hpp>

#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace redfish
{

inline void requestRoutesCELogService(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/LogServices/CELog/")
        .privileges(redfish::privileges::getLogService)
        .methods(boost::beast::http::verb::get)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName) {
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
                    "/redfish/v1/Systems/{}/LogServices/CELog",
                    BMCWEB_REDFISH_SYSTEM_URI_NAME);
                asyncResp->res.jsonValue["@odata.type"] =
                    "#LogService.v1_2_0.LogService";
                asyncResp->res.jsonValue["Name"] = "CE Log Service";
                asyncResp->res.jsonValue["Description"] =
                    "System CE Log Service";
                asyncResp->res.jsonValue["Id"] = "CELog";
                asyncResp->res.jsonValue["OverWritePolicy"] = "WrapsWhenFull";

                std::pair<std::string, std::string> redfishDateTimeOffset =
                    redfish::time_utils::getDateTimeOffsetNow();

                asyncResp->res.jsonValue["DateTime"] =
                    redfishDateTimeOffset.first;
                asyncResp->res.jsonValue["DateTimeLocalOffset"] =
                    redfishDateTimeOffset.second;

                asyncResp->res.jsonValue["Entries"]["@odata.id"] =
                    boost::urls::format(
                        "/redfish/v1/Systems/{}/LogServices/CELog/Entries",
                        BMCWEB_REDFISH_SYSTEM_URI_NAME);
                asyncResp->res.jsonValue["Actions"]["#LogService.ClearLog"]
                                        ["target"] = boost::urls::format(
                    "/redfish/v1/Systems/{}/LogServices/CELog/Actions/LogService.ClearLog",
                    BMCWEB_REDFISH_SYSTEM_URI_NAME);
            });
}

inline void dBusCELogEntryCollection(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    eventlog_utils::LogServiceParentCollection collection)
{
    const std::string_view memberId =
        getMemberIdFromParentCollection(collection);
    const std::string collectionStr =
        logServiceParentCollectionToString(collection);
    const std::string logEntryDescriptor =
        getLogEntryDescriptorFromParentCollection(collection);

    if (collectionStr.empty() || memberId.empty() || logEntryDescriptor.empty())
    {
        messages::internalError(asyncResp->res);
        return;
    }

    std::string logType = "CELog";
    // Collections don't include the static data added by SubRoute
    // because it has a duplicate entry for members
    asyncResp->res.jsonValue["@odata.type"] =
        "#LogEntryCollection.LogEntryCollection";
    asyncResp->res.jsonValue["@odata.id"] =
        boost::urls::format("/redfish/v1/{}/{}/LogServices/{}/Entries",
                            collectionStr, memberId, logType);
    asyncResp->res.jsonValue["Name"] =
        std::format("{} Event Log Entries", logEntryDescriptor);
    asyncResp->res.jsonValue["Description"] =
        std::format("Collection of {} Event Log Entries", logEntryDescriptor);

    // DBus implementation of EventLog/Entries
    // Make call to Logging Service to find all log entry objects
    sdbusplus::object_path path("/xyz/openbmc_project/logging");
    dbus::utility::getManagedObjects(
        "xyz.openbmc_project.Logging", path,
        [asyncResp, collectionStr, memberId, logEntryDescriptor,
         logType](const boost::system::error_code& ec,
                  const dbus::utility::ManagedObjectType& resp) {
            eventlog_utils::afterLogEntriesGetManagedObjects(
                asyncResp, logType, true, collectionStr, memberId,
                logEntryDescriptor, ec, resp);
        });
}

inline void updateManagementSystemAckProperty(
    const std::optional<bool>& resolved,
    const std::optional<bool>& managementSystemAck,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& entryId)
{
    if (resolved.has_value())
    {
        setDbusProperty(asyncResp, "Resolved", "xyz.openbmc_project.Logging",
                        "/xyz/openbmc_project/logging/entry/" + entryId,
                        "xyz.openbmc_project.Logging.Entry", "Resolved",
                        *resolved);
    }

    if (managementSystemAck.has_value())
    {
        BMCWEB_LOG_DEBUG("Updated ManagementSystemAck Property");
        setDbusProperty(asyncResp, "ManagementSystemAck",
                        "xyz.openbmc_project.Logging",
                        "/xyz/openbmc_project/logging/entry/" + entryId,
                        "org.open_power.Logging.PEL.Entry",
                        "ManagementSystemAck", *managementSystemAck);
    }
}

inline void deleteEventLogEntry(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& entryId)
{
    // Process response from Logging service.
    // ast-grep-ignore: long-lambda
    auto respHandler = [asyncResp,
                        entryId](const boost::system::error_code& ec,
                                 const sdbusplus::message::message& msg) {
        BMCWEB_LOG_DEBUG("EventLogEntry (DBus) doDelete callback: Done");
        if (ec)
        {
            if (ec.value() == EBADR)
            {
                messages::resourceNotFound(asyncResp->res, "LogEntry", entryId);
                return;
            }

            const sd_bus_error* dbusError = msg.get_error();
            if (dbusError == nullptr)
            {
                messages::internalError(asyncResp->res);
                return;
            }
            if (std::string_view(
                    "xyz.openbmc_project.Common.Error.Unavailable") ==
                dbusError->name)
            {
                messages::propertyValueExternalConflict(asyncResp->res,
                                                        "LogEntry", "Delete");
                return;
            }

            BMCWEB_LOG_ERROR("EventLogEntry (DBus) doDelete "
                             "respHandler got error {}",
                             ec);

            messages::internalError(asyncResp->res);
            return;
        }
        asyncResp->res.result(boost::beast::http::status::ok);
    };

    // Make call to Logging service to request Delete Log
    crow::connections::systemBus->async_method_call(
        respHandler, "xyz.openbmc_project.Logging",
        "/xyz/openbmc_project/logging/entry/" + entryId,
        "xyz.openbmc_project.Object.Delete", "Delete");
}

inline void requestRoutesDBusCELogEntryCollection(App& app)
{
    BMCWEB_ROUTE(app, "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/")
        .privileges(redfish::privileges::getLogEntryCollection)
        .methods(boost::beast::http::verb::get)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName) {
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
                dBusCELogEntryCollection(
                    asyncResp,
                    eventlog_utils::LogServiceParentCollection::Systems);
            });
}

inline void dBusCELogEntryPatch(
    const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& entryId)
{
    std::optional<bool> resolved;
    std::optional<bool> managementSystemAck;
    if (!json_util::readJsonPatch(
            req, asyncResp->res,                                   //
            "Resolved", resolved,                                  //
            "Oem/OpenBMC/ManagementSystemAck", managementSystemAck //
            ))
    {
        return;
    }

    error_log_utils::getHiddenPropertyValue(
        asyncResp, entryId,
        [resolved, managementSystemAck, asyncResp,
         entryId](const std::optional<bool>& hiddenPropVal) {
            if (!hiddenPropVal.value_or(false))
            {
                messages::resourceNotFound(asyncResp->res, "LogEntry", entryId);
                return;
            }
            updateManagementSystemAckProperty(resolved, managementSystemAck,
                                              asyncResp, entryId);
        });
}

inline void dBusCELogEntryDelete(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp, std::string entryID)
{
    BMCWEB_LOG_DEBUG("Do delete single event entries.");
    dbus::utility::escapePathForDbus(entryID);

    error_log_utils::getHiddenPropertyValue(
        asyncResp, entryID,
        [asyncResp, entryID](const std::optional<bool>& hiddenPropVal) {
            if (!hiddenPropVal.value_or(false))
            {
                messages::resourceNotFound(asyncResp->res, "LogEntry", entryID);
                return;
            }
            deleteEventLogEntry(asyncResp, entryID);
        });
}

inline void requestRoutesDBusCELogEntry(App& app)
{
    BMCWEB_ROUTE(app,
                 "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/<str>/")
        .privileges(redfish::privileges::getLogEntry)
        .methods(boost::beast::http::verb::get)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName, const std::string& entryId) {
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

                eventlog_utils::dBusEventLogEntryGet(
                    asyncResp, "CELog", true,
                    eventlog_utils::LogServiceParentCollection::Systems,
                    entryId);
            });

    BMCWEB_ROUTE(app,
                 "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/<str>/")
        .privileges(redfish::privileges::patchLogEntry)
        .methods(boost::beast::http::verb::patch)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName, const std::string& entryId) {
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

                dBusCELogEntryPatch(req, asyncResp, entryId);
            });

    BMCWEB_ROUTE(app,
                 "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/<str>/")
        .privileges(redfish::privileges::deleteLogEntry)
        .methods(boost::beast::http::verb::delete_)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName, const std::string& param) {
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

                dBusCELogEntryDelete(asyncResp, param);
            });
}

inline void requestRoutesDBusCELogEntryDownloadPelJson(App& app)
{
    BMCWEB_ROUTE(
        app,
        "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/<str>/OemPelAttachment/")
        .privileges(redfish::privileges::getLogEntry)
        .methods(boost::beast::http::verb::get)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName, const std::string& param)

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

                std::string entryID = param;
                dbus::utility::escapePathForDbus(entryID);

                error_log_utils::getHiddenPropertyValue(
                    asyncResp, entryID,
                    // ast-grep-ignore: long-lambda
                    [asyncResp,
                     entryID](const std::optional<bool>& hiddenPropVal) {
                        if (!hiddenPropVal.value_or(false))
                        {
                            messages::resourceNotFound(asyncResp->res,
                                                       "LogEntry", entryID);
                            return;
                        }
                        boost::urls::url urlLogEntryPrefix = boost::urls::format(
                            "/redfish/v1/Systems/{}/LogServices/CELog/Entries",
                            BMCWEB_REDFISH_SYSTEM_URI_NAME);
                        error_log_utils::displayOemPelAttachment(
                            asyncResp, urlLogEntryPrefix, entryID);
                    });
            });
}

inline void requestRoutesDBusCELogEntryDownload(App& app)
{
    BMCWEB_ROUTE(
        app,
        "/redfish/v1/Systems/<str>/LogServices/CELog/Entries/<str>/attachment/")
        .privileges(redfish::privileges::getLogEntry)
        .methods(boost::beast::http::verb::get)(
            std::bind_front(handleSystemsDBusEventLogEntryDownloadGet,
                            std::ref(app), "System", true));
}

/**
 * DBusLogServiceActionsClear class supports POST method for ClearLog
 * action.
 */
inline void requestRoutesDBusCELogServiceActionsClear(App& app)
{
    /**
     * Function handles POST method request.
     * The Clear Log actions does not require any parameter.The action
     * deletes all entries found in the Entries collection for this Log
     * Service.
     */

    BMCWEB_ROUTE(
        app,
        "/redfish/v1/Systems/<str>/LogServices/CELog/Actions/LogService.ClearLog/")
        .privileges(redfish::privileges::postLogService)
        .methods(boost::beast::http::verb::post)(
            // ast-grep-ignore: long-lambda
            [&app](const crow::Request& req,
                   const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                   const std::string& systemName) {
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

                eventlog_utils::dBusLogServiceActionsClear(asyncResp);
            });
}

} // namespace redfish
