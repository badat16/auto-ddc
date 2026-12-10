# AutoDDC — Điều khiển độ sáng màn hình tự động (Camera + DDC/CI)

Ứng dụng Windows thuần C++20 (Win32 API + Media Foundation + DXVA2) siêu nhẹ để tự động điều chỉnh độ sáng nhiều màn hình ngoài qua **DDC/CI** dựa trên ánh sáng môi trường đo từ **camera/webcam**.

## Điểm tối ưu nhẹ CPU & RAM

- **Không dùng runtime nặng** (không Electron, không Python/OpenCV, không .NET, không Qt) — file thực thi độc lập chỉ **~290 KB**.
- **Chọn định dạng camera nhẹ nhất**: ưu tiên định dạng YUV không nén (`YUY2` / `NV12` / `I420`) ở độ phân giải và FPS thấp nhất (ví dụ `160x120` hoặc `320x240`), đọc trực tiếp kênh độ sáng `Y` mà không cần giải mã JPEG/RGB.
- **Tắt GPU/Hardware Transform** trong Media Foundation (`MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS = FALSE`) để tránh cấp phát bộ nhớ D3D11/DXGI.
- **Lấy mẫu lưới thưa (~1.200 điểm ảnh)**: tính trung bình độ sáng khung hình trong dưới 5 micro-giây.
- **Bù phơi sáng tự động (Auto-Exposure Compensation)**: đọc giá trị EV phơi sáng từ driver camera (`IAMCameraControl`) kết hợp với độ sáng pixel (`EV_scene = log2(Y) - exposure`) để đo chính xác cả phòng tối lẫn phòng sáng dù webcam bật Auto-Exposure.
- **0% CPU khi ẩn xuống khay hệ thống (System Tray)**: khi ẩn cửa sổ, timer cập nhật giao diện bị tắt hoàn toàn; khi màn hình tắt hoặc bấm Tạm dừng, camera được giải phóng ngay lập tức (tắt đèn LED webcam).
- **Chống nhấp nháy & chuyển mượt**: lọc trung bình trượt (EMA), vùng trễ (deadband/hysteresis) và chuyển bậc độ sáng êm dịu qua DDC/CI.

## Cấu trúc dự án

```text
f:\DDC project\
├── src\
│   ├── main.cpp               # Điểm vào WinMain, khóa 1 phiên bản chạy duy nhất
│   ├── config.h / .cpp        # Đọc/lưu cấu hình autoddc.ini & khởi động cùng Windows
│   ├── ddc_controller.h/.cpp  # Điều khiển đa màn hình DDC/CI qua DXVA2
│   ├── camera_sensor.h/.cpp   # Cảm biến ánh sáng Media Foundation FPS thấp + bù EV
│   ├── brightness_engine.h/.cpp # Bộ lọc EMA, đường cong độ sáng, luồng chạy nền
│   └── ui_window.h / .cpp     # Cửa sổ cấu hình gọn nhẹ + icon System Tray
├── res\
│   ├── app.manifest           # Hỗ trợ DPI PerMonitorV2 + Common Controls v6
│   └── app.rc                 # Resource nhúng manifest
├── build.ps1                  # Script biên dịch nhanh bằng MSYS2 g++
└── build\AutoDDC.exe          # File thực thi sau khi build
```

## Cách biên dịch

Yêu cầu: MSYS2 UCRT64 (`g++`, `windres`) trong `PATH`.

```powershell
# Build bản Release (tối ưu dung lượng, liên kết tĩnh, chạy độc lập)
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Build bản Debug
powershell -ExecutionPolicy Bypass -File .\build.ps1 -DebugBuild
```

## Cách sử dụng

1. Đảm bảo màn hình ngoài đã bật **DDC/CI** trong menu OSD của màn hình.
2. Chạy `build\AutoDDC.exe`.
3. Cửa sổ cấu hình sẽ hiển thị:
   - **Trạng thái trực tiếp**: ánh sáng môi trường đo được, giá trị EV (nếu camera hỗ trợ), độ sáng DDC hiện tại và danh sách màn hình DDC/CI.
   - **Cảm biến Camera**: chọn webcam nếu máy có nhiều camera.
   - **Cân bằng độ sáng từng màn hình (nit)**: bật `Đồng bộ theo nit (khóa trần theo màn sáng nhất)`, chọn từng màn hình (hiển thị tên thật từ EDID), nhập `Max nit` (mặc định màn chính `350 nit`, màn phụ `250 nit`), `Min nit` và `Bù (%)` riêng rồi bấm **Lưu màn**.
   - **Tinh chỉnh tự động**:
     - `Min / Max`: giới hạn độ sáng tối thiểu & tối đa (mặc định `10%` – `100%`).
     - `Offset`: bù sáng nhanh từ `-30%` đến `+30%`.
     - `Chu kỳ lấy mẫu`: từ `0.5s` đến `10.0s` (mặc định `1.5s`).
     - `Độ mượt (Smoothing)`: mức làm mượt EMA (càng cao càng êm, tránh nhảy đột ngột).
     - `Chống nhấp nháy (Deadband)`: chỉ đổi độ sáng khi chênh lệch vượt ngưỡng (mặc định `3%`).
4. Bấm dấu `X` hoặc nút **Ẩn xuống Tray** để thu gọn xuống khay hệ thống.
   - **Di chuột lên icon AutoDDC ở khay hệ thống và lăn chuột lên/xuống**: chỉnh nhanh `Bù độ sáng (Offset)` từng nấc `±3%` (hiện thông báo nổi nhỏ gọn ngay trên icon, không ảnh hưởng cửa sổ đang mở).
   - **Nhấp chuột phải** vào icon ở khay hệ thống để Tạm dừng/Tiếp tục, Quét lại thiết bị, bật Khởi động cùng Windows hoặc Thoát hoàn toàn.

## File cấu hình

Cấu hình tự động lưu tại `autoddc.ini` nằm cùng thư mục với `AutoDDC.exe`.
Có thể chạy kèm tham số `--minimized` để khởi chạy ẩn ngay xuống khay hệ thống.
