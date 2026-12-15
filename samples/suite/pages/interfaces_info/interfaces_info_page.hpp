#pragma once

#include "page_contract.hpp"
#include "pages/interfaces_info/interfaces_info_model.hpp"

namespace hmi::samples::suite {

/**
 * 선택한 보드의 단자 안내 목록과 상세를 그린다. 앱의 테마를 빌려 쓰고 페이지가 위젯을 소유한다.
 * 장치 서비스 없이 카탈로그와 선택 상태만 사용한다.
 */
class InterfacesInfoPage final : public SamplePage {
 public:
  InterfacesInfoPage() = default;
  InterfacesInfoPage(const InterfacesInfoPage&) = delete;
  InterfacesInfoPage& operator=(const InterfacesInfoPage&) = delete;
  ~InterfacesInfoPage() override;

  bool mount(lv_obj_t* parent, const PageContext& context) override;
  void set_locale(hmi::i18n::Locale locale) override;
  const char* back_label_key() const noexcept override { return "interfaces.back"; }
  bool handle_back() noexcept override;

 private:
  struct TextPair {
    lv_obj_t* title;
    lv_obj_t* body;
  };

  static void on_topic(lv_event_t* event);
  void refresh_detail(const InterfaceTopic& topic);

  InterfacesInfoModel model_{};
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  lv_obj_t* root_ = nullptr;
  lv_obj_t* list_ = nullptr;
  lv_obj_t* detail_ = nullptr;
  lv_obj_t* introduction_ = nullptr;
  lv_obj_t* detail_title_ = nullptr;
  std::array<TextPair, kInterfaceTopicCount> rows_{};
  TextPair connection_{};
  TextPair usage_{};
};

static_assert(sizeof(InterfacesInfoPage) <= 256U, "InterfacesInfoPage widget handles must stay bounded");

}  // namespace hmi::samples::suite
