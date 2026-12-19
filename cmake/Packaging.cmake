set(CPACK_PACKAGE_NAME "Clashless")
set(CPACK_PACKAGE_VENDOR "Clashless")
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
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
 
include(CPack)