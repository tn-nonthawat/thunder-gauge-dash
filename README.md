# ThunderGauge Dash

จอติดแฮนด์สำหรับกล่อง **Thunder Gauge Lite** (Honda Wave 110i) ใช้จอ CYD ขนาด 2.8 นิ้ว (ESP32-2432S028R) ใส่ไว้ในที่จับมือถือบนรถ กล่องเกจอ่านค่าจาก ECU ทาง K-Line แบบอ่านอย่างเดียว อ่าน GPS แล้วส่งข้อมูลมาที่จอนี้ผ่าน **ESP-NOW** จอจึงไม่ต้องต่อ Wi-Fi และยังใช้ได้ตอนมือถือต่อบลูทูธกับกล่องอยู่

*A handlebar display for the Thunder Gauge Lite box (Honda Wave 110i). English notes are further down.*

**ทุกอย่างอยู่ในหน้านี้หน้าเดียว:** ไฟล์แฟลชจอ ไฟล์แฟลชกล่องเกจ Lite (อยู่ในโฟลเดอร์ [`bin/`](bin/)) ไฟล์ปริ้นเคส (`case/stl/`) วงจรแบต และโค้ดทั้งหมด

| ไฟล์ใน `bin/` | ใช้กับ | วิธีใช้ |
|---|---|---|
| [`thunder-gauge-dash.bin`](bin/thunder-gauge-dash.bin) | จอ CYD | แฟลชผ่าน USB ที่ address `0x0` (หัวข้อ 3) |
| [`thunder-gauge-lite.bin`](bin/thunder-gauge-lite.bin) | กล่องเกจ Lite (ESP32-C3) | แฟลชผ่าน USB ที่ address `0x0` (หัวข้อ 2) |
| [`thunder-gauge-lite-update.bin`](bin/thunder-gauge-lite-update.bin) | กล่องเกจ Lite ที่ใช้รุ่นมี ESP-NOW อยู่แล้ว | อัปไร้สายผ่านหน้า `http://192.168.4.1/update` |

กดชื่อไฟล์ แล้วกดปุ่มดาวน์โหลด (Download raw file) มุมขวาบน

---

## สร้างเอง: ทีละขั้น

### 1. ของที่ต้องมี

| ชิ้น | หมายเหตุ |
|---|---|
| จอ CYD ESP32-2432S028R (2.8") | รุ่น USB ช่องเดียว จอ ILI9341 |
| การ์ด micro-SD | สำหรับแผนที่และไฟล์บันทึกเส้นทาง ขนาดตามพื้นที่แผนที่ที่สร้าง |
| กล่อง Thunder Gauge Lite | ต้องใช้เฟิร์มแวร์เวอร์ชันที่มี ESP-NOW ดูหัวข้อ 2 |
| โมดูล GPS แบบ NMEA 9600 เช่น NEO-6M | ต่อที่กล่องเกจ: GPS TX → ขา GPIO0 ของ C3, VCC, GND |
| เคส (ไม่บังคับ) | ไฟล์ STL อยู่ใน `case/stl/` |
| ชุดแบต (ไม่บังคับ) | แบตลิเธียม 3.7V ขนาด 503450 (ใช้ได้ราว 3 ชม.) หรือ 503048, บอร์ดชาร์จ TP4056 แบบมีวงจรป้องกัน, บอร์ดเพิ่มไฟ 3.7V → 5V, สวิตช์เลื่อน SS12D00, น็อต M3x12 ดูวงจรในหัวข้อ 5 |

### 2. อัปเฟิร์มแวร์กล่องเกจ

กล่องเกจต้องใช้เฟิร์มแวร์ Thunder Gauge Lite รุ่นที่ส่ง ESP-NOW และอ่าน GPS ได้ ไฟล์อยู่ในโฟลเดอร์ `bin/` ของ repo นี้แล้ว

- **ครั้งแรก (หรือกล่องยังเป็น v0.9-beta):** ต่อบอร์ด C3 เข้าคอมด้วยสาย USB แล้วแฟลช `bin/thunder-gauge-lite.bin` ที่ address `0x0` ด้วยวิธีเดียวกับหัวข้อ 3 รุ่นนี้แบ่งหน่วยความจำใหม่ ค่าตั้งเดิมในกล่องจะหาย ต้องตั้งค่าใน `http://192.168.4.1/setup` อีกรอบ
- **กล่องที่มี ESP-NOW อยู่แล้ว:** ต่อ Wi-Fi ของกล่อง เปิด `http://192.168.4.1/update` แล้วเลือก `bin/thunder-gauge-lite-update.bin`

โค้ดของกล่องเกจอยู่ที่โปรเจกต์ Thunder Gauge (github.com/tn-nonthawat/thunder-gauge) ไฟล์ `tg_link_packet.h` ของทั้งสองฝั่งต้องตรงกัน

### 3. แฟลชจอ (ไม่ต้องลง Arduino)

1. ดาวน์โหลด [`bin/thunder-gauge-dash.bin`](bin/thunder-gauge-dash.bin)
2. ต่อจอ CYD เข้าคอมด้วยสาย USB
3. เปิด https://espressif.github.io/esptool-js/ ด้วย Chrome หรือ Edge กด Connect แล้วเลือกพอร์ตของจอ
4. ใส่ Flash Address เป็น `0x0` เลือกไฟล์ `.bin` แล้วกด Program

ถ้าใช้ esptool ในคอม: `esptool.py --chip esp32 write_flash 0x0 thunder-gauge-dash.bin` (กล่องเกจ: `--chip esp32c3` กับ `thunder-gauge-lite.bin`)

**แฟลชจากมือถือ Android (แอป ESPFlash + สาย OTG):** เลือกไฟล์ทีละไฟล์ ติ๊กไว้ไฟล์เดียวที่ address `0x0` ถ้าติ๊ก 2 ไฟล์ที่ `0x0` พร้อมกัน แอปจะขึ้น "Firmware overlap" และไฟล์ `thunder-gauge-lite.bin` เป็นของกล่องเกจ (ESP32-C3) ใช้กับจอ CYD ไม่ได้ ส่วนป้าย "Unknown Format" ที่ขึ้นกับ `thunder-gauge-dash.bin` เป็นเรื่องปกติ (ไฟล์รวมของ ESP32 เริ่มที่ 0x1000 ช่วงต้นไฟล์จึงว่าง) แฟลชได้ตามปกติ

> **จับคู่กับกล่องเกจ:** ถ้าจอได้ยินกล่องเกจแค่ตัวเดียว จะใช้ตัวนั้นเอง ถ้าได้ยินตั้งแต่ 2 ตัวขึ้นไป หน้า PAIR จะเปิดขึ้นมาให้แตะเลือก เปลี่ยนทีหลังได้ที่ SETTINGS › GAUGE › PAIRED ไม่ต้องแก้ชื่อ Wi-Fi ในโค้ดแล้ว

### 4. ทำแผนที่ลงการ์ด SD

แท็บ MAP ใช้แผนที่ถนนซูม 13 และ 14 จากการ์ด SD (ซูม 15 จอขยายจากซูม 14 ให้เอง) แผนที่ทั้งประเทศใหญ่ราว 17 GB เลยไม่ได้แนบมาด้วย ให้สร้างเฉพาะพื้นที่ที่ขี่ด้วยสคริปต์ `tools/make_tiles.py` สคริปต์ดาวน์โหลดข้อมูลถนนจาก OpenStreetMap และข้อมูลความสูงจาก Copernicus เอง

```
pip install -r tools/requirements.txt
python tools/make_tiles.py --bbox 100.40 13.60 100.75 13.95 --zooms 13-14 --name "Bangkok" --out sd_card
```

- `--bbox` = ลองจิจูดต่ำสุด ละติจูดต่ำสุด ลองจิจูดสูงสุด ละติจูดสูงสุด หาได้จาก Google Maps
- Dash ใช้ซูม 13 และ 14 จึงใส่ `--zooms 13-14` ถ้ามีโฟลเดอร์ซูม 15 ในการ์ด จอจะใช้ของจริงแทนการขยาย (ถ้าจะใช้การ์ดเดียวกับ Dragon Radar ด้วย ใส่ช่วงซูมอื่นเพิ่มได้)
- ใส่ `--dry-run` เพื่อดูจำนวนไฟล์และขนาดก่อน
- ทั้งจังหวัดหรือทั้งประเทศ ให้ดาวน์โหลด `thailand-latest.osm.pbf` จาก Geofabrik แล้วใส่ `--roads-pbf thailand-latest.osm.pbf` จะเร็วกว่าดึงทาง Overpass
- เสร็จแล้วคัดลอกโฟลเดอร์ `sd_card/map` ไปไว้ที่ราก (root) ของการ์ด SD

ไม่มีการ์ด SD ก็ใช้ได้ แค่แท็บ MAP จะขึ้นว่าไม่มีแผนที่ และบันทึกเส้นทางไม่ได้

### 5. พิมพ์เคส

| ไฟล์ | ใช้ทำอะไร |
|---|---|
| `CYD_front.stl` | ฝาหน้า |
| `CYD_back.stl` | ฝาหลังแบบลึก ใส่แบต + บอร์ดชาร์จ TP4056 + บูสต์ + สวิตช์ SS12D00 ชาร์จผ่านช่อง USB-C ของ CYD ใช้น็อต M3x12 ขันจากด้านหลัง |
| `CYD_sleeve.stl` | เคสครอบสำหรับที่จับมือถือบนรถ (กว้าง 63 มม.) มีร่องให้แขนจับล็อก |
| `CYD_switch_slider.stl` | ปุ่มเลื่อนครอบสวิตช์เปิดปิด |

PLA หรือ PETG ได้ ไม่ต้องใช้ support ถ้าอยากแก้ขนาด ให้รันสคริปต์ `case/fusion/CYD_Case_v10.py` ใน Autodesk Fusion

**วงจรแบต** (ฝาหลังแบบใส่แบต): สวิตช์อยู่ฝั่ง 5V หลังบอร์ดเพิ่มไฟ ชาร์จผ่าน USB-C ของ CYD **ตอนเสียบชาร์จให้ปิดสวิตช์**

![วงจรแบต](case/wiring_battery.svg)

### 6. Build เอง (ถ้าจะแก้โค้ด)

Arduino IDE หรือ arduino-cli ต้องติดตั้งสองอย่าง:
- ESP32 core 3.x
- ไลบรารี **GFX Library for Arduino** (1.6.x) และ **U8g2**

`sketch.yaml` เลือกบอร์ด `esp32:esp32:esp32` แบบ Huge APP

```
arduino-cli compile -u -p COM? firmware/cyd_gauge_lcd
```

---

## หน้าจอ

| แท็บ | แสดง |
|---|---|
| **RIDE** | แถบรอบโค้ง (แดงตั้งแต่ 9,000) รอบเครื่องตัวใหญ่ ความเร็ว GPS + จำนวนดาวเทียม อุณหภูมิเครื่อง แบต แถบคันเร่งกับหัวฉีด |
| **SENSORS** | TPS % + แรงดันเซนเซอร์ อุณหภูมิ + แรงดันเซนเซอร์ เวลาเปิดหัวฉีด องศาจุดระเบิด O2 (สีบอกบาง/พอดี/หนา) ไบต์ fast-idle |
| **ANALYSIS** | โหมดหัวฉีด (CLOSED / OPEN / CUT) fuel trim ปั๊มน้ำมัน เกียร์ว่าง รหัสปัญหา · **ลบรหัสปัญหา:** มีรหัสขึ้นอยู่ แตะกล่อง DTC CODE (มีคำว่า CLEAR) จอถามยืนยัน (CANCEL / CLEAR) กล่องเกจลบให้เฉพาะตอน**ดับเครื่อง เปิดกุญแจ** แล้วอ่านรหัสใหม่ ถ้ายังเสียอยู่ รหัสจะกลับมา ลบได้แค่รายการรหัสในกล่อง ECU ไม่แตะโปรแกรมหรือแมพ |
| **MAP** | แผนที่ถนน (แตะมาตราส่วนเพื่อซูม 13 / 14 / 15) ตำแหน่ง เส้นทางที่ขี่ ค่า ECU ปุ่ม REC ปุ่ม TRIPS นาฬิกา เลือกได้ 3 แบบใน SETTINGS: PANEL แผนที่ตรงกลางพร้อมการ์ดความเร็วกับรอบ (ค่าเริ่มต้น), SPLIT แผนที่ด้านบน, FULL แผนที่เต็มแท็บ |
| **TRIPS** | กดปุ่ม TRIPS ในหน้า MAP: รายการทริปที่บันทึกไว้ (วันที่ ระยะทาง เวลา ความเร็วสูงสุด) หน้าละ 5 ทริป ปุ่ม UP / DOWN ปุ่ม DEL ลบทริป (ถามยืนยัน YES / NO) แตะทริปเพื่อเปิดรีเพลย์ |
| **รีเพลย์** | เล่นทริปเหมือนวิดีโอในหน้าตาแบบหน้า MAP ค่า ECU (รอบ หัวฉีด องศาไฟ O2 อุณหภูมิ แบต) ขยับตามจริงตลอดทาง ปุ่ม PLAY / PAUSE / AGAIN ความเร็ว x10 / x30 / x60 / x120 แถบเลื่อนเวลา ปุ่ม EXIT |
| **STATS** | แตะกล่อง REPLAY ในหน้า MAP: ตัวเลขสรุปของทริปที่กำลังรีเพลย์ ระยะทาง เวลา ความเร็วสูงสุด และค่าจาก ECU ตลอดทริป |
| **SETTINGS** | แตะโลโก้มุมซ้ายบน: **DISPLAY** ความสว่าง ปรับแสงอัตโนมัติ โหมดกลางคืน คอนทราสต์ หรี่จอ / ปิดจอเมื่อไม่ใช้ · **LOOK** ธีม หน้าตาแท็บ RIDE ตัวเลข การ์ด มุม · **MAP** เลย์เอาต์ MAP การหมุนแผนที่ ซูม บันทึกทริป · **SYSTEM** คาลิเบรตทัชสกรีน โหมดจำลอง รีเซ็ต · **AI** รุ่น AI บุคลิก คีย์ API · **GAUGE** ตั้งค่ากล่องเกจจากจอ (ประหยัดไฟ บลูทูธ Wi-Fi ของเกจ อุณหภูมิชิป รายละเอียดการเชื่อมต่อ จับคู่เกจ) · **ABOUT** เครดิตข้อมูลแผนที่และไลบรารี |
| **ASK AI** | ปุ่มในหน้า ANALYSIS: คุยกับช่าง AI (Gemini ของ Google) เป็นภาษาไทยหรืออังกฤษ ต้องใส่คีย์ Gemini API ของตัวเองและต่อ Wi-Fi (ฮอตสปอตมือถือ) ในหน้า SETTINGS › AI ข้อมูลที่ส่งไป Google มีแค่ตัวเลขของทริปล่าสุด ค่าสดจาก ECU และคำถาม ไม่ส่งตำแหน่ง เส้นทาง ชื่อ หรือวันเวลา |
| **GPS** | แผนภาพดาวเทียมบนท้องฟ้า fix / ดาวเทียม / HDOP / ความสูง / ความเร็ว / สูงสุด / ทิศ / เวลาไทย / พิกัด กราฟความแรงสัญญาณ |
| **LINK** | แตะสถานะที่มุมขวาบน: ช่อง ESP-NOW, MAC ของเกจ, ความแรงสัญญาณ, จำนวนแพ็กเก็ต, ไบต์ดิบจาก ECU, การ์ด SD, หน่วยความจำ |

**สถานะมุมขวาบนของจอ**

| ขึ้นว่า | ความหมาย |
|---|---|
| `ECU` สีเขียว | ได้ข้อมูลจริงจาก ECU |
| `ECU` สีเทา | ได้ยินเกจแล้ว แต่ ECU ยังไม่ตอบ |
| `LINK` สีแดง | ยังไม่ได้ยินเกจ |
| `SIM` สีเหลือง | โหมดจำลองของจอเอง |

**การกด**
- แตะแท็บด้านล่าง = เปลี่ยนหน้า
- แตะปุ่ม REC (หน้า MAP) = เริ่มหรือหยุดบันทึกเส้นทาง
- แตะปุ่ม TRIPS (หน้า MAP) = ดูทริปที่บันทึกไว้และเปิดรีเพลย์
- แตะโลโก้มุมซ้ายบน = เปิด SETTINGS
- แตะสถานะมุมขวาบน = เปิดหน้า LINK
- กดค้างที่จอ 1 วินาที = เปิดหรือปิดโหมดจำลอง ใช้ลองจอได้โดยไม่ต้องมีกล่องเกจ
- ปุ่ม BOOT บนจอ:
  - กดสั้น = เปลี่ยนค่า VCOM เพื่อให้สีดำบนจอ TN ดำขึ้น
  - กดค้าง 1 วินาที = เปลี่ยนความสว่างไฟพื้นหลัง
  - ทั้งสองค่าจะถูกจำไว้

**บันทึกเส้นทาง:** เปิด REC แล้ว เมื่อ GPS จับตำแหน่งได้ จะบันทึกลง `/track/YYYY-MM-DD_HHMM.gpx` ในการ์ด SD (ชื่อไฟล์เป็นเวลาไทย)
- เก็บจุดทุกครั้งที่ขยับเกิน 10 m
- เขียนลงการ์ดทุก 30 วินาที
- เปิดใน Google Earth หรือแอปแผนที่ทั่วไปได้
- ค่าจาก ECU บันทึกคู่กันทุก 1 วินาทีในไฟล์ `.ecu` ชื่อเดียวกัน ใช้ในรีเพลย์ ลบทริปในจอจะลบทั้งสองไฟล์

---

## English notes

- **Hardware**
  - **Screen:** ESP32-2432S028R (CYD)
    - ILI9341 display on HSPI
    - XPT2046 touch, bit-banged
    - micro-SD slot on VSPI
  - **Thunder Gauge Lite box:** ESP32-C3 reads the ECU over K-Line, read only. It needs the firmware with ESP-NOW + GPS support.
  - **GPS module:** NMEA at 9600 baud, TX → C3 GPIO0.
- **Link** (`firmware/cyd_gauge_lcd/tg_link_packet.h`, version 3; the gauge broadcasts on Wi-Fi channel 1):
  - `TglLive`: raw ECU bytes plus GPS speed, position and time, after every ECU reading
  - `TglGps`: satellites, DOP, altitude, once a second
  - `TglDtc`: fault codes, only on request (`TGL_DTC_REQ`)
  - Which gauge: the screen accepts packets only when the name hash matches `GAUGE_SSID`.
  - Must stay identical: the same header is in the Thunder Gauge Lite firmware, and both copies must match.
  - Fallback: `LINK_ESPNOW 0` joins the gauge Wi-Fi and polls `/api/live` instead.
- **Map tiles** (built by `tools/make_tiles.py`):
  - Layout: `/map/meta.txt` + `/map/<z>/<x>/<y>.bin`
  - Each tile is 256×256 bytes. Format 2: bits 7-5 = hillshade, bit 3 = no data, bits 4+2 = road class, bits 1-0 = contours.
  - The Dash reads zooms 13 and 14; zoom 15 is zoom 14 scaled ×2 unless `/map/15` exists.
- **Trips:** `/track/*.gpx` plus `/track/*.ecu` (packed 20-byte records, 1 Hz) for the replay; summaries are cached in `/track_sum.txt`.
- **Prebuilt files** in `bin/`: `thunder-gauge-dash.bin` (CYD, merged, flash at 0x0), `thunder-gauge-lite.bin` (gauge ESP32-C3, merged, 0x0), `thunder-gauge-lite-update.bin` (gauge app image for `/update`).
- The Dash never talks to the ECU itself. The gauge firmware in `bin/` reads the ECU and clears its fault-code list only on the owner's press, engine off and key on: from the phone page, or from the Dash (tap DTC CODE on ANALYSIS, confirm CLEAR; packet `TGL_DTC_CLR`, answer `TglClr`, new types so `TGL_VER` stays 3). Nothing else in the ECU is ever written.
- **Pairing:** with one gauge in range the screen takes it; with two or more it opens PAIR. SETTINGS > GAUGE > PAIRED changes it. Gauge power settings (`TglPow`, `TGL_POW_SET`) are new packet types; `TGL_VER` stays 3.
- **ASK AI** (optional): Gemini over the phone's hotspot, with the user's own API key (kept in NVS only). Sent: ride numbers, live values, the question. Never sent: position, track, names, date and time.

## License

MIT, see `LICENSE`. Map tiles you build contain OpenStreetMap data (© OpenStreetMap contributors, ODbL) and Copernicus DEM GLO-30 data (© DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018, provided under COPERNICUS by the European Union and ESA). Keep these credits when sharing tiles.
