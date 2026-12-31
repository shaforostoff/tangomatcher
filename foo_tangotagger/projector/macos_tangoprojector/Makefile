# Tango Projector for macOS 11 and later, Intel and Apple silicon.
#
#   make        build/TangoProjector.app
#   make run

APP := build/TangoProjector.app
SRC := main.swift Client.swift Stage.swift

.PHONY: all run clean

all: $(APP)

build/TangoProjector-%: $(SRC)
	mkdir -p build
	swiftc -O -wmo -target $*-apple-macosx11.0 $(SRC) -o $@

$(APP): build/TangoProjector-arm64 build/TangoProjector-x86_64 Info.plist
	rm -rf $@
	mkdir -p $@/Contents/MacOS
	lipo -create $(filter build/%,$^) -output $@/Contents/MacOS/TangoProjector
	strip -x $@/Contents/MacOS/TangoProjector
	cp Info.plist $@/Contents/
	codesign --force --sign - $@

run: $(APP)
	open $(APP)

clean:
	rm -rf build
