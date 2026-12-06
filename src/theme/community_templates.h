#pragma once

#include "config/config_types.h"
#include "theme/builtin_templates.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

class HttpClient;

namespace noctalia::theme {

  class CommunityTemplateService {
  public:
    static std::vector<AvailableTemplate> availableTemplates();

  };

  std::filesystem::path communityTemplatesCacheDir();
  std::filesystem::path communityTemplateDir(std::string_view id);
  std::filesystem::path communityTemplateConfigPath(std::string_view id);
  bool isSafeCommunityTemplateId(std::string_view id);

} // namespace noctalia::theme
