#ifndef APP_HAL_HC32SETTINGSSTORE_H
#define APP_HAL_HC32SETTINGSSTORE_H

#include "SettingsStore.h"

namespace hal {
class Hc32SettingsStore final : public SettingsStore {
  public:
    /** Selects one key in the shared application KV database. */
    explicit constexpr Hc32SettingsStore(const char* key = "app.settings") : key_(key) {}
    bool init();
    bool load(uint8_t* data, std::size_t capacity, std::size_t& length) override;
    bool save(const uint8_t* data, std::size_t length) override;

  private:
    const char* key_;
};
} // namespace hal

#endif
