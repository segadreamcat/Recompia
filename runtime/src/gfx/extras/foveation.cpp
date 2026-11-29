// SPDX-License-Identifier: GPL-3.0-or-later
// Fixed gaze-independent shading density for tracked world rendering. The
// render thread owns immutable rate maps; unsupported hardware keeps 1x1.
#include "extras/foveation.h"
#include "nxrt/log.h"
#include "nxrt/xr.h"
#include <algorithm>
#include <cmath>
#include <vector>
namespace nxrt::extras {
namespace {
struct Map {
    VkExtent2D extent;
    gfx::Image image;
    gfx::Buffer upload;
    VkRenderingFragmentShadingRateAttachmentInfoKHR attachment{VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR};
};
struct State {
    std::vector<Map> maps;
    gfx::Device* device = nullptr;
    bool queried = false, supported = false;
    VkExtent2D tile{};
} g;
void barrier(VkCommandBuffer cb, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}
} // namespace
void foveation_pipeline(const gfx::Device& device, VkGraphicsPipelineCreateInfo& info,
                        VkPipelineFragmentShadingRateStateCreateInfoKHR& rate) {
    if (!device.features().fragment_shading_rate || !xr::wanted())
        return;
    rate = {VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR};
    rate.pNext = info.pNext;
    rate.fragmentSize = {1, 1};
    rate.combinerOps[0] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
    rate.combinerOps[1] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR;
    info.pNext = &rate;
    info.flags |= VK_PIPELINE_CREATE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
}
const VkRenderingFragmentShadingRateAttachmentInfoKHR* foveation_attachment(gfx::Device& device, VkCommandBuffer commands,
                                                                            VkExtent2D extent) {
    if (!xr::foveation_enabled() || !device.features().fragment_shading_rate)
        return nullptr;
    if (!g.queried) {
        g.queried = true;
        g.device = &device;
        VkPhysicalDeviceFragmentShadingRatePropertiesKHR props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR};
        VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &props};
        vkGetPhysicalDeviceProperties2(device.physical(), &p);
        g.tile = props.minFragmentShadingRateAttachmentTexelSize;
        const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR>(
            vkGetInstanceProcAddr(device.instance(), "vkGetPhysicalDeviceFragmentShadingRatesKHR"));
        uint32_t n = 0;
        if (query && query(device.physical(), &n, nullptr) == VK_SUCCESS) {
            std::vector<VkPhysicalDeviceFragmentShadingRateKHR> rates(n, {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR});
            if (query(device.physical(), &n, rates.data()) == VK_SUCCESS)
                for (const auto& rate : rates)
                    if (rate.fragmentSize.width == 2 && rate.fragmentSize.height == 2 && (rate.sampleCounts & VK_SAMPLE_COUNT_1_BIT))
                        g.supported = true;
        }
        g.supported = g.supported && g.tile.width && g.tile.height;
        NXLOG_I("vr", "fixed foveation hardware %s, tile %ux%u; centre full rate, edges 2x2", g.supported ? "ready" : "unavailable",
                g.tile.width, g.tile.height);
    }
    if (!g.supported)
        return nullptr;
    for (const auto& map : g.maps)
        if (map.extent.width == extent.width && map.extent.height == extent.height)
            return &map.attachment;
    if (g.maps.size() >= 16)
        return nullptr;
    Map map;
    map.extent = extent;
    const uint32_t w = (extent.width + g.tile.width - 1) / g.tile.width, h = (extent.height + g.tile.height - 1) / g.tile.height;
    gfx::ImageDesc desc;
    desc.width = w;
    desc.height = h;
    desc.format = VK_FORMAT_R8_UINT;
    desc.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
    desc.name = "XR fixed shading density";
    if (device.create_image(desc, &map.image) != VK_SUCCESS)
        return nullptr;
    if (device.create_buffer(w * h, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, gfx::MemoryUse::Upload, &map.upload, "XR shading density upload") !=
        VK_SUCCESS) {
        device.destroy_image(map.image);
        return nullptr;
    }
    auto* bytes = static_cast<uint8_t*>(map.upload.mapped);
    uint32_t coarse = 0;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const float dx = (x + .5f) / w * 2 - 1, dy = (y + .5f) / h * 2 - 1;
            const bool peripheral = dx * dx + dy * dy > .70f * .70f;
            bytes[y * w + x] = peripheral ? 5 : 0;
            coarse += peripheral;
        }
    barrier(commands, map.image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(commands, map.upload.buffer, map.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier(commands, map.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT_KHR);
    map.attachment.imageView = map.image.view;
    map.attachment.imageLayout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
    map.attachment.shadingRateAttachmentTexelSize = g.tile;
    g.maps.push_back(map);
    NXLOG_I("vr", "fixed foveation rate map %ux%u for %ux%u: %.1f%% peripheral tiles", w, h, extent.width, extent.height,
            100.f * coarse / (w * h));
    return &g.maps.back().attachment;
}
void foveation_shutdown(gfx::Device& device) {
    if (g.device != &device)
        return;
    for (auto& map : g.maps) {
        device.destroy_image(map.image);
        device.destroy_buffer(map.upload);
    }
    g = {};
}
} // namespace nxrt::extras
