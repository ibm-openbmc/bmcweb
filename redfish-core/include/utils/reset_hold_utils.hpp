// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors
#pragma once

#include "async_resp.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "logging.hpp"
#include "utils/json_utils.hpp"

#include <boost/beast/http/status.hpp>
#include <sdbusplus/message/native_types.hpp>

#include <array>
#include <string>
#include <string_view>

namespace redfish
{
namespace reset_hold_utils
{

inline void callResetHoldMethod(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& method)
{
    constexpr std::array<std::string_view, 1> interfaces = {
        "xyz.openbmc_project.Control.ResetHold"};

    dbus::utility::getSubTree(
        "/xyz/openbmc_project/control", 0, interfaces,
        [asyncResp,
         method](const boost::system::error_code& ec,
                 const dbus::utility::MapperGetSubTreeResponse& subtree) {
            if (ec || subtree.empty())
            {
                BMCWEB_LOG_ERROR(
                    "ResetHold: No service found for Control.ResetHold: {}",
                    ec);
                messages::internalError(asyncResp->res);
                return;
            }

            const auto& [objectPath, serviceMap] = subtree.front();
            if (serviceMap.empty())
            {
                BMCWEB_LOG_ERROR(
                    "ResetHold: Empty service map for object path: {}",
                    objectPath);
                messages::internalError(asyncResp->res);
                return;
            }

            const std::string& service = serviceMap.front().first;

            dbus::utility::async_method_call(
                [asyncResp, method](const boost::system::error_code& ec2) {
                    if (ec2)
                    {
                        BMCWEB_LOG_ERROR(
                            "ResetHold: Failed to call method {}: {}", method,
                            ec2);
                        messages::internalError(asyncResp->res);
                        return;
                    }
                    messages::success(asyncResp->res);
                },
                service, objectPath, "xyz.openbmc_project.Control.ResetHold",
                method);
        });
}

inline void doResetHold(const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    callResetHoldMethod(asyncResp, "Hold");
}

inline void doResetRelease(const std::shared_ptr<bmcweb::AsyncResp>& asyncResp)
{
    callResetHoldMethod(asyncResp, "Release");
}

inline void handleIBMResetControlAction(
    crow::App& app, const crow::Request& req,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& managerId)
{
    if (!redfish::setUpRedfishRoute(app, req, asyncResp))
    {
        return;
    }

    if (managerId != BMCWEB_REDFISH_MANAGER_URI_NAME)
    {
        messages::resourceNotFound(asyncResp->res, "Manager", managerId);
        return;
    }

    std::string resetType;
    if (!json_util::readJsonAction(req, asyncResp->res, "ResetType", resetType))
    {
        return;
    }

    if (resetType == "Hold")
    {
        doResetHold(asyncResp);
    }
    else if (resetType == "Release")
    {
        doResetRelease(asyncResp);
    }
    else
    {
        messages::actionParameterValueFormatError(
            asyncResp->res, resetType, "ResetType", "IBM.ResetControl");
    }
}

} // namespace reset_hold_utils
} // namespace redfish
