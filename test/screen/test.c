/* test FOLDER: draws the scenes with gx/draw.c, on this PC's Vulkan (Mesa's, on the processor), into FOLDER/NAME.rgba. Each is drawn three times, with the
 * window in parts, for what a picture has to keep of those before it */
#include <stdarg.h>
#include "gx.h"
#include "draw.h"
#include "scenes.h"

void host_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
}
struct host_lock *host_lock_new(void) { return calloc(1, 1); }   /* one thread draws here */
void host_lock_acquire(struct host_lock *l) { }
void host_lock_release(struct host_lock *l) { }
#define MUST(call) do { VkResult r = call; if (r) { printf("%s: %d\n", #call, r); return 1; } } while (0)

static VkDeviceMemory memory_for(VkPhysicalDevice gpu, VkDevice device, VkMemoryRequirements needs, VkMemoryPropertyFlags kind)
{
	VkPhysicalDeviceMemoryProperties all;
	VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = needs.size };
	VkDeviceMemory memory;

	vkGetPhysicalDeviceMemoryProperties(gpu, &all);
	while (!(needs.memoryTypeBits >> info.memoryTypeIndex & 1) || (all.memoryTypes[info.memoryTypeIndex].propertyFlags & kind) != kind)
		info.memoryTypeIndex++;
	return vkAllocateMemory(device, &info, NULL, &memory) ? NULL : memory;
}

int main(int count, char **args)
{
	const char *checks[] = { "VK_LAYER_KHRONOS_validation" };
	VkInstance instance;
	VkPhysicalDevice gpu;
	VkDevice device;
	VkQueue queue;
	VkCommandPool pool;
	VkCommandBuffer commands;
	uint32_t one = 1;

	MUST(vkCreateInstance(&(VkInstanceCreateInfo){
		VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .enabledLayerCount = getenv("CHECK") != NULL, .ppEnabledLayerNames = checks,
		.pApplicationInfo = &(VkApplicationInfo){ VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 } }, NULL, &instance));
	vkEnumeratePhysicalDevices(instance, &one, &gpu);
	MUST(vkCreateDevice(gpu, &(VkDeviceCreateInfo){
		VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &draw_needs, .queueCreateInfoCount = 1,
		.pQueueCreateInfos = &(VkDeviceQueueCreateInfo){
			VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = (float[]){ 1 } } }, NULL, &device));
	vkGetDeviceQueue(device, 0, 0, &queue);
	if (draw_open(gpu, device, 0, queue))
		return 1;
	MUST(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }, NULL, &pool));

	for (const struct scene *s = scenes; s < scenes + SCENES; s++) {
		uint8_t *pixels = scene_window(s->film), *wrong = calloc(WL_SCREEN_WIDTH * WL_SCREEN_HEIGHT, 4), *out;
		struct picture film = s->film ? scene_film(s, s - scenes + 1) : (struct picture){ 0 };
		const int stride = WL_SCREEN_WIDTH * 4, half = WL_SCREEN_HEIGHT / 2;
		const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		const VkBufferImageCopy copy = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { s->width, s->height, 1 } };
		struct draw d = {
			.width = s->width, .height = s->height, .after = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .film = s->film ? &film : NULL,
			.light = s->light, .hdr = s->hdr, .peak = PEAK, .white = WHITE,
		};
		const size_t size = (size_t)s->width * s->height * 4;
		uint8_t *before = malloc(size);
		VkMemoryRequirements needs;
		VkDeviceMemory memory, seen;
		VkBuffer buffer;

		MUST(vkCreateImage(device, &(VkImageCreateInfo){
			VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
			.extent = { s->width, s->height, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
			.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT }, NULL, &d.image));
		vkGetImageMemoryRequirements(device, d.image, &needs);
		memory = memory_for(gpu, device, needs, 0);
		MUST(vkBindImageMemory(device, d.image, memory, 0));
		MUST(vkCreateImageView(device, &(VkImageViewCreateInfo){
			VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = d.image, .viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = all }, NULL, &d.view));
		MUST(vkCreateBuffer(device, &(VkBufferCreateInfo){
			VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT }, NULL, &buffer));
		vkGetBufferMemoryRequirements(device, buffer, &needs);
		seen = memory_for(gpu, device, needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
		MUST(vkBindBufferMemory(device, buffer, seen, 0));
		MUST(vkMapMemory(device, seen, 0, VK_WHOLE_SIZE, 0, (void **)&out));

		/* first wrong pixels; then the right ones: two parts at once, with some between them, and the rest a picture later */
		if (draw_window(wrong, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT, stride, 0, WL_SCREEN_HEIGHT) || draw(&d) ||
		    draw_window(pixels, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT, stride, 0, 10) ||
		    draw_window(pixels, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT, stride, half - 10, half) || draw(&d) ||
		    draw_window(pixels, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT, stride, half, WL_SCREEN_HEIGHT) || draw(&d))
			return 1;
		/* Without a film the start screen's pixels, red first, have to look like the window's. */
		for (d.start = 0; d.start <= !s->film; d.start++) {
			if (d.start) {
				for (int i = 0; i < stride * WL_SCREEN_HEIGHT; i += 4)
					memcpy(wrong + i, (uint8_t[]){ pixels[i + 2], pixels[i + 1], pixels[i], pixels[i + 3] }, 4);
				if (draw_start((uint32_t *)wrong, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT) || draw(&d))
					return 1;
				memcpy(before, out, size);
			}
			MUST(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){
				VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }, &commands));
			MUST(vkBeginCommandBuffer(commands, &(VkCommandBufferBeginInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }));
			vkCmdCopyImageToBuffer(commands, d.image, d.after, buffer, 1, &copy);
			MUST(vkEndCommandBuffer(commands));
			MUST(vkQueueSubmit(queue, 1, &(VkSubmitInfo){ VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands }, NULL));
			vkDeviceWaitIdle(device);
			if (d.start && memcmp(before, out, size)) {
				printf("%s: another picture from the start screen\n", s->name);
				return 1;
			}
		}
		scene_write(args[1], s, out);
		vkDestroyImageView(device, d.view, NULL);
		vkDestroyImage(device, d.image, NULL);
		vkDestroyBuffer(device, buffer, NULL);
		vkFreeMemory(device, memory, NULL);
		vkFreeMemory(device, seen, NULL);
		free(pixels);
		free(wrong);
		free(before);
		free(film.y);
	}
	printf("%d scenes\n", SCENES);
}
