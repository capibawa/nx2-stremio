/*
 * draw.c - the window and the film behind it, with Vulkan.
 *
 * Both are textures over the screen or a part of it. Their pixels go through
 * memory that the GPU sees too (struct room), one for each of the two pictures
 * that can be under way: the GPU still reads the last one's while the next is
 * written. Nothing here knows of the console: the PC draws the same
 * (test/screen).
 */
#include <string.h>
#include "gx.h"
#include "draw.h"
#include "wl.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

const VkPhysicalDeviceVulkan13Features draw_needs = {
	.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .synchronization2 = 1, .dynamicRendering = 1,
};

/* shaders/film.glsl has the same. */
struct film {
	float place[4], turn[4], matrix[3][4], gamut[3][4], offset[3], kind, enlarged[2], window_enlarged[2], peak, white, none[2];
	float bends[24][4], mixes[18][4], mixed[4];
};
struct window { float enlarged[2], see_through, light; };   /* window.frag's */

struct room {
	VkBuffer buffer;
	VkDeviceMemory memory;
	uint8_t *at;
	VkDeviceSize size;
};

struct texture {
	VkImage image;
	VkImageView view;
	VkDeviceMemory memory;
	int width, height, filled;
};

static struct host_lock *queue_mutex;
static VkPhysicalDeviceMemoryProperties memories;
static VkDevice device;
static VkQueue queue;
static VkSampler sampler;
static VkDescriptorSetLayout set_layout;
static VkPipelineLayout layout;
static struct texture window, start, luma, chroma;
static int laid;                        /* the window is draw_layers()'s, not draw_window()'s */
static unsigned drawn;                  /* the film's picture in the last two */
static struct under_way {
	VkCommandBuffer commands;
	VkFence done;
	VkSemaphore ready;
	VkDescriptorSet set;
	struct room window, film, numbers;
	int top, bottom;                /* the rows of the window that are new */
	int free;                       /* the GPU is done with it */
} under_way[2], *next = under_way;
static struct laying {                  /* the same for draw_layers() */
	VkCommandBuffer commands;
	VkFence done;
	VkDescriptorSet sets[DRAW_LAYERS];
	int free;
} laying[2], *lay = laying;

void queue_lock(void) { host_lock_acquire(host_lock_once(&queue_mutex)); }
void queue_unlock(void) { host_lock_release(queue_mutex); }

static int failed(const char *what, VkResult result)
{
	if (result >= 0)
		return 0;
	host_log("gx: draw: %.*s failed (%d)\n", (int)strcspn(what, "("), what, result);
	return 1;
}
#define FAILED(call) failed(#call, call)

static VkDeviceMemory memory_new(const VkMemoryRequirements *of, VkMemoryPropertyFlags kind)
{
	VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = of->size };
	VkDeviceMemory memory = VK_NULL_HANDLE;

	for (; info.memoryTypeIndex < memories.memoryTypeCount; info.memoryTypeIndex++)
		if ((of->memoryTypeBits >> info.memoryTypeIndex & 1) &&
		    (memories.memoryTypes[info.memoryTypeIndex].propertyFlags & kind) == kind)
			break;
	if (FAILED(vkAllocateMemory(device, &info, NULL, &memory)))
		return VK_NULL_HANDLE;
	return memory;
}

VkDeviceMemory draw_memory(VkImage image)
{
	VkMemoryRequirements needs;

	vkGetImageMemoryRequirements(device, image, &needs);
	return memory_new(&needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
}

static int room_for(struct room *room, VkDeviceSize size, VkBufferUsageFlags use)
{
	const VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = use };
	VkMemoryRequirements needs;

	if (room->size >= size)
		return 0;
	vkDestroyBuffer(device, room->buffer, NULL);
	vkFreeMemory(device, room->memory, NULL);
	memset(room, 0, sizeof(*room));
	if (FAILED(vkCreateBuffer(device, &info, NULL, &room->buffer)))
		return -1;
	vkGetBufferMemoryRequirements(device, room->buffer, &needs);
	room->memory = memory_new(&needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	if (!room->memory || FAILED(vkBindBufferMemory(device, room->buffer, room->memory, 0)) ||
	    FAILED(vkMapMemory(device, room->memory, 0, VK_WHOLE_SIZE, 0, (void **)&room->at)))
		return -1;
	room->size = size;
	return 0;
}

static void texture_end(struct texture *t)
{
	queue_lock();
	vkQueueWaitIdle(queue);
	queue_unlock();
	vkDestroyImageView(device, t->view, NULL);
	vkDestroyImage(device, t->image, NULL);
	vkFreeMemory(device, t->memory, NULL);
	memset(t, 0, sizeof(*t));
}

/* 1 if it is another one now. */
static int texture_for(struct texture *t, int width, int height, VkFormat format, VkImageUsageFlags more)
{
	const VkImageCreateInfo info = {
		VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = format,
		.extent = { width, height, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | more,
	};
	VkImageViewCreateInfo view = {
		VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
		.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};

	if (t->view && t->width == width && t->height == height)
		return 0;
	texture_end(t);
	t->width = width;
	t->height = height;
	if (FAILED(vkCreateImage(device, &info, NULL, &t->image)))
		return -1;
	t->memory = draw_memory(t->image);
	view.image = t->image;
	if (!t->memory || FAILED(vkBindImageMemory(device, t->image, t->memory, 0)) ||
	    FAILED(vkCreateImageView(device, &view, NULL, &t->view)))
		return -1;
	return 1;
}

VkSemaphore draw_ready(void)
{
	if (!next->free && FAILED(vkWaitForFences(device, 1, &next->done, 1, UINT64_MAX)))
		return VK_NULL_HANDLE;
	next->free = 1;
	return next->ready;
}

static int window_for(int width, int height)
{
	return texture_for(&window, width, height, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
}

/* Rows for a texture, with the next picture. made: texture_for()'s. */
static int take_rows(const struct texture *t, int made, const uint8_t *pixels, int stride, int top, int bottom)
{
	size_t row = (size_t)t->width * 4;
	int height = t->height;

	if (made < 0 || room_for(&next->window, row * height, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
		return -1;
	if (made || !t->filled) {
		top = 0;
		bottom = height;
	} else if (next->bottom) {   /* others are not drawn yet: with what is between */
		top = top < next->top ? top : next->top;
		bottom = bottom > next->bottom ? bottom : next->bottom;
	}
	for (int y = top; y < bottom; y++)
		memcpy(next->window.at + y * row, pixels + (size_t)y * stride, row);
	next->top = top;
	next->bottom = bottom;
	return 0;
}

int draw_window(const uint8_t *pixels, int width, int height, int stride, int top, int bottom)
{
	laid = 0;
	return draw_ready() ? take_rows(&window, window_for(width, height), pixels, stride, top, bottom) : -1;
}

int draw_start(const uint32_t *pixels, int width, int height)
{
	return draw_ready() ? take_rows(&start, texture_for(&start, width, height, VK_FORMAT_R8G8B8A8_UNORM, 0), (const uint8_t *)pixels,
					width * 4, 0, height) : -1;
}

void draw_start_end(void) { texture_end(&start); }

static void image_becomes(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 before, VkAccessFlags2 wrote,
			  VkPipelineStageFlags2 then, VkAccessFlags2 access)
{
	const VkImageMemoryBarrier2 barrier = {
		VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = before, .srcAccessMask = wrote, .dstStageMask = then,
		.dstAccessMask = access, .oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};

	vkCmdPipelineBarrier2(commands, &(VkDependencyInfo){
		VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier });
}

/* Its rows from top to before bottom, from where they are in the room. */
static void fill(struct texture *t, const struct room *from, VkDeviceSize at, int bytes, int top, int bottom)
{
	const VkImageLayout sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, written = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	const VkBufferImageCopy copy = {
		.bufferOffset = at + (VkDeviceSize)top * t->width * bytes, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
		.imageOffset = { 0, top, 0 }, .imageExtent = { t->width, bottom - top, 1 },
	};

	image_becomes(next->commands, t->image, t->filled ? sampled : VK_IMAGE_LAYOUT_UNDEFINED, written, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
		      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	vkCmdCopyBufferToImage(next->commands, from->buffer, t->image, written, 1, &copy);
	image_becomes(next->commands, t->image, written, sampled, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
	t->filled = 1;
}

/* ---------- the shaders: made from shaders/ by build/shaders.sh ---------- */

static const uint32_t window_vert[] = {
#include "window.vert.inc"
}, window_frag[] = {
#include "window.frag.inc"
}, film_vert[] = {
#include "film.vert.inc"
}, film_vert_hdr[] = {
#include "film.vert.hdr.inc"
}, film_frag[] = {
#include "film.frag.inc"
}, film_frag_hdr[] = {
#include "film.frag.hdr.inc"
}, film_frag_dovi[] = {
#include "film.frag.dovi.inc"
}, film_frag_dovi_hdr[] = {
#include "film.frag.dovi.hdr.inc"
};
#define SHADER(a) { a, sizeof(a) }

enum { WINDOW, LAYER, FILM, FILM_HDR, FILM_DOVI, FILM_DOVI_HDR, PIPELINES };
static const struct { struct { const uint32_t *code; size_t size; } vertex, fragment; } shaders[PIPELINES] = {
	[WINDOW] = { SHADER(window_vert), SHADER(window_frag) },
	[LAYER] = { SHADER(window_vert), SHADER(window_frag) },   /* a window's into the window's texture */
	[FILM] = { SHADER(film_vert), SHADER(film_frag) },
	[FILM_HDR] = { SHADER(film_vert_hdr), SHADER(film_frag_hdr) },
	[FILM_DOVI] = { SHADER(film_vert), SHADER(film_frag_dovi) },
	[FILM_DOVI_HDR] = { SHADER(film_vert_hdr), SHADER(film_frag_dovi_hdr) },
};

/* Made when there is something to draw with it. */
static VkPipeline pipeline(int which)
{
	static VkPipeline made[PIPELINES];
	const VkShaderModuleCreateInfo code[2] = {
		{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = shaders[which].vertex.size, .pCode = shaders[which].vertex.code },
		{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = shaders[which].fragment.size, .pCode = shaders[which].fragment.code },
	};
	VkPipelineShaderStageCreateInfo stages[2] = {
		{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .pName = "main" },
		{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .pName = "main" },
	};
	const VkFormat format = which == LAYER ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
	const VkDynamicState dynamic[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	const VkPipelineColorBlendAttachmentState over = {   /* the window's colours have its alpha in them already */
		.blendEnable = which <= LAYER, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE,
		.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
		.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .colorWriteMask = 15,
	};
	const VkGraphicsPipelineCreateInfo info = {
		VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		.pNext = &(VkPipelineRenderingCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &format },
		.stageCount = 2, .pStages = stages, .layout = layout,
		.pVertexInputState = &(VkPipelineVertexInputStateCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO },
		.pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP },
		.pViewportState = &(VkPipelineViewportStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 },
		.pRasterizationState = &(VkPipelineRasterizationStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1 },
		.pMultisampleState = &(VkPipelineMultisampleStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT },
		.pColorBlendState = &(VkPipelineColorBlendStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &over },
		.pDynamicState = &(VkPipelineDynamicStateCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = COUNT(dynamic), .pDynamicStates = dynamic },
	};

	if (made[which])
		return made[which];
	for (int i = 0; i < 2; i++)
		if (FAILED(vkCreateShaderModule(device, &code[i], NULL, &stages[i].module)))
			return VK_NULL_HANDLE;   /* what is lost with it is little, and it will not get better */
	if (FAILED(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &made[which])))
		made[which] = VK_NULL_HANDLE;
	for (int i = 0; i < 2; i++)
		vkDestroyShaderModule(device, stages[i].module, NULL);
	return made[which];
}

enum { SETS = COUNT(under_way) + COUNT(laying) * DRAW_LAYERS };

int draw_open(VkPhysicalDevice gpu, VkDevice with, uint32_t family, VkQueue on)
{
	const VkSamplerCreateInfo smooth = {
		VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
	};
	const VkDescriptorPoolSize sizes[] = {
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, SETS }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * SETS },
	};
	const VkDescriptorPoolCreateInfo sets = {
		VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = SETS, .poolSizeCount = COUNT(sizes), .pPoolSizes = sizes,
	};
	const VkCommandPoolCreateInfo commands = {
		VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = family,
	};
	const VkPushConstantRange window_numbers = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(struct window) };
	VkDescriptorSetLayoutBinding bindings[4] = { { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT } };
	VkDescriptorPool set_pool;
	VkCommandPool command_pool, laying_pool;   /* of two threads: see draw_start() */

	device = with;
	queue = on;
	vkGetPhysicalDeviceMemoryProperties(gpu, &memories);
	if (FAILED(vkCreateSampler(device, &smooth, NULL, &sampler)))
		return -1;
	for (int i = 1; i < 4; i++)
		bindings[i] = (VkDescriptorSetLayoutBinding){ i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &sampler };
	if (FAILED(vkCreateDescriptorSetLayout(device, &(VkDescriptorSetLayoutCreateInfo){
			VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 4, .pBindings = bindings }, NULL, &set_layout)) ||
	    FAILED(vkCreatePipelineLayout(device, &(VkPipelineLayoutCreateInfo){
			VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &set_layout,
			.pushConstantRangeCount = 1, .pPushConstantRanges = &window_numbers }, NULL, &layout)) ||
	    FAILED(vkCreateDescriptorPool(device, &sets, NULL, &set_pool)) ||
	    FAILED(vkCreateCommandPool(device, &commands, NULL, &command_pool)) || FAILED(vkCreateCommandPool(device, &commands, NULL, &laying_pool)))
		return -1;
	for (struct under_way *u = under_way; u < under_way + COUNT(under_way); u++) {
		if (FAILED(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){
				VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = command_pool, .commandBufferCount = 1 }, &u->commands)) ||
		    FAILED(vkAllocateDescriptorSets(device, &(VkDescriptorSetAllocateInfo){
				VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = set_pool, .descriptorSetCount = 1,
				.pSetLayouts = &set_layout }, &u->set)) ||
		    FAILED(vkCreateFence(device, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &u->done)) ||
		    FAILED(vkCreateSemaphore(device, &(VkSemaphoreCreateInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &u->ready)) ||
		    room_for(&u->numbers, sizeof(struct film), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
			return -1;
		u->free = 1;
	}
	for (struct laying *l = laying; l < laying + COUNT(laying); l++) {
		if (FAILED(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){
				VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = laying_pool, .commandBufferCount = 1 }, &l->commands)) ||
		    FAILED(vkCreateFence(device, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &l->done)))
			return -1;
		for (int i = 0; i < DRAW_LAYERS; i++)
			if (FAILED(vkAllocateDescriptorSets(device, &(VkDescriptorSetAllocateInfo){
					VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = set_pool, .descriptorSetCount = 1,
					.pSetLayouts = &set_layout }, &l->sets[i])))
				return -1;
		l->free = 1;
	}
	return pipeline(WINDOW) && pipeline(FILM) ? 0 : -1;
}

/* ---------- a picture ---------- */

/* For a texture on so many of the screen's dots across. */
static void set_enlarged(float to[2], const struct texture *t, float across)
{
	int enlarged = across > t->width;

	to[0] = enlarged ? t->width : 0;
	to[1] = enlarged ? t->height : 0;
}

static void set_matrix(float to[3][4], const float from[9])
{
	for (int i = 0; i < 9; i++)
		to[i / 3][i % 3] = from[i];
}

/* Where the film belongs and what its colours are. */
static struct film describe(const struct picture *f, const struct draw *d)
{
	const struct gx_colours *c = &f->colours;
	int bt2020 = c->space == GX_BT2020 || c->space == GX_BT2020_CL;
	int wide = c->primaries == GX_BT2020;
	float kr = bt2020 ? 0.2627f : c->space == GX_BT709 ? 0.2126f : 0.299f;
	float kb = bt2020 ? 0.0593f : c->space == GX_BT709 ? 0.0722f : 0.114f;
	float kg = 1 - kr - kb;
	float ys = c->full_range ? 1 : 255 / 219.0f, cs = c->full_range ? 1 : 255 / 224.0f;
	/* A column each for Y, U and V. */
	const float matrix[9] = {
		ys, ys, ys,
		0, -2 * kb * (1 - kb) / kg * cs, 2 * (1 - kb) * cs,
		2 * (1 - kr) * cs, -2 * kr * (1 - kr) / kg * cs, 0,
	};
	/* BT.2020's red, green and blue in BT.709's, and the other way. The
	 * screen's are BT.2020's with HDR, else BT.709's. */
	static const float same[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	static const float to_bt709[9] = {
		1.6605f, -0.1246f, -0.0182f, -0.5876f, 1.1329f, -0.1006f, -0.0728f, -0.0083f, 1.1187f,
	};
	static const float to_bt2020[9] = {
		0.6274f, 0.0691f, 0.0164f, 0.3293f, 0.9195f, 0.0880f, 0.0433f, 0.0114f, 0.8956f,
	};
	const float *from_bt2020 = d->hdr ? same : to_bt709, *from_bt709 = d->hdr ? to_bt2020 : same;
	/* Of the angle that it is turned by, and how much of the screen its rows take. */
	float cosine = (1 - f->turned) % 2, sine = (2 - f->turned) % 2;
	float across = f->turned % 2 ? (float)(f->bottom - f->top) * d->height / WL_SCREEN_HEIGHT :
				       (float)(f->right - f->left) * d->width / WL_SCREEN_WIDTH;
	struct film to = {
		.place = { (float)f->left / WL_SCREEN_WIDTH, (float)f->top / WL_SCREEN_HEIGHT,
			   (float)f->right / WL_SCREEN_WIDTH, (float)f->bottom / WL_SCREEN_HEIGHT },
		.turn = { cosine, -sine, sine, cosine }, .peak = d->hdr ? d->peak / d->white : 1, .white = d->white,
	};

	if (f->has_dovi) {
		const struct dovi *dovi = &f->dovi;
		float gamut[9] = { 0 };

		for (int i = 0; i < 9; i++) {
			for (int k = 0; k < 3; k++)
				gamut[i] += from_bt2020[3 * k + i % 3] * dovi->to_bt2020[i / 3 * 3 + k];
		}
		set_matrix(to.matrix, dovi->to_eye);
		set_matrix(to.gamut, gamut);
		memcpy(to.offset, dovi->offset, sizeof(to.offset));
		to.kind = 1;
		memcpy(to.bends, dovi->bends, sizeof(to.bends));
		memcpy(to.mixes, dovi->mixes, sizeof(to.mixes));
		memcpy(to.mixed, dovi->mixed, sizeof(dovi->mixed));
	} else {
		set_matrix(to.matrix, matrix);
		set_matrix(to.gamut, wide ? from_bt2020 : from_bt709);
		to.offset[0] = c->full_range ? 0 : 16 / 255.0f;
		to.offset[1] = to.offset[2] = 128 / 255.0f;
		to.kind = c->transfer == GX_PQ ? 1 : c->transfer == GX_HLG ? 2 : wide ? 3 : 0;
	}
	set_enlarged(to.enlarged, &luma, across);
	set_enlarged(to.window_enlarged, &window, d->width);
	return to;
}

/* The film's picture, if it is another one, into the textures. */
static int take_film(const struct picture *f)
{
	size_t dots = (size_t)f->width * f->height;

	if (luma.filled && f->serial == drawn)
		return 0;
	if (texture_for(&luma, f->width, f->height, VK_FORMAT_R8_UNORM, 0) < 0 ||
	    texture_for(&chroma, f->width / 2, f->height / 2, VK_FORMAT_R8G8_UNORM, 0) < 0 ||
	    room_for(&next->film, dots + dots / 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
		return -1;
	memcpy(next->film.at, f->y, dots + dots / 2);
	fill(&luma, &next->film, 0, 1, 0, luma.height);
	fill(&chroma, &next->film, dots, 2, 0, chroma.height);
	drawn = f->serial;
	return 0;
}

static void use(VkDescriptorSet set, VkImageView view, int binding)
{
	vkUpdateDescriptorSets(device, 1, &(VkWriteDescriptorSet){
		VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = binding, .descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
		.pImageInfo = &(VkDescriptorImageInfo){ .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } }, 0, NULL);
}

static void paint(VkCommandBuffer to, VkPipeline with)
{
	vkCmdBindPipeline(to, VK_PIPELINE_BIND_POINT_GRAPHICS, with);
	vkCmdDraw(to, 4, 1, 0, 0);
}

static void begin(VkCommandBuffer to, VkImageView view, VkRect2D all, const VkClearColorValue *of)
{
	vkCmdBeginRendering(to, &(VkRenderingInfo){
		VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = all, .layerCount = 1, .colorAttachmentCount = 1,
		.pColorAttachments = &(VkRenderingAttachmentInfo){
			VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.color = *of } });
	vkCmdSetScissor(to, 0, 1, &all);
}

static const VkCommandBufferBeginInfo once = {
	VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
};

static int submit(const VkSubmitInfo2 *info, VkFence done)
{
	VkResult result;

	if (FAILED(vkResetFences(device, 1, &done)))
		return -1;
	queue_lock();
	result = vkQueueSubmit2(queue, 1, info, done);
	queue_unlock();
	return failed("vkQueueSubmit2", result) ? -1 : 0;
}

/* A `lay` that the GPU is done with. */
static int lay_ready(void)
{
	if (!lay->free && FAILED(vkWaitForFences(device, 1, &lay->done, 1, UINT64_MAX)))
		return -1;
	lay->free = 1;
	return FAILED(vkBeginCommandBuffer(lay->commands, &once)) ? -1 : 0;
}

static int lay_submit(void)
{
	if (FAILED(vkEndCommandBuffer(lay->commands)) ||
	    submit(&(VkSubmitInfo2){
			VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &(VkCommandBufferSubmitInfo){
				VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = lay->commands } }, lay->done))
		return -1;
	lay->free = 0;
	return 0;
}

int draw_layers(const struct draw_layer *layers, int count, int width, int height)
{
	const VkImageLayout sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, painted = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	const struct window how = { .see_through = 1, .light = 1 };
	VkPipeline with = pipeline(LAYER);

	if (!with || window_for(width, height) < 0 || lay_ready())
		return -1;
	image_becomes(lay->commands, window.image, VK_IMAGE_LAYOUT_UNDEFINED, painted, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
		      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
	begin(lay->commands, window.view, (VkRect2D){ .extent = { width, height } }, &(VkClearColorValue){ { 0, 0, 0, 0 } });
	vkCmdPushConstants(lay->commands, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(how), &how);
	for (int i = 0; i < count && i < DRAW_LAYERS; i++) {
		const struct draw_layer *l = &layers[i];

		use(lay->sets[i], l->view, 3);
		vkCmdBindDescriptorSets(lay->commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &lay->sets[i], 0, NULL);
		vkCmdSetViewport(lay->commands, 0, 1, &(VkViewport){ l->x, l->y, l->width, l->height, 0, 1 });
		paint(lay->commands, with);
	}
	vkCmdEndRendering(lay->commands);
	image_becomes(lay->commands, window.image, painted, sampled, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
	if (lay_submit())
		return -1;
	lay = lay == laying ? laying + 1 : laying;
	window.filled = 1;
	laid = 1;
	return 0;
}

int draw_read(uint8_t *to)
{
	static struct room room;
	const VkImageLayout sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, read = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	const size_t size = (size_t)window.width * window.height * 4;

	if (!window.filled || room_for(&room, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT) || lay_ready())
		return -1;
	image_becomes(lay->commands, window.image, sampled, read, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
		      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
	vkCmdCopyImageToBuffer(lay->commands, window.image, read, room.buffer, 1, &(VkBufferImageCopy){
		.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { window.width, window.height, 1 } });
	image_becomes(lay->commands, window.image, read, sampled, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
		      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
	vkCmdPipelineBarrier2(lay->commands, &(VkDependencyInfo){
		VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &(VkMemoryBarrier2){
			VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT } });
	if (lay_submit() || FAILED(vkWaitForFences(device, 1, &lay->done, 1, UINT64_MAX)))
		return -1;
	memcpy(to, room.at, size);
	return 0;
}

int draw(const struct draw *d)
{
	const VkImageLayout painted = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	const VkClearColorValue black = { { 0, 0, 0, d->hdr ? 192 / 255.0f : 1 } };   /* with HDR blue has the other bits */
	const VkSemaphoreSubmitInfo wait = {
		VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = d->ready, .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
	}, signal = {
		VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = d->drawn, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
	};
	struct window how = { .see_through = d->film != NULL, .light = d->light };
	struct texture *over = d->start ? &start : &window;
	VkPipeline film = VK_NULL_HANDLE;

	if (!draw_ready() || (d->film && !(film = pipeline(FILM + d->hdr + 2 * d->film->has_dovi))) ||
	    FAILED(vkBeginCommandBuffer(next->commands, &once)))
		return -1;
	if (next->bottom && (d->start || !laid))
		fill(over, &next->window, 0, 4, next->top, next->bottom);
	next->bottom = 0;
	if (d->film) {
		if (take_film(d->film))
			return -1;
		*(struct film *)next->numbers.at = describe(d->film, d);
		vkUpdateDescriptorSets(device, 1, &(VkWriteDescriptorSet){
			VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = next->set, .descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.pBufferInfo = &(VkDescriptorBufferInfo){ next->numbers.buffer, 0, sizeof(struct film) } }, 0, NULL);
		use(next->set, luma.view, 1);
		use(next->set, chroma.view, 2);
	}
	if (over->filled)
		use(next->set, over->view, 3);

	image_becomes(next->commands, d->image, VK_IMAGE_LAYOUT_UNDEFINED, painted, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
		      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
	begin(next->commands, d->view, (VkRect2D){ .extent = { d->width, d->height } }, &black);
	vkCmdSetViewport(next->commands, 0, 1, &(VkViewport){ 0, 0, d->width, d->height, 0, 1 });
	vkCmdBindDescriptorSets(next->commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &next->set, 0, NULL);
	if (d->film && over->filled)
		paint(next->commands, film);
	if (over->filled && !d->hdr) {   /* else it went with the film */
		set_enlarged(how.enlarged, over, d->width);
		vkCmdPushConstants(next->commands, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(how), &how);
		paint(next->commands, pipeline(WINDOW));
	}
	vkCmdEndRendering(next->commands);
	image_becomes(next->commands, d->image, painted, d->after, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		      VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
	if (FAILED(vkEndCommandBuffer(next->commands)) ||
	    submit(&(VkSubmitInfo2){
			VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .waitSemaphoreInfoCount = d->ready != VK_NULL_HANDLE, .pWaitSemaphoreInfos = &wait,
			.commandBufferInfoCount = 1, .pCommandBufferInfos = &(VkCommandBufferSubmitInfo){
				VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = next->commands },
			.signalSemaphoreInfoCount = d->drawn != VK_NULL_HANDLE, .pSignalSemaphoreInfos = &signal }, next->done))
		return -1;
	next->free = 0;
	next = next == under_way ? under_way + 1 : under_way;
	return 0;
}
