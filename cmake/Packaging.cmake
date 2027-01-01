set(CPACK_PACKAGE_NAME "Clashless")
set(CPACK_PACKAGE_VENDOR "OJDrey")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Clashless - class schedule automation")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Clashless")
# Старий ключ реєстру: за ним інсталятор знаходить і видаляє попередню версію під назвою SmartSchedule.
set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "SmartSchedule")
set(CPACK_PACKAGE_FILE_NAME "Clashless-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_EXECUTABLES "Clashless" "Clashless")
 
if(WIN32)
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_POST_BUILD_SCRIPTS "${CMAKE_CURRENT_LIST_DIR}/UpdateInfo.cmake")
    set(CPACK_NSIS_DISPLAY_NAME "Clashless")
    set(CPACK_NSIS_PACKAGE_NAME "Clashless")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin/Clashless.exe")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "Clashless.exe")
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_CREATE_ICONS_EXTRA "CreateShortCut '$DESKTOP\\\\Clashless.lnk' '$INSTDIR\\\\bin\\\\Clashless.exe'")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA "Delete '$DESKTOP\\\\Clashless.lnk'")
    # Деінсталятор SmartSchedule не може видалити сам себе, тому його залишок прибираємо тут.
    # Якщо в теці ще є bin, стару версію вирішили залишити, і деінсталятор їй потрібен.
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "
  IfFileExists '$PROGRAMFILES64\\\\SmartSchedule\\\\bin\\\\*.*' +3
  Delete '$PROGRAMFILES64\\\\SmartSchedule\\\\Uninstall.exe'
  RMDir '$PROGRAMFILES64\\\\SmartSchedule'
")

    # Інсталятор не може замінити файли відкритої програми, а шаблон CPack цього не перевіряє,
    # тож додаємо перевірку на початок. Назва м'ютекса та сама, що в updateshared.h.
    set(NSIS_TEMPLATE ${CMAKE_ROOT}/Modules/Internal/CPack/NSIS.template.in)
    set(NSIS_START "Function .onInit\n")
    set(NSIS_TEXT "")
    if(EXISTS ${NSIS_TEMPLATE})
        file(READ ${NSIS_TEMPLATE} NSIS_TEXT)
    endif()
    string(FIND "${NSIS_TEXT}" "${NSIS_START}" NSIS_POSITION)
    if(NSIS_POSITION EQUAL -1)
        message(WARNING "Шаблон інсталятора змінився: перевірку, чи закрито програму, не додано.")
    else()
        string(REPLACE "${NSIS_START}" "${NSIS_START}
checkRunning:
  System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w \"Global\\Clashless.Running\") p .r0 ?e'
  Pop $1
  StrCmp $0 0 0 programRunning
  StrCmp $1 5 programRunning programClosed
programRunning:
  System::Call 'kernel32::CloseHandle(p r0)'
  StrCpy $2 \"Close all Clashless windows and click Retry.\"
  StrCmp $LANGUAGE 1058 0 +2
  StrCpy $2 \"Закрийте всі вікна Clashless і натисніть «Повторити».\"
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION $2 /SD IDCANCEL IDRETRY checkRunning
  Abort
programClosed:
" NSIS_TEXT "${NSIS_TEXT}")
    endif()

    # Шлях у реєстрі містить назву видавця. Лишаємо той, що був, поки видавцем вважався Clashless,
    # інакше новий інсталятор не бачитиме записів попередніх версій.
    string(REPLACE "Software\\@CPACK_PACKAGE_VENDOR@\\" "Software\\@CPACK_PACKAGE_NAME@\\" NSIS_TEXT "${NSIS_TEXT}")

    # Шаблон CPack не вказує у властивостях файлу інсталятора ні видавця, ні версії.
    set(NSIS_LEVEL "RequestExecutionLevel admin\n")
    string(REPLACE "${NSIS_LEVEL}" "${NSIS_LEVEL}
  VIProductVersion \"${PROJECT_VERSION}.0\"
  VIFileVersion \"${PROJECT_VERSION}.0\"
  VIAddVersionKey /LANG=1058 \"CompanyName\" \"${CPACK_PACKAGE_VENDOR}\"
  VIAddVersionKey /LANG=1058 \"FileDescription\" \"Clashless - Інсталятор\"
  VIAddVersionKey /LANG=1058 \"FileVersion\" \"${PROJECT_VERSION}.0\"
  VIAddVersionKey /LANG=1058 \"LegalCopyright\" \"© 2026 ${CPACK_PACKAGE_VENDOR}\"
  VIAddVersionKey /LANG=1058 \"ProductName\" \"Clashless\"
  VIAddVersionKey /LANG=1058 \"ProductVersion\" \"${PROJECT_VERSION}.0\"
" NSIS_TEXT "${NSIS_TEXT}")

    if(NSIS_TEXT)
        file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/nsis/NSIS.template.in "${NSIS_TEXT}")
        list(PREPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_BINARY_DIR}/nsis)
    endif()
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
 
include(CPack)