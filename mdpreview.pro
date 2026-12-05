QT       += core gui widgets
CONFIG   += plugin
TEMPLATE  = lib
TARGET    = mdpreview

# 与 notepad-- 自带运行时保持一致：Qt 5.15.2 + MSVC 2019 64 位
# 如需 MinGW 构建，请换成对应 kit，但 DLL 必须是 x64。

VERSION      = 1.0.0
INCLUDEPATH += $$PWD/src
SOURCES     += src/mdpreviewplugin.cpp
HEADERS     += src/pluginGl.h

# 输出目录（编译后把 mdpreview.dll 复制到 notepad-- 的 plugin 目录）
DESTDIR = $$PWD/bin