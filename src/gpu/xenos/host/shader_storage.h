/**
 * @file        gpu/xenos/host/shader_storage.h
 *
 * @copyright   Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *              All rights reserved.
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <condition_variable>
#include <atomic>
#include <array>
#include <format>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>

#include <rex/platform/thread.h>
#include <rex/platform/sync.h>
#include <rex/types.h>

namespace rex::gpu {

// Vulkan and D3D12 currently use different raw-shader storage versions. Keep
// their files separate; switching APIs must not truncate the other API's cache.
inline std::filesystem::path ShaderStorageFilePath(const std::filesystem::path& folder,
                                                   u32 title_id, std::string_view api,
                                                   u32 version) {
  const auto destination = folder / std::format("{:08X}.{}.xsh", title_id, api);
  std::error_code error;
  if (!std::filesystem::exists(destination, error)) {
    const auto legacy = folder / std::format("{:08X}.xsh", title_id);
    std::ifstream input(legacy, std::ios::binary);
    std::array<unsigned char, 8> header{};
    input.read(reinterpret_cast<char*>(header.data()), header.size());
    const u32 stored_version = (u32{header[4]} << 24) | (u32{header[5]} << 16) |
                               (u32{header[6]} << 8) | u32{header[7]};
    if (input.gcount() == static_cast<std::streamsize>(header.size()) &&
        header[0] == 'X' && header[1] == 'E' && header[2] == 'S' && header[3] == 'H' &&
        stored_version == version) {
      input.close();
      std::filesystem::copy_file(legacy, destination, std::filesystem::copy_options::none, error);
    }
  }
  return destination;
}

/**
 * The shader and pipeline storage files of a pipeline cache and the thread that writes them.
 *
 * @tparam ShaderType The shader type the writer queue holds.
 * @tparam PipelineType The stored pipeline description the writer queue holds.
 */
template <typename ShaderType, typename PipelineType>
struct ShaderStorage {
  std::filesystem::path cache_root;
  u32 title_id = 0;

  std::fstream shader_file;
  std::filesystem::path shader_file_path;
  u32 shader_index = 0; /**< Incremented when switching the storage. */
  std::atomic<bool> shader_file_flush_needed{false};
  std::fstream pipeline_file;
  std::filesystem::path pipeline_file_path;
  std::atomic<bool> pipeline_file_flush_needed{false};

  std::mutex write_request_lock;              /**< Guards the queues and flags below. */
  std::condition_variable write_request_cond; /**< Signaled when the queues or flags change. */
  std::deque<const ShaderType*> write_shader_queue;
  std::deque<PipelineType> write_pipeline_queue;
  bool write_flush_shaders = false;
  bool write_flush_pipelines = false;
  bool write_thread_shutdown = false;
  std::unique_ptr<rex::platform::Thread> write_thread;

  /** Stops the writer thread, discards the queues and closes both streams. */
  void Shutdown() {
    if (write_thread) {
      {
        std::lock_guard<std::mutex> lock(write_request_lock);
        write_thread_shutdown = true;
      }
      write_request_cond.notify_all();
      rex::platform::Wait(write_thread.get(), false);
      write_thread.reset();
    }
    write_shader_queue.clear();
    write_pipeline_queue.clear();

    if (pipeline_file.is_open()) {
      pipeline_file.close();
      pipeline_file_flush_needed = false;
    }

    if (shader_file.is_open()) {
      shader_file.close();
      shader_file_flush_needed = false;
    }

    cache_root.clear();
    title_id = 0;
  }
};

}  // namespace rex::gpu
