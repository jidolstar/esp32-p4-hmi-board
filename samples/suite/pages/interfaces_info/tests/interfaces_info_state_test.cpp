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
}
