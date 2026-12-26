// The runtime starts without a boot image on the console, because code cannot be mapped below 4 GB there. It then opens
// the jars of the core library itself and interprets them, even if they were compiled. This library is loaded before
// libdexfile and answers those calls with the dex files of the compiled file $ART_CORE_OAT, which know their code. The
// jars hold no dex files themselves (image.sh). For dex2oat, which compiles the app on the console, it gives the dex
// files as they were in the jars.
// It also keeps the runtime from opening compiled files with dlopen (below).
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


#include "android-base/logging.h"
#include "android-base/strings.h"
#include "dex/art_dex_file_loader.h"
#include "dex/dex_file.h"
#include "dex/dex_file_loader.h"
#include "oat_file.h"
#include "runtime.h"
#include "vdex_file.h"

namespace art {

using DexFiles = std::vector<std::unique_ptr<const DexFile>>;

static const OatFile* CoreOatFile() {
  static const OatFile* core = [] {
    const char* name = getenv("ART_CORE_OAT");
    CHECK(name != nullptr) << "ART_CORE_OAT names no file";
    std::string error;
    OatFile* file = OatFile::Open(/* zip_fd= */ -1, name, name, /* executable= */ true, /* low_4gb= */ false,
                                  /* abs_dex_location= */ nullptr, /* reservation= */ nullptr, &error);
    CHECK(file != nullptr) << name << ": " << error;
    return file;
  }();
  return core;
}

// The dex files of the core library's compiled file, without the instructions that the compiler replaced in them: those
// need a runtime that has started.
static const VdexFile& CoreVdexFile() {
  static const std::unique_ptr<VdexFile> core = [] {
    const std::string name = GetVdexFilename(getenv("ART_CORE_OAT"));
    std::string error;
    // Opened here: by its name it would be opened for writing, too, and it is on a disk that is only read.
    const int fd = open(name.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat st;
    CHECK(fd >= 0 && fstat(fd, &st) == 0) << name << ": " << strerror(errno);
    std::unique_ptr<VdexFile> file = VdexFile::Open(fd, st.st_size, name, /* writable= */ true, /* low_4gb= */ false,
                                                    /* unquicken= */ true, &error);
    close(fd);
    CHECK(file != nullptr) << name << ": " << error;
    return file;
  }();
  return *core;
}

bool ArtDexFileLoader::Open(const char* filename, const std::string& location, bool verify, bool verify_checksum,
                            std::string* error_msg, DexFiles* dex_files) const {
  if (!Runtime::Current()->IsStarted()) {
    bool found = false;
    const bool compiler = Runtime::Current()->IsAotCompiler();
    const uint8_t* plain = nullptr;
    for (const OatDexFile* dex : CoreOatFile()->GetOatDexFiles()) {
      if (compiler) plain = CoreVdexFile().GetNextDexFileData(plain);
      if (DexFileLoader::GetBaseLocation(dex->GetDexFileLocation()) != location) continue;
      std::unique_ptr<const DexFile> opened =
          compiler ? Open(plain, reinterpret_cast<const DexFile::Header*>(plain)->file_size_, dex->GetDexFileLocation(),
                          dex->GetDexFileLocationChecksum(), /* oat_dex_file= */ nullptr, /* verify= */ false,
                          /* verify_checksum= */ false, error_msg)
                   : dex->OpenDexFile(error_msg);
      if (opened == nullptr) return false;
      dex_files->push_back(std::move(opened));
      found = true;
    }
    if (found) return true;
  }
  using Method = bool (*)(const ArtDexFileLoader*, const char*, const std::string&, bool, bool, std::string*, DexFiles*);
  static const Method next = reinterpret_cast<Method>(dlsym(
      RTLD_NEXT, "_ZNK3art16ArtDexFileLoader4OpenEPKcRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEbbPS8_"
                 "PSt6vectorISt10unique_ptrIKNS_7DexFileESt14default_deleteISF_EESaISI_EE"));
  CHECK(next != nullptr) << dlerror();
  return next(this, filename, location, verify, verify_checksum, error_msg, dex_files);
}

}  // namespace art

// The system's loader maps a library as a whole before it maps its parts. In the console layer a mapping is a copy, so
// that read the app's file twice. Without dlopen the runtime takes its own loader, which maps the parts only.
extern "C" void* dlopen(const char* name, int flags) {
  static const auto next = reinterpret_cast<void* (*)(const char*, int)>(dlsym(RTLD_NEXT, "dlopen"));
  if (name != nullptr && android::base::EndsWith(name, ".odex")) return nullptr;
  return next(name, flags);
}
