# Gắn Vigil Engine vào app Android

[English](INTEGRATION.md)

Dành cho người đã có một app Android và muốn mở EXE Windows trong app đó. Vigil PC gắn engine theo đúng cách này.

Engine theo giấy phép Apache 2.0: phát hành app thì kèm tệp `LICENSE` và `NOTICE` của kho này.

## Cần gì

| | |
|---|---|
| Máy chạy | ARM64, Android 10 (API 29) trở lên, có Vulkan |
| Công cụ dựng | NDK 27.1.12297006, CMake 3.22.1, JDK 17, Android Gradle Plugin 8.4.2, Kotlin 2.0.21 |

Đó là các bản đã dựng thật. Bản khác có thể được nhưng chưa thử.

## 1. Thêm thư viện

Để hai kho cạnh nhau:

```
du-an/
  App-cua-ban/
  Vigil-Engine/
```

`settings.gradle`:

```groovy
include ':vigilengine'
project(':vigilengine').projectDir = file('../Vigil-Engine/android/lib')
```

`build.gradle` ở gốc:

```groovy
classpath 'com.android.tools.build:gradle:8.4.2'
classpath 'org.jetbrains.kotlin:kotlin-gradle-plugin:2.0.21'
```

`app/build.gradle`:

```groovy
android {
    defaultConfig { ndk { abiFilters 'arm64-v8a' } }
    packaging { jniLibs { useLegacyPackaging = true } }   // bắt buộc
}
dependencies { implementation project(':vigilengine') }
```

`useLegacyPackaging` là bắt buộc: engine chạy `libvigilrun.so` như một chương trình cho các tiến trình con, nên bộ cài phải giải nén tệp đó ra.

App có `minSdk` dưới 29 thì thêm dòng này trong `AndroidManifest.xml`, rồi tự kiểm `Build.VERSION.SDK_INT >= 29` trước khi gọi engine:

```xml
<uses-sdk tools:overrideLibrary="com.vigil.engine" />
```

Màn hình chơi, dịch vụ nền và các quyền của engine đã khai sẵn trong thư viện, app không phải khai lại.

**App có lớp `Application` riêng** thì lớp đó phải kế thừa lớp của engine, vì engine nạp cấu hình và thư viện ở đó, trước mọi thứ khác:

```kotlin
class MyApp : com.vigil.engine.App() {
    override fun onCreate() {
        super.onCreate()
        if (getProcessName().endsWith(":engine")) return   // đừng làm việc nặng trong tiến trình của game
        // khởi tạo của app
    }
}
```

```xml
<application android:name=".MyApp" tools:replace="android:name">
```

App chưa có lớp `Application` thì không cần làm gì. Thư viện còn đặt `allowNativeHeapPointerTagging`, `memtagMode` và `gwpAsanMode`: đừng ghi đè ba mục này.

## 2. Mở một EXE

Kotlin:

```kotlin
import com.vigil.engine.Launch

val exe = File(path)
require(exe.isFile && exe.canRead())
startActivity(Launch.intent(this, exe, listOf("-tham-so")))
```

Java:

```java
startActivity(Launch.intent(this, exe, Collections.emptyList()));
```

- `Launch.intent` ghi một tệp cấu hình, nên gọi ở luồng nền. `startActivity` thì gọi ở luồng giao diện.
- Engine chạy trong tiến trình riêng tên `<gói app>:engine`. Mỗi lúc chỉ chạy một game: kiểm tra tiến trình này trước khi mở game khác.
- Game nằm ngoài thư mục của app thì app phải tự xin quyền đọc. Cách ít rắc rối nhất là chép game vào thư mục riêng của app.

## 3. Cài đặt cho người dùng

| Hàm | Việc |
|---|---|
| `Launch.fast(c)`, `Launch.setFast(c, on)` | Hiệu năng cao. Tốn pin hơn, không đổi hình |
| `Launch.small(c)`, `Launch.setSmall(c, on)` | Tiết kiệm RAM ảnh (`gpu.astc`). **Giảm nhẹ chất lượng ảnh**, nên hãy để người dùng tự bật và nói rõ điều đó |

Đổi có hiệu lực từ lần mở game sau. Danh sách đầy đủ các công tắc ở [`engine/toi_uu.h`](../engine/toi_uu.h).

## 4. Save và ổ C:

Ổ `C:` của engine nằm ở `<filesDir>/c`, thư mục người dùng là `<filesDir>/c/Users/vigil`. Gỡ app là mất, nên hãy có nút sao lưu.

App đang có sẵn save của Wine thì làm như Vigil PC:

1. Chép dự phòng save cũ một lần, trước khi engine chạy lần đầu.
2. Cho `AppData/Roaming`, `AppData/Local`, `AppData/LocalLow`, `Documents`, `Saved Games` trong ổ của engine trỏ sang thư mục tương ứng của Wine bằng liên kết.
3. Gặp thư mục thật đã có sẵn thì đổi tên để giữ lại, không xoá.

Đừng để Wine và engine cùng mở một game: hai bên sẽ ghi đè save của nhau.

## 5. Kiểm lại

1. Mở một EXE nhỏ trước, ví dụ `engine/build/guest/hello.exe` rồi `d3d12cube.exe`.
2. Dò trước xem game thiếu hàm Windows nào, trên máy tính: `vigil-run --check game.exe`.
3. Mở game, xem nhật ký bằng `adb logcat`.

| Gặp | Thường là |
|---|---|
| Không thấy `libvigilrun.so`, tiến trình con không mở được | thiếu `useLegacyPackaging = true` |
| Lỗi trùng lớp Kotlin khi dựng | hai bản `kotlin-stdlib` khác nhau: loại `kotlin-stdlib-jdk7`, `-jdk8`, `-common` cũ |
| Game biến mất lúc nạp màn | Android đóng vì thiếu RAM. Thử bật tiết kiệm RAM ảnh |
| Lần đầu vào rất lâu | đang dịch mã và shader. Lần sau nhanh hơn vì đã lưu ra đĩa |

## Không dùng Kotlin

App viết bằng C hay C++ gọi thẳng các hàm trong [`android/vigil_android.h`](../android/vigil_android.h): `vigil_start` để chạy, `vigil_surface` để đưa mặt vẽ, `vigil_touch`, `vigil_key`, `vigil_pad` cho điều khiển, `vigil_frames` để đếm khung.
