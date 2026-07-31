# extra_script.py - PlatformIO post-build action:
# copies the freshly built firmware.bin into web-flash/ so the browser
# flasher page (web-flash/index.html) always serves the latest build.
import os
import shutil

from SCons.Script import Import

Import("env")

# SCons exec's this script, so __file__ isn't defined. Use the SCons target's
# path to anchor the project root (the firmware.bin lives in <project>/.pio/build/<env>/).
PROJECT_DIR = os.getcwd()
WEB_FLASH_DIR = os.path.join(PROJECT_DIR, "web-flash")
DEST = os.path.join(WEB_FLASH_DIR, "firmware.bin")


def copy_firmware(source, target, env):
    src = str(target[0])
    os.makedirs(WEB_FLASH_DIR, exist_ok=True)
    shutil.copy(src, DEST)
    size = os.path.getsize(DEST)
    pct = size / 1044464 * 100
    print(f"[web-flash] copied {os.path.basename(src)} -> web-flash/firmware.bin "
          f"({size} bytes, Flash {pct:.1f}%)")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", copy_firmware)
