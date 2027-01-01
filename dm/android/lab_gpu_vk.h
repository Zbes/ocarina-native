// Caller owns synchronization and the staging slice for this submission.
#pragma once
#include "lab_gpu.h"

static inline void lab_gpu_record(VkCommandBuffer cmd, VkBuffer src, VkDeviceSize offset,
                                  VkImage image, unsigned width, lab_gpu_rows r) {
    VkBufferImageCopy region={.bufferOffset=offset,
        .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,r.layer,1},
        .imageOffset={0,(int32_t)r.y,0},.imageExtent={width,r.rows,1}};
    vkCmdCopyBufferToImage(cmd,src,image,VK_IMAGE_LAYOUT_GENERAL,1,&region);
}
