#include "config/config_types.h"
#include "config/schema/config_schema.h"
#include "config/schema/config_schema_fields.h"
#include "config/schema/engine.h"

namespace noctalia::config::schema {

  namespace {
    const Schema<IiConfig::Bar>& iiBarSchema() {
      static const Schema<IiConfig::Bar> s = {
          field(&IiConfig::Bar::enabled, "enabled"),
      };
      return s;
    }
  } // namespace

  const Schema<IiConfig>& iiSchema() {
    static const Schema<IiConfig> s = {
        subTable(&IiConfig::bar, "bar", iiBarSchema()),
    };
    return s;
  }

} // namespace noctalia::config::schema
