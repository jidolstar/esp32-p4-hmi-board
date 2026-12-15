#include "pages/interfaces_info/interfaces_info_model.hpp"

#include <cassert>
#include <limits>

int main() {
  using namespace hmi::samples::suite;
  InterfacesInfoModel model;
  const auto& topics = interface_topics();
  assert(model.selected() == nullptr);
  assert(!model.back_to_list());
  assert(!model.open(topics.size()));
  for (std::size_t index = 0; index < topics.size(); ++index) {
    assert(model.open(index));
    assert(model.selected() == &topics[index]);
    assert(!model.open(std::numeric_limits<std::size_t>::max()));
    assert(model.selected() == &topics[index]);
    assert(model.back_to_list());
    assert(model.selected() == nullptr);
  }
  model.set_board("jc1060p470c");
  using hmi::samples::suite::generated::TextId;
  assert(model.intro() == TextId::interfaces_jc1060_intro);
  assert(model.open(0));
  assert(model.selected()->title == TextId::interfaces_jc1060_usb_title);
  assert(!model.open(model.topic_count()));
  model.set_board("jc8012p4a1");
  assert(model.selected() == nullptr);
  assert(model.topic_count() == topics.size());
}
