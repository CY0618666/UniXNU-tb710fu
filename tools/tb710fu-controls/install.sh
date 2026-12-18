#!/bin/bash
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
SDK="$(xcrun --show-sdk-path)"
TOOLCHAIN="/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain"
APP="/Applications/TB710FUControls.app"
APPEX="$APP/Contents/PlugIns/TB710FUControlsWidget.appex"

echo "[1/6] Compiling tb710fu-autorotate daemon..."
clang -O2 -fobjc-arc -framework Foundation -framework CoreGraphics -framework IOKit \
  "$SRC_DIR/autorotate.m" -o /tmp/tb710fu-autorotate
echo 1234 | sudo -S mkdir -p /usr/local/bin
echo 1234 | sudo -S cp /tmp/tb710fu-autorotate /usr/local/bin/tb710fu-autorotate
echo 1234 | sudo -S chmod 755 /usr/local/bin/tb710fu-autorotate
echo 1234 | sudo -S codesign --force --sign - /usr/local/bin/tb710fu-autorotate

echo "[2/6] Building TB710FUControls.app + ControlWidget extension..."
rm -rf /tmp/TB710FUControls.app /tmp/tb710fu-meta
mkdir -p /tmp/TB710FUControls.app/Contents/MacOS /tmp/TB710FUControls.app/Contents/Resources
mkdir -p /tmp/TB710FUControls.app/Contents/PlugIns/TB710FUControlsWidget.appex/Contents/MacOS
mkdir -p /tmp/TB710FUControls.app/Contents/PlugIns/TB710FUControlsWidget.appex/Contents/Resources
mkdir -p /tmp/tb710fu-meta

swiftc -O -parse-as-library -target arm64-apple-macosx26.0 -sdk "$SDK" \
  "$SRC_DIR/HostApp.swift" \
  -o /tmp/TB710FUControls.app/Contents/MacOS/TB710FUControls

cat << EOF > /tmp/tb710fu-meta/ofm.json
{
  "$SRC_DIR/ControlsWidget.swift": {
    "object": "/tmp/tb710fu-meta/ControlsWidget.o",
    "const-values": "/tmp/tb710fu-meta/ControlsWidget.swiftconstvalues"
  }
}
EOF

echo '["AppIntent","SetValueIntent","ControlConfigurationIntent","AppEntity","AppEnum","TransientAppEntity","AppShortcutsProvider","ControlWidget"]' > /tmp/tb710fu-meta/protos.json

swiftc -O -c -parse-as-library -target arm64-apple-macosx26.0 -sdk "$SDK" \
  -module-name TB710FUControlsWidget \
  -emit-const-values \
  -Xfrontend -const-gather-protocols-file -Xfrontend /tmp/tb710fu-meta/protos.json \
  -output-file-map /tmp/tb710fu-meta/ofm.json \
  "$SRC_DIR/ControlsWidget.swift"

swiftc -O -target arm64-apple-macosx26.0 -sdk "$SDK" \
  -Xlinker -e -Xlinker _NSExtensionMain \
  -framework WidgetKit -framework AppIntents -framework SwiftUI -framework Foundation \
  /tmp/tb710fu-meta/ControlsWidget.o \
  -o /tmp/TB710FUControls.app/Contents/PlugIns/TB710FUControlsWidget.appex/Contents/MacOS/TB710FUControlsWidget

echo "[3/6] Extracting AppIntents metadata..."
echo "$SRC_DIR/ControlsWidget.swift" > /tmp/tb710fu-meta/sources.txt
echo "/tmp/tb710fu-meta/ControlsWidget.swiftconstvalues" > /tmp/tb710fu-meta/constvals.txt
xcrun appintentsmetadataprocessor \
  --output /tmp/TB710FUControls.app/Contents/PlugIns/TB710FUControlsWidget.appex/Contents/Resources \
  --toolchain-dir "$TOOLCHAIN" \
  --module-name TB710FUControlsWidget \
  --sdk-root "$SDK" \
  --xcode-version 2600 \
  --platform-family macOS \
  --deployment-target 26.0 \
  --target-triple arm64-apple-macosx26.0 \
  --source-file-list /tmp/tb710fu-meta/sources.txt \
  --swift-const-vals-list /tmp/tb710fu-meta/constvals.txt \
  --force --no-app-shortcuts-localization

cat << 'EOF' > /tmp/TB710FUControls.app/Contents/Info.plist
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key><string>zh_CN</string>
  <key>CFBundleDisplayName</key><string>TB710FU 控制项</string>
  <key>CFBundleExecutable</key><string>TB710FUControls</string>
  <key>CFBundleIdentifier</key><string>com.tb710fu.controls</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>CFBundleName</key><string>TB710FUControls</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>CFBundleSupportedPlatforms</key><array><string>MacOSX</string></array>
  <key>CFBundleVersion</key><string>6</string>
  <key>LSMinimumSystemVersion</key><string>26.0</string>
  <key>LSUIElement</key><true/>
  <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
EOF

cat << 'EOF' > /tmp/TB710FUControls.app/Contents/PlugIns/TB710FUControlsWidget.appex/Contents/Info.plist
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key><string>zh_CN</string>
  <key>CFBundleDisplayName</key><string>TB710FU 控制中心</string>
  <key>CFBundleExecutable</key><string>TB710FUControlsWidget</string>
  <key>CFBundleIdentifier</key><string>com.tb710fu.controls.widget</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>CFBundleName</key><string>TB710FUControlsWidget</string>
  <key>CFBundlePackageType</key><string>XPC!</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>CFBundleSupportedPlatforms</key><array><string>MacOSX</string></array>
  <key>CFBundleVersion</key><string>6</string>
  <key>LSMinimumSystemVersion</key><string>26.0</string>
  <key>NSExtension</key>
  <dict>
    <key>NSExtensionPointIdentifier</key><string>com.apple.widgetkit-extension</string>
  </dict>
</dict>
</plist>
EOF

cat << 'EOF' > /tmp/tb710fu-widget.entitlements
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>com.apple.security.app-sandbox</key><true/>
  <key>com.apple.security.temporary-exception.files.absolute-path.read-write</key>
  <array>
    <string>/Users/Shared/tb710fu_controls/</string>
  </array>
</dict>
</plist>
EOF

echo "[4/6] Installing and signing /Applications/TB710FUControls.app..."
pkill -x TB710FUControls 2>/dev/null || true
echo 1234 | sudo -S rm -rf "$APP"
echo 1234 | sudo -S mv /tmp/TB710FUControls.app "$APP"
echo 1234 | sudo -S codesign --force --sign - --entitlements /tmp/tb710fu-widget.entitlements "$APPEX"
echo 1234 | sudo -S codesign --force --sign - --entitlements /tmp/tb710fu-widget.entitlements "$APP"

echo "[5/6] Installing LaunchAgent com.tb710fu.autorotate..."
mkdir -p "$HOME/Library/LaunchAgents" /Users/Shared/tb710fu_controls
chmod 777 /Users/Shared/tb710fu_controls
if [ ! -f /Users/Shared/tb710fu_controls/autorotate ]; then
  echo 0 > /Users/Shared/tb710fu_controls/autorotate
fi
if [ ! -f /Users/Shared/tb710fu_controls/torch ]; then
  echo 0 > /Users/Shared/tb710fu_controls/torch
fi
if [ ! -f /Users/Shared/tb710fu_controls/dtw ]; then
  echo 1 > /Users/Shared/tb710fu_controls/dtw
fi
if [ ! -f /Users/Shared/tb710fu_controls/nosleep ]; then
  echo 0 > /Users/Shared/tb710fu_controls/nosleep
fi
chmod 666 /Users/Shared/tb710fu_controls/* 2>/dev/null || true

cat << 'EOF' > "$HOME/Library/LaunchAgents/com.tb710fu.autorotate.plist"
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>com.tb710fu.autorotate</string>
  <key>ProgramArguments</key>
  <array>
    <string>/usr/local/bin/tb710fu-autorotate</string>
  </array>
  <key>RunAtLoad</key><true/>
  <key>KeepAlive</key><true/>
  <key>LimitLoadToSessionType</key><string>Aqua</string>
</dict>
</plist>
EOF

launchctl bootout "gui/$(id -u)/com.tb710fu.autorotate" 2>/dev/null || true
launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/com.tb710fu.autorotate.plist"

cat << 'EOF' > "$HOME/Library/LaunchAgents/com.tb710fu.controls.app.plist"
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>com.tb710fu.controls.app</string>
  <key>ProgramArguments</key>
  <array>
    <string>/Applications/TB710FUControls.app/Contents/MacOS/TB710FUControls</string>
  </array>
  <key>RunAtLoad</key><true/>
  <key>KeepAlive</key><false/>
  <key>LimitLoadToSessionType</key><string>Aqua</string>
</dict>
</plist>
EOF

launchctl bootout "gui/$(id -u)/com.tb710fu.controls.app" 2>/dev/null || true
launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/com.tb710fu.controls.app.plist"

echo "[6/6] Registering WidgetKit extension with LaunchServices & pluginkit..."
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$APP"
pluginkit -a "$APPEX"
pluginkit -e use -i com.tb710fu.controls.widget || true
sleep 2
pluginkit -m -v -i com.tb710fu.controls.widget
ls -la "$APPEX/Contents/Resources/Metadata.appintents"
ps aux | grep -E 'TB710FUControls|tb710fu-autorotate' | grep -v grep
echo "INSTALL_COMPLETE"
