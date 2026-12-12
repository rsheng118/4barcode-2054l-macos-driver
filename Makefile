CC := xcrun clang
MACOSX_DEPLOYMENT_TARGET ?= 11.0
CFLAGS := -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror \
	-Wno-deprecated-declarations -arch arm64 \
	-mmacosx-version-min=$(MACOSX_DEPLOYMENT_TARGET)
LDLIBS := -lcups
BUILD := build
FILTER := $(BUILD)/rasterto2054l
STAGE := $(BUILD)/root
DRIVER := Library/Printers/4Barcode2054L
PPDDIR := Library/Printers/PPDs/Contents/Resources

.PHONY: all test sanitize stage validate validate-strict package install uninstall clean
all: $(FILTER)

$(BUILD):
	mkdir -p "$@"

$(FILTER): src/rasterto2054l.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o "$@" $(LDLIBS)
	codesign --force --sign - "$@"

$(BUILD)/test-driver: tests/test_driver.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o "$@" $(LDLIBS) \
		-framework CoreGraphics -framework CoreText -framework CoreFoundation

test: $(FILTER) $(BUILD)/test-driver validate
	"$(BUILD)/test-driver" "$(FILTER)" ppd/4B-2054L.ppd
	/bin/bash tests/pdf-pipeline.sh

sanitize: $(BUILD)/test-driver
	$(CC) $(CFLAGS) -O1 -g -fsanitize=address,undefined src/rasterto2054l.c \
		-o "$(BUILD)/rasterto2054l-sanitize" $(LDLIBS)
	"$(BUILD)/test-driver" "$(BUILD)/rasterto2054l-sanitize" ppd/4B-2054L.ppd

stage: $(FILTER)
	install -d "$(STAGE)/$(DRIVER)/Filter" "$(STAGE)/$(PPDDIR)"
	install -m 0755 "$(FILTER)" "$(STAGE)/$(DRIVER)/Filter/rasterto2054l"
	install -m 0644 ppd/4B-2054L.ppd "$(STAGE)/$(PPDDIR)/4B-2054L-native.ppd"
	install -m 0644 LICENSE "$(STAGE)/$(DRIVER)/LICENSE"
	install -m 0755 scripts/uninstall.sh "$(STAGE)/$(DRIVER)/uninstall.sh"

validate: stage
	cupstestppd -v -I filters ppd/4B-2054L.ppd
	lipo -verify_arch arm64 "$(FILTER)"
	codesign --verify --strict "$(FILTER)"

validate-strict:
	cupstestppd -v ppd/4B-2054L.ppd

package: test
	/bin/bash scripts/package.sh

install: package
	sudo -A /usr/sbin/installer -pkg "$(CURDIR)/build/4B-2054L-0.1.0-arm64.pkg" -target /

uninstall:
	sudo -A /bin/bash scripts/uninstall.sh

clean:
	rm -f "$(BUILD)/rasterto2054l" "$(BUILD)/rasterto2054l-sanitize" "$(BUILD)/test-driver"
