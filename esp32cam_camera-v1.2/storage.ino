// ============================================================
// SD CARD INIT
// ============================================================

bool initSD() {
  // AI-Thinker uses 1-bit SD_MMC mode to free up GPIO13
  if (!SD_MMC.begin("/sdcard", true)) {
    Serial.println("SD Card mount failed");
    return false;
  }

  if (SD_MMC.cardType() == CARD_NONE) {
    Serial.println("No SD card attached");
    return false;
  }

  Serial.printf(
    "SD card OK — %lluMB\n",
    SD_MMC.cardSize() / (1024 * 1024)
  );

  // Count existing photos to avoid overwriting
  File root = SD_MMC.open("/photos");

  if (!root) {
    SD_MMC.mkdir("/photos");
  } else {
    File file = root.openNextFile();

    while (file) {
      if (!file.isDirectory()) photoCount++;
      file = root.openNextFile();
    }

    root.close();
  }

  return true;
}

// ============================================================
// DEBUG LOGGING
// ============================================================

void logDebug(const String& msg) {
  // Always retain normal Serial output as well
  Serial.println(msg);

  if (!sdCardOK) return;

  File logFile = SD_MMC.open("/debug.log", FILE_APPEND);

  if (!logFile) {
    Serial.println("DEBUG LOG: failed to open /debug.log");
    return;
  }

  logFile.printf(
    "[%lu ms] %s\n",
    millis(),
    msg.c_str()
  );

  logFile.close();
}

// ============================================================
// PATH HELPERS
// ============================================================

static String sanitizePath(String input) {
  input.replace("..", "");
  input.replace("/", "");
  return input;
}

// ============================================================
// FILE OPERATIONS
// ============================================================

void clearRollFolder() {
  if (!sdCardOK) return;

  SD_MMC.mkdir("/roll");

  File dir = SD_MMC.open("/roll");

  if (!dir) return;

  File f = dir.openNextFile();

  while (f) {
    SD_MMC.remove(String("/roll/") + f.name());
    f = dir.openNextFile();
  }
}

bool deleteFolderContents(const String& dirPath) {
  File dir = SD_MMC.open(dirPath);

  if (!dir || !dir.isDirectory()) return false;

  File entry = dir.openNextFile();

  while (entry) {
    String entryName = String(entry.name());
    String fullPath = dirPath + "/" + entryName;

    bool ok =
      entry.isDirectory()
        ? (deleteFolderContents(fullPath) &&
           SD_MMC.rmdir(fullPath.c_str()))
        : SD_MMC.remove(fullPath.c_str());

    entry.close();

    if (!ok) {
      dir.close();
      return false;
    }

    entry = dir.openNextFile();
  }

  dir.close();
  return true;
}

bool deleteDevelopedRoll(const String& dirName) {
  if (!sdCardOK || dirName.length() == 0) return false;

  String safeDir = sanitizePath(dirName);

  if (safeDir.length() == 0) return false;

  String path = "/photos/" + safeDir;

  if (!deleteFolderContents(path)) return false;

  return SD_MMC.rmdir(path.c_str());
}

bool deleteDevelopedPhoto(
  const String& fileName,
  const String& dirName
) {
  if (!sdCardOK || fileName.length() == 0) return false;

  String safeName = sanitizePath(fileName);

  if (safeName.length() == 0) return false;

  String path = "/photos/" + safeName;

  if (dirName.length() > 0) {
    String safeDir = sanitizePath(dirName);

    if (safeDir.length() == 0) return false;

    path = "/photos/" + safeDir + "/" + safeName;
  }

  return SD_MMC.remove(path.c_str());
}

bool renameRoll(
  const String& oldDir,
  const String& newName
) {
  if (
    !sdCardOK ||
    oldDir.length() == 0 ||
    newName.length() == 0
  ) {
    return false;
  }

  String safeOld = sanitizePath(oldDir);
  String safeNew = sanitizePath(newName);

  if (
    safeOld.length() == 0 ||
    safeNew.length() == 0
  ) {
    return false;
  }

  String oldPath = "/photos/" + safeOld;
  String newPath = "/photos/" + safeNew;

  return SD_MMC.rename(
    oldPath.c_str(),
    newPath.c_str()
  );
}

// ============================================================
// ROLL MANAGEMENT
// ============================================================

void startRoll(const String& film) {
  rollFilm      = film;
  rollDeveloped = false;
  rollFrames    = 0;

  clearRollFolder();
  saveRollState();
  signalNewRollLoaded();
}

bool developCurrentRoll(
  String& rollDirName,
  String& developedJson,
  String& error
) {
  if (digitalMode) {
    error = "digital_mode";
    return false;
  }

  if (rollFilm == "") {
    error = "no_roll";
    return false;
  }

  if (rollFrames == 0) {
    error = "empty";
    return false;
  }

  if (rollDeveloped) {
    error = "already";
    return false;
  }

  if (!sdCardOK) {
    error = "no_sd";
    return false;
  }

  rollCount++;

  rollDirName =
    "r" +
    String(rollCount < 10 ? "0" : "") +
    String(rollCount) +
    "_" +
    rollFilm;

  String rollDirPath =
    "/photos/" + rollDirName;

  SD_MMC.mkdir("/photos");
  SD_MMC.mkdir(rollDirPath.c_str());

  developedJson = "[";

  bool first = true;

  File dir = SD_MMC.open("/roll");

  if (dir) {
    File f = dir.openNextFile();

    while (f) {
      String fname = String(f.name());
      String src   = "/roll/" + fname;
      String dst   = rollDirPath + "/" + fname;

      f.close();

      File in = SD_MMC.open(src, FILE_READ);

      if (in) {
        File out = SD_MMC.open(dst, FILE_WRITE);

        if (out) {
          uint8_t buf[512];
          size_t n;

          while (
            (n = in.read(buf, sizeof(buf))) > 0
          ) {
            out.write(buf, n);
          }

          out.close();
          SD_MMC.remove(src);

          if (!first) developedJson += ",";

          developedJson +=
            "{\"name\":\"" +
            fname +
            "\"}";

          first = false;
        }

        in.close();
      }

      f = dir.openNextFile();
    }
  }

  developedJson += "]";

  rollDeveloped = true;

  saveRollState();

  Serial.printf(
    "Roll #%d developed: %s, %d frames -> /photos/%s\n",
    rollCount,
    rollFilm.c_str(),
    rollFrames,
    rollDirName.c_str()
  );

  return true;
}

// ============================================================
// JPEG EXIF ROTATION HELPER
// Prepends a minimal EXIF APP1 segment with an orientation tag
// directly into the open File, then writes the rest of the JPEG.
// ============================================================

static void writeJpegWithExif(
  File& file,
  const uint8_t* buf,
  size_t len,
  uint8_t orientation
) {
  const uint8_t exif[] = {
    0xFF, 0xE1,
    0x00, 0x22,
    0x45, 0x78, 0x69, 0x66, 0x00, 0x00,
    0x49, 0x49,
    0x2A, 0x00,
    0x08, 0x00, 0x00, 0x00,
    0x01, 0x00,
    0x12, 0x01,
    0x03, 0x00,
    0x01, 0x00, 0x00, 0x00,
    orientation, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00
  };

  file.write(buf, 2);
  file.write(exif, sizeof(exif));
  file.write(buf + 2, len - 2);
}

// ============================================================
// CAPTURE & SAVE
// ============================================================

String captureAndSave() {
  if (
    !digitalMode &&
    (
      rollFilm == "" ||
      rollDeveloped ||
      rollFrames >= ROLL_SIZE
    )
  ) {
    return "";
  }

  logDebug("CAPTURE START");

  logDebug(
    "Memory before capture: heap=" +
    String(ESP.getFreeHeap()) +
    " psram=" +
    String(ESP.getFreePsram())
  );

  // ----------------------------------------------------------
  // Flush stale frames
  // ----------------------------------------------------------

  for (int i = 0; i < 1; i++) {
    unsigned long flushStart = millis();

    camera_fb_t* stale =
      esp_camera_fb_get();

    unsigned long flushTime =
      millis() - flushStart;

    if (stale) {
      logDebug(
        "Flush " +
        String(i + 1) +
        " OK len=" +
        String(stale->len) +
        " time=" +
        String(flushTime) +
        "ms"
      );

      esp_camera_fb_return(stale);
    } else {
      logDebug(
        "Flush " +
        String(i + 1) +
        " FAILED after " +
        String(flushTime) +
        "ms"
      );
    }
  }

  // ----------------------------------------------------------
  // Flash
  // ----------------------------------------------------------

  if (flashEnabled) {
    digitalWrite(
      LED_FLASH_PIN,
      HIGH
    );
  }

  delay(100);

  // ----------------------------------------------------------
  // Actual exposure
  // ----------------------------------------------------------

  logDebug("Requesting final frame");

  unsigned long captureStart =
    millis();

  camera_fb_t* fb =
    esp_camera_fb_get();

  unsigned long captureTime =
    millis() - captureStart;

  if (flashEnabled) {
    digitalWrite(
      LED_FLASH_PIN,
      LOW
    );
  }

  if (!fb) {
    logDebug(
      "CAPTURE FAILED after " +
      String(captureTime) +
      "ms"
    );

    logDebug(
      "Memory after failure: heap=" +
      String(ESP.getFreeHeap()) +
      " psram=" +
      String(ESP.getFreePsram())
    );

    logDebug("CAPTURE END - FAILED");
    return "";
  }

  logDebug(
    "CAPTURE OK " +
    String(fb->width) +
    "x" +
    String(fb->height) +
    " len=" +
    String(fb->len) +
    " format=" +
    String(fb->format) +
    " time=" +
    String(captureTime) +
    "ms"
  );

  // ----------------------------------------------------------
  // Work out filename
  // ----------------------------------------------------------

  photoCount++;

  String path;

  if (digitalMode) {
    path =
      "/photos/digital_" +
      String(photoCount) +
      ".jpg";
  } else {
    rollFrames++;

    saveRollState();

    path =
      "/roll/" +
      rollFilm +
      "_" +
      String(rollFrames) +
      ".jpg";
  }

  // ----------------------------------------------------------
  // Save JPEG
  // ----------------------------------------------------------

  if (sdCardOK) {
    unsigned long saveStart =
      millis();

    File file =
      SD_MMC.open(
        path,
        FILE_WRITE
      );

    if (file) {
#if CAPTURE_ROTATION != 1
      writeJpegWithExif(
        file,
        fb->buf,
        fb->len,
        CAPTURE_ROTATION
      );
#else
      file.write(
        fb->buf,
        fb->len
      );
#endif

      file.close();

      unsigned long saveTime =
        millis() - saveStart;

      logDebug(
        "SAVE OK " +
        path +
        " bytes=" +
        String(fb->len) +
        " time=" +
        String(saveTime) +
        "ms"
      );
    } else {
      logDebug(
        "SAVE FAILED: could not open " +
        path
      );
    }
  } else {
    logDebug(
      "SAVE SKIPPED: SD unavailable"
    );
  }

  // ----------------------------------------------------------
  // Release framebuffer
  // ----------------------------------------------------------

  esp_camera_fb_return(fb);

  logDebug(
    "Memory after capture: heap=" +
    String(ESP.getFreeHeap()) +
    " psram=" +
    String(ESP.getFreePsram())
  );

  logDebug("CAPTURE END - OK");

  // ----------------------------------------------------------
  // End-of-roll signal
  // ----------------------------------------------------------

  if (
    !digitalMode &&
    rollFrames >= ROLL_SIZE
  ) {
    blinkFlashFast(
      3,
      80,
      80
    );
  }

  return path;
}