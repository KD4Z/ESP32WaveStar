#pragma once
// AXS15231B capacitive touch (on its own I2C bus). Single point, landscape coordinates 0..639 x 0..171.
#include "I2cBus.h"

namespace hw {

class TouchPanel {
 public:
  bool begin();
  // True while a finger is down; x, y are valid then.
  bool read(int &x, int &y);
  uint8_t raw[8] = {};  // first bytes of the last report (diagnostics)
  int rawAlong = 0, rawAcross = 0;  // the controller's own counts of the last report, before correction

 private:
  I2cBus *bus_ = nullptr;
  i2c_master_dev_handle_t dev_ = nullptr;
};

}  // namespace hw
