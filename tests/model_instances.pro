# Reuse the application sources and resources, replacing only its entry point.
include(../leocad.pro)

MODEL_INSTANCE_ROOT = $$clean_path($$PWD/..)

SOURCES -= qt/qtmain.cpp

for(source, SOURCES): MODEL_INSTANCE_SOURCES += $$absolute_path($$source, $$MODEL_INSTANCE_ROOT)
for(header, HEADERS): MODEL_INSTANCE_HEADERS += $$absolute_path($$header, $$MODEL_INSTANCE_ROOT)
for(form, FORMS): MODEL_INSTANCE_FORMS += $$absolute_path($$form, $$MODEL_INSTANCE_ROOT)
for(resource, RESOURCES): MODEL_INSTANCE_RESOURCES += $$absolute_path($$resource, $$MODEL_INSTANCE_ROOT)
for(directory, INCLUDEPATH): MODEL_INSTANCE_INCLUDES += $$absolute_path($$directory, $$MODEL_INSTANCE_ROOT)

SOURCES = $$MODEL_INSTANCE_SOURCES $$PWD/lc_connectionplacement_test.cpp $$PWD/lc_decorate_test.cpp $$PWD/lc_exchange_test.cpp $$PWD/lc_instructions_test.cpp \
	lc_instructionspages_test.cpp \
	lc_instructionswindow_test.cpp \
	lc_mcpinstructions_test.cpp \
	lc_mcplongtools_test.cpp $$PWD/lc_mcpbusy_test.cpp $$PWD/lc_instructionsdata_test.cpp $$PWD/lc_mcpcommands_test.cpp $$PWD/lc_mcplarge_test.cpp $$PWD/lc_mirror_test.cpp $$PWD/lc_modelcheck_test.cpp $$PWD/lc_modelinstance_test.cpp $$PWD/lc_pieceorder_test.cpp $$PWD/lc_povray_test.cpp $$PWD/lc_problems_test.cpp $$PWD/lc_render_test.cpp $$PWD/lc_renderdialog_test.cpp $$PWD/lc_steps_test.cpp $$PWD/lc_stepsuggestion_test.cpp $$PWD/lc_testlibrary.cpp
HEADERS = $$MODEL_INSTANCE_HEADERS $$PWD/lc_connectionplacement_test.h $$PWD/lc_decorate_test.h $$PWD/lc_exchange_test.h $$PWD/lc_instructions_test.h \
	lc_instructionspages_test.h \
	lc_instructionswindow_test.h \
	lc_mcpinstructions_test.h \
	lc_mcplongtools_test.h $$PWD/lc_mcpbusy_test.h $$PWD/lc_instructionsdata_test.h $$PWD/lc_mcpcommands_test.h $$PWD/lc_mcplarge_test.h $$PWD/lc_mcptestproject.h $$PWD/lc_mcptestthreads.h $$PWD/lc_mirror_test.h $$PWD/lc_modelcheck_test.h $$PWD/lc_pieceorder_test.h $$PWD/lc_povray_test.h $$PWD/lc_problems_test.h $$PWD/lc_render_test.h $$PWD/lc_rendertestproject.h $$PWD/lc_renderdialog_test.h $$PWD/lc_steps_test.h $$PWD/lc_stepsuggestion_test.h $$PWD/lc_testlibrary.h $$PWD/lc_testmemorylimit.h
FORMS = $$MODEL_INSTANCE_FORMS
RESOURCES = $$MODEL_INSTANCE_RESOURCES
INCLUDEPATH = $$MODEL_INSTANCE_INCLUDES
PRECOMPILED_HEADER = $$MODEL_INSTANCE_ROOT/common/lc_global.h
win32-msvc*: PRECOMPILED_SOURCE = $$MODEL_INSTANCE_ROOT/common/lc_global.cpp

QT += testlib
CONFIG += console testcase
CONFIG -= app_bundle
TARGET = leocad_modelinstance_tests
QMAKE_INFO_PLIST = $$MODEL_INSTANCE_ROOT/qt/Info.plist
RC_ICONS =
QMAKE_BUNDLE_DATA =
INSTALLS =
QMAKE_EXTRA_COMPILERS =
