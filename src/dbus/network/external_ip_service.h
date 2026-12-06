#pragma once

#include <string>

class ExternalIpService {
public:
  const std::string& externalIp() const noexcept { return m_externalIp; }

private:
  std::string m_externalIp;
};
