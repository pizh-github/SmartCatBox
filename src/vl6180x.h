#pragma once

#include <Arduino.h>
#include <Wire.h>

class VL6180X {
 public:
  explicit VL6180X(TwoWire &wire = Wire);

  bool init();
  void configureDefault();

  void setTimeout(uint16_t timeoutMs) { ioTimeout = timeoutMs; }
  bool timeoutOccurred();

  uint8_t readRangeSingle();
  uint8_t rangeStatus() const { return lastRangeStatus; }
  bool busErrorOccurred() const { return lastBusError; }

  void setAddress(uint8_t newAddress);
  uint8_t address() const { return i2cAddress; }

  void writeReg(uint16_t reg, uint8_t value);
  void writeReg16Bit(uint16_t reg, uint16_t value);
  uint8_t readReg(uint16_t reg);
  uint16_t readReg16Bit(uint16_t reg);

 private:
  enum Reg : uint16_t {
    IDENTIFICATION_MODEL_ID = 0x000,
    SYSTEM_FRESH_OUT_OF_RESET = 0x016,
    SYSTEM_INTERRUPT_CLEAR = 0x015,
    SYSTEM_INTERRUPT_CONFIG_GPIO = 0x014,
    SYSRANGE_START = 0x018,
    SYSRANGE_INTERMEASUREMENT_PERIOD = 0x01B,
    SYSRANGE_MAX_CONVERGENCE_TIME = 0x01C,
    SYSRANGE_PART_TO_PART_RANGE_OFFSET = 0x024,
    SYSRANGE_VHV_RECALIBRATE = 0x02E,
    SYSRANGE_VHV_REPEAT_RATE = 0x031,
    SYSALS_INTERMEASUREMENT_PERIOD = 0x03E,
    SYSALS_ANALOGUE_GAIN = 0x03F,
    SYSALS_INTEGRATION_PERIOD = 0x040,
    RESULT_RANGE_STATUS = 0x04D,
    RESULT_INTERRUPT_STATUS_GPIO = 0x04F,
    RESULT_RANGE_VAL = 0x062,
    RANGE_SCALER = 0x096,
    READOUT_AVERAGING_SAMPLE_PERIOD = 0x10A,
    I2C_SLAVE_DEVICE_ADDRESS = 0x212,
    INTERLEAVED_MODE_ENABLE = 0x2A3,
  };

  void setScaling(uint8_t newScaling);

  TwoWire &bus;
  uint8_t i2cAddress = 0x29;
  uint8_t scaling = 1;
  uint8_t lastRangeStatus = 0;
  int8_t ptpOffset = 0;
  uint16_t ioTimeout = 100;
  bool didTimeout = false;
  bool busError = false;
  bool lastBusError = false;
};
