# Macintosh Classic Mini Finans Bilgisayarı

Masamın köşesinde sessizce durup canlı **Gram Altın, Dolar/TL, Bitcoin veya istediğim herhangi bir borsa verisini** gösteren, gerektiğinde beni Türkçe sesli olarak uyaran minyatür bir **Macintosh Classic II** yapma fikriyle bu projeye başladım. Ortaya tek bir **ESP32-C3 SuperMini**, küçücük bir `0.96"` OLED ekran, dahili batarya, gizli bir dokunmatik sensör ve tamamı 3D yazıcıdan çıkan retro bir kasa çıktı.

![Tamamlanmış Mini Macintosh Classic Finans Bilgisayarı](images/05_final_classic_mac.jpg)

Projenin hem elektronik/yazılım tarafını hem de 3D baskı dosyalarını [GitHub](https://github.com/ademkivanc/FinancialComputer) ve [buildtrace.dev](https://buildtrace.dev) üzerinden paylaşıyorum.

---

## Cihaz Neler Yapıyor?

- **Retro Açılış & Canlı Dashboard:** Açılışta ekranda klasik **Apple logosu** ve altında **`buildtrace.dev`** belirir; Wi-Fi bağlandıktan sonra `finans.local` bilgisini verip **3 enstrümanlı** ferah Dashboard'a geçer (`7×10` piksel okunaklı fiyat fontu + yanında günlük `%` değişim oranı).
- **Görünmez Dokunmatik Kontrol (`TTP223B`):** Kasa üzerinde ekstra fiziksel tuş açmak yerine dokunmatik sensörü içeriden tavanın altına yapıştırdım. Kutunun üstüne hafifçe dokunduğunuzda 3 enstrümanın **1G / 1H / 1A / 1Y** detay grafikleri arasında sırayla geçer; aktif bir alarm çalıyorsa tek dokunuşla susturur.
- **10 Saniye Basılı Tutarak Wi-Fi Sıfırlama:** Tavana 2 saniyeden uzun dokunulduğunda ekranda geri sayım başlar, **10 saniye** basılı tutulduğunda kayıtlı Wi-Fi sıfırlanır ve kurulum portalı yeniden açılır.
- **Tamamen Türkçe Sesli Fiyat Alarmı:** Harici ses kütüphanesi veya SD kart kullanmadan, doğrudan ESP32-C3'ün dahili **I2S (`driver/i2s_std.h`)** sürücüsü ile Flash hafızadaki Türkçe ses kliplerini okur. Hedef fiyat aşıldığında *"Dikkat. Limit üstüne çıktı."* veya *"Dikkat. Limit altına düştü."* uyarısını arka arkaya **3 kez** çalar (3.7V pil beslemesinde yüksek ve temiz ses çıkışı için soft-limiter ile güçlendirilmiştir).
- **Lokal Web Yönetim Paneli (`http://finans.local`):** Cihazla aynı ağdayken tarayıcıdan bağlanıp enstrümanları değiştirebilir, Yahoo Finance üzerinden yeni hisse/coin arayabilir, alt/üst fiyat alarmı kurabilir, ses seviyesini test edebilir ve veri yenileme hızını **10 saniyeye** kadar düşürebilirsiniz.

---

## Gerekli Malzemeler

| Bileşen | Açıklama |
|---|---|
| **ESP32-C3 SuperMini** | Ana kontrolcü, Wi-Fi & Web yönetim paneli (USB-C arkaya bakar) |
| **0.96" I2C OLED (SSD1306)** | `128×64` ekran (mavi/beyaz veya sarı-mavi) |
| **MAX98357A I2S Amplifikatör** | 3W Mono Sınıf-D ses yükseltici (`VIN` hattına kondansatör + hoparlör/direnç filtreli) |
| **2415 Mini Hoparlör** | `8 Ω 1 W` (`24 × 15 × 4 mm`) |
| **TTP223B Dokunmatik Sensör** | Kasa içi tavana yapıştırılan kapasitif dokunmatik buton |
| **TP4056 USB-C Şarj Modülü** | Dahili Li-Po şarj devresi (korumalı çıkış) |
| **Sertec 103040 3.7V 1200mAh Li-Po** | `30 × 40 × 10 mm` dahili batarya |
| **IC-205 Slide Switch** | Arka duvardaki ana aç/kapa sürgü anahtarı (`11.5 × 5.9 × 5.0 mm`) |
| **4 × M2×6–8 mm Vida** | Havşa başlı alt kapak sabitleme vidaları |
| **İnce Çok Telli Esnek Kablo** | Kasa içi dar montaj için silikon kaplı ince kablolar (**önemli!**) |

---

## Pin Bağlantı Şeması

> ESP32-C3 SuperMini üzerindeki `GPIO 2`, `GPIO 8` ve `GPIO 9` boot/strapping pinleri olduğu için devre bağlantıları güvenli pinlere dağıtılmıştır.

| Modül Pini | Bağlandığı Yer | Açıklama |
|---|---|---|
| OLED `VCC` / `GND` | `3V3` / `GND` | `3.3V` ekran beslemesi |
| OLED `SDA` / `SCL` | `GPIO 6` / `GPIO 7` | I2C haberleşme (`400 kHz`) |
| MAX98357A `VIN` / `GND` | Pil `+` (`OUT+` anahtar sonrası) / `GND` | Ses kesintisi ve dip paraziti önlemek için `VIN–GND` arasına kondansatör eklenmesi önerilir |
| MAX98357A `BCLK` / `LRC` / `DIN` | `GPIO 4` / `GPIO 3` / `GPIO 1` | I2S ses veri ve saat hatları (`GAIN` ve `SD` boş) |
| TTP223B `VCC` / `GND` / `I/O` | `3V3` / `GND` / `GPIO 5` | Varsayılan (`A`/`B` lehim köprüleri açık) Active-HIGH modda çalışır |
| Pil `+` / `-` → TP4056 | `B+` / `B-` | Li-Po pil şarj bağlantısı |
| IC-205 Anahtar | `TP4056 OUT+` ile sistem `+` arasına seri | Cihaz kapalıyken bile pil USB-C üzerinden güvenle şarj olmaya devam eder |

---

## Adım Adım Yapım Süreci

İlk fikirden çalışan mini Classic Mac'e kadar adım adım kendi masaüstümden kareler:

### 1. Breadboard Prototipi ve Ses/Ekran Testleri
Tüm modülleri kasa içine almadan önce breadboard üzerinde kurup Yahoo Finance bağlantısını, grafikleri ve 3.7V pil ile ses çıkış kalitesini doğruladım (`VIN–GND` arası kondansatör ve direnç denemeleri bu aşamada yapıldı).

![Breadboard ilk prototip testi](images/01_breadboard_prototip.jpg)

### 2. 3D Baskı Parçaları ve Kasa İçi Yerleşim Provası
Classic Mac kasasını bastıktan sonra OLED ekranı ön çerçeve raylarına, pil, amfi, ESP32-C3 ve TP4056'yı ise alt tabanın dikey kızaklarına oturtup fiziksel boşlukları kontrol ettim.

![3D baskı parçaları ve kasa içi yerleşim provası](images/02_parca_yerlesim_testi.jpg)

![Macintosh Classic II Parça Yerleşim ve Montaj Rehberi](cad/classic_mac_assembly_guide.png)

### 3. Açık Devre Lehimleme ve Kablo Hazırlığı
Tüm bileşenleri breadboard'dan çıkarıp doğrudan birbirine lehimledim. Ancak bu aşamada standart kalın jumper kablolar kullandığım için kasa içine geçerken ciddi bir kablo sıkışması yaşadım:

> **Küçük Ama Çok Önemli Tavsiye:** Kasa (`38.0 × 56.0 × 49.5 mm`) gerçekten oldukça kompakt. Bu yüzden **kabloları sığdırmak biraz zorlayıcı oldu**. Projeyi yapacak arkadaşlara şiddetle **daha kısa kesilmiş ve ince, çok telli esnek (silikonlu) kablo** kullanmalarını tavsiye ederim; montajı katbekat kolaylaştıracaktır.

![Açık devre lehimleme ve kablolama](images/03_kablolama_lehim.jpg)

### 4. Gövde İçi Montaj (TTP223B Tavan & IC-205 Anahtar)
Alt tabandaki bileşenleri yerleştirdikten sonra kırmızı dokunmatik sensörü (`TTP223B`) üst kasanın iç ön tavanına boşluksuz yapıştırdım, sürgü anahtarı arka cebe geçirip kabloları içeri katlayarak kasayı kapattım.

![Classic Mac kasa içi montaj aşaması](images/04_kasa_montaj.jpg)

> 3D baskı dosyaları ve ölçü detayları için [cad/README.md](cad/README.md) sayfasına göz atabilirsiniz.

### 5. Sonuç: Masadaki Mini Macintosh Classic!
Alttan 4 adet M2 vida sıkıldıktan sonra cihaz hazır. Hem pil üzerinde taşınabiliyor hem de arka porttan USB-C ile şarj olabiliyor.

![Çalışan Mini Macintosh Classic Finans Bilgisayarı](images/05_final_classic_mac.jpg)

---

## İlk Kurulum ve Kullanım

1. Cihaz ilk kez açıldığında (veya tavana **10 saniye** basılı tutularak sıfırlandığında) ekranda **`WIFI KURULUM MODU`** açılır.
2. Telefon veya bilgisayardan **`Mini Finans Kurulum`** Wi-Fi ağına bağlanın.
3. Tarayıcıda **`http://192.168.4.1`** adresini açın, **Wi-Fi Ağlarını Listele** butonuyla açılan pencereden ağınızı seçip şifrenizi kaydedin.
4. Cihaz bağlandığında OLED ekranda **`finans.local`** yazar; aynı ağdaki tarayıcınızdan **`http://finans.local`** adresine girerek 3 slotu dilediğiniz gibi özelleştirebilirsiniz.

---

## Derleme ve Karta Yükleme (PlatformIO)

```bash
# Repoyu klonlama
git clone https://github.com/ademkivanc/FinancialComputer.git
cd FinancialComputer

# Derleme
pio run

# ESP32-C3 SuperMini'ye yükleme
pio run -t upload

# Seri port monitörü (115200 baud)
pio device monitor
```

### Türkçe Uyarı Seslerini Değiştirmek İsterseniz
macOS üzerinde [tools/generate_tr_voice.py](tools/generate_tr_voice.py) betiğini düzenleyip çalıştırarak uyarı cümlelerini (`include/voice_clips_tr.h`) yeniden üretebilirsiniz:

```bash
python3 tools/generate_tr_voice.py
```

---

## 3D Kasa Dosyaları

Classic Mac STL/3MF dosyaları ve ayrıntılı montaj kılavuzu için **[cad/README.md](cad/README.md)** klasörüne bakabilirsiniz.

---

## Destek

Projeyi faydalı bulduysanız ve yeni maker projelerine destek olmak isterseniz: [Buy Me a Coffee](https://buymeacoffee.com/ademfiltekl)
