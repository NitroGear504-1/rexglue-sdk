#pragma once

#include <map>
#include <vector>
#include <rex/platform/process.h>
#include <rex/logging/log_category.h>
#include "gpu/xenos/host/vulkan/vulkan_device.h"

namespace rex::gpu::vulkan {
// Diagnostic only: serial timestamp pairs perturb overlap. Results identify
// expensive commands; normal benchmarks must leave IRONMAN_GPU_TIMESTAMPS off.
class GpuTimestampProbe {
 public:
  static bool Enabled() {
    static const bool enabled =
        rex::platform::GetEnvironmentValue("IRONMAN_GPU_TIMESTAMPS").value_or("") == "1";
    return enabled;
  }
  explicit GpuTimestampProbe(const VulkanDevice* device) : device_(device) {
    const auto& ifn = device_->GetVulkanInstance()->GetFunctions();
    VkPhysicalDeviceProperties properties{};
    ifn.vkGetPhysicalDeviceProperties(device_->GetPhysicalDevice(), &properties);
    period_ = properties.limits.timestampPeriod;
    u32 count = 0;
    ifn.vkGetPhysicalDeviceQueueFamilyProperties(device_->GetPhysicalDevice(), &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    ifn.vkGetPhysicalDeviceQueueFamilyProperties(device_->GetPhysicalDevice(), &count, families.data());
    valid_bits_ = families[device_->GetQueueFamilyGraphicsCompute()].timestampValidBits;
    const auto& dfn = device_->GetFunctions();
    write_ = reinterpret_cast<PFN_vkCmdWriteTimestamp>(ifn.vkGetDeviceProcAddr(device_->GetDevice(), "vkCmdWriteTimestamp"));
    read_ = reinterpret_cast<PFN_vkGetQueryPoolResults>(ifn.vkGetDeviceProcAddr(device_->GetDevice(), "vkGetQueryPoolResults"));
    if (!valid_bits_ || !write_ || !read_) return;
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = kQueries;
    if (dfn.vkCreateQueryPool(device_->GetDevice(), &info, nullptr, &pool_) != VK_SUCCESS)
      pool_ = VK_NULL_HANDLE;
  }
  ~GpuTimestampProbe() {
    if (pool_) device_->GetFunctions().vkDestroyQueryPool(device_->GetDevice(), pool_, nullptr);
  }
  void Reset(VkCommandBuffer command) {
    commands_.clear();
    if (pool_) device_->GetFunctions().vkCmdResetQueryPool(command, pool_, 0, kQueries);
  }
  bool Begin(VkCommandBuffer command, const char* kind, VkPipeline pipeline) {
    if (!pool_ || commands_.size() * 2 >= kQueries) return false;
    write_(command, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool_, static_cast<u32>(commands_.size() * 2));
    commands_.push_back({kind, pipeline});
    return true;
  }
  void End(VkCommandBuffer command) {
    write_(command, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool_, static_cast<u32>(commands_.size() * 2 - 1));
  }
  // Called only after the submission's existing fence completes. Never waits.
  void Report(u64 submission) {
    if (!pool_ || commands_.empty()) return;
    std::vector<u64> ticks(commands_.size() * 2);
    if (read_(device_->GetDevice(), pool_, 0, static_cast<u32>(ticks.size()),
              ticks.size() * sizeof(u64), ticks.data(), sizeof(u64), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    struct Sum { u64 count = 0; double ms = 0; };
    std::map<std::pair<const char*, VkPipeline>, Sum> sums;
    const u64 mask = valid_bits_ >= 64 ? ~u64{0} : (u64{1} << valid_bits_) - 1;
    for (size_t i = 0; i < commands_.size(); ++i) {
      auto& sum = sums[{commands_[i].kind, commands_[i].pipeline}];
      ++sum.count;
      sum.ms += static_cast<double>((ticks[i * 2 + 1] - ticks[i * 2]) & mask) * period_ / 1e6;
    }
    for (const auto& [key, sum] : sums)
      REXGPU_INFO("IRONMAN_GPU_TIME submission={} kind={} pipeline={} calls={} gpu_ms={:.3f}",
                  submission, key.first, reinterpret_cast<void*>(key.second), sum.count, sum.ms);
    commands_.clear();
  }
 private:
  static constexpr u32 kQueries = 8192;
  const VulkanDevice* device_;
  VkQueryPool pool_ = VK_NULL_HANDLE;
  PFN_vkCmdWriteTimestamp write_ = nullptr;
  PFN_vkGetQueryPoolResults read_ = nullptr;
  double period_ = 1;
  u32 valid_bits_ = 0;
  struct Command { const char* kind; VkPipeline pipeline; };
  std::vector<Command> commands_;
};
}  // namespace rex::gpu::vulkan
