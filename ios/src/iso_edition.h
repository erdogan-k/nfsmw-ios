// NFSMW Recompiled (iOS) - detect the game edition (USA / PAL Europe / etc.)
// directly from an Xbox 360 ISO's default.xex at launch time.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace rex::ui {
class WindowedApp;
class WindowedAppContext;
}  // namespace rex::ui

namespace nfsmw::edition {

struct IsoEdition {
  std::string id;        // "usa", "pal_eu", "pal_es", "jpn", or "" if unknown
  std::string name;      // human-readable edition name
  std::string language;  // Xbox 360 --user_language value
  std::string country;   // Xbox 360 --user_country value
  std::string sha256;    // lowercase hex SHA-256 of default.xex (empty on read error)
  uint32_t entry_point = 0;

  bool known() const { return !id.empty(); }
};

// Reads default.xex from an Xbox 360 XDVDFS ISO (raw, XGD2, XGD3, XGD1) and
// identifies the edition by SHA-256 (with PDB name fallback).
IsoEdition DetectFromIso(const std::filesystem::path& iso_path);

#if defined(NFSMW_MULTI_EDITION) && NFSMW_MULTI_EDITION
// Loads @loader_path/Frameworks/libnfsmw_<edition_id>.dylib for this session.
bool LoadPlugin(const std::string& edition_id, std::string& error_out);
std::unique_ptr<rex::ui::WindowedApp> CreatePluginApp(rex::ui::WindowedAppContext& ctx);
void PrepareGraphics(void (*progress)(uint32_t, uint32_t, void*), void* context);
void PurgeCaches();
#endif

}  // namespace nfsmw::edition
