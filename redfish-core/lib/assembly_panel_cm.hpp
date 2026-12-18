// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors
#pragma once

#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "logging.hpp"

#include <boost/system/error_code.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>

namespace redfish
{

inline void afterGetReadyToRemoveOfPanel(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const nlohmann::json::json_pointer& assemblyJsonPtr,
    const boost::system::error_code& ec, const bool value)
{
    if (ec)
    {
        if (ec.value() != EBADR)
        {
            BMCWEB_LOG_ERROR("DBUS response error: {}", ec.value());
            messages::internalError(asyncResp->res);
        }
        return;
    }

    // Special handling for LCD and base panel CM.
    asyncResp->res.jsonValue[assemblyJsonPtr]["Oem"]["OpenBMC"]["@odata.type"] =
        "#OpenBMCAssembly.v1_0_0.OpenBMC";

    // if panel is not present, implies it is already removed or
    // can be placed.
    asyncResp->res
        .jsonValue[assemblyJsonPtr]["Oem"]["OpenBMC"]["ReadyToRemove"] = !value;
}

inline void getReadyToRemoveOfPanel(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const auto& serviceName, const std::string& assembly,
    const nlohmann::json::json_pointer& assemblyJsonPtr)
{
    std::string fru = sdbusplus::object_path(assembly).filename();
    if (fru == "panel0" || fru == "panel1")
    {
        dbus::utility::getProperty<bool>(
            serviceName, assembly, "xyz.openbmc_project.Inventory.Item",
            "Present",
            std::bind_front(afterGetReadyToRemoveOfPanel, asyncResp,
                            assemblyJsonPtr));
    }
}

inline void afterFRUPanelAction(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::string& action, const boost::system::error_code& ec)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("Call to Manager failed for action: {} with error: {}",
                         action, ec.value());
        messages::internalError(asyncResp->res);
        return;
    }
}

inline void doPanelCM(const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
                      const std::string& assembly, bool readyToRemove)
{
    // Based on the status of readyToRemove flag, inventory data like CCIN and
    // present property needs to be updated for this FRU.
    // readyToRemove as true implies FRU has been prepared for removal. Set
    // action as "deleteFRUVPD". This is the api exposed by vpd-manager to clear
    // CCIN and set present property as false for the FRU. readyToRemove as
    // false implies FRU has been replaced. Set action as "CollectFRUVPD". This
    // is the api exposed by vpd-manager to recollect vpd for a given FRU.
    std::string action = "CollectFRUVPD";
    if (readyToRemove)
    {
        action = "deleteFRUVPD";
    }

    dbus::utility::async_method_call(
        [asyncResp, action](const boost::system::error_code& ec) {
            afterFRUPanelAction(asyncResp, action, ec);
        },
        "com.ibm.VPD.Manager", "/com/ibm/VPD/Manager", "com.ibm.VPD.Manager",
        action, sdbusplus::object_path(assembly));
}

} // namespace redfish
