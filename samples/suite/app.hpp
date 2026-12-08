#pragma once

#include <memory>

#include "page_contract.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::samples::suite {

/** 레지스트리의 첫 페이지를 생성하고, 호스트의 LVGL 포트보다 먼저 정리한다. */
class SampleSuiteApp {
 public:
  bool begin(const profiles::AppContext &context);

 private:
  std::unique_ptr<SamplePage> page_;
};

}  // namespace hmi::samples::suite
