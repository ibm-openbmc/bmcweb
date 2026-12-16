// SPDX-License-Identifier: Apache-2.0
// SPDX-FileCopyrightText: Copyright OpenBMC Authors
#pragma once

#include "registries.hpp"

#include <array>

namespace redfish::registries
{
struct BiosAttributeRegistry
{
    static constexpr Header header = {
        "Copyright 2020 OpenBMC. All rights reserved.",
        "#MessageRegistry.v1_4_0.MessageRegistry",
        1,
        0,
        0,
        "Bios Attribute Registry",
        "en",
        "This registry defines the messages for bios attribute registry.",
        "BiosAttributeRegistry",
        "DMTF",
    };
    static constexpr const char* url = nullptr;

    static constexpr std::array<MessageEntry, 0> registry = {};
};

[[gnu::constructor]] inline void registerBiosAttributeRegistry()
{
    registerRegistry<BiosAttributeRegistry>();
}
} // namespace redfish::registries
