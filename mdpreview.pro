QT       += core gui widgets
CONFIG   += plugin c++14
TEMPLATE  = lib
TARGET    = mdpreview

# 与 notepad-- 自带运行时保持一致：Qt 5.15.2 + MSVC 2019 64 位
# 如需 MinGW 构建，请换成对应 kit，但 DLL 必须是 x64。

# 源文件是 UTF-8，MSVC 默认按本地代码页解释中文字面量，会导致界面文字乱码
win32-msvc* {
    QMAKE_CXXFLAGS += /utf-8
    QMAKE_CFLAGS   += /utf-8
}

# md4c：Markdown -> HTML（MIT，GitHub 方言，GitHub 本身同源实现）
INCLUDEPATH += $$PWD/src $$PWD/src/md4c
SOURCES     += src/mdpreviewplugin.cpp \
               src/md4c/md4c.c \
               src/md4c/md4c-html.c \
               src/md4c/entity.c
HEADERS     += src/pluginGl.h \
               src/md4c/md4c.h \
               src/md4c/md4c-html.h \
               src/md4c/entity.h

# 输出目录（编译后把 mdpreview.dll 复制到 notepad-- 的 plugin 目录）
DESTDIR = $$PWD/bin