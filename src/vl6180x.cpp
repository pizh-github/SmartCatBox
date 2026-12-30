#include "vl6180x.h"

namespace {
const uint16_t kScalerValues[] = {0, 253, 127, 84};
}

VL6180X::VL6180X(TwoWire &wire) : bus(wire) {}

void VL6180X::setAddress(uint8_t newAddress) {
  writeReg(I2C_SLAVE_DEVICE_ADDRESS, newAddress & 0x7F);
  if (!busError) {
    i2cAddress = newAddress & 0x7F;
  }
}

void VL6180X::writeReg(uint16_t reg, uint8_t value) {
  bus.beginTransmission(i2cAddress);
  bus.write(static_cast<uint8_t>(reg >> 8));
  bus.write(static_cast<uint8_t>(reg & 0xFF));
  bus.write(value);
  busError = (bus.endTransmission() != 0);
}

void VL6180X::writeReg16Bit(uint16_t reg, uint16_t value) {
  bus.beginTransmission(i2cAddress);
  bus.write(static_cast<uint8_t>(reg >> 8));
  bus.write(static_cast<uint8_t>(reg & 0xFF));
  bus.write(static_cast<uint8_t>(value >> 8));
  bus.write(static_cast<uint8_t>(value & 0xFF));
  busError = (bus.endTransmission() != 0);
}

uint8_t VL6180X::readReg(uint16_t reg) {
  bus.beginTransmission(i2cAddress);
  bus.write(static_cast<uint8_t>(reg >> 8));
  bus.write(static_cast<uint8_t>(reg & 0xFF));
  busError = (bus.endTransmission() != 0);
  if (busError) return 0;

  if (bus.requestFrom(i2cAddress, static_cast<uint8_t>(1)) != 1) {
    busError = true;
    return 0;
  }
  return static_cast<uint8_t>(bus.read());
}

uint16_t VL6180X::readReg16Bit(uint16_t reg) {
  bus.beginTransmission(i2cAddress);
  bus.write(static_cast<uint8_t>(reg >> 8));
  bus.write(static_cast<uint8_t>(reg & 0xFF));
  busError = (bus.endTransmission() != 0);
  if (busError) return 0;

  if (bus.requestFrom(i2cAddress, static_cast<uint8_t>(2)) != 2) {
    busError = true;
    return 0;
  }
  uint16_t value = static_cast<uint16_t>(bus.read()) << 8;
  value |= static_cast<uint8_t>(bus.read());
  return value;
}

bool VL6180X::init() {
  busError = false;
  if (readReg(IDENTIFICATION_MODEL_ID) != 0xB4) {
    return false;
  }

  ptpOffset = static_cast<int8_t>(readReg(SYSRANGE_PART_TO_PART_RANGE_OFFSET));

  if (readReg(SYSTEM_FRESH_OUT_OF_RESET) == 1) {
    scaling = 1;

    // Mandatory private settings from ST AN4545 (SR03 settings)
    writeReg(0x207, 0x01);
    writeReg(0x208, 0x01);
    writeReg(0x096, 0x00);
    writeReg(0x097, 0xFD);
    writeReg(0x0E3, 0x01);
    writeReg(0x0E4, 0x03);
    writeReg(0x0E5, 0x02);
    writeReg(0x0E6, 0x01);
    writeReg(0x0E7, 0x03);
    writeReg(0x0F5, 0x02);
    writeReg(0x0D9, 0x05);
    writeReg(0x0DB, 0xCE);
    writeReg(0x0DC, 0x03);
    writeReg(0x0DD, 0xF8);
    writeReg(0x09F, 0x00);
    writeReg(0x0A3, 0x3C);
    writeReg(0x0B7, 0x00);
    writeReg(0x0BB, 0x3C);
    writeReg(0x0B2, 0x09);
    writeReg(0x0CA, 0x09);
    writeReg(0x198, 0x01);
    writeReg(0x1B0, 0x17);
    writeReg(0x1AD, 0x00);
    writeReg(0x0FF, 0x05);
    writeReg(0x100, 0x05);
    writeReg(0x199, 0x05);
    writeReg(0x1A6, 0x1B);
    writeReg(0x1AC, 0x3E);
    writeReg(0x1A7, 0x1F);
    writeReg(0x030, 0x00);

    writeReg(SYSTEM_FRESH_OUT_OF_RESET, 0x00);
  } else {
    uint16_t scaler = readReg16Bit(RANGE_SCALER);
    if (scaler == kScalerValues[3]) {
      scaling = 3;
    } else if (scaler == kScalerValues[2]) {
      scaling = 2;
    } else {
      scaling = 1;
    }
    ptpOffset = static_cast<int8_t>(ptpOffset * scaling);
  }

  configureDefault();
  return !busError;
}

void VL6180X::configureDefault() {
  writeReg(READOUT_AVERAGING_SAMPLE_PERIOD, 0x30);
  writeReg(SYSALS_ANALOGUE_GAIN, 0x46);
  writeReg(SYSRANGE_VHV_REPEAT_RATE, 0xFF);
  writeReg16Bit(SYSALS_INTEGRATION_PERIOD, 0x0063);
  writeReg(SYSRANGE_VHV_RECALIBRATE, 0x01);

  writeReg(SYSRANGE_INTERMEASUREMENT_PERIOD, 0x09);
  writeReg(SYSALS_INTERMEASUREMENT_PERIOD, 0x31);
  writeReg(SYSTEM_INTERRUPT_CONFIG_GPIO, 0x24);
  writeReg(SYSRANGE_MAX_CONVERGENCE_TIME, 0x31);
  writeReg(INTERLEAVED_MODE_ENABLE, 0x00);
  setScaling(1);
}

void VL6180X::setScaling(uint8_t newScaling) {
  if (newScaling < 1 || newScaling > 3) return;

  constexpr uint8_t kDefaultCrosstalkValidHeight = 20;

  scaling = newScaling;
  writeReg16Bit(RANGE_SCALER, kScalerValues[scaling]);
  writeReg(SYSRANGE_PART_TO_PART_RANGE_OFFSET,
           static_cast<uint8_t>(ptpOffset / scaling));
  writeReg(0x021, kDefaultCrosstalkValidHeight / scaling);

  uint8_t rangeCheck = readReg(0x02D);
  writeReg(0x02D, static_cast<uint8_t>((rangeCheck & 0xFE) | (scaling == 1)));
}

uint8_t VL6180X::readRangeSingle() {
  didTimeout = false;
  lastBusError = false;
  lastRangeStatus = 0xFF;

  writeReg(SYSRANGE_START, 0x01);
  if (busError) {
    lastBusError = true;
    return 255;
  }

  const uint32_t start = millis();
  while ((readReg(RESULT_INTERRUPT_STATUS_GPIO) & 0x07) != 0x04) {
    if (busError) {
      lastBusError = true;
      return 255;
    }
    if (ioTimeout > 0 && (millis() - start) > ioTimeout) {
      didTimeout = true;
      return 255;
    }
    delay(1);
  }

  const uint8_t range = readReg(RESULT_RANGE_VAL);
  lastRangeStatus = readReg(RESULT_RANGE_STATUS) >> 4;
  writeReg(SYSTEM_INTERRUPT_CLEAR, 0x01);
  if (busError) lastBusError = true;
  return static_cast<uint8_t>(range * scaling);
}

bool VL6180X::timeoutOccurred() {
  bool result = didTimeout;
  didTimeout = false;
  return result;
}
