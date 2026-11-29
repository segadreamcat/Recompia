// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/gfx.h"
namespace nxrt::extras {
void foveation_pipeline(const gfx::Device& device, VkGraphicsPipelineCreateInfo& info,
                        VkPipelineFragmentShadingRateStateCreateInfoKHR& rate);
const VkRenderingFragmentShadingRateAttachmentInfoKHR* foveation_attachment(gfx::Device& device, VkCommandBuffer commands,
                                                                            VkExtent2D extent);
void foveation_shutdown(gfx::Device& device);
} // namespace nxrt::extras
