// NFSMW Recompiled (iOS) - Xbox 360 ISO edition detection.
//
// Parses the XDVDFS volume descriptor and root directory tree of an Xbox 360
// ISO to locate default.xex, hashes it with SHA-256, and maps it to the
// edition tables in tools/ediciones/ediciones.json.
#include "iso_edition.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unordered_set>
#include <vector>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#include <dlfcn.h>
#endif

namespace nfsmw::edition {
namespace {

constexpr uint64_t kSector = 2048;
constexpr char kXdvdfsMagic[20] = {'M', 'I', 'C', 'R', 'O', 'S', 'O', 'F', 'T', '*',
                                   'X', 'B', 'O', 'X', '*', 'M', 'E', 'D', 'I', 'A'};
constexpr uint8_t kAttrDirectory = 0x10;

constexpr uint64_t kKnownBases[] = {
    0x00000000ULL,  // raw / trimmed XISO
    0x0FD90000ULL,  // XGD2 (standard Xbox 360)
    0x02080000ULL,  // XGD3
    0x18300000ULL,  // XGD1
};

struct KnownEdition {
  const char* id;
  const char* name;
  const char* language;
  const char* country;
  const char* sha256;
  const char* pdb;
};

constexpr KnownEdition kKnownEditions[] = {
    {"usa", "USA", "1", "103",
     "aebdf3c14d1e4e4ed2c130d94bc1a0e97bd6d5bf39bdfdef33c3909c9cc4ba4c",
     "NfsMWRelease.pdb"},
    {"pal_eu", "PAL Europe", "1", "35",
     "e2ea2ff11bf84cb30430d824d7bfe699a3acf3e7400d21b9a7c938e3d7a10474",
     "NfsMWEuropeRelease.pdb"},
    {"pal_es", "PAL Spain", "5", "31",
     "aad15fc218d034de3131f746e0b763dd8049a40dd676efc87667fcaf4fc72694",
     "NfsMWEuropeSpanRelease.pdb"},
    {"jpn", "Japan", "2", "53",
     "23af89d49a713ff948af7b9bc06557b06e94e8629adc40a29513ab6f5cafb33d",
     "NfsMWJapanRelease.pdb"},
};

uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t ReadBe32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

bool EqualsIgnoreCase(const char* a, size_t len, const char* b) {
  if (std::strlen(b) != len) return false;
  for (size_t i = 0; i < len; ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool CheckMagicAt(std::ifstream& file, uint64_t base) {
  file.clear();
  file.seekg(static_cast<std::streamoff>(base + 32 * kSector), std::ios::beg);
  if (!file) return false;
  char buf[20];
  file.read(buf, sizeof(buf));
  return file.gcount() == sizeof(buf) && std::memcmp(buf, kXdvdfsMagic, sizeof(kXdvdfsMagic)) == 0;
}

bool FindDefaultXex(std::ifstream& file, uint64_t base, uint32_t& out_sector, uint32_t& out_size) {
  file.clear();
  file.seekg(static_cast<std::streamoff>(base + 32 * kSector), std::ios::beg);
  std::array<uint8_t, kSector> vd{};
  file.read(reinterpret_cast<char*>(vd.data()), vd.size());
  if (file.gcount() != static_cast<std::streamsize>(vd.size())) return false;
  if (std::memcmp(vd.data(), kXdvdfsMagic, sizeof(kXdvdfsMagic)) != 0) return false;

  const uint32_t root_sector = ReadLe32(vd.data() + 0x14);
  const uint32_t root_size = ReadLe32(vd.data() + 0x18);
  if (root_size == 0 || root_size > (16u << 20)) return false;

  std::vector<uint8_t> table(root_size);
  file.clear();
  file.seekg(static_cast<std::streamoff>(base + static_cast<uint64_t>(root_sector) * kSector),
             std::ios::beg);
  file.read(reinterpret_cast<char*>(table.data()), static_cast<std::streamsize>(table.size()));
  if (static_cast<size_t>(file.gcount()) < table.size()) return false;

  std::vector<uint32_t> stack{0};
  std::unordered_set<uint32_t> visited;
  while (!stack.empty()) {
    const uint32_t off = stack.back();
    stack.pop_back();
    if (!visited.insert(off).second) continue;
    if (off + 14 > table.size()) continue;

    const uint16_t left = ReadLe16(table.data() + off);
    const uint16_t right = ReadLe16(table.data() + off + 2);
    const uint32_t sector = ReadLe32(table.data() + off + 4);
    const uint32_t size = ReadLe32(table.data() + off + 8);
    const uint8_t attrs = table[off + 12];
    const uint8_t name_len = table[off + 13];

    if (left != 0 && left != 0xFFFF) stack.push_back(static_cast<uint32_t>(left) * 4u);
    if (right != 0 && right != 0xFFFF) stack.push_back(static_cast<uint32_t>(right) * 4u);

    if (name_len == 0 || off + 14 + name_len > table.size()) continue;
    if ((attrs & kAttrDirectory) != 0) continue;

    const char* name = reinterpret_cast<const char*>(table.data() + off + 14);
    if (EqualsIgnoreCase(name, name_len, "default.xex")) {
      out_sector = sector;
      out_size = size;
      return true;
    }
  }
  return false;
}

uint32_t ParseXexEntryPoint(const std::vector<uint8_t>& head) {
  if (head.size() < 24 || std::memcmp(head.data(), "XEX2", 4) != 0) return 0;
  const uint32_t opt_count = ReadBe32(head.data() + 20);
  const size_t max_count = std::min<size_t>(opt_count, (head.size() - 24) / 8);
  for (size_t i = 0; i < max_count; ++i) {
    const uint32_t key = ReadBe32(head.data() + 24 + i * 8);
    const uint32_t val = ReadBe32(head.data() + 28 + i * 8);
    if (key == 0x00010100u) return val;
  }
  return 0;
}

bool ContainsAsciiCaseInsensitive(const std::vector<uint8_t>& buf, const char* needle) {
  const size_t nlen = std::strlen(needle);
  if (nlen == 0 || buf.size() < nlen) return false;
  auto it = std::search(buf.begin(), buf.end(), needle, needle + nlen,
                        [](uint8_t a, char b) {
                          return std::tolower(a) == std::tolower(static_cast<unsigned char>(b));
                        });
  return it != buf.end();
}

}  // namespace

IsoEdition DetectFromIso(const std::filesystem::path& iso_path) {
  IsoEdition result;
  std::ifstream file(iso_path, std::ios::binary);
  if (!file) return result;

  uint64_t base = UINT64_MAX;
  for (uint64_t candidate : kKnownBases) {
    if (CheckMagicAt(file, candidate)) {
      base = candidate;
      break;
    }
  }
  if (base == UINT64_MAX) return result;

  uint32_t xex_sector = 0, xex_size = 0;
  if (!FindDefaultXex(file, base, xex_sector, xex_size)) return result;
  if (xex_size == 0 || xex_size > (64u << 20)) return result;

  file.clear();
  file.seekg(static_cast<std::streamoff>(base + static_cast<uint64_t>(xex_sector) * kSector),
             std::ios::beg);
  if (!file) return result;

  std::vector<uint8_t> head;
  head.reserve(std::min<uint32_t>(xex_size, 65536u));

#ifdef __APPLE__
  CC_SHA256_CTX sha;
  CC_SHA256_Init(&sha);
#endif

  std::array<uint8_t, 65536> chunk{};
  uint32_t remaining = xex_size;
  while (remaining > 0) {
    const uint32_t want = std::min<uint32_t>(remaining, static_cast<uint32_t>(chunk.size()));
    file.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(want));
    const auto got = static_cast<uint32_t>(file.gcount());
    if (got == 0) return result;
    if (head.size() < 65536u) {
      const size_t take = std::min<size_t>(got, 65536u - head.size());
      head.insert(head.end(), chunk.data(), chunk.data() + take);
    }
#ifdef __APPLE__
    CC_SHA256_Update(&sha, chunk.data(), got);
#endif
    remaining -= got;
  }

  result.entry_point = ParseXexEntryPoint(head);

#ifdef __APPLE__
  unsigned char digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256_Final(digest, &sha);
  char hex[CC_SHA256_DIGEST_LENGTH * 2 + 1];
  for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i) {
    std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
  }
  result.sha256 = hex;

  for (const auto& ed : kKnownEditions) {
    if (result.sha256 == ed.sha256) {
      result.id = ed.id;
      result.name = ed.name;
      result.language = ed.language;
      result.country = ed.country;
      return result;
    }
  }
#endif

  // Fallback: match by PDB filename embedded in the XEX header.
  for (const auto& ed : kKnownEditions) {
    if (ContainsAsciiCaseInsensitive(head, ed.pdb)) {
      result.id = ed.id;
      result.name = ed.name;
      result.language = ed.language;
      result.country = ed.country;
      return result;
    }
  }

  return result;
}

#if defined(NFSMW_MULTI_EDITION) && NFSMW_MULTI_EDITION
namespace {
using CreateAppFn = rex::ui::WindowedApp* (*)(rex::ui::WindowedAppContext*);
using PrepareGraphicsFn = void (*)(void (*)(uint32_t, uint32_t, void*), void*);
using PurgeCachesFn = void (*)();

void* g_plugin_handle = nullptr;
CreateAppFn g_create_app = nullptr;
PrepareGraphicsFn g_prepare_graphics = nullptr;
PurgeCachesFn g_purge_caches = nullptr;
}  // namespace

bool LoadPlugin(const std::string& edition_id, std::string& error_out) {
  if (g_plugin_handle) return true;
  if (edition_id.empty()) {
    error_out = "Unknown ISO edition";
    return false;
  }
  const std::string path = "@loader_path/Frameworks/libnfsmw_" + edition_id + ".dylib";
  void* handle = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW);
  if (!handle) {
    const char* err = dlerror();
    error_out = err ? err : ("Failed to load " + path);
    return false;
  }
  auto create_fn = reinterpret_cast<CreateAppFn>(dlsym(handle, "nfsmw_edition_create_app"));
  if (!create_fn) {
    const char* err = dlerror();
    error_out = err ? err : "Missing nfsmw_edition_create_app in edition plugin";
    dlclose(handle);
    return false;
  }
  g_plugin_handle = handle;
  g_create_app = create_fn;
  g_prepare_graphics = reinterpret_cast<PrepareGraphicsFn>(dlsym(handle, "nfsmw_native_prepare_graphics"));
  g_purge_caches = reinterpret_cast<PurgeCachesFn>(dlsym(handle, "nfsmw_native_purge_caches"));
  return true;
}

std::unique_ptr<rex::ui::WindowedApp> CreatePluginApp(rex::ui::WindowedAppContext& ctx) {
  if (!g_create_app) return nullptr;
  return std::unique_ptr<rex::ui::WindowedApp>(g_create_app(&ctx));
}

void PrepareGraphics(void (*progress)(uint32_t, uint32_t, void*), void* context) {
  if (g_prepare_graphics) g_prepare_graphics(progress, context);
}

void PurgeCaches() {
  if (g_purge_caches) g_purge_caches();
}
#endif

}  // namespace nfsmw::edition
