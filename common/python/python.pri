# Shared qmake integration for the opt-in embedded Python build.

isEmpty(LC_PYTHON_PROJECT_ROOT): LC_PYTHON_PROJECT_ROOT = $$_PRO_FILE_PWD_
LC_PYTHON_SCRIPT = $$shell_quote($$clean_path($$LC_PYTHON_PROJECT_ROOT/tools/python/prepare_python.py))

win32 {
	LC_PYTHON_TARGET = windows-x86_64
	LC_PYTHON_PREPARE = py -3 $$LC_PYTHON_SCRIPT --target windows-x86_64
} else:macx {
	contains(QMAKE_APPLE_DEVICE_ARCHS, x86_64):contains(QMAKE_APPLE_DEVICE_ARCHS, arm64) {
		LC_PYTHON_TARGET = macos-universal
	} else:contains(QMAKE_APPLE_DEVICE_ARCHS, x86_64) {
		LC_PYTHON_TARGET = macos-x86_64
	} else:contains(QMAKE_APPLE_DEVICE_ARCHS, arm64) {
		LC_PYTHON_TARGET = macos-arm64
	} else:equals(QMAKE_HOST.arch, arm64):equals(QMAKE_HOST.os, Darwin) {
		LC_PYTHON_TARGET = macos-arm64
	} else {
		LC_PYTHON_TARGET = macos-x86_64
	}
	LC_PYTHON_PREPARE = python3 $$LC_PYTHON_SCRIPT --target $$LC_PYTHON_TARGET
} else:unix {
	LC_PYTHON_TARGET = linux-x86_64
	LC_PYTHON_PREPARE = python3 $$LC_PYTHON_SCRIPT --target linux-x86_64
} else {
	error("Python embedding has no dependency target for this platform.")
}

LC_PYTHON_VERIFY = $$LC_PYTHON_PREPARE --verify-only
!system($$LC_PYTHON_VERIFY) {
	error("Python inputs are missing or stale. Run: $$LC_PYTHON_PREPARE")
}

LC_PYTHON_GENERATED_PRI = $$clean_path($$LC_PYTHON_PROJECT_ROOT/build/python/$$LC_PYTHON_TARGET/python.pri)
!exists($$LC_PYTHON_GENERATED_PRI) {
	error("Generated Python qmake inputs are missing. Run: $$LC_PYTHON_PREPARE")
}
include($$LC_PYTHON_GENERATED_PRI)

!exists($$LC_PYTHON_INCLUDE/Python.h) {
	error("Prepared CPython headers are missing or stale. Run: $$LC_PYTHON_PREPARE")
}
!exists($$LC_PYTHON_INCLUDE/pybind11/embed.h) {
	error("Prepared pybind11 headers are missing or stale. Run: $$LC_PYTHON_PREPARE")
}
isEmpty(LC_PYTHON_LINK) {
	error("Prepared CPython link inputs are missing or stale. Run: $$LC_PYTHON_PREPARE")
}

INCLUDEPATH += $$LC_PYTHON_INCLUDE
DEFINES += LC_ENABLE_PYTHON=1
!contains(CONFIG, python_package) {
	DEFINES += LC_PYTHON_BUILD_RUNTIME_PATH=\\\"$$LC_PYTHON_RUNTIME\\\"
}
