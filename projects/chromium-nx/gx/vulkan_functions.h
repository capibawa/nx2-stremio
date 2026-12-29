/*
 * The functions of Vulkan that GTK calls, and gxhost's for them: guest/vulkan.c
 * has them all, and hands them on to the host's of the same name (vulkan.c).
 */
#define VULKAN_FUNCTIONS(F) \
	F(vkAcquireNextImageKHR) F(vkAllocateCommandBuffers) F(vkAllocateDescriptorSets) F(vkAllocateMemory) F(vkBeginCommandBuffer) \
	F(vkBindBufferMemory) F(vkBindImageMemory) F(vkBindImageMemory2) F(vkCmdBeginQuery) F(vkCmdBeginRenderPass) F(vkCmdBindDescriptorSets) \
	F(vkCmdBindPipeline) F(vkCmdBindVertexBuffers) F(vkCmdBlitImage) F(vkCmdClearAttachments) F(vkCmdCopyBufferToImage) \
	F(vkCmdCopyImageToBuffer) F(vkCmdDraw) F(vkCmdEndQuery) F(vkCmdEndRenderPass) F(vkCmdPipelineBarrier) F(vkCmdResetQueryPool) \
	F(vkCmdSetScissor) F(vkCmdSetViewport) F(vkCmdWriteTimestamp) F(vkCreateBuffer) F(vkCreateCommandPool) F(vkCreateDescriptorPool) \
	F(vkCreateDescriptorSetLayout) F(vkCreateDevice) F(vkCreateFence) F(vkCreateFramebuffer) F(vkCreateGraphicsPipelines) F(vkCreateImage) \
	F(vkCreateImageView) F(vkCreateInstance) F(vkCreatePipelineCache) F(vkCreatePipelineLayout) F(vkCreateQueryPool) F(vkCreateRenderPass) \
	F(vkCreateSampler) F(vkCreateSamplerYcbcrConversion) F(vkCreateSemaphore) F(vkCreateShaderModule) F(vkCreateSwapchainKHR) \
	F(vkDestroyBuffer) F(vkDestroyCommandPool) F(vkDestroyDescriptorPool) F(vkDestroyDescriptorSetLayout) F(vkDestroyDevice) \
	F(vkDestroyFence) F(vkDestroyFramebuffer) F(vkDestroyImage) F(vkDestroyImageView) F(vkDestroyInstance) F(vkDestroyPipeline) \
	F(vkDestroyPipelineCache) F(vkDestroyPipelineLayout) F(vkDestroyQueryPool) F(vkDestroyRenderPass) F(vkDestroySampler) \
	F(vkDestroySamplerYcbcrConversion) F(vkDestroySemaphore) F(vkDestroyShaderModule) F(vkDestroySurfaceKHR) F(vkDestroySwapchainKHR) \
	F(vkDeviceWaitIdle) F(vkEndCommandBuffer) F(vkEnumerateDeviceExtensionProperties) F(vkEnumerateInstanceExtensionProperties) \
	F(vkEnumerateInstanceLayerProperties) F(vkEnumeratePhysicalDevices) F(vkFreeCommandBuffers) F(vkFreeDescriptorSets) F(vkFreeMemory) \
	F(vkGetBufferMemoryRequirements) F(vkGetDeviceProcAddr) F(vkGetDeviceQueue) F(vkGetFenceStatus) F(vkGetImageMemoryRequirements) \
	F(vkGetImageMemoryRequirements2) F(vkGetImageSubresourceLayout) F(vkGetInstanceProcAddr) F(vkGetPhysicalDeviceExternalSemaphoreProperties) \
	F(vkGetPhysicalDeviceFeatures2) F(vkGetPhysicalDeviceFormatProperties2) F(vkGetPhysicalDeviceImageFormatProperties2) \
	F(vkGetPhysicalDeviceMemoryProperties) F(vkGetPhysicalDeviceProperties) F(vkGetPhysicalDeviceProperties2) \
	F(vkGetPhysicalDeviceQueueFamilyProperties) F(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) F(vkGetPhysicalDeviceSurfaceFormatsKHR) \
	F(vkGetPhysicalDeviceSurfacePresentModesKHR) F(vkGetPhysicalDeviceSurfaceSupportKHR) F(vkGetPipelineCacheData) F(vkGetQueryPoolResults) \
	F(vkGetSwapchainImagesKHR) F(vkMapMemory) F(vkMergePipelineCaches) F(vkQueueSubmit) F(vkResetCommandBuffer) F(vkResetFences) \
	F(vkUnmapMemory) F(vkUpdateDescriptorSets) F(vkWaitForFences)
