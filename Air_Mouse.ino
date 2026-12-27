\
#include <Wire.h>
#include <BleMouse.h>
#include <math.h>

// ---------------- PIN CONFIGURATION ----------------

#define SDA_PIN 21
#define SCL_PIN 22

#define MPU_ADDR 0x68

#define LEFT_BUTTON 18
#define RIGHT_BUTTON 19

// ---------------- BLUETOOTH ----------------

BleMouse bleMouse("ESP32 Air Mouse", "DIY", 100);

// ---------------- SETTINGS ----------------

const float SENSITIVITY = 0.25;
const float DEADZONE = 1.5;
const float SMOOTHING = 0.5;

const float SCROLL_SENSITIVITY = 0.12;
const float SCROLL_DEADZONE = 2.0;

const unsigned long DEBOUNCE_MS = 25;
const unsigned long LONG_PRESS_MS = 350;

// ---------------- GYROSCOPE VARIABLES ----------------

float offsetX = 0;
float offsetY = 0;
float offsetZ = 0;

float smoothX = 0;
float smoothY = 0;

float remainderX = 0;
float remainderY = 0;
float scrollRemainder = 0;

// ---------------- BUTTON STRUCTURE ----------------

struct Button {
  int pin;

  bool rawState = HIGH;
  bool stableState = HIGH;

  unsigned long lastChange = 0;
  unsigned long pressTime = 0;

  bool pressedEvent = false;
  bool releasedEvent = false;
};

Button leftBtn;
Button rightBtn;

bool dragging = false;
bool comboLock = false;

// ---------------- MPU6050 READING ----------------

bool readGyro(float &gx, float &gy, float &gz) {

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x43);

  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom((uint8_t)MPU_ADDR,
                       (size_t)6, true) != 6) {
    return false;
  }

  int16_t rawX = (Wire.read() << 8) | Wire.read();
  int16_t rawY = (Wire.read() << 8) | Wire.read();
  int16_t rawZ = (Wire.read() << 8) | Wire.read();

  gx = rawX / 65.5;
  gy = rawY / 65.5;
  gz = rawZ / 65.5;

  return true;
}

// ---------------- GYROSCOPE CALIBRATION ----------------

void calibrateGyro() {

  const int samples = 300;

  float totalX = 0;
  float totalY = 0;
  float totalZ = 0;

  int successful = 0;

  Serial.println();
  Serial.println("Keep Air Mouse completely still...");

  delay(1000);

  for (int i = 0; i < samples; i++) {

    float gx, gy, gz;

    if (readGyro(gx, gy, gz)) {
      totalX += gx;
      totalY += gy;
      totalZ += gz;

      successful++;
    }

    if ((i + 1) % 50 == 0) {
      Serial.print("Calibration: ");
      Serial.print(i + 1);
      Serial.println("/300");
    }

    delay(5);
  }

  if (successful < 250) {

    Serial.println("Gyroscope calibration failed!");

    while (true) {
      delay(1000);
    }
  }

  offsetX = totalX / successful;
  offsetY = totalY / successful;
  offsetZ = totalZ / successful;

  Serial.println("Calibration complete!");

  Serial.print("GX offset: ");
  Serial.println(offsetX);

  Serial.print("GY offset: ");
  Serial.println(offsetY);

  Serial.print("GZ offset: ");
  Serial.println(offsetZ);
}

// ---------------- BUTTON INITIALIZATION ----------------

void initializeButton(Button &btn, int pin) {

  btn.pin = pin;

  pinMode(pin, INPUT_PULLUP);

  btn.rawState = digitalRead(pin);
  btn.stableState = btn.rawState;
  btn.lastChange = millis();
}

// ---------------- BUTTON DEBOUNCING ----------------

void updateButton(Button &btn) {

  btn.pressedEvent = false;
  btn.releasedEvent = false;

  bool currentReading = digitalRead(btn.pin);

  if (currentReading != btn.rawState) {

    btn.rawState = currentReading;
    btn.lastChange = millis();
  }

  if (millis() - btn.lastChange >= DEBOUNCE_MS) {

    if (btn.stableState != btn.rawState) {

      btn.stableState = btn.rawState;

      if (btn.stableState == LOW) {

        btn.pressedEvent = true;
        btn.pressTime = millis();

      } else {

        btn.releasedEvent = true;
      }
    }
  }
}

// ---------------- SETUP ----------------

void setup() {

  Serial.begin(115200);

  initializeButton(leftBtn, LEFT_BUTTON);
  initializeButton(rightBtn, RIGHT_BUTTON);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);
  Wire.setTimeOut(50);

  Serial.println("ESP32 Air Mouse Starting...");

  // Wake up MPU6050

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);

  if (Wire.endTransmission() != 0) {

    Serial.println("MPU6050 connection failed!");

    while (true) {
      delay(1000);
    }
  }

  // Set gyroscope range to +/-500 degrees/second

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x1B);
  Wire.write(0x08);

  if (Wire.endTransmission() != 0) {

    Serial.println("MPU6050 configuration failed!");

    while (true) {
      delay(1000);
    }
  }

  // Calibrate sensor

  calibrateGyro();

  // Start Bluetooth mouse

  Serial.println("Starting Bluetooth...");

  bleMouse.begin();

  Serial.println("Air Mouse ready!");
}

// ---------------- MAIN LOOP ----------------

void loop() {

  updateButton(leftBtn);
  updateButton(rightBtn);

  bool leftPressed = (leftBtn.stableState == LOW);
  bool rightPressed = (rightBtn.stableState == LOW);

  // Wait for Bluetooth connection

  if (!bleMouse.isConnected()) {
    delay(10);
    return;
  }

  float gx, gy, gz;

  if (!readGyro(gx, gy, gz)) {
    Serial.println("MPU6050 read error!");
    delay(10);
    return;
  }

  // Remove gyroscope offsets

  gx -= offsetX;
  gy -= offsetY;
  gz -= offsetZ;

  // ---------------- BOTH BUTTONS: SCROLL MODE ----------------

  if (leftPressed && rightPressed) {

    if (!comboLock) {

      comboLock = true;
      scrollRemainder = 0;

      if (dragging) {
        bleMouse.release(MOUSE_LEFT);
        dragging = false;
      }

      Serial.println("SCROLL MODE");
    }

    if (fabs(gy) > SCROLL_DEADZONE) {

      scrollRemainder += gy * SCROLL_SENSITIVITY;

      int wheel = (int)scrollRemainder;

      if (wheel != 0) {

        bleMouse.move(0, 0, wheel);

        scrollRemainder -= wheel;
      }
    }

    delay(10);
    return;
  }

  // After entering scroll mode, ignore individual
  // button actions until BOTH buttons are released.

  if (comboLock) {

    if (!leftPressed && !rightPressed) {

      comboLock = false;
      scrollRemainder = 0;

      Serial.println("SCROLL MODE EXITED");
    }

    delay(10);
    return;
  }

  // ---------------- LEFT BUTTON: DRAG / CLICK ----------------

  if (leftPressed && !dragging) {

    if (millis() - leftBtn.pressTime >= LONG_PRESS_MS) {

      bleMouse.press(MOUSE_LEFT);

      dragging = true;

      Serial.println("DRAG STARTED");
    }
  }

  if (leftBtn.releasedEvent) {

    if (dragging) {

      bleMouse.release(MOUSE_LEFT);

      dragging = false;

      Serial.println("DRAG ENDED");

    } else {

      bleMouse.click(MOUSE_LEFT);

      Serial.println("LEFT CLICK");
    }
  }

  // ---------------- RIGHT BUTTON: RIGHT CLICK ----------------

  if (rightBtn.releasedEvent) {

    bleMouse.click(MOUSE_RIGHT);

    Serial.println("RIGHT CLICK");
  }

  // ---------------- CURSOR MOVEMENT ----------------

  if (fabs(gx) < DEADZONE) gx = 0;
  if (fabs(gz) < DEADZONE) gz = 0;

  float targetX = -gz * SENSITIVITY;
  float targetY = -gx * SENSITIVITY;

  // Smoothing

  smoothX = smoothX * (1.0 - SMOOTHING)
          + targetX * SMOOTHING;

  smoothY = smoothY * (1.0 - SMOOTHING)
          + targetY * SMOOTHING;

  // Preserve fractional movement

  remainderX += smoothX;
  remainderY += smoothY;

  int moveX = (int)remainderX;
  int moveY = (int)remainderY;

  remainderX -= moveX;
  remainderY -= moveY;

  if (moveX != 0 || moveY != 0) {

    bleMouse.move(moveX, moveY);
  }

  delay(10);
}
