# AutoDDC — Điều khiển độ sáng màn hình tự động (Camera + DDC/CI)

[English](README.md) | **Tiếng Việt**

Ứng dụng Windows thuần C++20 (Win32 API + Media Foundation + DXVA2) siêu nhẹ để tự động điều chỉnh độ sáng nhiều màn hình ngoài qua **DDC/CI** dựa trên ánh sáng môi trường đo từ **camera/webcam**.

## Điểm tối ưu nhẹ CPU & RAM

- **Không dùng runtime nặng** (không Electron, không Python/OpenCV, không .NET, không Qt) — file thực thi độc lập chỉ **~320 KB** và dùng khoảng **~3.8 MB Private RAM** khi chạy nền.
- **Chọn định dạng camera nhẹ nhất**: ưu tiên định dạng YUV không nén (`YUY2` / `NV12` / `I420`) ở độ phân giải và FPS thấp nhất (ví dụ `160x120` hoặc `320x240`), đọc trực tiếp kênh độ sáng `Y` mà không cần giải mã JPEG/RGB.
- **Tắt GPU/Hardware Transform** trong Media Foundation (`MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS = FALSE`) để tránh cấp phát bộ nhớ D3D11/DXGI.
- **Lấy mẫu lưới thưa (~1.200 điểm ảnh)**: tính trung bình độ sáng khung hình trong dưới 5 micro-giây.
- **Bù phơi sáng tự động (Auto-Exposure Compensation)**: đọc giá trị EV phơi sáng từ driver camera (`IAMCameraControl`) kết hợp với độ sáng pixel (`EV_scene = log2(Y) - exposure`) để đo chính xác cả phòng tối lẫn phòng sáng dù webcam bật Auto-Exposure.
- **0% CPU khi ẩn xuống khay hệ thống (System Tray)**: khi ẩn cửa sổ, timer cập nhật giao diện bị tắt hoàn toàn; khi màn hình tắt hoặc bấm Tạm dừng, camera được giải phóng ngay lập tức (tắt đèn LED webcam).

## Tính năng chính

- **Cân bằng độ sáng theo `nit` từng màn hình**: nhận diện tên màn hình thật (EDID), quy đổi độ sáng vật lý theo `Max nit` / `Min nit` và `Bù (%)` riêng cho từng màn hình (khóa trần theo màn sáng nhất).
- **Chỉnh nhanh Offset bằng con lăn chuột dưới System Tray**: di chuột lên icon số offset ở khay hệ thống và lăn chuột lên/xuống (`±3%`/nấc), hiện thông báo nổi gọn nhẹ.
- **Icon tray hiển thị số offset trực tiếp** (`0`, `+3`, `-6`, ...) phân biệt theo màu sắc.
- **Chống nhấp nháy & chuyển mượt**: lọc trung bình trượt (EMA), vùng trễ (deadband) và chuyển bậc độ sáng êm dịu qua DDC/CI.
- **Song ngữ Anh / Việt**: mặc định Tiếng Anh, chuyển đổi trực tiếp ngay trong bảng điều khiển.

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
2. Chạy `AutoDDC.exe` (tải tại mục [Releases](https://github.com/badat16/auto-ddc/releases) hoặc tự biên dịch).
3. Tinh chỉnh trong bảng điều khiển:
   - **Cân bằng độ sáng từng màn hình (nit)**: chọn từng màn hình, nhập `Max nit` (mặc định màn chính `350 nit`, màn phụ `250 nit`), `Min nit` và `Bù (%)` riêng rồi bấm **Lưu màn**.
   - **Tinh chỉnh tự động**: chỉnh `Min`/`Max`, `Offset`, `Chu kỳ lấy mẫu`, `Độ mượt` và `Chống nhấp nháy`.
   - **Ngôn ngữ**: chọn `English` hoặc `Tiếng Việt` (áp dụng tức thì).
4. Bấm dấu `X` hoặc nút **Ẩn xuống Tray** để thu gọn xuống khay hệ thống:
   - **Di chuột lên icon AutoDDC và lăn chuột lên/xuống**: chỉnh nhanh `Offset` từng nấc `±3%`.
   - **Nhấp chuột trái** để mở/ẩn bảng điều khiển; **Nhấp chuột phải** để Tạm dừng/Tiếp tục, Quét lại, Khởi động cùng Windows hoặc Thoát.

## File cấu hình

Cấu hình tự động lưu tại `autoddc.ini` nằm cùng thư mục với `AutoDDC.exe`.
Có thể chạy kèm tham số `--minimized` để khởi chạy ẩn ngay xuống khay hệ thống.
