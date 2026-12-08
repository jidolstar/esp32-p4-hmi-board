#include "app.hpp"

#include "page_registry.hpp"

namespace hmi::samples::suite {

bool SampleSuiteApp::begin(const profiles::AppContext &) {
  if (page_ || generated::page_descriptor_count() == 0U) {
    return false;
  }
  page_.reset(generated::page_descriptors()[0].create());
  if (!page_) {
    return false;
  }
  page_->mount(lv_scr_act());
  return true;
}

}  // namespace hmi::samples::suite
