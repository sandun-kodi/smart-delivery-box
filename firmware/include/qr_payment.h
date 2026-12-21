#pragma once
#include <Arduino.h>
#include <Adafruit_ILI9341.h>

// ============================================================================
// EP-04: Cryptographic HMAC-SHA256 Payment-on-Delivery QR Generator & Renderer
// ============================================================================

struct CodPaymentToken {
  char     box_id[16];
  char     batch_ref[40];
  uint32_t cod_lkr;
  int32_t  delta_w_g;
  uint32_t ts;
  char     nonce[12];
  char     hmac_hex[20]; // 16 hex chars (64-bit truncated HMAC-SHA256)
  char     url[256];
};

// Configure backend host (e.g. "pay.smartbox.lk" or LAN IP "192.168.1.10:8000" in EP-06)
void qrSetPaymentHost(const char* host);
const char* qrGetPaymentHost();

// Build & sign an offline-verifiable COD payment claim URL
bool qrBuildSignedCodToken(const char* batchRef,
                           uint32_t codLkr,
                           int32_t deltaWG,
                           CodPaymentToken* outToken);

// Render the crisp scannable QR code + verified COD banner onto the 240x320 TFT
bool qrRenderCodScreen(Adafruit_ILI9341& tft,
                       const CodPaymentToken& token,
                       uint32_t remainingSec);

// Flicker-free footer countdown update without redrawing the QR matrix
void qrUpdateCodCountdown(Adafruit_ILI9341& tft,
                          const CodPaymentToken& token,
                          uint32_t remainingSec);
