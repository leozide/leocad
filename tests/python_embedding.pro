TEMPLATE = app
TARGET = leocad_python_embedding_test
CONFIG += console
CONFIG -= app_bundle
QT += core gui widgets opengl network xml concurrent printsupport

greaterThan(QT_MAJOR_VERSION, 5) {
	QT += openglwidgets
}

CONFIG += c++17 precompile_header
PRECOMPILED_HEADER = ../common/lc_global.h

LC_PYTHON_PROJECT_ROOT = $$clean_path($$_PRO_FILE_PWD_/..)
include(../common/python/python.pri)

INCLUDEPATH += ../common ../common/python
SOURCES += \
	../common/python/lc_pythonruntime.cpp \
	python_embedding_test.cpp

HEADERS += ../common/python/lc_pythonruntime.h

DEFINES += LC_PYTHON_TEST_INITIALIZATION_FAILURE
