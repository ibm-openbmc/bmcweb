// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors

#pragma once

#include "bmcweb_config.h"

#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "logging.hpp"

#include <asm-generic/errno.h>

#include <boost/system/error_code.hpp>
#include <boost/url/format.hpp>
#include <boost_formatters.hpp>
#include <nlohmann/json.hpp>
#include <sdbusplus/message/native_types.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace redfish
{
namespace error_log_utils
{

inline void getHiddenPropertyValue(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& entryId,
    std::function<void(const std::optional<bool>& hidden)>&& callback)
{
    // Explicit move here to avoid clang tidy warning
    auto movedCallback = std::move(callback);

    dbus::utility::getProperty<bool>(
        *crow::connections::systemBus, "xyz.openbmc_project.Logging",
        "/xyz/openbmc_project/logging/entry/" + entryId,
        "org.open_power.Logging.PEL.Entry", "Hidden",
        // ast-grep-ignore: long-lambda
        [movedCallback = std::move(movedCallback), asyncResp,
         entryId](const boost::system::error_code& ec, bool hidden) {
            if (ec)
            {
                if (ec.value() == EBADR)
                {
                    // Put this log trace to journal by default.
                    BMCWEB_LOG_ERROR(
                        "DBUS property 'Hidden' for entry {} does not exist",
                        entryId);
                    movedCallback(std::nullopt);
                    return;
                }
                BMCWEB_LOG_ERROR(
                    "Failed to get DBUS property 'Hidden' for entry {}: {}",
                    entryId, ec);
                redfish::messages::internalError(asyncResp->res);
                return;
            }
            movedCallback(hidden);
        });
}

inline void displayOemPelAttachment(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const boost::urls::url& urlLogEntryPrefix, const std::string& entryID)
{
    // ast-grep-ignore: long-lambda
    auto respHandler = [asyncResp, urlLogEntryPrefix,
                        entryID](const boost::system::error_code& ec,
                                 const std::string& pelJson) {
        if (ec.value() == EBADR)
        {
            messages::resourceNotFound(asyncResp->res, "OemPelAttachment",
                                       entryID);
            return;
        }
        if (ec)
        {
            BMCWEB_LOG_ERROR("DBUS response error {}", ec);
            messages::internalError(asyncResp->res);
            return;
        }

        asyncResp->res.jsonValue["@odata.id"] = boost::urls::format(
            "{}/{}/OemPelAttachment", urlLogEntryPrefix, entryID);
        asyncResp->res.jsonValue["@odata.type"] =
            "#IBMLogEntryAttachment.v1_0_0.IBMLogEntryAttachment";

        asyncResp->res.jsonValue["Name"] = "OemPelAttachment";
        asyncResp->res.jsonValue["Id"] = "OemPelAttachment";

        asyncResp->res.jsonValue["Oem"]["IBM"]["PelJson"] = pelJson;
        asyncResp->res.jsonValue["Oem"]["IBM"]["@odata.type"] =
            "#IBMLogEntryAttachment.v1_0_0.IBM";
    };

    uint32_t id = 0;

    auto [ptrIndex,
          ecIndex] = std::from_chars(&*entryID.begin(), &*entryID.end(), id);

    if (ecIndex != std::errc())
    {
        BMCWEB_LOG_ERROR("Unable to convert to entryID {} to uint32_t",
                         entryID);
        messages::internalError(asyncResp->res);
        return;
    }

    dbus::utility::async_method_call(
        respHandler, "xyz.openbmc_project.Logging",
        "/xyz/openbmc_project/logging", "org.open_power.Logging.PEL",
        "GetPELJSON", id);
}

} // namespace error_log_utils
} // namespace redfish
