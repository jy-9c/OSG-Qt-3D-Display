QT += widgets network

CONFIG += c++17

TARGET = OSG_Qt_sub

SOURCES += \
    main.cpp \
    mainwindow.cpp \
    osgviewwidget.cpp \
    controlpanel.cpp \
    infopanel.cpp \
    aircraftparamspanel.cpp \
    sceneassistantclient.cpp \
    sceneassistanttools.cpp \
    sceneassistantpanel.cpp

HEADERS += \
    mainwindow.h \
    osgviewwidget.h \
    controlpanel.h \
    infopanel.h \
    aircraftparamspanel.h \
    sceneassistantclient.h \
    sceneassistanttools.h \
    sceneassistantpanel.h

FORMS += \
    mainwindow.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target

# dock use
ADS_OUT_ROOT = $${OUT_PWD}/..
DESTDIR = $${ADS_OUT_ROOT}/lib
CONFIG += debug_and_release
adsBuildStatic {
    DEFINES += ADS_STATIC
}

LIBS += -L$${ADS_OUT_ROOT}/lib
include(../ads.pri)
INCLUDEPATH += ../src
DEPENDPATH += ../src

# OSG 场景桥接 DLL（MSVC 预编译、纯 C 接口；MinGW 侧用导入库 libosg_bridge.a 链接）
# 必须写导入库的完整路径：若写成 -L../osg_bridge -losg_bridge，MinGW ld 会优先命中输出目录
# lib/ 下上一次部署的旧 osg_bridge.dll（-L 中输出目录排在前面），导致新增导出函数报 undefined reference。
INCLUDEPATH += $$PWD/../osg_bridge
DEPENDPATH += $$PWD/../osg_bridge
LIBS += $$PWD/../osg_bridge/libosg_bridge.a

# 构建后把 OSG 运行时（DLL / 插件 / assets / osg_bridge.dll）部署到 exe 所在目录
win32 {
    DEPLOY_BAT_WIN = $$system_path($$PWD/../deploy_runtime.bat)
    DEPLOY_OUT_WIN = $$system_path($$DESTDIR)
    QMAKE_POST_LINK += cmd /c $$DEPLOY_BAT_WIN $$DEPLOY_OUT_WIN
}
