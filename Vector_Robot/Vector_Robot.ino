#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <math.h>

// -------- PIN TANIMLARI (ESP32-S3-N16R8) --------
#define TFT_CS     10
#define TFT_DC     9
#define TFT_RST    14
#define TFT_MOSI   11
#define TFT_SCK    12
#define TFT_MISO   13

#define TRIG_PIN   5
#define ECHO_PIN   6
#define SOUND_PIN  1   // ADC1_CH0 (analog cikis: AO)

// -------- EKRAN AYARLARI --------
#define EKRAN_W    320
#define EKRAN_H    240
// Breadboard kablolarinda goruntu bozulursa 27000000 (27 MHz) yapin
#define SPI_HIZ_HZ 40000000UL

// -------- SES & MESAFE ESIKLERI (gerekirse ince ayar yapin) --------
const int   ALKIS_ESIK          = 260;    // Ortam gurultusunun uzerinde alkis/ani ses esigi
const int   SES_TEPKI_ESIK      = 80;     // Konusma / hafif ses bar hareket esigi
const float COK_YAKIN_CM        = 9.0f;   // Yuzune cok yaklasma (kizdirir)
const float SEVME_ALT_CM        = 10.0f;  // Nazik el yaklastirma alt siniri
const float SEVME_UST_CM        = 26.0f;  // Nazik el yaklastirma ust siniri
const float ILGI_UST_CM         = 85.0f;  // Merakla takip etme menzili

// -------- ZAMANLAMA --------
const unsigned long UYKUSUZ_UZGUN_MS = 22000UL; // 22 sn hareketsiz -> sikilir/uzulur
const unsigned long UYKU_SURESI_MS   = 40000UL; // 40 sn hareketsiz -> uyur

// -------- RENKLER (RGB565) --------
#define RENK_SIYAH   0x0000
#define RENK_BEYAZ   0xFFFF
#define RENK_CYAN    0x07FF   // Klasik Vector goz rengi
#define RENK_YESIL   0x07F3   // Mutlu (turkuaz-yesil)
#define RENK_SARI    0xFFE0   // Saskin
#define RENK_KIRMIZI 0xFA00   // Kizgin (sicak turuncu-kirmizi)
#define RENK_MAVI    0x3BDF   // Uzgun
#define RENK_UYKU    0x2498   // Uyku (yumusak los mavi)
#define RENK_MOR     0xA9FF   // Dusunuyor

// -------- DUYGU / DURUM TIPLERI --------
enum Mod {
  MOD_NORMAL = 0,
  MOD_MUTLU,
  MOD_MERAKLI,
  MOD_SASKIN,
  MOD_KIZGIN,
  MOD_UZGUN,
  MOD_UYKU,
  MOD_DUSUNUYOR
};

struct GozParam {
  float genislik;
  float yukseklik;
  float koseR;
  float ustIcEgim;     // Kizgin kapak kesimi (px)
  float ustDisEgim;    // Uzgun kapak kesimi (px)
  float altGulus;      // Mutlu kavis kesimi (px)
  float asimetri;      // Sol-sag yukseklik farki (merakli)
  float kasYukseklik;  // Goz ustune kas mesafesi
  float kasAcisi;      // +: kizgin (ic asagi), -: uzgun (dis asagi)
  float kasGorunurluk; // 0..1
  float r, g, b;       // 5-6-5 float renk kanallari
};

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);
GFXcanvas16* canvas = nullptr;

const char* modAdi(Mod m) {
  switch (m) {
    case MOD_NORMAL:    return "NORMAL";
    case MOD_MUTLU:     return "MUTLU";
    case MOD_MERAKLI:   return "MERAKLI";
    case MOD_SASKIN:    return "SASKIN";
    case MOD_KIZGIN:    return "KIZGIN";
    case MOD_UZGUN:     return "UZGUN";
    case MOD_UYKU:      return "UYKU";
    case MOD_DUSUNUYOR: return "DUSUNUYOR";
    default:            return "BILINMIYOR";
  }
}

GozParam hedefProfil(Mod m) {
  GozParam p;
  uint16_t renk = RENK_CYAN;

  switch (m) {
    case MOD_MUTLU:
      p = {86, 82, 26, 0, 0, 50, 0, 18, -6, 0.85f, 0, 0, 0};
      renk = RENK_YESIL;
      break;
    case MOD_MERAKLI:
      p = {82, 92, 22, 0, 0, 0, 18, 22, -4, 1.0f, 0, 0, 0};
      renk = RENK_CYAN;
      break;
    case MOD_SASKIN:
      p = {92, 108, 26, 0, 0, 0, 0, 28, -2, 1.0f, 0, 0, 0};
      renk = RENK_SARI;
      break;
    case MOD_KIZGIN:
      p = {84, 72, 14, 30, 0, 0, 0, 12, 24, 1.0f, 0, 0, 0};
      renk = RENK_KIRMIZI;
      break;
    case MOD_UZGUN:
      p = {80, 74, 22, 0, 26, 0, 0, 14, -20, 0.9f, 0, 0, 0};
      renk = RENK_MAVI;
      break;
    case MOD_UYKU:
      p = {84, 12, 6, 0, 0, 0, 0, 10, 0, 0.0f, 0, 0, 0};
      renk = RENK_UYKU;
      break;
    case MOD_DUSUNUYOR:
      p = {78, 80, 20, 6, 0, 0, 10, 20, 8, 0.9f, 0, 0, 0};
      renk = RENK_MOR;
      break;
    case MOD_NORMAL:
    default:
      p = {82, 88, 22, 0, 0, 0, 0, 19, 0, 0.95f, 0, 0, 0};
      renk = RENK_CYAN;
      break;
  }

  p.r = (float)((renk >> 11) & 0x1F);
  p.g = (float)((renk >> 5)  & 0x3F);
  p.b = (float)( renk        & 0x1F);
  return p;
}

uint16_t renkPaketle(float r, float g, float b) {
  int ri = constrain((int)lroundf(r), 0, 31);
  int gi = constrain((int)lroundf(g), 0, 63);
  int bi = constrain((int)lroundf(b), 0, 31);
  return (uint16_t)((ri << 11) | (gi << 5) | bi);
}

uint16_t renkKaristir(uint16_t c1, uint16_t c2, float t) {
  t = constrain(t, 0.0f, 1.0f);
  float r = ((c1 >> 11) & 0x1F) + (float)(((c2 >> 11) & 0x1F) - ((c1 >> 11) & 0x1F)) * t;
  float g = ((c1 >> 5)  & 0x3F) + (float)(((c2 >> 5)  & 0x3F) - ((c1 >> 5)  & 0x3F)) * t;
  float b = ( c1        & 0x1F) + (float)(( c2        & 0x1F) - ( c1        & 0x1F)) * t;
  return renkPaketle(r, g, b);
}

float lerpF(float mevcut, float hedef, float hiz) {
  return mevcut + (hedef - mevcut) * hiz;
}

// -------- GLOBAL DURUMLAR --------
Mod aktifMod = MOD_NORMAL;
Mod oncekiMod = MOD_NORMAL;
bool otonomMod = true;
unsigned long modBaslangicMs = 0;
unsigned long modSureMs = 0;        // 0 ise suresiz
unsigned long sonEtkilesimMs = 0;

GozParam mevcut;
GozParam hedef;

// Bakis & kirpma animasyonu
float bakisX = 0, bakisY = 0;
float hedefBakisX = 0, hedefBakisY = 0;
unsigned long sonrakiBakisMs = 0;

float kirpmaCarpan = 1.0f;
bool kirpiyor = false;
unsigned long kirpmaBaslangicMs = 0;
unsigned long sonrakiKirpmaMs = 2500;
int ciftKirpmaKalan = 0;

// Ses takibi
int sesPencereMin = 4095;
int sesPencereMax = 0;
unsigned long sonSesPencereMs = 0;
int ortamGurultu = 120;
int sonSesSeviye = 0;

// Alkis algilama
unsigned long sonAlkisMs = 0;
unsigned long ilkAlkisMs = 0;
int alkisSayisi = 0;

// Mesafe takibi
unsigned long sonMesafeMs = 0;
float aktifMesafe = -1.0f;
float oncekiMesafe = -1.0f;
int yakinSayac = 0;
unsigned long cokYakinBaslangicMs = 0;
unsigned long sevmeBaslangicMs = 0;

// Ekran & debug zamanlayici
unsigned long sonCizimMs = 0;
unsigned long sonLogMs = 0;

// -------- MOD DEGISTIRME --------
void modAyarla(Mod yeniMod, unsigned long sureMs) {
  if (aktifMod != yeniMod) {
    oncekiMod = aktifMod;
    aktifMod = yeniMod;
    hedef = hedefProfil(yeniMod);
    modBaslangicMs = millis();
  } else if (sureMs > 0) {
    modBaslangicMs = millis();
  }
  modSureMs = sureMs;
}

// -------- SENSORLER --------
float mesafeOkuCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // 12 ms timeout (~206 cm): animasyonlari kilitlemez
  unsigned long sure = pulseIn(ECHO_PIN, HIGH, 12000UL);
  if (sure == 0) return -1.0f;
  return (sure * 0.0343f) / 2.0f;
}

void sesKalibreEt() {
  long toplam = 0;
  const int tur = 8;
  for (int i = 0; i < tur; i++) {
    int mn = 4095, mx = 0;
    unsigned long bas = millis();
    while (millis() - bas < 60) {
      int v = analogRead(SOUND_PIN);
      if (v < mn) mn = v;
      if (v > mx) mx = v;
    }
    toplam += (mx - mn);
  }
  ortamGurultu = constrain((int)(toplam / tur) + 25, 40, 1200);
  Serial.printf("Ses taban kalibrasyonu tamamlandi: %d\n", ortamGurultu);
}

void sensorleriGuncelle(unsigned long simdi) {
  // 1) Her dongude mikrofonu ornekle
  int anlik = analogRead(SOUND_PIN);
  if (anlik < sesPencereMin) sesPencereMin = anlik;
  if (anlik > sesPencereMax) sesPencereMax = anlik;

  if (simdi - sonSesPencereMs >= 60) {
    sonSesPencereMs = simdi;
    int genlik = max(0, sesPencereMax - sesPencereMin);
    sesPencereMin = 4095;
    sesPencereMax = 0;

    sonSesSeviye = max(0, genlik - ortamGurultu);

    if (otonomMod && sonSesSeviye > ALKIS_ESIK && (simdi - sonAlkisMs > 220)) {
      sonAlkisMs = simdi;
      sonEtkilesimMs = simdi;

      if (alkisSayisi == 0 || (simdi - ilkAlkisMs > 900)) {
        ilkAlkisMs = simdi;
        alkisSayisi = 1;
        // Ilk alkis/ani ses: hemen saskin tepki ver
        modAyarla(MOD_SASKIN, 1600);
      } else {
        alkisSayisi++;
        if (alkisSayisi == 2) {
          // Iki hizli alkis: sevinir!
          modAyarla(MOD_MUTLU, 2800);
        } else if (alkisSayisi >= 3) {
          // 3+ gurultu: kizar!
          modAyarla(MOD_KIZGIN, 3200);
          alkisSayisi = 0;
        }
      }
    } else if (otonomMod && sonSesSeviye > SES_TEPKI_ESIK) {
      sonEtkilesimMs = simdi;
      if (aktifMod == MOD_UYKU) {
        modAyarla(MOD_MERAKLI, 2400);
      }
    }
  }

  // Alkis penceresi suresi dolduysa sifirla
  if (alkisSayisi > 0 && (simdi - ilkAlkisMs > 1000)) {
    alkisSayisi = 0;
  }

  // 2) Ultrasonik mesafe (100 ms aralikla)
  if (simdi - sonMesafeMs >= 100) {
    sonMesafeMs = simdi;
    oncekiMesafe = aktifMesafe;
    aktifMesafe = mesafeOkuCm();

    if (!otonomMod) return;

    if (aktifMesafe > 2.0f && aktifMesafe < COK_YAKIN_CM) {
      sonEtkilesimMs = simdi;
      if (cokYakinBaslangicMs == 0) cokYakinBaslangicMs = simdi;
      if (simdi - cokYakinBaslangicMs > 1400) {
        modAyarla(MOD_KIZGIN, 2800);
      } else if (yakinSayac == 0 && oncekiMesafe > 28.0f) {
        modAyarla(MOD_SASKIN, 1400);
      }
      yakinSayac++;
      sevmeBaslangicMs = 0;
    } else if (aktifMesafe >= SEVME_ALT_CM && aktifMesafe <= SEVME_UST_CM) {
      sonEtkilesimMs = simdi;
      cokYakinBaslangicMs = 0;
      yakinSayac = 0;
      if (sevmeBaslangicMs == 0) sevmeBaslangicMs = simdi;
      if (simdi - sevmeBaslangicMs > 550 && aktifMod != MOD_MUTLU && aktifMod != MOD_KIZGIN) {
        modAyarla(MOD_MUTLU, 2600);
      }
    } else if (aktifMesafe > SEVME_UST_CM && aktifMesafe <= ILGI_UST_CM) {
      sonEtkilesimMs = simdi;
      cokYakinBaslangicMs = 0;
      sevmeBaslangicMs = 0;
      yakinSayac = 0;
      if (aktifMod == MOD_UYKU || aktifMod == MOD_UZGUN) {
        modAyarla(MOD_MERAKLI, 2500);
      }
    } else {
      cokYakinBaslangicMs = 0;
      sevmeBaslangicMs = 0;
      yakinSayac = 0;
    }
  }
}

void davranisGuncelle(unsigned long simdi) {
  // Gecici duygu suresi bittiyse normal moda don
  if (otonomMod && modSureMs > 0 && (simdi - modBaslangicMs >= modSureMs)) {
    modAyarla(MOD_NORMAL, 0);
  }

  // Hareketsizlikten sikilma ve uyku dongusu
  if (otonomMod) {
    unsigned long sessizSure = simdi - sonEtkilesimMs;
    if (sessizSure > UYKU_SURESI_MS && aktifMod != MOD_UYKU) {
      modAyarla(MOD_UYKU, 0);
    } else if (sessizSure > UYKUSUZ_UZGUN_MS && sessizSure <= UYKU_SURESI_MS &&
               (aktifMod == MOD_NORMAL || aktifMod == MOD_DUSUNUYOR)) {
      modAyarla(MOD_UZGUN, 0);
    }
  }

  // Otonom bakis yonleri
  if (aktifMod == MOD_DUSUNUYOR) {
    hedefBakisX = sinf(simdi * 0.0045f) * 20.0f;
    hedefBakisY = -6.0f;
  } else if (aktifMod == MOD_UYKU) {
    hedefBakisX = 0;
    hedefBakisY = 8;
  } else if (aktifMod == MOD_UZGUN) {
    hedefBakisX = sinf(simdi * 0.0012f) * 8.0f;
    hedefBakisY = 12;
  } else if (simdi >= sonrakiBakisMs) {
    if (aktifMod == MOD_MERAKLI) {
      hedefBakisX = (float)random(-22, 23);
      hedefBakisY = (float)random(-12, 8);
      sonrakiBakisMs = simdi + random(900, 2000);
    } else if (aktifMod == MOD_NORMAL) {
      int zar = random(0, 100);
      if (zar < 35) {
        hedefBakisX = 0;
        hedefBakisY = 0;
      } else {
        hedefBakisX = (float)random(-20, 21);
        hedefBakisY = (float)random(-10, 11);
      }
      sonrakiBakisMs = simdi + random(1500, 3800);
    } else {
      hedefBakisX = 0;
      hedefBakisY = 0;
      sonrakiBakisMs = simdi + 600;
    }
  }

  // Dogal goz kirpma (uyku ve mutlu modda kapali)
  if (aktifMod != MOD_UYKU && aktifMod != MOD_MUTLU) {
    if (!kirpiyor && simdi >= sonrakiKirpmaMs) {
      kirpiyor = true;
      kirpmaBaslangicMs = simdi;
      if (ciftKirpmaKalan == 0 && random(0, 100) < 22) {
        ciftKirpmaKalan = 1;
      }
    }
  } else {
    kirpiyor = false;
    kirpmaCarpan = 1.0f;
  }

  if (kirpiyor) {
    unsigned long gecen = simdi - kirpmaBaslangicMs;
    if (gecen < 75) {
      kirpmaCarpan = 1.0f - (float)gecen / 75.0f * 0.92f;
    } else if (gecen < 165) {
      kirpmaCarpan = 0.08f + (float)(gecen - 75) / 90.0f * 0.92f;
    } else {
      kirpmaCarpan = 1.0f;
      kirpiyor = false;
      if (ciftKirpmaKalan > 0) {
        ciftKirpmaKalan--;
        sonrakiKirpmaMs = simdi + 160;
      } else {
        sonrakiKirpmaMs = simdi + random(2400, 5600);
      }
    }
  }

  // Parametreleri yumusak gecisle guncelle
  const float hiz = 0.22f;
  mevcut.genislik      = lerpF(mevcut.genislik,      hedef.genislik,      hiz);
  mevcut.yukseklik     = lerpF(mevcut.yukseklik,     hedef.yukseklik,     hiz);
  mevcut.koseR         = lerpF(mevcut.koseR,         hedef.koseR,         hiz);
  mevcut.ustIcEgim     = lerpF(mevcut.ustIcEgim,     hedef.ustIcEgim,     hiz);
  mevcut.ustDisEgim    = lerpF(mevcut.ustDisEgim,    hedef.ustDisEgim,    hiz);
  mevcut.altGulus      = lerpF(mevcut.altGulus,      hedef.altGulus,      hiz);
  mevcut.asimetri      = lerpF(mevcut.asimetri,      hedef.asimetri,      hiz);
  mevcut.kasYukseklik  = lerpF(mevcut.kasYukseklik,  hedef.kasYukseklik,  hiz);
  mevcut.kasAcisi      = lerpF(mevcut.kasAcisi,      hedef.kasAcisi,      hiz);
  mevcut.kasGorunurluk = lerpF(mevcut.kasGorunurluk, hedef.kasGorunurluk, hiz);
  mevcut.r             = lerpF(mevcut.r,             hedef.r,             0.18f);
  mevcut.g             = lerpF(mevcut.g,             hedef.g,             0.18f);
  mevcut.b             = lerpF(mevcut.b,             hedef.b,             0.18f);

  bakisX = lerpF(bakisX, hedefBakisX, 0.20f);
  bakisY = lerpF(bakisY, hedefBakisY, 0.20f);
}

// -------- CIZIM FONKSIYONLARI --------
void egikKasCiz(int x1, int y1, int x2, int y2, int kalinlik, uint16_t renk) {
  float dx = (float)(x2 - x1);
  float dy = (float)(y2 - y1);
  float uzunluk = hypotf(dx, dy);
  if (uzunluk < 1.0f) return;

  float nx = -dy / uzunluk * (kalinlik * 0.5f);
  float ny =  dx / uzunluk * (kalinlik * 0.5f);

  int ax = (int)lroundf(x1 + nx), ay = (int)lroundf(y1 + ny);
  int bx = (int)lroundf(x2 + nx), by = (int)lroundf(y2 + ny);
  int cx = (int)lroundf(x2 - nx), cy = (int)lroundf(y2 - ny);
  int dxp = (int)lroundf(x1 - nx), dyp = (int)lroundf(y1 - ny);

  canvas->fillTriangle(ax, ay, bx, by, cx, cy, renk);
  canvas->fillTriangle(ax, ay, cx, cy, dxp, dyp, renk);
  canvas->fillCircle(x1, y1, kalinlik / 2, renk);
  canvas->fillCircle(x2, y2, kalinlik / 2, renk);
}

void gozCiz(int cx, int cy, bool solMu, uint16_t anaRenk, int sesZipla) {
  float asimOfset = solMu ? (mevcut.asimetri * 0.4f) : (-mevcut.asimetri * 0.4f);
  int ew = max(8, (int)lroundf(mevcut.genislik));
  int eh = max(6, (int)lroundf((mevcut.yukseklik + asimOfset + sesZipla) * kirpmaCarpan));
  int er = min((int)lroundf(mevcut.koseR), min(ew, eh) / 2);

  int ex = cx - ew / 2;
  int ey = cy - eh / 2;

  // Parlak dis goz kutusu
  canvas->fillRoundRect(ex, ey, ew, eh, er, anaRenk);

  // Derinlik ve parlaklik efekti (goz yeterince acikken)
  if (eh > 28) {
    uint16_t parlak = renkKaristir(anaRenk, RENK_BEYAZ, 0.72f);
    uint16_t icGolge = renkKaristir(anaRenk, RENK_SIYAH, 0.28f);

    // Hafif ic cerceve (canli iris hissi)
    int pad = 6;
    if (ew > pad * 2 + 8 && eh > pad * 2 + 8) {
      canvas->fillRoundRect(ex + pad, ey + pad, ew - pad * 2, eh - pad * 2, max(4, er - 5), icGolge);
      int parlakW = max(12, (int)(ew * 0.42f));
      int parlakH = max(12, (int)(eh * 0.42f));
      canvas->fillRoundRect(cx - parlakW / 2 + (int)(bakisX * 0.18f),
                            cy - parlakH / 2 + (int)(bakisY * 0.12f),
                            parlakW, parlakH, min(parlakW, parlakH) / 2, anaRenk);
    }

    // Kose parlama noktasi
    int glX = ex + ew / 3;
    int glY = ey + eh / 3;
    canvas->fillCircle(glX, glY, max(4, min(ew, eh) / 11), parlak);
  }

  // Kizgin ust-ic kapak kesimi
  if (mevcut.ustIcEgim > 1.0f && eh > 18) {
    int egim = (int)lroundf(mevcut.ustIcEgim);
    if (solMu) {
      canvas->fillTriangle(ex - 2, ey - 2, ex + ew + 2, ey - 2, ex + ew + 2, ey + egim, RENK_SIYAH);
    } else {
      canvas->fillTriangle(ex - 2, ey - 2, ex + ew + 2, ey - 2, ex - 2, ey + egim, RENK_SIYAH);
    }
  }

  // Uzgun ust-dis kapak kesimi
  if (mevcut.ustDisEgim > 1.0f && eh > 18) {
    int egim = (int)lroundf(mevcut.ustDisEgim);
    if (solMu) {
      canvas->fillTriangle(ex - 2, ey - 2, ex + ew + 2, ey - 2, ex - 2, ey + egim, RENK_SIYAH);
    } else {
      canvas->fillTriangle(ex - 2, ey - 2, ex + ew + 2, ey - 2, ex + ew + 2, ey + egim, RENK_SIYAH);
    }
  }

  // Mutlu alt kavis kesimi (^ ^ seklinde gulen goz)
  if (mevcut.altGulus > 1.0f && eh > 24) {
    int gulus = (int)lroundf(mevcut.altGulus);
    int rDaire = max(ew / 2 + 6, (int)(ew * 0.72f));
    int daireY = ey + eh + rDaire - gulus;
    canvas->fillCircle(cx, daireY, rDaire, RENK_SIYAH);
  }

  // Ifadeli kaslar
  if (mevcut.kasGorunurluk > 0.1f) {
    uint16_t kasRenk = renkKaristir(RENK_SIYAH, anaRenk, mevcut.kasGorunurluk);
    int kasY = ey - (int)lroundf(mevcut.kasYukseklik);
    int egim = (int)lroundf(mevcut.kasAcisi * 0.5f);

    int x1 = cx - (int)(ew * 0.42f);
    int x2 = cx + (int)(ew * 0.42f);
    int y1, y2;

    if (solMu) {
      y1 = kasY - egim; // Dis taraf
      y2 = kasY + egim; // Ic taraf
    } else {
      y1 = kasY + egim; // Ic taraf
      y2 = kasY - egim; // Dis taraf
    }
    egikKasCiz(x1, y1, x2, y2, 8, kasRenk);
  }
}

void uykuZzzCiz(unsigned long simdi, uint16_t anaRenk) {
  canvas->setTextColor(renkKaristir(anaRenk, RENK_BEYAZ, 0.35f));
  for (int i = 0; i < 3; i++) {
    float faz = fmodf((simdi * 0.0007f) + i * 0.33f, 1.0f);
    int zx = 225 + (int)(faz * 48.0f) + (int)(sinf(faz * 6.28f) * 6.0f);
    int zy = 95 - (int)(faz * 68.0f);
    int boyut = (faz > 0.55f) ? 3 : ((faz > 0.25f) ? 2 : 1);
    canvas->setTextSize(boyut);
    canvas->setCursor(zx, zy);
    canvas->print("Z");
  }
}

void dusunmeNoktalariCiz(unsigned long simdi, uint16_t anaRenk) {
  int aktif = (simdi / 280) % 3;
  for (int i = 0; i < 3; i++) {
    int dx = 136 + i * 24;
    int r = (i == aktif) ? 6 : 3;
    uint16_t c = (i == aktif) ? anaRenk : renkKaristir(RENK_SIYAH, anaRenk, 0.4f);
    canvas->fillCircle(dx, 214, r, c);
  }
}

void sesGostergesiCiz(uint16_t anaRenk) {
  if (sonSesSeviye < SES_TEPKI_ESIK) return;
  int w = constrain(map(sonSesSeviye, SES_TEPKI_ESIK, ALKIS_ESIK * 2, 16, 170), 16, 170);
  int x = (EKRAN_W - w) / 2;
  uint16_t barRenk = (sonSesSeviye > ALKIS_ESIK) ? RENK_SARI : anaRenk;
  canvas->fillRoundRect(x, 224, w, 6, 3, barRenk);
}

void ekranCiz(unsigned long simdi) {
  canvas->fillScreen(RENK_SIYAH);

  uint16_t anaRenk = renkPaketle(mevcut.r, mevcut.g, mevcut.b);

  // Canli nefes alma + mutlu ziplama + saskin/kizgin titreme
  int nefesY = (int)lroundf(sinf(simdi * 0.0028f) * 3.0f);
  int mutluZiplama = (aktifMod == MOD_MUTLU) ? (int)lroundf(fabsf(sinf(simdi * 0.011f)) * -9.0f) : 0;

  int shakeX = 0, shakeY = 0;
  if ((aktifMod == MOD_SASKIN || aktifMod == MOD_KIZGIN) && (simdi - modBaslangicMs < 550)) {
    shakeX = random(-3, 4);
    shakeY = random(-3, 4);
  }

  int sesZipla = constrain(map(sonSesSeviye, SES_TEPKI_ESIK, ALKIS_ESIK * 2, 0, 10), 0, 10);
  if (aktifMod == MOD_UYKU) sesZipla = 0;

  int merkezX = EKRAN_W / 2 + (int)lroundf(bakisX) + shakeX;
  int merkezY = 128 + (int)lroundf(bakisY) + nefesY + mutluZiplama + shakeY;
  int ara = 64; // Goz merkezleri arasi mesafenin yarisi

  gozCiz(merkezX - ara, merkezY, true,  anaRenk, sesZipla);
  gozCiz(merkezX + ara, merkezY, false, anaRenk, sesZipla);

  if (aktifMod == MOD_UYKU) {
    uykuZzzCiz(simdi, anaRenk);
  } else if (aktifMod == MOD_DUSUNUYOR) {
    dusunmeNoktalariCiz(simdi, anaRenk);
  } else {
    sesGostergesiCiz(anaRenk);
  }

  tft.drawRGBBitmap(0, 0, canvas->getBuffer(), EKRAN_W, EKRAN_H);
}

// -------- SERI PORT TEST KOMUTLARI --------
void seriKomutKontrol() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == '\n' || c == '\r' || c == ' ') return;

  sonEtkilesimMs = millis();
  switch (c) {
    case '0': otonomMod = false; modAyarla(MOD_NORMAL, 0);    break;
    case '1': otonomMod = false; modAyarla(MOD_MUTLU, 0);     break;
    case '2': otonomMod = false; modAyarla(MOD_MERAKLI, 0);   break;
    case '3': otonomMod = false; modAyarla(MOD_SASKIN, 0);    break;
    case '4': otonomMod = false; modAyarla(MOD_KIZGIN, 0);    break;
    case '5': otonomMod = false; modAyarla(MOD_UZGUN, 0);     break;
    case '6': otonomMod = false; modAyarla(MOD_UYKU, 0);      break;
    case '7': otonomMod = false; modAyarla(MOD_DUSUNUYOR, 0); break;
    case 'a':
    case 'A':
      otonomMod = true;
      modAyarla(MOD_NORMAL, 0);
      Serial.println("Otonom moda donuldu.");
      return;
    case 'k':
    case 'K':
      sesKalibreEt();
      return;
    default:
      return;
  }
  Serial.printf("Manuel mod -> %s (Otonom icin 'a' yazin)\n", modAdi(aktifMod));
}

// -------- SETUP & LOOP --------
void setup() {
  Serial.begin(115200);
  delay(250);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  analogReadResolution(12);
  randomSeed(esp_random());

  // SS pinine -1 verilir; CS yonetimini Adafruit kutuphanesi guvenle yapar
  SPI.begin(TFT_SCK, TFT_MISO, TFT_MOSI, -1);
  tft.begin(SPI_HIZ_HZ);
  tft.setRotation(1); // 320x240 yatay
  tft.fillScreen(RENK_SIYAH);

  canvas = new GFXcanvas16(EKRAN_W, EKRAN_H);
  if (!canvas || !canvas->getBuffer()) {
    Serial.println("HATA: Bellek tamponu ayrilamadi! Tools -> PSRAM -> OPI PSRAM acin.");
    while (true) delay(100);
  }

  mevcut = hedefProfil(MOD_NORMAL);
  hedef  = hedefProfil(MOD_NORMAL);
  sonEtkilesimMs = millis();

  sesKalibreEt();

  Serial.println("Vector-tarzi Robot hazir!");
  Serial.println("Test komutlari: 0-7 (modlar), a (otonom), k (ses kalibrasyon)");
}

void loop() {
  unsigned long simdi = millis();

  seriKomutKontrol();
  sensorleriGuncelle(simdi);
  davranisGuncelle(simdi);

  // ~30 FPS maksimum yenileme
  if (simdi - sonCizimMs >= 33) {
    sonCizimMs = simdi;
    ekranCiz(simdi);
  }

  if (simdi - sonLogMs >= 1000) {
    sonLogMs = simdi;
    Serial.printf("Mod: %-9s | Mesafe: %5.1f cm | Ses: %4d (Taban: %d) | Otonom: %s\n",
                  modAdi(aktifMod), aktifMesafe, sonSesSeviye, ortamGurultu,
                  otonomMod ? "EVET" : "HAYIR");
  }
}
