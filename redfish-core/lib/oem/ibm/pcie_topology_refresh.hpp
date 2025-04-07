#pragma once

#include "async_resp.hpp"
#include "dbus_singleton.hpp"
#include "dbus_utility.hpp"
#include "error_messages.hpp"
#include "http_request.hpp"
#include "io_context_singleton.hpp"
#include "logging.hpp"
#include "utils/dbus_utils.hpp"

#include <sys/types.h>

#include <boost/asio/steady_timer.hpp>
#include <boost/system/error_code.hpp>
#include <sdbusplus/asio/property.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace redfish
{

inline void checkPCIeTopologyRefresh(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::shared_ptr<boost::asio::steady_timer>& timer, size_t retryCount);

inline void afterAsyncWaitTimerPCIeTopologyRefresh(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::shared_ptr<boost::asio::steady_timer>& timer, size_t retryCount,
    const boost::system::error_code& ec)
{
    if (ec)
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            messages::internalError(asyncResp->res);
        }
        return;
    }
    checkPCIeTopologyRefresh(asyncResp, timer, retryCount + 1);
}

inline void afterGetPropertyPCIeTopologyRefresh(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::shared_ptr<boost::asio::steady_timer>& timer, size_t retryCount,
    const boost::system::error_code& ec, bool pcieRefreshValue)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("DBUS response error {}", ec.value());
        messages::internalError(asyncResp->res);
        return;
    }

    // After PCIe Topology Refresh, it sets the pcieRefreshValue value to false.
    // If a value is not false, extend the time for upto retryCount times (1s
    // for each retry)
    if (!pcieRefreshValue)
    {
        BMCWEB_LOG_DEBUG("PCIeTopologyRefresh complete");
        return;
    }

    BMCWEB_LOG_DEBUG("PCIeTopologyRefresh in progress, retrying...");
    timer->expires_after(std::chrono::seconds(1));
    timer->async_wait(std::bind_front(afterAsyncWaitTimerPCIeTopologyRefresh,
                                      asyncResp, timer, retryCount));
}

inline void checkPCIeTopologyRefresh(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const std::shared_ptr<boost::asio::steady_timer>& timer, size_t retryCount)
{
    if (retryCount >= 8)
    {
        BMCWEB_LOG_ERROR("PCIe Topology Refresh timed out after 8s");
        messages::internalError(asyncResp->res);
        return;
    }

    dbus::utility::getProperty<bool>(
        *crow::connections::systemBus, "xyz.openbmc_project.PLDM",
        "/xyz/openbmc_project/pldm", "com.ibm.PLDM.PCIeTopology",
        "PCIeTopologyRefresh",
        [asyncResp, timer, retryCount](const boost::system::error_code& ec,
                                       bool pcieRefreshValue) {
            afterGetPropertyPCIeTopologyRefresh(asyncResp, timer, retryCount,
                                                ec, pcieRefreshValue);
        });
}

inline void afterSetPropertyPCIeTopologyRefresh(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp,
    const boost::system::error_code& ec)
{
    if (ec)
    {
        BMCWEB_LOG_ERROR("PCIe Topology Refresh failed {}.", ec.value());
        messages::internalError(asyncResp->res);
        return;
    }

    std::shared_ptr<boost::asio::steady_timer> topologyRefreshTimer =
        std::make_shared<boost::asio::steady_timer>(getIoContext());
    topologyRefreshTimer->expires_after(std::chrono::seconds(1));

    checkPCIeTopologyRefresh(asyncResp, topologyRefreshTimer, 0);
}

/**
 * @brief Sets PCIe Topology Refresh state.
 *
 * @param[in] req - The request data
 * @param[in] asyncResp   Shared pointer for generating response message.
 * @param[in] state   PCIe Topology Refresh state from request.
 *
 * @return None.
 */
inline void setPCIeTopologyRefresh(
    const crow::Request& /* req */,
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp, const bool state)
{
    BMCWEB_LOG_DEBUG("Set PCIe Topology Refresh status.");

    sdbusplus::asio::setProperty(
        *crow::connections::systemBus, "xyz.openbmc_project.PLDM",
        "/xyz/openbmc_project/pldm", "com.ibm.PLDM.PCIeTopology",
        "PCIeTopologyRefresh", state,
        [asyncResp](const boost::system::error_code& ec) {
            afterSetPropertyPCIeTopologyRefresh(asyncResp, ec);
        });
}

/**
 * @brief Sets Save PCIe Topology Info state.
 *
 * @param[in] asyncResp   Shared pointer for generating response message.
 * @param[in] state   Save PCIe Topology Info state from request.
 *
 * @return None.
 */
inline void setSavePCIeTopologyInfo(
    const std::shared_ptr<bmcweb::AsyncResp>& asyncResp, const bool state)
{
    BMCWEB_LOG_DEBUG("Set Save PCIe Topology Info status.");

    setDbusProperty(asyncResp, "SavePCIeTopologyInfo",
                    "xyz.openbmc_project.PLDM",
                    sdbusplus::object_path("/xyz/openbmc_project/pldm"),
                    "com.ibm.PLDM.PCIeTopology", "SavePCIeTopologyInfo", state);
}

} // namespace redfish
