# PlatformIO post-build script: erzeugt factory.bin (alles ab 0x0) für den Erstflash
# per Web-Flasher (z.B. https://espressif.github.io/esptool-js/) oder esptool.
import os

Import("env")  # noqa: F821  (von PlatformIO bereitgestellt)


def merge_bin(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    app_bin = os.path.join(build_dir, env.subst("${PROGNAME}.bin"))
    out_bin = os.path.join(build_dir, "factory.bin")

    chip = env.BoardConfig().get("build.mcu", "esp32s3")
    flash_size = env.BoardConfig().get("upload.flash_size", "16MB")
    # "keep": Bootloader-Header (inkl. SHA-Digest) bleibt unverändert – QIO ist bereits eingebaut
    flash_mode = "keep"
    flash_freq = "keep"

    images = []
    for offset, image in env.get("FLASH_EXTRA_IMAGES", []):
        images += [env.subst(offset), env.subst(image)]
    images += [env.subst(env.get("ESP32_APP_OFFSET", "0x10000")), app_bin]

    esptool = os.path.join(env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py")
    cmd = " ".join([
        '"$PYTHONEXE"', f'"{esptool}"', "--chip", chip, "merge_bin",
        "-o", f'"{out_bin}"',
        "--flash_mode", flash_mode, "--flash_freq", flash_freq, "--flash_size", flash_size,
    ] + [f'"{x}"' for x in images])

    print("==> factory.bin erzeugen")
    env.Execute(cmd)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_bin)  # noqa: F821
