/*
 * Copyright (C) 2018 The Android Open Source Project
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

#include "backtrace_helper.h"

#include <algorithm>
#include <vector>

#include "native_stack_dump.h"

namespace art {

void BacktraceCollector::Collect() {
  std::vector<uintptr_t> pcs(skip_count_ + max_depth_);
  pcs.resize(CollectNativeStack(pcs.data(), pcs.size()));
  if (pcs.size() > skip_count_) {
    num_frames_ = pcs.size() - skip_count_;
    std::copy(pcs.begin() + skip_count_, pcs.end(), out_frames_);
  }
}

}  // namespace art
