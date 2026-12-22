// Generate the single machine line consumed by Studio. Run inside the private
// Mesa launcher at package qualification time, never on a frame submission.
#include <vulkan/vulkan.h>
#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

static bool extent(std::string_view text, unsigned &n) {
	const auto end = text.data() + text.size();
	const auto parsed = std::from_chars(text.data(), end, n);
	return parsed.ec == std::errc{} && parsed.ptr == end && n && n <= 65535;
}

static bool valid(std::string_view s) {
	if (s.empty() || s.find(" | ") != s.npos) return false;
	for (unsigned char c : s) if (c < 32 || c == 127 || c == '"') return false;
	return true;
}

static bool report(VkInstance instance, unsigned width, unsigned height) {
	uint32_t count = 0;
	if (vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || count != 1) return false;
	VkPhysicalDevice gpu{};
	if (vkEnumeratePhysicalDevices(instance, &count, &gpu) != VK_SUCCESS || count != 1) return false;
	VkPhysicalDeviceProperties base{};
	vkGetPhysicalDeviceProperties(gpu, &base);
	if (base.apiVersion < VK_API_VERSION_1_2) return false;
	VkPhysicalDeviceDriverProperties driver{};
	driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
	VkPhysicalDeviceProperties2 props{};
	props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
	props.pNext = &driver;
	vkGetPhysicalDeviceProperties2(gpu, &props);
	if (!valid(base.deviceName) || !valid(driver.driverName) || !valid(driver.driverInfo) ||
			!std::string_view(driver.driverInfo).starts_with("Mesa ")) return false;

	const auto &limits = base.limits;
	if (width > limits.maxImageDimension2D || height > limits.maxImageDimension2D) return false;
	vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
	std::vector<VkQueueFamilyProperties> queues(count);
	vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
	std::string has;
	auto add = [&](std::string_view name) {
		if (!has.empty()) has += ',';
		has += name;
	};
	for (const auto &q : queues) {
		if (q.queueCount && (q.queueFlags & VK_QUEUE_COMPUTE_BIT) && limits.maxComputeWorkGroupInvocations >= 64) {
			add("compute");
			break;
		}
	}
	VkImageFormatProperties image{};
	if (vkGetPhysicalDeviceImageFormatProperties(gpu, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TYPE_2D,
			VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
			VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 0, &image) == VK_SUCCESS &&
			image.maxExtent.width >= width && image.maxExtent.height >= height) add("storage_images");
	for (unsigned n : {16, 32, 48, 64, 128})
		if (limits.maxPerStageDescriptorSampledImages >= n) add("sampled_images_" + std::to_string(n));
	if (has.empty()) return false;
	return std::printf("machine key=\"%s | %s %s | %ux%u\" api=vulkan has=%s\n", base.deviceName,
			driver.driverName, driver.driverInfo, width, height, has.c_str()) > 0;
}

int main(int argc, char **argv) {
	unsigned width, height;
	if (argc != 3 || !extent(argv[1], width) || !extent(argv[2], height)) {
		std::fputs("usage: graph-caps WIDTH HEIGHT\n", stderr);
		return 2;
	}
	VkApplicationInfo app{};
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.apiVersion = VK_API_VERSION_1_2;
	VkInstanceCreateInfo info{};
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
#ifdef __APPLE__
	const char *extension = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
	info.enabledExtensionCount = 1;
	info.ppEnabledExtensionNames = &extension;
	info.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif
	VkInstance instance{};
	if (vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS) return 1;
	const bool ok = report(instance, width, height);
	vkDestroyInstance(instance, nullptr);
	if (!ok) std::fputs("expected one Mesa Vulkan 1.2 device and a supported extent\n", stderr);
	return ok ? 0 : 1;
}
