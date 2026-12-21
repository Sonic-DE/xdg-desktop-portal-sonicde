ecm_add_tests(
    xdgshortcuttest.cpp

    LINK_LIBRARIES Qt::Test Qt::Gui
)
target_link_libraries(xdgshortcuttest Qt::GuiPrivate xdg-desktop-portal-kde-backend)

add_test(NAME servicereplacementtest
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/servicereplacementtest.py
        $<TARGET_FILE:xdg-desktop-portal-sonicde> $<TARGET_FILE:xdg-desktop-portal-kde>
)
set_tests_properties(servicereplacementtest PROPERTIES
    LABELS "integration"
    SKIP_RETURN_CODE 77
    TIMEOUT 90
)

add_test(NAME settingsportaltest
    COMMAND python3 -B ${CMAKE_CURRENT_SOURCE_DIR}/settingsportaltest.py
        $<TARGET_FILE:xdg-desktop-portal-sonicde> $<TARGET_FILE:xdg-desktop-portal-kde>
)
set_tests_properties(settingsportaltest PROPERTIES
    LABELS "integration"
    SKIP_RETURN_CODE 77
    TIMEOUT 90
)

add_test(
    NAME colorschemetest
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/colorschemetest.py
)
set_tests_properties(colorschemetest PROPERTIES ENVIRONMENT "CMAKE_RUNTIME_OUTPUT_DIRECTORY=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set_tests_properties(colorschemetest PROPERTIES
    ENVIRONMENT "CMAKE_RUNTIME_OUTPUT_DIRECTORY=$<TARGET_FILE_DIR:xdg-desktop-portal-sonicde>;PORTAL_SERVICE_NAME=org.freedesktop.impl.portal.desktop.sonicde;PORTAL_EXECUTABLE_NAME=xdg-desktop-portal-sonicde"
    LABELS "unit"
)

ecm_add_test(inputcapturebarriertest.cpp TEST_NAME inputcapturebarriertest LINK_LIBRARIES xdg-desktop-portal-kde-backend Qt::Test Qt::Gui)

# Pure unit tests for the X11 replacement components
set(_x11_unit_tests
    x11capturetest
    x11workertest
    pipewirestreamtest
    x11inputtest
    xeismountertest
    x11clipboardprotocoltest
    portalhelperstest
    filechooserparenttest
    usbportaltest
)

foreach(_test IN LISTS _x11_unit_tests)
    ecm_add_test(${_test}.cpp
        TEST_NAME ${_test}
        LINK_LIBRARIES
            Qt::Test
            Qt::Core
            Qt::Gui
            Qt::Widgets
            Qt::DBus
            Qt::Qml
            xdg-desktop-portal-kde-backend
            PkgConfig::XCB
            PkgConfig::XCB_COMPOSITE
            PkgConfig::XCB_XFIXES
            PkgConfig::XCB_RANDR
            PkgConfig::XCB_XTEST
            PkgConfig::XKB
            PkgConfig::XKB_X11
            PkgConfig::PIPEWIRE
            PkgConfig::LIBEIS
    )
    target_include_directories(${_test} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    set_tests_properties(${_test} PROPERTIES LABELS "unit")
endforeach()

add_executable(screencastsessiontest screencastsessiontest.cpp)
target_include_directories(screencastsessiontest PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(screencastsessiontest PRIVATE
    xdg-desktop-portal-kde-backend Qt::Test Qt::Widgets Qt::DBus KF6::StatusNotifierItem KF6::I18n PkgConfig::PIPEWIRE
)
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
if(DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME screencastsessiontest
        COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:screencastsessiontest>
    )
    set_tests_properties(screencastsessiontest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        LABELS "unit"
        TIMEOUT 30
    )
endif()

add_executable(settingsportaltest settingsportaltest.cpp)
target_link_libraries(settingsportaltest PRIVATE
    xdg-desktop-portal-kde-backend Qt::Test Qt::DBus Qt::Widgets KF6::ConfigCore
)
if(DBUS_RUN_SESSION_EXECUTABLE)
    # Keep the existing Python integration test named settingsportaltest.
    add_test(NAME settingsportalunittest
        COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:settingsportaltest>
    )
    set_tests_properties(settingsportalunittest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;DISPLAY=invalid-display"
        LABELS "unit"
        TIMEOUT 30
    )
endif()

add_executable(clipboardportaltest clipboardportaltest.cpp)
target_link_libraries(clipboardportaltest PRIVATE
    xdg-desktop-portal-kde-backend Qt::Test Qt::DBus Qt::Widgets KF6::StatusNotifierItem KF6::I18n PkgConfig::PIPEWIRE PkgConfig::XCB
)
if(DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME clipboardportaltest
        COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:clipboardportaltest>
    )
    set_tests_properties(clipboardportaltest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;DISPLAY=invalid-display"
        LABELS "unit"
        TIMEOUT 60
    )
endif()

set_tests_properties(usbportaltest PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=xcb;QML_IMPORT_PATH=$<TARGET_FILE_DIR:usbportaltest>;QML2_IMPORT_PATH=$<TARGET_FILE_DIR:usbportaltest>"
)
target_link_libraries(usbportaltest xdg-desktop-portal-kde-backendplugin)
set_tests_properties(filechooserparenttest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=xcb")
target_link_libraries(filechooserparenttest Qt::Widgets KF6::ConfigCore KF6::KIOFileWidgets)

set(_test_portal_prefix ${CMAKE_CURRENT_BINARY_DIR}/test-prefix)
set(_test_portal_dir ${_test_portal_prefix}/share/xdg-desktop-portal/portals)
set(_test_config_dir ${_test_portal_prefix}/share/xdg-desktop-portal)
set(_test_dbus_dir ${_test_portal_prefix}/share/dbus-1/services)
file(MAKE_DIRECTORY ${_test_portal_dir} ${_test_config_dir} ${_test_dbus_dir})
configure_file(test-sonicde.portal.in ${_test_portal_dir}/sonicde-test.portal @ONLY)
configure_file(test-sonicde-portals.conf.in ${_test_config_dir}/sonicde-portals.conf @ONLY)
configure_file(org.freedesktop.impl.portal.desktop.sonicde.test.service.in ${_test_dbus_dir}/org.freedesktop.impl.portal.desktop.sonicde.test.service @ONLY)

add_executable(xdg-desktop-portal-sonicde-test screencasttestbackend.cpp)
target_include_directories(xdg-desktop-portal-sonicde-test PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(xdg-desktop-portal-sonicde-test PRIVATE
    xdg-desktop-portal-kde-backend
    Qt::Core
    Qt::DBus
    Qt::Gui
    Qt::Widgets
    Qt::PrintSupport
    Qt::QuickWidgets
    Qt::Quick
    Qt::Qml
    KF6::CoreAddons
    KF6::ConfigCore
    KF6::ConfigGui
    KF6::GlobalAccel
    KF6::I18n
    KF6::I18nQml
    KF6::Notifications
    KF6::Service
    KF6::WidgetsAddons
    KF6::WindowSystem
    KF6::IconThemes
    KF6::StatusNotifierItem
    KF6::Crash
    PkgConfig::PIPEWIRE
)

add_executable(directbackendclient directbackendclient.cpp)
target_link_libraries(directbackendclient PRIVATE
    Qt::Core
    Qt::DBus
    Qt::Gui
    Qt::Widgets
    PkgConfig::PIPEWIRE
)

add_test(NAME directbackendproducertest COMMAND directbackendclient)
set_tests_properties(directbackendproducertest PROPERTIES
    ENVIRONMENT "XDP_SONICDE_TEST_BACKEND=$<TARGET_FILE:xdg-desktop-portal-sonicde-test>;QT_QPA_PLATFORM=xcb;XDG_CURRENT_DESKTOP=SonicDE:KDE"
    LABELS "live;direct-producer"
    SKIP_RETURN_CODE 77
)

add_test(NAME sandboxfrontendtest COMMAND directbackendclient)
set_tests_properties(sandboxfrontendtest PROPERTIES
    ENVIRONMENT "XDP_SONICDE_TEST_BACKEND=$<TARGET_FILE:xdg-desktop-portal-sonicde-test>;QT_QPA_PLATFORM=xcb;XDG_CURRENT_DESKTOP=SonicDE:KDE"
    LABELS "live;sandbox"
    SKIP_RETURN_CODE 77
)

add_test(NAME manualchooservalidationtest COMMAND directbackendclient)
set_tests_properties(manualchooservalidationtest PROPERTIES
    ENVIRONMENT "XDP_SONICDE_TEST_BACKEND=$<TARGET_FILE:xdg-desktop-portal-sonicde-test>;QT_QPA_PLATFORM=xcb;XDG_CURRENT_DESKTOP=SonicDE:KDE"
    LABELS "manual;interactive"
    SKIP_RETURN_CODE 77
)
