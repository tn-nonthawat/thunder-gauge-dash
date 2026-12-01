# =====================================================================
#  CYD Case v10 - สร้างเคส ESP32 CYD 2.8" ใหม่ใน Fusion 360 จากค่าที่วัดจากไฟล์ CYD_CASE_v10.3mf
#
#  วิธีใช้: Fusion 360 > Utilities > Scripts and Add-ins > (+) เลือกโฟลเดอร์นี้ > Run
#  สคริปต์สร้างเอกสารใหม่ มี 2 component: "CYD front" (ฝาหน้า มีช่องจอ) และ "CYD back" (ฝาหลัง)
#  ทั้งสองชิ้นวางในท่าพิมพ์ (ด้านนอกเครื่องคว่ำลงพื้น Z = 0) แบบเดียวกับไฟล์ต้นฉบับ
#
#  แก้ขนาด: เปลี่ยนตัวเลขในหมวด "ขนาด" ด้านล่าง แล้วรันใหม่ (ได้เอกสารใหม่ทุกครั้ง)
#  หรือแก้ใน Fusion ได้ตรงๆ เพราะทุกขั้นเป็น feature ใน timeline (sketch / extrude / fillet)
#  หน่วยทุกค่าเป็นมิลลิเมตร  พิกัด X = ด้านยาว, Y = ด้านสั้น นับจากมุมของแต่ละชิ้น
# =====================================================================
import adsk.core
import adsk.fusion
import traceback

# ---------------- ขนาด (มม.) ----------------
CASE_W = 90.2          # ด้านยาว
CASE_H = 54.2          # ด้านสั้น
CORNER_R = 4.5         # มุมโค้งเมื่อมองจากด้านบน
EDGE_R = 2.0           # ขอบโค้งด้านนอกเครื่อง (ขอบที่ติดพื้นตอนพิมพ์)
SCREW_X = (6.1, 84.1)  # ตำแหน่งน็อต M3 ทั้ง 4 มุม
SCREW_Y = (6.1, 48.1)

# ฝาหน้า
FRONT_H = 6.8          # ความสูงรวม
FRONT_PLATE = 1.0      # ความหนาแผ่นหน้า
# ช่องมองจอ x0, y0, x1, y1  ภาพจริงของจอ (57.6 x 43.2) อยู่ที่ X 20.0-77.6 วัดจากบอร์ดจริงในเคสพิมพ์ลอง
# (ค่าเดิมจากไฟล์ต้นฉบับ 13.3-73.3 บังภาพด้านหนึ่ง 4.3 มม. และเห็นขอบกระจกอีกด้าน 6.7 มม.)
# 2026-11-29 วัดจากรูปจอขาวมีกรอบ (ฝาหน้า v3): ขอบดำ ฝั่ง Y0 1.9, ฝั่ง Y54 1.6, ฝั่ง USB 1.1, ฝั่งบน 1.15 มม.
# ภาพจริงอยู่ราว X 20.3-77.25, Y 6.0-48.6 → ลดช่องเหลือขอบดำราว 0.4 มม. เท่ากันทุกด้าน (เดิม 19.2, 4.1, 78.4, 50.22)
WINDOW = (19.9, 5.6, 77.65, 49.0)
POCKET = (9.6, 1.6, 81.1, 52.6)         # ช่องใส่ตัวจอ (จาก FRONT_PLATE ถึง POCKET_TOP)
POCKET_TOP = 5.0       # ระดับที่บอร์ดวาง
SKIRT_T = 1.0          # ขอบรอบนอกที่ครอบลิ้นของฝาหลัง (ตั้งแต่ POCKET_TOP ถึง FRONT_H)
SKIRT_IN_R = 3.5       # มุมโค้งด้านในของขอบรอบนอก
PILOT_D = 2.6          # รูนำเกลียวในฝาหน้า ให้น็อต M3 ขันเกลียวกินพลาสติก
PILOT_FLOOR = 1.2      # รูนำเกลียวหยุดที่ระดับนี้ เหลือผิวหน้าเคสตันไว้ ไม่เห็นรูจากด้านหน้า
# ช่องเว้าหลบ R21 ที่ปลายบอร์ดฝั่งตรงข้าม USB x0, y0, x1, y1, เริ่มที่ Z
# (เดิม (1.0, 36.1, 9.6, 44.6) อยู่ผิดมุม หมุนกลับ 180° ให้ตรง R21 ที่พิมพ์ลองแล้ว)
FRONT_NOTCH = (CASE_W - 9.6, CASE_H - 44.6, CASE_W - 1.0, CASE_H - 36.1, 3.5)
# เว้าขอบฝาหน้าเหนือช่อง USB ของฝาหลัง (ช่วง Y เดียวกัน) ให้หัวปลั๊กมีที่ ไม่ชนขอบฝาหน้า
# x1 = 2.0 หยุดก่อนขอบบอร์ด (บอร์ดเริ่มราว X 2.1) ตัดจาก Z นี้ขึ้นไปถึงขอบประกบ
FRONT_PORT_NOTCH = (-1.0, 9.5, 2.0, 32.5, 4.0)

# ฝาหลัง
# BAT_EXTRA: ทำฝาหลังลึกขึ้นเพื่อใส่แบต (0 = เคสบางแบบเดิม ไม่มีช่องแบต)
# แบตหนา 5.3 วางบนแผ่นหลัง เหนือแบตเหลือที่ให้ชิ้นส่วนใต้บอร์ด CYD ราว 3.7 มม.
BAT_EXTRA = 4.2
BACK_H = 6.5 + BAT_EXTRA   # ความสูงถึงขอบบนผนัง (ไม่รวมลิ้น)
BACK_PLATE = 1.5       # ความหนาแผ่นหลัง
WALL = 2.0             # ความหนาผนัง
BOSS = 9.5             # เสาน็อตที่มุม: กว้างจากขอบนอกถึงระยะนี้
BOSS_R = 3.0           # มุมโค้งของเสาน็อตด้านที่หันเข้ากลางเคส
# น็อตขันจากด้านหลัง: M3x8 เมื่อ BAT_EXTRA = 0, M3x12 เมื่อ BAT_EXTRA = 4.2 (กินเกลียวในฝาหน้าราว 2 มม.)
HEAD_D, HEAD_DEPTH = 6.0, 2.5            # รูจมหัวน็อตที่ผิวหลังเครื่อง
SHANK_D = 3.4          # รูทะลุเสาน็อต (ต่อจากรูจมหัวถึงบนเสา)
BRIDGE_LAYER = 0.3     # ความหนาชั้นสะพานใต้รูจม (หนากว่าชั้นพิมพ์ 0.2 ให้มีชั้นเต็มตกอยู่ในนั้นเสมอ)
# ช่องที่ผนัง: (x0, y0, x1, y1, เริ่มที่ Z) ส่วนที่ยื่นออกนอกเคสตั้งใจให้ตัดทะลุผนัง
BACK_OPENINGS = [
    # ระดับ Z นับจากขอบบนผนังเดิม จึงบวก BAT_EXTRA ให้ช่องยังอยู่ตรงพอร์ตของบอร์ด
    (13.0, -1.0, 21.0, WALL + 0.5, 2.5 + BAT_EXTRA),          # ผนังด้านยาว Y = 0
    (28.5, -1.0, 37.0, WALL + 0.5, 2.5 + BAT_EXTRA),
    (44.0, -1.0, 58.0, WALL + 0.5, 4.0 + BAT_EXTRA),
    (CASE_W - WALL - 0.5, 9.5, CASE_W + 1.0, 32.5, 2.5 + BAT_EXTRA),   # ผนังด้านสั้นขวา X = max
]
TAB_H = 1.8            # ลิ้นสวมเข้าขอบของฝาหน้า
TAB_IN, TAB_OUT = 1.1, 2.0   # ลิ้นอยู่ระหว่างระยะนี้จากขอบนอก (หนา 0.9 เผื่อช่องว่าง 0.1)
TABS = [  # (x0, y0, x1, y1)
    (9.5, TAB_IN, 13.0, TAB_OUT), (21.0, TAB_IN, 28.5, TAB_OUT),
    (38.08, TAB_IN, 43.08, TAB_OUT), (58.53, TAB_IN, 80.03, TAB_OUT),
    (26.14, CASE_H - TAB_OUT, 61.14, CASE_H - TAB_IN),
    (TAB_IN, 16.5, TAB_OUT, 36.5),
    (CASE_W - TAB_OUT, 33.07, CASE_W - TAB_IN, 43.07),
]
# ปุ่มกดแบบลิ้นยืดหยุ่นบนแผ่นหลัง (น่าจะไว้กดปุ่ม RST/BOOT ของบอร์ด)
BTN_BOX = (10.0, 40.7, 18.0, 48.7)       # กรอบร่องรอบลิ้น
BTN_TONGUES = [(10.67, 13.67), (14.33, 17.33)]   # ช่วง X ของลิ้นแต่ละอัน
BTN_TONGUE_TOP = 48.03                    # ปลายลิ้น (โคนลิ้นอยู่ที่ BTN_BOX y0)
BTN_HINGE = (41.17, 1.2)                  # บานพับบาง: ถึงระยะ Y นี้ ความหนาเหลือ 1.2
BTN_NUB = (45.42, 47.42, 0.7 + BAT_EXTRA)  # ปุ่มนูนใต้ลิ้น: y0, y1, สูง (ยาวขึ้นตามความลึกที่เพิ่ม)
BTN_SKIN = 0.0                            # แผ่นชั้นแรกใต้ร่องรอบลิ้น (กรีดออกหลังพิมพ์) 0 = ร่องทะลุแบบเดิม

# แบต LiPo 29.5 x 48.2 x 5.3 วางแนวนอนกลางเคส มีรางกั้นสองข้างยาว และที่กั้นปลายด้านขวา
# ปลายด้านซ้ายเปิดไว้ให้สายแบตออกไปหา TP4056 (ติดแบตด้วยเทปกาวสองหน้า)
BAT = (22.0, 12.35, 70.2, 41.85)          # x0, y0, x1, y1
BAT_RAIL_GAP, BAT_RAIL_T, BAT_RAIL_H = 0.5, 1.0, 1.5
# TP4056 ชาร์จ USB-C ขนาด 13.5 x 17.4 บอร์ดหนา 0.7 หัว USB ยื่นเลยขอบบอร์ด 1.5
# วางบนแท่นสูง CHG_STAND ชิดผนังด้านซ้าย (X = 0 ฝั่งตรงข้ามพอร์ตของ CYD) หัว USB หันออกนอกเคส
CHG_W, CHG_L, CHG_PCB = 13.5, 17.4, 0.7
CHG_X0 = WALL + 0.2                       # ขอบบอร์ดด้านหัว USB
CHG_Y0 = CASE_H / 2 - CHG_W / 2           # กลางเคส
CHG_STAND = 2.0                           # ยกบอร์ดให้ช่อง USB ไม่กินขอบล่างของเคส
CHG_RAIL_T, CHG_RAIL_H = 1.0, 1.2         # รางข้างบอร์ด (ยึดเพิ่มด้วยกาวร้อน)
USB_C_H = 2.5                             # ความสูงหัว USB-C
PORT_W, PORT_H = 12.5, 7.0                # ช่องที่ผนังให้หัวปลั๊ก USB-C เสียบได้
# สวิตช์เลื่อน SS12D00 (ตัวเดียวกับ Dragon Radar) วัดจากไฟล์ STEP: ตัว 8.5 x 3.5 ลึก 3.0
# ก้านยื่นจากตัว 2.7 เลื่อนได้ช่วง 3.0 ติดที่ผนังด้านยาว Y = max ก้านโผล่นอกเคสราว 1.5
SW_X = 30.0                               # กึ่งกลางสวิตช์ตามแนว X
SW_L, SW_H, SW_D = 8.5, 3.5, 3.0          # ยาว (X), สูง (Z), ลึก (Y ไม่รวมขาและก้าน)
SW_Z0 = BACK_PLATE + 1.0                  # ใต้ตัวสวิตช์ (วางบนฐานสูง 1 มม.)
SW_WALL = 1.2                             # ผนังตรงสวิตช์บางลงเหลือเท่านี้ ก้านจะโผล่ออกมาพอให้นิ้วเลื่อน
# 2026-11-30 ช่อง 4.0 สั้นไป: ก้านกว้าง ~1.5 + ระยะเลื่อน 3.0 = 4.5 ก้านติดขอบช่องก่อนสุดทาง (เคสพิมพ์จริงสวิตช์ติด)
SW_SLOT = (5.4, 2.7)                      # ช่องก้าน: ยาวตามทางเลื่อน x สูง

# ผังแบต v3 (BAT_LAYOUT = 3): ชาร์จผ่าน USB-C ของ CYD (VBUS จากขา D1 เข้า IN+ ของบอร์ดชาร์จ) จึงไม่มีช่องชาร์จที่ผนัง
# - บอร์ดชาร์จถอดหัว USB-C แล้ว (13.3 x 17.5 สูง 2.5) วางบนแผ่นหลังใต้ช่อง USB ของ CYD ที่ปลายล่าง (ใกล้ D1 และ P1)
# - บอร์ดเพิ่มไฟ 5V (20.1 x 24.9 สูง 4.0) วางที่ปลายบน ใต้โมดูล ESP32 (เหลือที่ราว 2 มม.)
# - แบตเลื่อนลง 1 มม. จากผังเดิมให้บอร์ดเพิ่มไฟพอดี  ตำแหน่งชิ้นส่วนใต้บอร์ด CYD วัดจากรูป (±1 มม.)
# ยึดบอร์ดด้วยขอบกั้นรูปตัว L ที่มุม 4 มุม (ด้านข้างเปิดให้สายออก) + เทปกาวสองหน้า
# 0 = ผังเดิม (บอร์ดชาร์จมีหัว USB-C ออกผนังปลายบน)
BAT_LAYOUT = 3
# 2026-11-30 แบตจริง 503450 วัดได้ 50.0 x 33.6 หนา 5.7 (เดิมออกแบบไว้ให้ 503048 48.2 x 29.5 หนา 5.3)
# ยาวเต็มช่องระหว่างบอร์ดเพิ่มไฟกับบอร์ดชาร์จ จึงไม่มีที่กั้นปลาย ใช้ร่องลึกกับรางข้างยึดแทน
BAT_V3 = (23.0, 10.3, 73.0, 43.9)         # แบต x0, y0, x1, y1 (สายแบตออกปลาย X สูง ไปหาบอร์ดชาร์จ)
BAT_POCKET_D = 0.8   # ร่องใต้แบตลึกกว่าบอร์ดอื่น (แผ่นหลังเหลือ 0.7) แบตหนาขึ้น 0.4 แต่ผิวบนแบตอยู่ระดับเดิม
CHG_BOX = (74.3, 10.85, 87.6, 28.35)      # บอร์ดชาร์จ 13.3 (X) x 17.5 (Y)
BOOST_BOX = (2.4, 14.0, 22.5, 38.9)      # บอร์ดเพิ่มไฟ 20.1 (X) x 24.9 (Y)
CORNER_T, CORNER_L, CORNER_H, CORNER_C = 1.0, 3.0, 1.2, 0.2   # ขอบกั้นมุม: หนา, ยาวแต่ละขา, สูง, ช่องว่างรอบบอร์ด
POCKET_D = 0.4     # ร่องตื้นที่แผ่นหลังตามรูปบอร์ดแต่ละตัว (แบต, บอร์ดชาร์จ, บอร์ดเพิ่มไฟ) บอกตำแหน่งวาง  แผ่นหลังเหลือ 1.1  0 = ไม่มี

# สันจับด้านข้างสำหรับที่จับมือถือบนรถ: แขนจับหุบสุดกว้าง 58.4 เคสกว้างแค่ 54.2 จึงจับไม่ติด
# เพิ่มสันที่ผนังด้านยาวทั้งสองฝั่งของฝาหลัง ให้กว้างรวม CASE_H + 2*GRIP_W = 63.0 แขนต้องถ่างออกและบีบแน่น
# สันเว้นช่วงที่มีช่องพอร์ตและสวิตช์ (0 = ไม่มีสัน)
GRIP_W = 4.4
GRIP_X = (6.0, CASE_W - 6.0)
GRIP_GAP = 0.5         # เว้นห่างจากขอบช่องพอร์ต/สวิตช์
GRIP_CHAMFER = 1.0     # ลบมุมปลายสันและขอบนอก

BACK_OFFSET_Y = -64.0  # วางฝาหลังไว้ใต้ฝาหน้าแบบในถาดพิมพ์

# เคสครอบ (สีส้ม): ถาดสวมตัวเครื่องที่ประกอบแล้ว ใช้กับฝาหลังรุ่นที่ไม่มีสันจับ (GRIP_W = 0)
# ทำให้กว้างรวม SLEEVE_OUT_W ให้แขนที่จับมือถือ (หุบสุด 58.4) ถ่างออกแล้วบีบไว้
# พิมพ์คว่ำแผ่นหลังลงพื้น พิกัด X, Y เดียวกับฝาหลัง Z = 0 คือผิวนอกแผ่นหลังของเคสครอบ
SLEEVE_CL = 0.1        # ช่องว่างรอบตัวเครื่อง (แน่นแบบบีบ ไม่มีขอเกี่ยว/ขอบมุมล็อกแล้ว; เดิม 0.25)
SLEEVE_PLATE = 1.2     # แผ่นหลัง
SLEEVE_END = 1.8       # ผนังด้านสั้น (บางพอให้งอตอนดันเครื่องผ่านขอบล็อก)
SLEEVE_OUT_W = 63.0    # กว้างรวมด้านที่แขนจับ
SLEEVE_R = 6.0         # มุมโค้งด้านนอก
SLEEVE_EDGE_R = 1.5    # ขอบโค้งรอบแผ่นหลัง
SLEEVE_LIP = (0.0, 0.0, 0.3, 0.4)    # ขอบล็อกเต็มผนังด้านสั้น (เลิกใช้ ขอเกี่ยว 4 มุมแทน): ยื่นขั้นแรก, ขั้นสอง, สูงขั้นแรก, สูงขั้นสอง
# ขอเกี่ยวล็อกเล็ก 4 มุม ที่ผนังด้านสั้น: (ฝั่ง -1 = X 0 / +1 = X max, ช่วง Y ของลิ้น)
# ลิ้นแยกจากผนังด้วยร่อง 2 ข้าง บางลงเหลือ SLEEVE_HOOK_T ให้งอได้ หัวขอเกี่ยวงุ้มข้ามขอบหน้าจอ SLEEVE_HOOK_REACH
# ฝั่ง X max มุมล่างชิดช่อง USB: ช่องนั้นเป็นร่องอีกข้างของลิ้นอยู่แล้ว
SLEEVE_HOOKS = []   # เลิกใช้: เปลี่ยนเป็นขอบบางที่มุม (SLEEVE_CORNER_LIP) ตัวอย่างเดิม [(-1, 5.0, 10.0), (-1, 44.2, 49.2), (1, 4.8, 8.3), (1, 44.2, 49.2)]
# ขอบบางที่มุมทั้งสี่ งุ้มข้ามขอบหน้าจอ ยึดตัวเครื่องไว้: (ยื่นเข้าจากผนังด้านใน, หนา, ยาวจากมุมตามแต่ละด้าน)
# ใส่เครื่อง: สอดปลายด้านหนึ่งเข้าใต้ขอบมุมสองอันก่อน แล้วกดปลายอีกด้านลง ผนังจะงอให้ผ่าน
SLEEVE_CORNER_LIP = None   # เลิกใช้: ยึดด้วยความแน่น SLEEVE_CL แทน (เดิม (1.2, 0.8, 10.0))
SLEEVE_TOP_DROP = 1.2      # ผนังต่ำกว่าหน้าจอเท่านี้: เคสครอบบางลง 2 มม. จากรุ่นขอบมุม (15.3 -> 13.3)
SLEEVE_HOOK_SLOT = 0.8     # ร่องข้างลิ้น
SLEEVE_HOOK_Z0 = 2.0       # ร่องเริ่มที่ระดับนี้ (ลิ้นยาวราว 12.5 มม.)
SLEEVE_HOOK_T = 1.2        # ความหนาลิ้น
SLEEVE_HOOK_REACH = 1.4    # หัวขอเกี่ยวยื่นเข้าจากผนังด้านใน (เลยขอบตัวเครื่องราว 1.15)
SLEEVE_HOOK_H = 1.4        # ความหนาหัวขอเกี่ยวเหนือหน้าจอ
SLEEVE_OPEN_PAD = 1.0  # ขยายช่องพอร์ตกว้างกว่าช่องของฝาหลังข้างละเท่านี้
SLEEVE_OFFSET_Y = -134.0
# ช่องสวิตช์ที่ผนังเคสครอบ: ยาวตาม X, ช่วง Z (นับจากผิวนอกแผ่นหลังของฝาหลัง ก้านอยู่ราว Z 3.2-5.3)
# 2026-11-30 ช่องเดิมปิดด้านบน (Z ถึง 7.0) + SLEEVE_CL 0.1: ก้านยื่น ~1.5 ชนผนังตอนดันเครื่องลง และเหลือที่เหนือก้านแค่ ~0.45 -> สวิตช์ติด
# เปลี่ยนเป็นร่องเปิดถึงขอบบน (z1 = None) ก้านเลื่อนลงตามร่องได้ตอนใส่เครื่อง
SLEEVE_SW_WIN = None   # เดิม (14.0, 1.8, None): ใส่เคสแล้วนิ้วเข้าไปไม่ถึงก้าน -> ใช้ปุ่มเลื่อน SLEEVE_SLIDER แทน
# ปุ่มเลื่อนสวิตช์ (2026-11-30): ชิ้นแยกพิมพ์เอง ฝังอยู่ในผนังด้านยาว Y = max ของเคสครอบ หน้าปุ่มเสมอผิวนอก
# ด้านในเป็นแผ่นปีก (flange) อยู่ในร่องที่ผนังด้านใน มีร่องรูปตัว U เปิดด้านบน คร่อมก้านสวิตช์ ด้านนอกเป็นแกนกดที่โผล่ช่องผนัง
# ใส่ปุ่มจากด้านในก่อนใส่เครื่อง (แกนเข้าช่อง ปีกลงร่อง) ตัวเครื่องดันไว้ไม่ให้หลุด
# ก้านสวิตช์ลงมาตามร่องแนวตั้งที่ผนังด้านในตอนใส่เครื่อง แล้วเข้าร่อง U ของปุ่ม (ให้ปุ่มอยู่ฝั่งเดียวกับสวิตช์ก่อนใส่)
# (ปีก X, ปีก Z, ปีกหนา Y, แกน X, แกน Z, ระยะเลื่อน, ร่องก้าน X, ช่องว่าง)
SLEEVE_SLIDER = dict(fx=12.0, fz=7.5, ft=1.5, sx=6.0, sz=4.0, travel=3.7, nx=2.2, cl=0.2, channel=False)
SLIDER_OFFSET_Y = -200.0
# 2026-11-30 วัดบนแฮนด์: แขนที่จับมือถือ (สูง 27.4) จับที่ระยะ 20.6-22 มม. จากปลายบนของเคสครอบ = X ราว 20-48
# ตรงนั้นผนังด้านยาว Y = 0 ถูกเจาะช่องพอร์ตตัดถึงขอบบน (X 12-22, 27.5-38, 43-59) เหลือเนื้อผนังเต็มความสูงแค่ 2 ท่อน กว้างท่อนละ 5 มม.
# แขนเลยกดไม่โดนผนัง จับไม่อยู่  รุ่นแบตไม่มีสายออกทางช่อง JST แล้ว จึงปิดช่องที่ผนังด้านยาวของเคสครอบ
# เหลือแค่ช่องที่ระบุใน SLEEVE_LONG_PORTS แบบหน้าต่าง (ไม่ตัดถึงขอบบน มีขอบบนเต็มให้แขนกด)  None = ตัดทุกช่องถึงขอบบนแบบเดิม
SLEEVE_LONG_PORTS = [(13.0, 21.0), (28.5, 37.0), (44.0, 58.0)]   # ช่อง JST (GPIO) สองช่อง + ช่องกว้าง 14 (เดาว่าการ์ด SD) เป็นหน้าต่างทั้งหมด
# ร่องให้ปลายแขนที่จับมือถือลงไปล็อก (ผู้ใช้วัดจากชิ้นที่พิมพ์ 2026-11-30): ขั้นเปิดด้านบนที่ผิวนอกผนังด้านยาว
# (ด้าน, เริ่มห่างจากปลายนอกด้าน X = 0, ยาว)  ด้าน +1 = Y max (ด้านสวิตช์), -1 = Y = 0 (ด้านช่อง GPIO)
SLEEVE_ARM_GROOVES = [(+1, 19.8, 36.3), (-1, 20.8, 26.2)]
SLEEVE_ARM_GROOVE_D = 2.0   # ลึกเข้าไปในผนัง (ผนังหนา 4.2; เดิม 2.5 ลึกไป)
SLEEVE_ARM_GROOVE_H = 3.3   # สูงลงมาจากขอบบน
SLEEVE_PORT_WIN_TOP = 1.0             # หน้าต่างสูงเลยขอบบนของฝาหลังไปเท่านี้   # ชิ้นปุ่มวางไว้ตรงนี้ในถาดพิมพ์
# เจาะแผ่นหลังของเคสครอบให้โล่ง ลดน้ำหนัก เหลือขอบรองตัวเครื่องรอบๆ (x0, y0, x1, y1, มุมโค้ง)
# ครอบช่องลิ้นกดปุ่ม BOOT/RST ไปด้วยในตัว  None = แผ่นหลังเต็มแบบเดิม
SLEEVE_WINDOW = (8.0, 7.0, 81.2, 50.0, 4.0)   # ขยายด้านบนให้พ้นร่องลิ้นกดปุ่ม (BTN_BOX ถึง Y 48.7)

# หัว GPS ที่ปลายบนของเคสครอบ (ด้าน X = 0 ฝั่งช่อง JST, ตอนใส่บนแฮนด์อยู่ด้านบน)  GPS_HEAD = False = ปลายบางแบบเดิม
# ผนังด้านสั้นหนาขึ้นเป็นหัวเต็มความกว้าง มีช่องเปิดหันเข้าหาตัวเครื่อง: บอร์ด ATGM336H (15.8 x 13, ชิปหันขึ้นฟ้า)
# กับเสาเซรามิก (18.7 x 5.9 x 4.4, หน้าสีเงินแนบผนังนอก) สายเสาที่เหลือขดไว้ด้านหลัง แล้วดันตัวเครื่องลง
# ผนังตัวเครื่องจะปิดช่องไว้  สาย VCC/GND/TX เดินในร่องผนังด้านยาว Y = 0 ไปถึงช่อง JST
# (CN1 = 3.3V, GND, IO27) ซึ่งเป็นช่องที่ 1 หรือ 2 ร่องยาวถึงช่องที่ 2 จึงใช้ได้ทั้งสองแบบ
# ล็อกบอร์ด: ขอบ PCB ฝั่งขาสาย (Y ต่ำ) สอดเข้าร่องตายตัวก่อน แล้วกดอีกฝั่งลงให้คลิปงอแล้วดีดล็อกหลัง PCB
# เสา: ช่องพอดีตามยาว (กดแน่น) + เทปกาวสองหน้า
GPS_HEAD = False            # เลิกใช้: ย้ายบอร์ด GPS เข้าไปในฝาหลัง (GPS_BACK) แทน
GPS_IN = 6.0                 # ช่องลึก (X): ชิป ~2.4 + PCB <= 1.0 + สายเสาขดด้านหลัง
GPS_WALL = 1.2               # ผนังนอกด้านบน (ด้านที่หันขึ้นฟ้า)
GPS_Y0 = 4.5                 # ช่องเริ่มที่ Y นี้ (ความยาวคำนวณจากชิ้นที่วางเรียงกัน)
GPS_FLOOR = 0.6              # พื้นใต้ช่อง (บอร์ดกว้าง 13 ตั้งตามความหนาเครื่อง)
GPS_CAV_H = 13.4             # ความสูงช่อง (Z) บอร์ด 13 + เผื่อ
GPS_CAP = 0.6                # หลังคาช่อง (พิมพ์เป็นสะพานตามแนว Y) หัวจึงสูงกว่าขอบเคสครอบ เสมอหน้าจอพอดี
GPS_PCB = (15.8, 13.0)       # PCB ยาว (Y) x กว้าง (Z)
GPS_CHIP_H = 2.6             # ระยะจากผนังนอกถึงหน้า PCB (ชิป + ฝาโลหะ ~2.4)
GPS_PCB_T = 1.1              # ร่องรับ PCB (PCB หนา 0.6-1.0)
GPS_GRIP = 0.8               # ขอบ PCB ที่ร่อง/คลิปจับ
GPS_CLIP_T = 0.8             # คลิปบางเท่านี้ งอตามแนว Y
GPS_CLIP_Z1 = 10.0           # คลิปและที่รองสูงถึงตรงนี้ เหนือขึ้นไปเว้นให้สายเสาข้ามไปหาเสา
GPS_ANT = (18.7, 4.4)        # เสา ยาว (Y) x หนา (X)
GPS_WIRE_Z = (8.0, 11.0)     # ร่องสาย: ช่วง Z (จากผิวนอกแผ่นหลังของเคสครอบ) อยู่เหนือร่องล็อก PCB
GPS_WIRE_D = 2.6             # ร่องลึกเข้าไปในผนังด้านยาว
GPS_WIRE_X1 = 38.0           # ร่องยาวถึงตรงนี้ (เลยช่อง JST ที่ 2)

# บอร์ด GPS ATGM336H ในฝาหลัง: วางนอนบนแผ่นหลัง ชิปหันเข้าหาบอร์ด CYD เลื่อนเข้ารางสองข้างจากฝั่ง X ต่ำ (ฝั่งขาสาย)
# จนชนที่กั้นปลาย  ตำแหน่งเป็นพื้นที่โล่งกลางหลังบอร์ด CYD (ใต้โลโก้ Pb / ข้างช่อง SD มีแต่ตัวต้านทาน SMD เตี้ยๆ)
# ห่างเสา Wi-Fi ของโมดูล ESP32 (ขอบบน X = 0) ราว 40 มม.  ระยะถึงหลังบอร์ด CYD 6.7: PCB 1.0 + ชิป 2.4 จึงเหลือที่ ~2.8
# ใช้กับฝาหลังแบบบาง (BAT_EXTRA = 0)  None = ไม่มีราง
GPS_BACK = (42.0, 22.0)      # มุมบอร์ด x0 (ฝั่งขาสาย), y0  บอร์ด 15.8 ตาม X x 13 ตาม Y
GPS_BACK_PCB = (15.8, 13.0)
GPS_BACK_SLOT = 1.2          # ร่องรับ PCB สูง (PCB หนา 0.6-1.0)
GPS_BACK_LIP = (0.8, 0.8)    # ขอบรางที่ทับ PCB: ยื่นเข้า, หนา
GPS_BACK_RAIL = 1.6          # ผนังรางด้านนอก
# เสาเซรามิก: ตั้งตะแคงเหนือบอร์ด GPS (ฝั่งขอบบน) หน้าสีเงินหันไปทางขอบบนของเครื่อง (ฟ้า ตอนอยู่บนแฮนด์)
# ตรงนั้นหลังบอร์ด CYD มีแค่ลาย U4 ที่ว่าง  เสาสูง 5.9 เกินที่ว่าง จึงเจาะแผ่นหลังลงเป็นหลุมให้เหลือพื้นบาง
# (x หน้าเสา, y0), ขนาด: หนา X (เซรามิก 4.4 + ฝาโลหะหลัง 1.7), ยาว Y, สูง Z
GPS_ANT_BACK = (34.0, 20.0)
GPS_ANT_SIZE = (6.1, 18.7, 5.9)
GPS_ANT_FLOOR = 0.6          # พื้นหลุมใต้เสา: เสาสูงถึง 6.5 หลังบอร์ด CYD อยู่ที่ 6.7
GPS_ANT_WALL = (1.2, 3.0)    # ผนังกั้นหน้า/หลังเสา: หนา, สูงจากแผ่นหลัง (ผนังหลังมีช่องกลางให้สายเสาออก)

# ---------------------------------------------------------------------
MM = 0.1   # หน่วยภายในของ Fusion API คือเซนติเมตร
app = adsk.core.Application.get()
ui = app.userInterface


def P(x, y, z=0.0):
    return adsk.core.Point3D.create(x * MM, y * MM, z * MM)


def val(mm):
    return adsk.core.ValueInput.createByReal(mm * MM)


class Part:
    def __init__(self, root, name, offset_y=0.0):
        m = adsk.core.Matrix3D.create()
        m.translation = adsk.core.Vector3D.create(0, offset_y * MM, 0)
        self.occ = root.occurrences.addNewComponent(m)
        self.comp = self.occ.component
        self.comp.name = name
        self.body = None
        self.planes = {}

    # ระนาบขนานพื้นที่ความสูง z
    def plane(self, z):
        if abs(z) < 1e-9:
            return self.comp.xYConstructionPlane
        key = round(z, 4)
        if key not in self.planes:
            pin = self.comp.constructionPlanes.createInput()
            pin.setByOffset(self.comp.xYConstructionPlane, val(z))
            pl = self.comp.constructionPlanes.add(pin)
            pl.name = 'Z %.2f' % z
            pl.isLightBulbOn = False
            self.planes[key] = pl
        return self.planes[key]

    def sketch(self, z, name):
        sk = self.comp.sketches.add(self.plane(z))
        sk.name = name
        return sk

    @staticmethod
    def rect(sk, x0, y0, x1, y1):
        sk.sketchCurves.sketchLines.addTwoPointRectangle(P(x0, y0), P(x1, y1))

    @staticmethod
    def rounded_rect(sk, x0, y0, x1, y1, r):
        # สี่เหลี่ยมมุมโค้งในสเก็ตช์เลย (ไม่ใช่ fillet ทีหลัง) วาดทวนเข็มนาฬิกา: มุมโค้งก่อน แล้วต่อด้วยเส้นตรง
        arcs = sk.sketchCurves.sketchArcs
        half_pi = 1.5707963267948966
        corners = [((x0 + r, y0 + r), (x0, y0 + r)), ((x1 - r, y0 + r), (x1 - r, y0)),
                   ((x1 - r, y1 - r), (x1, y1 - r)), ((x0 + r, y1 - r), (x0 + r, y1))]
        made = [arcs.addByCenterStartSweep(P(*c), P(*s), half_pi) for c, s in corners]
        lines = sk.sketchCurves.sketchLines
        for i in range(4):
            lines.addByTwoPoints(made[i].endSketchPoint, made[(i + 1) % 4].startSketchPoint)

    @staticmethod
    def polygon(sk, pts):
        lines = sk.sketchCurves.sketchLines
        first = prev = None
        for i, (x, y) in enumerate(pts):
            nx, ny = pts[(i + 1) % len(pts)]
            start = prev.endSketchPoint if prev else P(x, y)
            end = first.startSketchPoint if i == len(pts) - 1 else P(nx, ny)
            prev = lines.addByTwoPoints(start, end)   # ต่อปลายเส้นเข้าด้วยกัน ให้เป็นรูปปิด
            if first is None:
                first = prev

    @staticmethod
    def circle(sk, cx, cy, d):
        sk.sketchCurves.sketchCircles.addByCenterRadius(P(cx, cy), d / 2 * MM)

    def extrude(self, sk, height, op, name, profiles=None):
        coll = adsk.core.ObjectCollection.create()
        for p in (profiles if profiles is not None else sk.profiles):
            coll.add(p)
        ext = self.comp.features.extrudeFeatures
        inp = ext.createInput(coll, op)
        inp.setDistanceExtent(False, val(height))
        if self.body is not None and op != adsk.fusion.FeatureOperations.NewBodyFeatureOperation:
            inp.participantBodies = [self.body]
        f = ext.add(inp)
        f.name = name
        if self.body is None:
            self.body = f.bodies.item(0)
            self.body.name = self.comp.name
        return f

    def cut(self, z, height, name, rects=(), circles=()):
        sk = self.sketch(z, name)
        for r in rects:
            self.rect(sk, *r)
        for c in circles:
            self.circle(sk, *c)
        return self.extrude(sk, height, adsk.fusion.FeatureOperations.CutFeatureOperation, name)

    def join(self, z, height, name, rects=()):
        sk = self.sketch(z, name)
        for r in rects:
            self.rect(sk, *r)
        return self.extrude(sk, height, adsk.fusion.FeatureOperations.JoinFeatureOperation, name)

    # ---- เลือกขอบสำหรับ fillet ----
    def vertical_edges(self, xy, z_min=-1e9, z_max=1e9):
        coll = adsk.core.ObjectCollection.create()
        for e in self.body.edges:
            a, b = e.startVertex.geometry, e.endVertex.geometry
            if abs(a.x - b.x) > 1e-5 or abs(a.y - b.y) > 1e-5 or abs(a.z - b.z) < 1e-5:
                continue
            zlo, zhi = min(a.z, b.z) / MM, max(a.z, b.z) / MM
            if zlo < z_min - 0.01 or zhi > z_max + 0.01:
                continue
            for x, y in xy:
                if abs(a.x / MM - x) < 0.01 and abs(a.y / MM - y) < 0.01:
                    coll.add(e)
                    break
        return coll

    def bottom_outer_edges(self):
        coll = adsk.core.ObjectCollection.create()
        for f in self.body.faces:
            if f.geometry.surfaceType != adsk.core.SurfaceTypes.PlaneSurfaceType:
                continue
            bb = f.boundingBox
            if abs(bb.minPoint.z) > 1e-5 or abs(bb.maxPoint.z) > 1e-5:
                continue
            for lp in f.loops:
                if lp.isOuter:
                    for e in lp.edges:
                        coll.add(e)
        return coll

    def fillet(self, edges, radius, name):
        if edges.count == 0:
            raise RuntimeError('fillet "%s": no edges found' % name)
        fl = self.comp.features.filletFeatures
        inp = fl.createInput()
        try:
            inp.edgeSetInputs.addConstantRadiusEdgeSet(edges, val(radius), True)
        except AttributeError:   # Fusion รุ่นเก่า
            inp.addConstantRadiusEdgeSet(edges, val(radius), True)
        f = fl.add(inp)
        f.name = name
        return f


def outer_shell(part, height):
    sk = part.sketch(0, 'Outline')
    part.rect(sk, 0, 0, CASE_W, CASE_H)
    part.extrude(sk, height, adsk.fusion.FeatureOperations.NewBodyFeatureOperation, 'Body')
    corners = [(x, y) for x in (0, CASE_W) for y in (0, CASE_H)]
    part.fillet(part.vertical_edges(corners), CORNER_R, 'Corner radius')
    part.fillet(part.bottom_outer_edges(), EDGE_R, 'Outer edge round')


def counterbore(part, screws, top):
    # รูจมหัวน็อตจากผิวที่ติดพื้น (Z = 0) แล้วต่อด้วยรูทะลุถึง top
    # ชั้นสะพานใต้รูจม: ชิ้นพิมพ์คว่ำ ขอบรูจมเป็นวงแหวนลอยกลางอากาศ เส้นจะย้อยเป็นรอย
    # ชั้นแรกเหลือร่องกว้างเท่ารูทะลุ (เส้นพาดข้ามรูจมได้เป็นสะพาน) ชั้นที่สองเหลือสี่เหลี่ยมจัตุรัส
    # แล้วจึงเป็นรูกลม ทุกชั้นมีของรองรับ ไม่ต้องใช้ซัพพอร์ต
    part.cut(0, HEAD_DEPTH, 'Screw head counterbore', circles=[(x, y, HEAD_D) for x, y in screws])
    s = SHANK_D / 2
    slot_h = (HEAD_D * HEAD_D / 4 - s * s) ** 0.5   # ร่องอยู่ในวงรูจมพอดี
    z = HEAD_DEPTH
    part.cut(z, BRIDGE_LAYER, 'Screw bridge 1', rects=[(x - s, y - slot_h, x + s, y + slot_h) for x, y in screws])
    z += BRIDGE_LAYER
    part.cut(z, BRIDGE_LAYER, 'Screw bridge 2', rects=[(x - s, y - s, x + s, y + s) for x, y in screws])
    z += BRIDGE_LAYER
    part.cut(z, top - z, 'Screw clearance', circles=[(x, y, SHANK_D) for x, y in screws])


def build_front(root):
    f = Part(root, 'CYD front')
    outer_shell(f, FRONT_H)
    # ขอบรอบนอก: เจาะด้านในส่วนบนออก เหลือผนังหนา SKIRT_T
    # ต้องเป็นมุมโค้งตั้งแต่ในสเก็ตช์ ถ้าใช้สี่เหลี่ยมมุมฉาก มุมจะทะลุผนังด้านนอกที่โค้ง CORNER_R
    sk = f.sketch(POCKET_TOP, 'Skirt recess')
    f.rounded_rect(sk, SKIRT_T, SKIRT_T, CASE_W - SKIRT_T, CASE_H - SKIRT_T, SKIRT_IN_R)
    f.extrude(sk, FRONT_H - POCKET_TOP, adsk.fusion.FeatureOperations.CutFeatureOperation, 'Skirt recess')
    f.cut(FRONT_PLATE, POCKET_TOP - FRONT_PLATE, 'Display pocket', rects=[POCKET])
    f.cut(0, FRONT_PLATE, 'Screen window', rects=[WINDOW])
    n = FRONT_NOTCH
    f.cut(n[4], POCKET_TOP - n[4], 'Left wall notch', rects=[n[:4]])
    n = FRONT_PORT_NOTCH
    f.cut(n[4], FRONT_H - n[4] + 0.5, 'USB port notch', rects=[n[:4]])
    # น็อตขันจากด้านหลัง: ฝาหน้ามีแค่รูนำเกลียวแบบตัน ไม่ทะลุหน้าเคส หัวน็อตจึงไม่โผล่ด้านหน้า
    f.cut(PILOT_FLOOR, POCKET_TOP - PILOT_FLOOR, 'Screw pilot holes',
          circles=[(x, y, PILOT_D) for x in SCREW_X for y in SCREW_Y])
    return f


def build_back(root):
    b = Part(root, 'CYD back', BACK_OFFSET_Y)
    outer_shell(b, BACK_H)
    depth = BACK_H - BACK_PLATE
    b.cut(BACK_PLATE, depth, 'Cavity', rects=[(WALL, WALL, CASE_W - WALL, CASE_H - WALL)])
    xs = [(WALL, BOSS), (CASE_W - BOSS, CASE_W - WALL)]
    ys = [(WALL, BOSS), (CASE_H - BOSS, CASE_H - WALL)]
    b.join(BACK_PLATE, depth, 'Screw bosses', rects=[(x[0], y[0], x[1], y[1]) for x in xs for y in ys])
    inner = [(BOSS if x[0] == WALL else CASE_W - BOSS, BOSS if y[0] == WALL else CASE_H - BOSS) for x in xs for y in ys]
    b.fillet(b.vertical_edges(inner, BACK_PLATE, BACK_H), BOSS_R, 'Boss inner corners')
    counterbore(b, [(x, y) for x in SCREW_X for y in SCREW_Y], BACK_H)
    for i, o in enumerate(BACK_OPENINGS):
        b.cut(o[4], BACK_H - o[4] + 0.5, 'Wall opening %d' % (i + 1), rects=[o[:4]])
    b.join(BACK_H, TAB_H, 'Locating tabs', rects=TABS)

    # ปุ่มกดแบบลิ้น: ร่องรอบลิ้นสองอัน ทะลุแผ่นหลัง วาดเป็นเส้นปิดเส้นเดียว (กรอบลบลิ้น)
    # ร่องไม่ทะลุผิวนอก เหลือแผ่นบาง BTN_SKIN ชั้นแรกยึดลิ้นไว้กับแผ่นหลัง ลิ้นจะไม่ยกหลุดจากฐานพิมพ์
    # พิมพ์เสร็จแล้วใช้คัตเตอร์กรีดตามร่องจากด้านใน ลิ้นจะกดได้เหมือนเดิม
    sk = b.sketch(BTN_SKIN, 'Button slots')
    bx = BTN_BOX
    pts = [(bx[0], bx[1]), (bx[0], bx[3]), (bx[2], bx[3]), (bx[2], bx[1])]
    for x0, x1 in reversed(BTN_TONGUES):   # เดินจากขวาไปซ้ายตามขอบล่าง อ้อมขึ้นรอบลิ้นแต่ละอัน
        pts += [(x1, bx[1]), (x1, BTN_TONGUE_TOP), (x0, BTN_TONGUE_TOP), (x0, bx[1])]
    b.polygon(sk, pts)
    b.extrude(sk, BACK_PLATE - BTN_SKIN, adsk.fusion.FeatureOperations.CutFeatureOperation, 'Button slots')
    hy, ht = BTN_HINGE
    b.cut(ht, BACK_PLATE - ht, 'Button hinge thinning', rects=[(x0, bx[1], x1, hy) for x0, x1 in BTN_TONGUES])
    ny0, ny1, nh = BTN_NUB
    b.join(BACK_PLATE, nh, 'Button nubs', rects=[(x0, ny0, x1, ny1) for x0, x1 in BTN_TONGUES])
    if BAT_EXTRA > 0:
        battery_bay(b)
    elif GPS_BACK:
        gps_back_slot(b)
    if GRIP_W > 0:
        grip_ribs(b)
    return b


def gps_back_slot(b):
    # two rails along X: each an outer wall with a lip over the PCB edge, the PCB slides in under the lips from
    # the low-X end (pins and wires stay outside the rails) until it hits the end stop
    x0, y0 = GPS_BACK
    L, W = GPS_BACK_PCB
    x1, y1 = x0 + L, y0 + W
    sh, (lr, lt), rw = GPS_BACK_SLOT, GPS_BACK_LIP, GPS_BACK_RAIL
    h = sh + lt
    c = 0.15                                           # clearance around the PCB
    b.join(BACK_PLATE, h, 'GPS rails', rects=[
        (x0, y0 - c - rw, x1 + c, y0 + lr),            # rail at Y low
        (x0, y1 - lr, x1 + c, y1 + c + rw),            # rail at Y high
        (x1 + c, y0 - c - rw, x1 + c + 1.2, y1 + c + rw),   # end stop
    ])
    b.cut(BACK_PLATE, sh, 'GPS PCB slot', rects=[(x0 - 0.5, y0 - c, x1 + c, y1 + c)])
    # ceramic antenna on its side: a pocket sunk into the back plate, a wall in front (sky side) and two stubs behind
    ax, ay = GPS_ANT_BACK
    at, al, ah = GPS_ANT_SIZE
    wt, wh = GPS_ANT_WALL
    c = 0.1
    ax1, ay0, ay1 = ax + at + c, ay - c, ay + al + c
    b.join(BACK_PLATE, wh, 'GPS antenna walls', rects=[
        (ax - c - wt, ay0 - wt, ax - c, ay1 + wt),          # front wall, full length
        (ax1, ay0 - wt, ax1 + wt, ay0 + 4.0),               # back stubs at the ends (coax leaves through the middle)
        (ax1, ay1 - 4.0, ax1 + wt, ay1 + wt),
        (ax - c, ay0 - wt, ax1 + wt, ay0),                  # end walls
        (ax - c, ay1, ax1 + wt, ay1 + wt),
    ])
    b.cut(GPS_ANT_FLOOR, BACK_PLATE - GPS_ANT_FLOOR, 'GPS antenna pocket', rects=[(ax - c, ay0, ax1, ay1)])


def grip_ribs(b):
    # แบ่งสันเป็นช่วงๆ ข้ามช่องที่ผนังด้านยาว Y = 0 และช่องสวิตช์ที่ผนัง Y = max
    gaps0 = [(o[0], o[2]) for o in BACK_OPENINGS if o[1] < 0]
    gaps1 = [(SW_X - SW_L / 2 - 2.0, SW_X + SW_L / 2 + 2.0)] if BAT_EXTRA > 0 else []
    c, w = GRIP_CHAMFER, GRIP_W
    sk = b.sketch(0, 'Grip ribs')
    for side, gaps in ((0, gaps0), (1, gaps1)):
        x = GRIP_X[0]
        spans = []
        for g0, g1 in sorted(gaps):
            if g0 - GRIP_GAP > x + 2 * c:
                spans.append((x, g0 - GRIP_GAP))
            x = g1 + GRIP_GAP
        if GRIP_X[1] > x + 2 * c:
            spans.append((x, GRIP_X[1]))
        for x0, x1 in spans:
            # ฝั่ง Y = 0 สันยื่นไปทาง -Y ฝั่ง Y = max ยื่นไปทาง +Y (ซ้อนเข้าในผนัง 0.5 ให้เนื้อต่อกัน)
            if side == 0:
                pts = [(x0, 0.5), (x0, -w + c), (x0 + c, -w), (x1 - c, -w), (x1, -w + c), (x1, 0.5)]
            else:
                pts = [(x0, CASE_H - 0.5), (x1, CASE_H - 0.5), (x1, CASE_H + w - c), (x1 - c, CASE_H + w),
                       (x0 + c, CASE_H + w), (x0, CASE_H + w - c)]
            b.polygon(sk, pts)
    coll = [pr for pr in sk.profiles]
    b.extrude(sk, BACK_H, adsk.fusion.FeatureOperations.JoinFeatureOperation, 'Grip ribs', profiles=coll)


def corner_stops(b, box, name, skip_x=0):
    # L-shaped stops at the four corners of a board, open along the sides for the wires
    # skip_x = -1 / +1: no stops at the low-X / high-X end (the battery is right next to it)
    x0, y0, x1, y1 = box
    c, t, l = CORNER_C, CORNER_T, CORNER_L
    x0, y0, x1, y1 = x0 - c, y0 - c, x1 + c, y1 + c
    rects = []
    for cx, sx in ((x0, -1), (x1, 1)):
        if sx == skip_x:
            continue
        for cy, sy in ((y0, -1), (y1, 1)):
            ox, oy = cx + sx * t, cy + sy * t
            rects.append((min(ox, cx - sx * l), min(cy, oy), max(ox, cx - sx * l), max(cy, oy)))   # leg along X
            rects.append((min(cx, ox), min(oy, cy - sy * l), max(cx, ox), max(oy, cy - sy * l)))   # leg along Y
    b.join(BACK_PLATE, CORNER_H, name, rects=rects)


def battery_bay_v3(b):
    x0, y0, x1, y1 = BAT_V3
    g, t = BAT_RAIL_GAP, BAT_RAIL_T
    # side rails only: the battery fills the gap between the boost and the charger, its ends sit in the deep pocket
    b.join(BACK_PLATE, BAT_RAIL_H, 'Battery rails', rects=[
        (x0, y0 - g - t, x1, y0 - g),
        (x0, y1 + g, x1, y1 + g + t),
    ])
    corner_stops(b, CHG_BOX, 'Charger stops', skip_x=-1)
    corner_stops(b, BOOST_BOX, 'Boost stops', skip_x=1)
    c = CORNER_C
    if POCKET_D > 0:
        b.cut(BACK_PLATE - POCKET_D, POCKET_D, 'Board pockets', rects=[
            (bx0 - c, by0 - c, bx1 + c, by1 + c) for bx0, by0, bx1, by1 in (CHG_BOX, BOOST_BOX)])
    if BAT_POCKET_D > 0:
        b.cut(BACK_PLATE - BAT_POCKET_D, BAT_POCKET_D, 'Battery pocket', rects=[(x0 - c, y0 - c, x1 + c, y1 + c)])
    power_switch(b)


def battery_bay(b):
    if BAT_LAYOUT == 3:
        return battery_bay_v3(b)
    x0, y0, x1, y1 = BAT
    g, t = BAT_RAIL_GAP, BAT_RAIL_T
    b.join(BACK_PLATE, BAT_RAIL_H, 'Battery rails', rects=[
        (x0, y0 - g - t, x1 + g + t, y0 - g),          # รางด้านล่าง
        (x0, y1 + g, x1 + g + t, y1 + g + t),          # รางด้านบน
        (x1 + g, y0 - g, x1 + g + t, y1 + g),          # ที่กั้นปลายขวา
    ])
    # แท่นวาง TP4056 กับรางสองข้าง
    cx1 = CHG_X0 + CHG_L
    cy0, cy1 = CHG_Y0, CHG_Y0 + CHG_W
    b.join(BACK_PLATE, CHG_STAND, 'Charger stand', rects=[(WALL, cy0 - 0.3 - CHG_RAIL_T, cx1, cy1 + 0.3 + CHG_RAIL_T)])   # กว้างรวมรางด้วย รางจะได้ตั้งบนแท่น
    top = BACK_PLATE + CHG_STAND
    b.join(top, CHG_RAIL_H, 'Charger rails', rects=[
        (WALL, cy0 - 0.3 - CHG_RAIL_T, cx1, cy0 - 0.3),
        (WALL, cy1 + 0.3, cx1, cy1 + 0.3 + CHG_RAIL_T),
    ])
    # ช่อง USB-C ที่ผนังซ้าย ตรงกลางหัว USB (หัว USB วางบนบอร์ด)
    zc = top + CHG_PCB + USB_C_H / 2
    yc = CASE_H / 2
    b.cut(zc - PORT_H / 2, PORT_H, 'Charge port', rects=[(-1.0, yc - PORT_W / 2, WALL + 0.5, yc + PORT_W / 2)])
    power_switch(b)


def power_switch(b):
    sx0, sx1 = SW_X - SW_L / 2, SW_X + SW_L / 2
    face = CASE_H - SW_WALL                   # หน้าสวิตช์ชิดผนังที่บางลง
    inner = CASE_H - WALL
    # ฐานใต้สวิตช์ และเสากั้นสองข้าง (ยึดเพิ่มด้วยกาวร้อน)
    b.join(BACK_PLATE, SW_Z0 - BACK_PLATE + POCKET_D, 'Switch base', rects=[(sx0 - 1.2, face - SW_D - 0.5, sx1 + 1.2, inner)])
    if POCKET_D > 0:
        # ร่องตื้นตามรูปตัวสวิตช์บนฐาน (ขอบฐานสูงขึ้น POCKET_D ก้นร่องอยู่ที่ SW_Z0 เดิม ช่องก้านจึงยังตรง)
        b.cut(SW_Z0, POCKET_D, 'Switch pocket', rects=[(sx0 - 0.15, face - SW_D - 0.15, sx1 + 0.15, inner + 0.1)])
    b.join(SW_Z0, SW_H, 'Switch posts', rects=[
        (sx0 - 1.2, face - SW_D - 0.5, sx0 - 0.15, inner),
        (sx1 + 0.15, face - SW_D - 0.5, sx1 + 1.2, inner),
    ])
    # ผนังบางลงตรงตัวสวิตช์ แล้วเจาะช่องก้าน
    b.cut(SW_Z0 - 0.1, SW_H + 0.3, 'Switch wall pocket', rects=[(sx0 - 0.15, inner - 0.5, sx1 + 0.15, face)])
    sl, sh = SW_SLOT
    zc = SW_Z0 + SW_H / 2
    b.cut(zc - sh / 2, sh, 'Switch lever slot', rects=[(SW_X - sl / 2, face - 0.5, SW_X + sl / 2, CASE_H + 1.0)])


def build_sleeve(root):
    s = Part(root, 'CYD sleeve', SLEEVE_OFFSET_Y)
    dev_h = (6.5 + BAT_EXTRA) + FRONT_H              # ความหนาตัวเครื่องที่ประกอบแล้ว
    top = SLEEVE_PLATE + dev_h - SLEEVE_TOP_DROP     # ขอบบนต่ำกว่าหน้าจอ SLEEVE_TOP_DROP
    cl = SLEEVE_CL
    ix0, iy0, ix1, iy1 = -cl, -cl, CASE_W + cl, CASE_H + cl
    ox0, ox1 = ix0 - SLEEVE_END, ix1 + SLEEVE_END
    if GPS_HEAD:
        ox0 = ix0 - GPS_IN - GPS_WALL                # ปลายบนหนาเป็นหัว GPS
    side = (SLEEVE_OUT_W - CASE_H) / 2
    oy0, oy1 = -side, CASE_H + side
    sk = s.sketch(0, 'Sleeve outline')
    s.rounded_rect(sk, ox0, oy0, ox1, oy1, SLEEVE_R)
    s.extrude(sk, top, adsk.fusion.FeatureOperations.NewBodyFeatureOperation, 'Sleeve body')
    s.fillet(s.bottom_outer_edges(), SLEEVE_EDGE_R, 'Sleeve edge round')
    # ช่องใส่ตัวเครื่อง: ล่างกว้างเต็ม ด้านบนแคบลงที่ผนังด้านสั้นเป็นขอบล็อก 2 ขั้น
    l1, l2, h1, h2 = SLEEVE_LIP
    r = CORNER_R + cl
    z_lip = top - h1 - h2
    for z0, h, d, name in ((SLEEVE_PLATE, z_lip - SLEEVE_PLATE, 0.0, 'Sleeve pocket'),
                           (z_lip, h1, l1, 'Sleeve lip 1'), (z_lip + h1, h2, l2, 'Sleeve lip 2')):
        sk = s.sketch(z0, name)
        s.rounded_rect(sk, ix0 + d, iy0, ix1 - d, iy1, r)
        s.extrude(sk, h, adsk.fusion.FeatureOperations.CutFeatureOperation, name)
    # ช่องพอร์ตตามช่องของฝาหลัง (ตัวเครื่องวางบนแผ่นหลังของเคสครอบ จึงเลื่อน Z ขึ้น SLEEVE_PLATE)
    pad = SLEEVE_OPEN_PAD
    rects = []
    for o in BACK_OPENINGS:
        x0, y0, x1, y1, z = o
        if y0 < 0:          # ผนังด้านยาว Y = 0
            rects.append((x0 - pad, oy0 - 1.0, x1 + pad, iy0 + 0.5, z))
        else:               # ผนังด้านสั้น X = max (พอร์ต USB ของ CYD)
            rects.append((ix1 - 0.5, y0 - pad, ox1 + 1.0, y1 + pad, z))
    snap_hooks(s, ix0, ix1, ox0, ox1, top)
    wall_top = top
    if SLEEVE_CORNER_LIP:
        corner_lips(s, ix0, iy0, ix1, iy1, ox0, oy0, ox1, oy1, top)
        wall_top = top + SLEEVE_CORNER_LIP[1]     # ผนังสูงขึ้นเท่าความหนาขอบมุม ขอบมุมจึงเรียบเสมอขอบเคส
    for i, (x0, y0, x1, y1, z) in enumerate(rects):
        z0 = SLEEVE_PLATE + z - pad
        z1 = wall_top + 0.5
        if SLEEVE_LONG_PORTS is not None and y0 < 0:      # ผนังด้านยาว Y = 0 (ด้านที่แขนจับ)
            if not any(abs(x0 + pad - a) < 0.01 and abs(x1 - pad - b) < 0.01 for a, b in SLEEVE_LONG_PORTS):
                continue
            z1 = SLEEVE_PLATE + BACK_H + SLEEVE_PORT_WIN_TOP
        s.cut(z0, z1 - z0, 'Sleeve port %d' % (i + 1), rects=[(x0, y0, x1, y1)])
    for sd, a0, ln in SLEEVE_ARM_GROOVES:
        gd = SLEEVE_ARM_GROOVE_D
        y0, y1 = (oy1 - gd, oy1 + 1.0) if sd > 0 else (oy0 - 1.0, oy0 + gd)
        s.cut(top - SLEEVE_ARM_GROOVE_H, wall_top + 0.5 - (top - SLEEVE_ARM_GROOVE_H), 'Arm groove %+d' % sd,
              rects=[(ox0 + a0, y0, ox0 + a0 + ln, y1)])
    if GPS_HEAD:
        gps_head(s, ix0, iy0, ox0, oy0, oy1, top)
    # ช่องที่ผนังด้านยาว Y = max ตรงก้านสวิตช์ (รุ่นมีแบต) กว้างพอให้นิ้วเลื่อนก้านได้
    if BAT_EXTRA > 0 and SLEEVE_SLIDER:
        slider_cuts(s, iy1, oy1, wall_top)
    if BAT_EXTRA > 0 and SLEEVE_SW_WIN:
        wl, z0, z1 = SLEEVE_SW_WIN
        if z1 is None:
            z1 = wall_top + 0.5 - SLEEVE_PLATE
        s.cut(SLEEVE_PLATE + z0, z1 - z0, 'Sleeve switch window',
              rects=[(SW_X - wl / 2, iy1 - 0.5, SW_X + wl / 2, oy1 + 1.0)])
    # ช่องที่แผ่นหลังตรงลิ้นกดปุ่ม BOOT/RST
    if SLEEVE_WINDOW:
        x0, y0, x1, y1, r = SLEEVE_WINDOW
        sk = s.sketch(0, 'Sleeve back window')
        s.rounded_rect(sk, x0, y0, x1, y1, r)
        s.extrude(sk, SLEEVE_PLATE, adsk.fusion.FeatureOperations.CutFeatureOperation, 'Sleeve back window')
    else:
        bx = BTN_BOX
        s.cut(0, SLEEVE_PLATE, 'Sleeve button window', rects=[(bx[0] - 1.0, bx[1] - 1.0, bx[2] + 1.0, bx[3] + 1.0)])
    return s


def slider_zc():
    return SLEEVE_PLATE + SW_Z0 + SW_H / 2          # ความสูงกลางก้านสวิตช์ในเคสครอบ


def slider_cuts(s, iy1, oy1, wall_top):
    d = SLEEVE_SLIDER
    zc, c = slider_zc(), d['cl']
    yp = iy1 + d['ft'] + 0.1                          # ก้นร่องปีก (ผนังด้านใน)
    fz0, fz1 = zc - d['fz'] / 2 - 0.1, zc + d['fz'] / 2 + 0.1
    px = (d['fx'] + d['travel']) / 2 + c
    s.cut(fz0, fz1 - fz0, 'Slider pocket', rects=[(SW_X - px, iy1 - 0.5, SW_X + px, yp)])
    sx = (d['sx'] + d['travel']) / 2 + c
    s.cut(zc - d['sz'] / 2 - c, d['sz'] + 2 * c, 'Slider slot', rects=[(SW_X - sx, yp - 0.1, SW_X + sx, oy1 + 1.0)])
    # ร่องแนวตั้งให้ก้านสวิตช์ (ยื่น ~1.5) ผ่านลงมาตอนใส่เครื่อง ครอบทั้งตำแหน่งเปิดและปิด
    if not d.get('channel', True):                   # ผู้ใช้ใส่ปุ่มได้โดยไม่ต้องมีร่องนำ (2026-11-30)
        return
    lx = (SW_SLOT[0] + 1.5) / 2
    s.cut(fz1 - 0.1, wall_top - fz1 + 0.6, 'Lever channel', rects=[(SW_X - lx, iy1 - 0.5, SW_X + lx, yp)])


def build_slider(root):
    # พิมพ์ด้านปีก (ด้านที่หันเข้าหาตัวเครื่อง) ลงพื้น  x = แนวเลื่อน, y = ความสูงในเคสครอบ, z = ความลึกจากผนังด้านใน
    d = SLEEVE_SLIDER
    zc = slider_zc()
    k = Part(root, 'Switch slider', SLIDER_OFFSET_Y)
    fx, fz, ft, sx, sz, nx = d['fx'], d['fz'], d['ft'], d['sx'], d['sz'], d['nx']
    wall = (SLEEVE_OUT_W - CASE_H) / 2 - SLEEVE_CL     # ความหนาผนังด้านยาว
    sk = k.sketch(0, 'Slider flange')
    k.rect(sk, -fx / 2, zc - fz / 2, fx / 2, zc + fz / 2)
    k.extrude(sk, ft, adsk.fusion.FeatureOperations.NewBodyFeatureOperation, 'Slider flange')
    k.join(ft, wall - ft - 0.05, 'Slider stem', rects=[(-sx / 2, zc - sz / 2, sx / 2, zc + sz / 2)])
    # ร่อง U คร่อมก้าน: เริ่มใต้ก้านเล็กน้อย เปิดถึงขอบบนของปีก (ก้านเลื่อนลงมาเข้าร่องตอนใส่เครื่อง)
    k.cut(0, ft, 'Lever notch', rects=[(-nx / 2, zc - SW_SLOT[1] / 2 - 0.4, nx / 2, zc + fz / 2 + 0.5)])
    # ร่องกันลื่นบนหน้าแกน
    top = wall - 0.05
    k.cut(top - 0.4, 0.5, 'Slider grip', rects=[(x - 0.3, zc - sz / 2 - 0.5, x + 0.3, zc + sz / 2 + 0.5) for x in (-1.6, 0.0, 1.6)])
    return k


def gps_head(s, ix0, iy0, ox0, oy0, oy1, top):
    # raise the head (outside the pocket, X < ix0) to the cavity roof: split the outline at X = ix0, keep the end piece
    head_top = GPS_FLOOR + GPS_CAV_H + GPS_CAP
    if head_top > top:
        sk = s.sketch(top, 'GPS head raise')
        s.rounded_rect(sk, ox0, oy0, CASE_W + 10.0, oy1, SLEEVE_R)
        sk.sketchCurves.sketchLines.addByTwoPoints(P(ix0, oy0 - 1.0), P(ix0, oy1 + 1.0))
        prof = [pr for pr in sk.profiles if pr.boundingBox.maxPoint.x <= (ix0 + 0.01) * MM]
        s.extrude(sk, head_top - top, adsk.fusion.FeatureOperations.JoinFeatureOperation, 'GPS head raise', profiles=prof)
    # layout along Y: hook slot | PCB | clip | antenna wall | antenna
    # along X from the outer wall xw: chip side, PCB front face xs, PCB back (retaining face) xb, room for the coax
    J = adsk.fusion.FeatureOperations.JoinFeatureOperation
    xw = ix0 - GPS_IN
    xs = xw + GPS_CHIP_H
    xb = xs + GPS_PCB_T
    g = GPS_GRIP
    zf, zc, zk = GPS_FLOOR, GPS_FLOOR + GPS_CAV_H, GPS_CLIP_Z1
    y0 = GPS_Y0
    yb0 = y0 + 1.0                      # PCB low-Y edge (pin side)
    yb1 = yb0 + GPS_PCB[0]              # PCB high-Y edge
    py0 = yb1 + 0.7                     # clip plate
    py1 = py0 + GPS_CLIP_T
    ya0 = py1 + 0.4                     # antenna end wall (reaches the roof: a pier for the roof bridge)
    ya1 = ya0 + 1.0
    y1 = ya1 + GPS_ANT[0] + 0.15        # antenna pocket: snug along Y
    # cavity, open toward the device (the device's end wall closes it)
    s.cut(zf, GPS_CAV_H, 'GPS cavity', rects=[(xw, y0, ix0 + 0.5, y1)])
    # pin side: fixed slot (front ledge + back lip) the PCB edge slides into first; low, below the wires
    hz = 7.0 - zf
    s.join(zf, hz, 'GPS PCB hook', rects=[(xw, y0, xb + 1.0, yb0 + g)])
    s.cut(zf, hz, 'GPS PCB hook slot', rects=[(xs, yb0 - 0.1, xb, yb0 + g + 0.1)])
    # far side: front ledge, then a thin clip standing on the floor with a stepped barb behind the PCB
    s.join(zf, zk - zf, 'GPS PCB ledge', rects=[(xw, yb1 - g, xs, yb1 + 0.3)])
    xe = ix0 - 0.4
    s.join(zf, zk - zf, 'GPS clip', rects=[(xs - 1.0, py0, xe, py1)])
    p_full = py0 - (yb1 - g)
    za = zk - 3.5
    for k, (z0, z1, p) in enumerate(((za, za + 0.6, p_full / 3), (za + 0.6, za + 1.2, p_full * 2 / 3), (za + 1.2, zk, p_full))):
        sk = s.sketch(z0, 'GPS clip barb %d' % (k + 1))
        s.polygon(sk, [(xb, py0 + 0.3), (xb, py0 - p), (xb + 0.4, py0 - p), (xe, py0 + 0.3)])
        s.extrude(sk, z1 - z0, J, 'GPS clip barb %d' % (k + 1))
    # antenna end wall, full height
    s.join(zf, GPS_CAV_H, 'GPS antenna wall', rects=[(xw, ya0, xw + GPS_ANT[1] + 0.1, ya1)])
    # wire channel: from the cavity's pin end through the head, then a groove in the long wall Y = 0 to the JST ports
    z0, z1 = GPS_WIRE_Z
    d = GPS_WIRE_D
    s.cut(z0, z1 - z0, 'GPS wire channel', rects=[
        (xw, iy0 - d, ix0 + 0.5, y0 + 0.5),
        (ix0 - 3.0, iy0 - d, GPS_WIRE_X1, iy0 + 0.5),
    ])


def snap_hooks(s, ix0, ix1, ox0, ox1, top):
    sl, t, rch, hh = SLEEVE_HOOK_SLOT, SLEEVE_HOOK_T, SLEEVE_HOOK_REACH, SLEEVE_HOOK_H
    cut_h = top - SLEEVE_HOOK_Z0 + 0.5
    for i, (side, y0, y1) in enumerate(SLEEVE_HOOKS):
        n = i + 1
        if side < 0:   # wall from ox0 (outside) to ix0 (inside), inward = +X
            out, inn, d = ox0, ix0, 1.0
        else:
            out, inn, d = ox1, ix1, -1.0
        xr = lambda a, b: (min(a, b), max(a, b))
        # two slots through the wall beside the tongue
        x_a, x_b = xr(out - d * 1.0, inn + d * 0.5)
        s.cut(SLEEVE_HOOK_Z0, cut_h, 'Hook %d slots' % n, rects=[(x_a, y0 - sl, x_b, y0), (x_a, y1, x_b, y1 + sl)])
        # thin the tongue from the outside so it bends easily
        wall = abs(inn - out)
        x_a, x_b = xr(out - d * 1.0, out + d * (wall - t))
        s.cut(SLEEVE_HOOK_Z0, cut_h, 'Hook %d thin' % n, rects=[(x_a, y0, x_b, y1)])
        # head: over the tongue, then a stepped ramp reaching in over the screen edge
        x_a, x_b = xr(out + d * (wall - t), inn)
        s.join(top, hh, 'Hook %d head' % n, rects=[(x_a, y0, x_b, y1)])
        for k, (r, z0, z1) in enumerate(((rch, 0.1, 0.7), (rch * 0.64, 0.7, 1.1), (rch * 0.3, 1.1, hh))):
            x_a, x_b = xr(inn - d * 0.01, inn + d * r)
            s.join(top + z0, z1 - z0, 'Hook %d ramp %d' % (n, k + 1), rects=[(x_a, y0, x_b, y1)])


def corner_lips(s, ix0, iy0, ix1, iy1, ox0, oy0, ox1, oy1, top):
    reach, t, L = SLEEVE_CORNER_LIP
    # a frame on top of the walls (raises the whole rim by t) reaching in by `reach`; the inward part is then
    # trimmed back to the four corners, so the corner lips sit flush with the rim
    sk = s.sketch(top, 'Corner lip frame')
    s.rounded_rect(sk, ox0, oy0, ox1, oy1, SLEEVE_R)
    s.rounded_rect(sk, ix0 + reach, iy0 + reach, ix1 - reach, iy1 - reach, max(0.5, CORNER_R + SLEEVE_CL - reach))
    ring = [pr for pr in sk.profiles if pr.profileLoops.count == 2]
    s.extrude(sk, t, adsk.fusion.FeatureOperations.JoinFeatureOperation, 'Corner lip frame', profiles=ring)
    m = 1.0
    s.cut(top, t + 0.5, 'Corner lips trim', rects=[
        (ix0 + L, iy0, ix1 - L, iy0 + reach + m),          # long side Y = 0, middle (inside the wall only)
        (ix0 + L, iy1 - reach - m, ix1 - L, iy1),          # long side Y = max, middle
        (ix0, iy0 + L, ix0 + reach + m, iy1 - L),          # short side X = 0, middle
        (ix1 - reach - m, iy0 + L, ix1, iy1 - L),          # short side X = max, middle
    ])


def run(context):
    try:
        doc = app.documents.add(adsk.core.DocumentTypes.FusionDesignDocumentType)
        design = adsk.fusion.Design.cast(app.activeProduct)
        design.designType = adsk.fusion.DesignTypes.ParametricDesignType
        root = design.rootComponent
        build_front(root)
        build_back(root)
        app.activeViewport.fit()
        ui.messageBox('CYD Case v10 created:\n'
                      ' - CYD front (screen frame)\n - CYD back (rear shell)\n\n'
                      'Right-click a body > Save As Mesh to export STL/3MF for printing.')
    except Exception:
        if ui:
            ui.messageBox('Failed:\n{}'.format(traceback.format_exc()))
