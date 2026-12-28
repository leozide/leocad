TEMPLATE = app
TARGET = leocad_tests

CONFIG += console testcase
equals(QT_MAJOR_VERSION, 5):lessThan(QT_MINOR_VERSION, 12) {
	CONFIG += c++1z
	win32-msvc*: QMAKE_CXXFLAGS += /std:c++17
	else: QMAKE_CXXFLAGS += -std=c++17
} else {
	CONFIG += c++17
}
CONFIG -= app_bundle

QT += concurrent network opengl printsupport testlib widgets

greaterThan(QT_MAJOR_VERSION, 5) {
	QT += openglwidgets
}

INCLUDEPATH += ../common

HEADERS += \
	../common/lc_mcpprotocol.h \
	../common/lc_mcpruntime.h \
	../common/lc_mcpstdio.h \
	lc_mcpteststdio.h \
	lc_tests.h

SOURCES += \
	../common/lc_instructionslayout.cpp \
	../common/lc_math.cpp \
	../common/lc_mcphttp.cpp \
	../common/lc_mcpprotocol.cpp \
	../common/lc_mcpruntime.cpp \
	../common/lc_mcpserver.cpp \
	../common/lc_mcpstdio.cpp \
	../common/lc_objectproperty.cpp \
	../common/lc_partkeywords.cpp \
	lc_instructionslayout_test.cpp \
	lc_math_test.cpp \
	lc_mcp_test.cpp \
	lc_mcpserver_test.cpp \
	lc_mcpstdio_test.cpp \
	lc_mcptasks_test.cpp \
	lc_objecthistory_test.cpp \
	lc_objectproperty_test.cpp \
	lc_partkeywords_test.cpp \
	main.cpp
