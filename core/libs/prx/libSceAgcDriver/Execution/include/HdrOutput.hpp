#ifndef CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_HDROUTPUT_HPP
#define CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_HDROUTPUT_HPP

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "prx/libSceAgcDriver/Graphics/include/Context.hpp"

namespace AgcDriver {

// The last stage for a screen in HDR mode. The presentation draws into Canvas() instead of the swapchain image, and
// Record() turns it into HDR10 and copies it over.
class HdrOutput {
public:
    static constexpr VkFormat CanvasFormat = VK_FORMAT_A2B10G10R10_UNORM_PACK32;

    explicit HdrOutput(const Graphics::Context& context);
    ~HdrOutput();
    HdrOutput(const HdrOutput&) = delete;
    HdrOutput& operator=(const HdrOutput&) = delete;

    // The player's switch (APS5_HDR=1), and Windows' own for the screen the window is on.
    static bool Wanted(void* window);

    bool Fits(VkExtent2D extent) const { return canvas.image != VK_NULL_HANDLE && extent.width == size.width && extent.height == size.height; }
    // No presentation may be in flight when the size changes.
    void Resize(VkExtent2D extent);
    VkImage Canvas() const { return canvas.image; }
    VkImage Result() const { return result.image; }
    // The canvas arrives in SHADER_READ_ONLY_OPTIMAL, the destination in TRANSFER_DST_OPTIMAL; the result stays in GENERAL.
    void Record(VkCommandBuffer commands, VkImage destination);

private:
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    Image create(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage);
    void destroy(Image& image) noexcept;
    void release() noexcept;

    Graphics::Context context;
    VkExtent2D size{};
    VkExtent2D smallSize{};
    Image canvas, result, surroundings;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

}

#endif
