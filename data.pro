TEMPLATE = app
TARGET = data_demo
CONFIG += console c++17
CONFIG -= app_bundle
QT = core sql
INCLUDEPATH += .
SOURCES += examples/data_demo.cpp modules/analysis/SessionStore.cpp modules/analysis/SessionAnalysis.cpp modules/analysis/ActionScoring.cpp modules/analysis/SessionExport.cpp modules/analysis/DataManager.cpp modules/analysis/ConfigStore.cpp
win32-msvc:QMAKE_CXXFLAGS += /utf-8
