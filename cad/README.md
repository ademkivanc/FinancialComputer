# Macintosh Classic II — 3D Baskı Kasa (`cad/`)

Mini Finans Bilgisayarı için özel olarak tasarlanmış, dar ekran çerçeveli ve derinliği arkaya uzatılmış **Macintosh Classic II** tarzı 3D yazdırılabilir kasa (`38.0 × 56.0 × 49.5 mm`).

![Macintosh Classic II Ön Önizleme](classic_mac_preview.png)
![Macintosh Classic II Arka Önizleme](classic_mac_rear_preview.png)

---

## Parça Yerleşim ve Montaj Rehberi

![Macintosh Classic II Parça Yerleşim Rehberi](classic_mac_assembly_guide.png)

---

## Baskı Dosyaları (`cad/stl_classic_mac/`)

Tüm STL dosyaları su geçirmez (manifold) ve destek (support) gerektirmeyecek şekilde tasarlanmıştır. Dilimleyicinizde tek seferde açmak isterseniz hazır **`mac.3mf`** proje dosyasını da kullanabilirsiniz.

| Dosya | Boyut (`X × Y × Z` mm) | Açıklama |
| --- | --- | --- |
| `01_mac_front_bezel.stl` | `38.0 × 8.5 × 45.0` | Dar çerçeveli CRT ön çerçeve, `0.96"` OLED PCB kızakları & alt rafı, Snow White oluk, 3.5" disket yuvası ve Apple rozet girintisi |
| `02_mac_rear_body.stl` | `38.0 × 49.1 × 45.0` | Arkaya uzatılmış gövde, 45° arka tavan eğimi, taşıma kolu oyuğu, her iki yanda 3 sıralı havalandırma/hoparlör ızgarası, merkezde **IC-205 Slide Switch** yuvası, altta **TP4056 USB-C + LED** ve **ESP32-C3 USB-C** pencereleri |
| `03_mac_bottom_tray.stl` | `38.0 × 52.5 × 12.0` | Önü `3.5 mm` girintili alt taban, `4 × M2` havşalı köşe vida sütunları + `103040` LiPo, `TP4056`, `MAX98357A`, `ESP32-C3` ve `2415` hoparlör dikey kızakları |
| `00_assembled_preview.stl` | Tüm montaj | Baskı için değil, dilimleyicide bütün montajı kontrol etmek içindir |
| `mac.3mf` | Hazır Proje | Parçaların tablaya yerleştirilmiş 3MF dosyası |

---

## İç Donanım Yerleşimi ve Montaj Notları

- **0.96" OLED Ekran (`27.3 × 27.8 mm` PCB):** `01_mac_front_bezel` içindeki yan raylara sürülüp alt rafa oturur. Köşelerden az miktarda sıcak silikonla sabitlenebilir.
- **TTP223B Dokunmatik Buton (`GPIO 5`):** `02_mac_rear_body` iç ön tavanının altına (taşıma kolu oyuğunun önündeki düz `1.8 mm` PLA yüzeye) pad tarafı arada hava boşluğu kalmayacak şekilde ince çift taraflı bant veya sıcak silikonla yapıştırılır. Böylece kasanın üstüne parmağınızla dokunarak ekran değiştirebilirsiniz.
- **IC-205 Slide Switch (`11.5 × 5.9 × 5.0 mm`):** Arka orta duvardaki iç geçme cebe oturur. Anahtarın orta bacağı ile bir kenar bacağını **TP4056 `OUT+`** hattına seri bağlarsanız cihaz kapalıyken de pil USB-C'den şarj olmaya devam eder.
- **103040 3.7V 1200mAh Li-Po Pil (`30 × 40 × 10 mm`):** Alt tabanın ön bölmesinde `40 mm` kenarı yukarı bakacak şekilde dikey durur.
- **TP4056 USB-C Şarj Modülü:** Arka-sol dikey kızakta durur; USB-C girişi ve üstündeki `Ø2.2 mm` şarj LED penceresi doğrudan arka duvardan görünür.
- **MAX98357A Amfi & 2415 Mini Hoparlör:** Amfi arka-orta yuvada, `24 × 15 × 4 mm` hoparlör ise sağ yan 3 sıralı ızgaranın hemen arkasındaki iki dikey klips arasında durur.
- **ESP32-C3 SuperMini:** Arka-sağ dikey kızakta USB-C portu doğrudan arka duvara bakacak şekilde yerleşir.

> **Önemli Kablo Uyarısı:** Kasa boyutları olabildiğince kompakt tutulduğu için iç hacim oldukça dardır. Montaj sırasında kalın tek damarlı jumper kablolar kasayı kapatmayı zorlaştırır; mutlaka **kısa kesilmiş, ince, çok telli esnek (silikon kaplı) kablo** kullanmanız önerilir.

### Baskı Ayarları
- **Katman Yüksekliği:** Ön panel ve CRT çerçeve detayları için `0.16 mm` önerilir (`%15–%20` doluluk yeterlidir).
- **Destek (Support):** Parçalar uygun yüzeyi tablaya oturacak şekilde yerleştirildiğinde destek gerektirmez.
- **Malzeme & Bağlantı:** Retro görünüm için mat krem/bej **PLA+** ve alt kapak için `4 × M2×6–8 mm` havşa başlı vida önerilir.
