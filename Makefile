# customizations -- convenience targets around the CMake cross build.
# Prerequisites: mingw-w64-gcc + cmake (see README.md).

BUILD := build
TOOLCHAIN := cmake/mingw64.cmake

.PHONY: all build check clean container-build
all: build

build: $(BUILD)/customizations.exe

# cmake -B is idempotent: reconfigures only when the inputs below change.
$(BUILD)/customizations.exe: customizations.c CMakeLists.txt $(TOOLCHAIN)
	cmake -B $(BUILD) -DCMAKE_TOOLCHAIN_FILE=$(TOOLCHAIN)
	cmake --build $(BUILD)

# Warnings gate, independent of CMake's cached flags.
check:
	x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -Werror -fsyntax-only customizations.c

clean:
	rm -rf $(BUILD)

# Build inside the Debian container (Containerfile); needs only podman on the host.
container-build:
	podman build -t customizations-builder .
	podman run --rm -v "$(CURDIR):/work:Z" -w /work customizations-builder $(MAKE) build
