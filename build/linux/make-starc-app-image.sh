#!/bin/sh

#
# $1 - application version
#

#
# Prepare folders structure
#
APP_IMAGE_DIR="appdir"
mkdir $APP_IMAGE_DIR/lib
mkdir $APP_IMAGE_DIR/plugins
mkdir $APP_IMAGE_DIR/crashpad
ls -l $APP_IMAGE_DIR

#
# Copy application binaries
#
APP_BIN_DIR="../../src/_build"
ls -l $APP_BIN_DIR
cp $APP_BIN_DIR/starcapp $APP_IMAGE_DIR/starc
cp $APP_BIN_DIR/libcorelib.so $APP_IMAGE_DIR/lib/
cp $APP_BIN_DIR/plugins/*.so $APP_IMAGE_DIR/plugins/

#
# Copy crashpad_handler
#
if [ ! -f "$APP_BIN_DIR/crashpad/crashpad_handler" ]; then
    echo "Error: crashpad_handler not found in $APP_BIN_DIR/crashpad/"
    echo "Make sure crashpad was built and copied during the build process."
    exit 1
fi
cp $APP_BIN_DIR/crashpad/crashpad_handler $APP_IMAGE_DIR/crashpad/
chmod +x $APP_IMAGE_DIR/crashpad/crashpad_handler

#
# Copy flathub required files
#
FLATHUB_DIR="flathub/share"
ls -l $FLATHUB_DIR
cp -R $FLATHUB_DIR $APP_IMAGE_DIR

#
# Add licence files
#
LICENSE_DIR="$APP_IMAGE_DIR/share/licenses/dev.storyapps.starc"
install -Dm644 ../../LICENSE "$LICENSE_DIR/GPL-3.0.txt" || exit 1
install -Dm644 ../../LICENSE-FLATPAK "$LICENSE_DIR/LICENSE-FLATPAK-v1.0.txt" || exit 1

#
# Make installer
#
wget -c -nv "https://github.com/probonopd/linuxdeployqt/releases/download/continuous/linuxdeployqt-continuous-x86_64.AppImage" -O linuxdeployqt
chmod a+x linuxdeployqt
./linuxdeployqt appdir/starc -no-copy-copyright-files -no-translations -always-overwrite -exclude-libs=libqsqlmimer,libqsqloci -extra-plugins=platforms,wayland-decoration-client,wayland-graphics-integration-client,wayland-shell-integration -executable=appdir/plugins/libcoreplugin.so -appimage -unsupported-allow-new-glibc
mv *.AppImage starc-setup.AppImage
