# Hold Attack — LeviLauncher Android Mod (26.71)

مود نيتيف لـ **LeviLauncher (Android)** يضيف زر هجوم مخصص على الشاشة:
- **ضغطة واحدة**: يضرب ضربة طبيعية واحدة فوراً.
- **ضغط مستمر (Hold)**: يضرب ضربات متوزعة بالتساوي على الثانية حسب الإعدادات (الافتراضي **5 ضربات/ثانية**).
- **تحكم كامل من إعدادات LeviLauncher (Mod Menu)**:
  - سلايدر **Hits Per Second (CPS)** من `1` إلى `20` (الافتراضي `5`).
  - خيار **Show Attack Button** لإظهار/إخفاء الزر.
  - خيار **Swing On Air** للتلويح الطبيعي في الهواء.
- **بدون تحويل التحكم إلى PC**: ينادي دوال اللعبة الأصلية مباشرة (`Level::getHitResult` → `HitResult::getEntity` → `LocalPlayer::swing` → `GameMode::attackInternal`) ولا يرسل أي `KeyEvent` أو `MouseEvent`.
- **دعم الإصدار**: Minecraft Bedrock `26.71` (`arm64-v8a`).

## التحميل (Download)
حمّل ملف `hold_attack-1.0.0-arm64-v8a.levipack` من صفحة **Releases** واستورده داخل LeviLauncher.

## البناء من المصدر (Build from Source)
```bash
# 1. Generate config.json & config.schema.json
cmake -S . -B build-config -G Ninja
cmake --build build-config --target levi_generate_config

# 2. Build & package for arm64-v8a
cmake -S . -B build-arm64-v8a -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_HOME/ndk/28.2.13676358/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-28 \
  -DANDROID_STL=c++_shared \
  -DLEVI_PACKAGE_CONFIG_DIR="$PWD/build-config/generated-config"

cmake --build build-arm64-v8a --target levi_package
```

## Credits
- Template: [QYCottage/levilauncher-android-mod-template](https://github.com/QYCottage/levilauncher-android-mod-template)
- 26.71 signatures & offsets reference: [QYCottage/BedrockTools](https://github.com/QYCottage/BedrockTools)
- SDK: [LiteLDev/preloader-android](https://github.com/LiteLDev/preloader-android)
