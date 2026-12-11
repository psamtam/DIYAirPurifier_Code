#pragma once
// Private implementation: included only by Firmware.cpp.
// ============================================================================
// 4. PWM, RELAY AND SENSOR POWER
// ============================================================================

void setupFanPWM() {
  pinMode(PIN_FAN, OUTPUT);
  digitalWrite(PIN_FAN, LOW);
  TCCR1A = 0; TCCR1B = 0; TCNT1 = 0;
  ICR1 = PWM_TOP; OCR1B = 0;
  TCCR1A = _BV(COM1B1) | _BV(WGM11);
  TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS10);
}

void setupLedPWM() {
  pinMode(PIN_LED, OUTPUT);
  TCCR3A = 0; TCCR3B = 0; TCCR3C = 0; TCNT3 = 0;
  ICR3 = PWM_TOP; OCR3A = 0;
  TCCR3A = _BV(COM3A1) | _BV(WGM31);
  TCCR3B = _BV(WGM33) | _BV(WGM32) | _BV(CS30);
}

void setFanPWM(uint8_t percent) {
  if (percent > 100) percent = 100;
  uint16_t duty = ((uint16_t)percent * 640U) / 100U;
  OCR1B = (duty >= 640) ? 639 : duty;
}

void setLedPWM(uint8_t percent) {
  if (percent > 100) percent = 100;
  setLedPerceptualLevel((uint16_t)percent * 100U);
}

// CIE 1931 lightness (L*) converted to relative luminance, then to PWM duty.
// The input is hundredths of a displayed percentage point to retain smooth
// fade interpolation between the integer levels shown by the UI.
void setLedPerceptualLevel(uint16_t level) {
  if (level > 10000) level = 10000;
  uint16_t duty;
  if (level <= 2300) {
    // Preserve one distinct PWM compare step per displayed integer percent
    // through the low-brightness range, where the CIE curve is below PWM
    // resolution. level is hundredths of a percentage point during fades.
    duty = level / 100U;
  } else {
    uint32_t q = ((uint32_t)(level + 1600U) * 1000UL) / 11600UL;
    uint32_t luminancePermille = ((q * q) / 1000UL * q) / 1000UL;
    duty = (uint32_t)luminancePermille * PWM_TOP / 1000UL;
  }
  if (!duty) {
    // OCR=0 in Fast PWM still produces narrow pulses: disconnect OC3A.
    TCCR3A &= (uint8_t)~_BV(COM3A1);
    digitalWrite(PIN_LED, LOW);
  } else {
    OCR3A = duty;
    TCCR3A |= _BV(COM3A1);
  }
  ledFadeLevel = level;
}

void updateLedFade(uint32_t now) {
  if (!ledFadeActive) return;
  uint32_t elapsedMs = now - ledFadeStartedMs;
  if (elapsedMs >= ledFadeDurationMs) {
    ledFadeActive = false;
    setLedPerceptualLevel(ledFadeTargetLevel);
    if (standbyPending && ledFadeTargetLevel == 0) { standbyPending = false; enterStandby(false); }
    return;
  }
  int32_t difference = (int32_t)ledFadeTargetLevel - ledFadeStartLevel;
  int32_t current = (int32_t)ledFadeStartLevel + difference * (int32_t)elapsedMs / (int32_t)ledFadeDurationMs;
  setLedPerceptualLevel((uint16_t)current);
}

void requestLedFade(uint16_t target, uint32_t durationMs) {
  updateLedFade(millis()); // Retarget from the actual in-flight brightness.
  if (target > 10000) target = 10000;
  ledFadeStartLevel = ledFadeLevel;
  ledFadeTargetLevel = target;
  ledFadeStartedMs = millis();
  ledFadeDurationMs = durationMs;
  if (!durationMs || ledFadeStartLevel == target) {
    ledFadeActive = false;
    setLedPerceptualLevel(target);
    if (standbyPending) { standbyPending = false; enterStandby(false); }
  } else ledFadeActive = true;
}

void beginLedRateLimitedOff() {
  updateLedFade(millis());
  ledBrightness = 0;
  delayTimers[1].cancel();
  uint32_t durationMs = (uint32_t)config.ledFadeRateCsPerPercent * ledFadeLevel / 10UL;
  requestLedFade(0, durationMs);
}

void setRelay(bool on) {
  fanRelayOn = on;
  digitalWrite(PIN_RELAY, (on ^ RELAY_ACTIVE_LOW) ? HIGH : LOW);
}

void setPmsPower(bool on) {
  pmsPowered = on;
  digitalWrite(PIN_PMS_EN, (on == PMS_ENABLE_ACTIVE_HIGH) ? HIGH : LOW);
  if (on) {
    pmsEnabledAtMs = millis();
    pmsFrameEverReceived = false;
    pmsError = false;
    pmBufferCount = 0;
    pmBufferIndex = 0;
    pmsIndex = 0;
  } else {
    pmsFrameEverReceived = false;
    pmsError = false;
    pmBufferCount = 0;
    pmBufferIndex = 0;
    pmsIndex = 0;
  }
}

bool shouldPowerPms() {
  if (powerState != OPERATING) return false;
  if (config.pmsEnabled == 0) return false;
  if (config.pmsEnabled == 1) return true;
  return fanSpeed == 0;
}

void syncPmsPower() {
  bool shouldBeOn = shouldPowerPms();
  if (pmsPowered != shouldBeOn) setPmsPower(shouldBeOn);
}

void applyFanOutput() {
  if (!fanSpeed) delayTimers[0].cancel();
  setFanPWM(fanSpeed);
  setRelay(fanSpeed > 0);
  syncPmsPower();
}

void applyLedOutput() {
  if (!ledBrightness) delayTimers[1].cancel();
  requestLedFade((uint16_t)ledBrightness * 100U, (uint32_t)config.ledFadeDurationCs * 10UL);
}

void applyLedOutputImmediately() {
  if (!ledBrightness) delayTimers[1].cancel();
  requestLedFade((uint16_t)ledBrightness * 100U, 0);
}

void applyOutputs() {
  applyFanOutput();
  applyLedOutput();
}

