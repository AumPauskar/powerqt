cmake_minimum_required(VERSION 3.19)

project(powerqt LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

qt_standard_project_setup()

qt_add_executable(powerqt
    WIN32 MACOSX_BUNDLE

    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    batterymanager.h
    batterymanager.cpp
    powerqt.desktop
)

target_link_libraries(powerqt
    PRIVATE
        Qt::Core
        Qt::Widgets
)

include(GNUInstallDirs)

configure_file(powerqt.service.in ${CMAKE_CURRENT_BINARY_DIR}/powerqt.service @ONLY)

install(TARGETS powerqt
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(FILES
    config.json
    DESTINATION ${CMAKE_INSTALL_DATADIR}/powerqt
)

install(FILES
    powerqt.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/powerqt.service
    DESTINATION lib/systemd/system
)

install(FILES
    powerqt.tmpfiles
    DESTINATION lib/tmpfiles.d
    RENAME powerqt.conf
)

install(CODE "
    set(_wants_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/systemd/system/multi-user.target.wants\")
    file(MAKE_DIRECTORY \"\${_wants_dir}\")
    file(CREATE_LINK \"../powerqt.service\" \"\${_wants_dir}/powerqt.service\" SYMBOLIC)
")
