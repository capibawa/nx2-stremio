/*
 * Copyright (C) 2016 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "native_stack_dump.h"

#include <dlfcn.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>

#include <ostream>
#include <string>
#include <vector>

#include "android-base/stringprintf.h"
#include "android-base/strings.h"

#include "base/file_utils.h"
#include "base/os.h"
#include "base/utils.h"

namespace art {

using android::base::StringPrintf;

size_t CollectNativeStack(uintptr_t* pcs, size_t max, const void* ucontext) {
  pthread_attr_t attributes;
  void* low = nullptr;
  size_t size = 0;
  if (pthread_getattr_np(pthread_self(), &attributes) == 0) {
    pthread_attr_getstack(&attributes, &low, &size);
    pthread_attr_destroy(&attributes);
  }
  const uintptr_t end = reinterpret_cast<uintptr_t>(low) + size;
  uintptr_t frame = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
  uintptr_t last = reinterpret_cast<uintptr_t>(low);
  size_t n = 0;
  if (ucontext != nullptr) {
    const mcontext_t& registers = reinterpret_cast<const ucontext_t*>(ucontext)->uc_mcontext;
    frame = registers.regs[29];
    if (n < max) pcs[n++] = registers.pc;
    // Of a function that has made no frame yet, or never does. Else it is there twice.
    if (n < max) pcs[n++] = registers.regs[30];
  }
  // Each function saves its caller's frame pointer and its return address. Compiled Java does not: there it ends.
  while (n < max && frame > last && frame % 16 == 0 && frame + 2 * sizeof(uintptr_t) <= end) {
    const uintptr_t* saved = reinterpret_cast<const uintptr_t*>(frame);
    if (saved[1] == 0) break;
    pcs[n++] = saved[1];
    last = frame;
    frame = saved[0];
  }
  return n;
}

// The file at an address, by the kernel: dladdr does not know the app's libraries.
static bool FindMap(uintptr_t pc, uintptr_t* offset, std::string* name) {
  FILE* maps = fopen("/proc/self/maps", "re");
  if (maps == nullptr) return false;
  char line[512];
  bool found = false;
  while (!found && fgets(line, sizeof(line), maps) != nullptr) {
    uintptr_t from, to, at;
    int path = 0;
    if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %*s %" SCNxPTR " %*s %*s %n", &from, &to, &at, &path) < 3) continue;
    if (pc < from || pc >= to) continue;
    line[strcspn(line, "\n")] = 0;
    *offset = pc - from + at;
    *name = path != 0 ? line + path : "";
    found = true;
  }
  fclose(maps);
  return found;
}

void DumpNativeStack(std::ostream& os, pid_t tid, const char* prefix, void* ucontext) {
  if (tid != GetTid()) {
    os << prefix << "(thread " << tid << " is not the one that asks)" << std::endl;
    return;
  }
  uintptr_t pcs[64];
  const size_t n = CollectNativeStack(pcs, arraysize(pcs), ucontext);
  for (size_t i = 0; i < n; ++i) {
    // As on Android, for the tools that read it: #XX pc <address in the file>  <file> (<function>+<offset>)
    uintptr_t offset = pcs[i];
    std::string name;
    const bool mapped = FindMap(pcs[i], &offset, &name);
    os << prefix << StringPrintf("#%02zu pc %016" PRIxPTR "  ", i, offset);
    os << (!mapped ? "???" : name.empty() ? "<anonymous>" : name);
    Dl_info info;
    if (dladdr(reinterpret_cast<void*>(pcs[i]), &info) != 0 && info.dli_sname != nullptr) {
      os << " (" << info.dli_sname << "+" << pcs[i] - reinterpret_cast<uintptr_t>(info.dli_saddr) << ")";
    }
    os << std::endl;
  }
}

void DumpKernelStack(std::ostream& os, pid_t tid, const char* prefix, bool include_count) {
  if (tid == GetTid()) {
    // There's no point showing that we're reading our stack out of /proc!
    return;
  }

  std::string kernel_stack_filename(StringPrintf("/proc/self/task/%d/stack", tid));
  std::string kernel_stack;
  if (!ReadFileToString(kernel_stack_filename, &kernel_stack)) {
    os << prefix << "(couldn't read " << kernel_stack_filename << ")\n";
    return;
  }

  std::vector<std::string> kernel_stack_frames;
  Split(kernel_stack, '\n', &kernel_stack_frames);
  if (kernel_stack_frames.empty()) {
    os << prefix << "(" << kernel_stack_filename << " is empty)\n";
    return;
  }
  // We skip the last stack frame because it's always equivalent to "[<ffffffff>] 0xffffffff",
  // which looking at the source appears to be the kernel's way of saying "that's all, folks!".
  kernel_stack_frames.pop_back();
  for (size_t i = 0; i < kernel_stack_frames.size(); ++i) {
    // Turn "[<ffffffff8109156d>] futex_wait_queue_me+0xcd/0x110"
    // into "futex_wait_queue_me+0xcd/0x110".
    const char* text = kernel_stack_frames[i].c_str();
    const char* close_bracket = strchr(text, ']');
    if (close_bracket != nullptr) {
      text = close_bracket + 2;
    }
    os << prefix;
    if (include_count) {
      os << StringPrintf("#%02zd ", i);
    }
    os << text << std::endl;
  }
}

}  // namespace art
