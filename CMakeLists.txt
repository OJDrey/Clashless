cmake_minimum_required(VERSION 3.19)
project(Clashless VERSION 1.21.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network Sql PrintSupport Svg LinguistTools)
if(Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0")
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

qt_standard_project_setup()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/QXlsx/QXlsx/CMakeLists.txt)
    set(QXLSX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/QXlsx/QXlsx)
else()
    include(FetchContent)
    FetchContent_Declare(
        QXlsx
        GIT_REPOSITORY https://github.com/QtExcel/QXlsx.git
        GIT_TAG        v1.5.1
        SOURCE_SUBDIR  no_cmake_subdir
    )
    FetchContent_MakeAvailable(QXlsx)
    set(QXLSX_DIR ${qxlsx_SOURCE_DIR}/QXlsx)
endif()

file(GLOB QXLSX_SOURCES CONFIGURE_DEPENDS ${QXLSX_DIR}/source/*.cpp)
file(GLOB QXLSX_HEADERS CONFIGURE_DEPENDS ${QXLSX_DIR}/header/*.h)
set_source_files_properties(${QXLSX_SOURCES} PROPERTIES COMPILE_DEFINITIONS
    "QT_NO_KEYWORDS;QT_NO_CAST_TO_ASCII;QT_NO_CAST_FROM_ASCII;QT_NO_URL_CAST_FROM_STRING;QT_NO_CAST_FROM_BYTEARRAY;QT_USE_QSTRINGBUILDER;QT_NO_SIGNALS_SLOTS_KEYWORDS;QT_USE_FAST_OPERATOR_PLUS")

configure_file(version.h.in ${CMAKE_CURRENT_BINARY_DIR}/version.h @ONLY)

# Переклад інтерфейсу. Після зміни текстів у коді: cmake --build build --target update_translations,
# потім перекласти нові рядки у файлі .ts (Qt Linguist або текстовий редактор).
set(TRANSLATION_TS ${CMAKE_CURRENT_SOURCE_DIR}/translations/clashless_en.ts)
set(TRANSLATION_QM ${CMAKE_CURRENT_BINARY_DIR}/clashless_en.qm)
add_custom_command(OUTPUT ${TRANSLATION_QM}
    COMMAND Qt6::lrelease -silent ${TRANSLATION_TS} -qm ${TRANSLATION_QM}
    DEPENDS ${TRANSLATION_TS}
    VERBATIM)
add_custom_target(translations DEPENDS ${TRANSLATION_QM})
add_custom_target(update_translations
    COMMAND Qt6::lupdate -no-obsolete -locations none . -ts ${TRANSLATION_TS}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    VERBATIM)

function(add_translations target)
    qt_add_resources(${target} translations PREFIX /i18n BASE ${CMAKE_CURRENT_BINARY_DIR} FILES ${TRANSLATION_QM})
    add_dependencies(${target} translations)
endfunction()

# Робота з базою: програмі й тестам потрібні ті самі файли.
set(DATABASE_SOURCES
    databasemanager.h databasemanager.cpp
    databaseutils.h
    databaseschema.cpp
    databasereferences.cpp
    databaseschedule.cpp
    databaseplan.cpp
    databasesubstitutions.cpp
    databasebackup.cpp
    language.h language.cpp
    undolog.h undolog.cpp
    lessontypes.h
    autobackup.h autobackup.cpp
    curriculum.h curriculum.cpp
    demodata.h demodata.cpp
)

qt_add_executable(Clashless
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.h mainwindow.cpp mainwindowfiles.cpp
    ${DATABASE_SOURCES}
    addentrydialog.h addentrydialog.cpp
    lessonactions.h lessonactions.cpp
    bellsdialog.h bellsdialog.cpp
    referencedialog.h referencedialog.cpp
    referenceconfigs.h referenceconfigs.cpp
    csvutils.h
    messages.h
    filedialogs.h
    weekcycle.h
    tablefile.h
    themepalette.h
    theme.h theme.cpp
    lineicon.h lineicon.cpp
    icons.qrc
    scheduleanalysis.h
    schedulefilter.h
    studycalendar.h studycalendar.cpp
    substitutionsdialog.h substitutionsdialog.cpp
    substitutionreportdialog.h substitutionreportdialog.cpp
    lessonchangesdialog.h lessonchangesdialog.cpp
    weekdialog.h weekdialog.cpp
    report.h report.cpp
    reportoutput.h reportoutput.cpp
    schedulesite.h schedulesite.cpp
    schedulesitedialog.h schedulesitedialog.cpp
    icalendar.h icalendar.cpp
    calendarexportdialog.h calendarexportdialog.cpp
    schedulegrid.h schedulegrid.cpp
    filterbar.h filterbar.cpp
    namecombo.h
    schedulehtml.h schedulehtml.cpp
    schedulexlsx.h schedulexlsx.cpp exportstyle.h
    namelookup.h
    groupchecklist.h
    groupsubjectsdialog.h groupsubjectsdialog.cpp
    subjectcombo.h
    schedulegenerator.h schedulegenerator.cpp
    plandialog.h plandialog.cpp
    generatedialog.h generatedialog.cpp
    scheduleimporter.h scheduleimporter.cpp
    importscheduledialog.h importscheduledialog.cpp
    conflictreportdialog.h conflictreportdialog.cpp
    entityscheduledialog.h entityscheduledialog.cpp
    workloaddialog.h workloaddialog.cpp
    roomloaddialog.h roomloaddialog.cpp
    teacherwishesdialog.h teacherwishesdialog.cpp
    saturdaydialog.h saturdaydialog.cpp
    daysoffdialog.h daysoffdialog.cpp
    autobackupdialog.h autobackupdialog.cpp
    setupwizard.h setupwizard.cpp
    updatepolicy.h updateshared.h
    updater.h updater.cpp
    updatedialog.h updatedialog.cpp
    updatemanager.h updatemanager.cpp
    userguide.h userguide.cpp guide.qrc
    ${QXLSX_SOURCES}
    ${QXLSX_HEADERS}
)

add_translations(Clashless)

if(MINGW)
    set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> <DEFINES> -O coff <FLAGS> <SOURCE> <OBJECT>")
endif()

if(WIN32 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/app.ico)
    target_sources(Clashless PRIVATE app.rc)
endif()

target_include_directories(Clashless PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${QXLSX_DIR}/header)

target_link_libraries(Clashless
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Network
        Qt6::Sql
        Qt6::PrintSupport
        Qt6::Svg
        Qt6::GuiPrivate
)

# Qt Creator пропонує запускати лише позначені так програми, тож помічник оновлення не потрапляє до списку.
set_target_properties(Clashless PROPERTIES FOLDER qtc_runnable)

if(WIN32)
    target_link_libraries(Clashless PRIVATE dwmapi)

    # Помічник оновлення працює, коли файли програми замінюються, тому не залежить від її бібліотек.
    configure_file(updatehelper.rc.in updatehelper.rc @ONLY)
    add_executable(ClashlessUpdate WIN32 updatehelper.cpp updateshared.h ${CMAKE_CURRENT_BINARY_DIR}/updatehelper.rc)
    set_target_properties(ClashlessUpdate PROPERTIES AUTOMOC OFF AUTORCC OFF)
    target_compile_definitions(ClashlessUpdate PRIVATE UNICODE _UNICODE)
    target_link_libraries(ClashlessUpdate PRIVATE bcrypt comctl32 ole32 shell32)
    if(MINGW)
        target_link_options(ClashlessUpdate PRIVATE -static)
    elseif(MSVC)
        target_compile_options(ClashlessUpdate PRIVATE /utf-8)
        target_link_options(ClashlessUpdate PRIVATE /MANIFEST:NO)
    endif()
    add_dependencies(Clashless ClashlessUpdate)
    install(TARGETS ClashlessUpdate RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(TARGETS Clashless
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(FILES icons/LICENSE DESTINATION licenses RENAME Lucide.txt)

qt_generate_deploy_app_script(
    TARGET Clashless
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

include(cmake/Packaging.cmake)

option(SMARTSCHEDULE_BUILD_TESTS "Build unit tests" OFF)
if(SMARTSCHEDULE_BUILD_TESTS)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(tst_smartschedule
        tests/tst_smartschedule.cpp
        ${DATABASE_SOURCES}
        namelookup.h subjectcombo.h
        schedulegenerator.h schedulegenerator.cpp
        scheduleimporter.h scheduleimporter.cpp
        scheduleanalysis.h schedulefilter.h
        studycalendar.h studycalendar.cpp
        icalendar.h icalendar.cpp
        schedulehtml.h schedulehtml.cpp
        schedulexlsx.h schedulexlsx.cpp exportstyle.h
        report.h report.cpp
        schedulesite.h schedulesite.cpp
        schedulegrid.h schedulegrid.cpp
        lineicon.h lineicon.cpp icons.qrc
        csvutils.h tablefile.h filedialogs.h weekcycle.h themepalette.h
        updatepolicy.h updateshared.h
        updater.h updater.cpp
        userguide.h userguide.cpp guide.qrc
        ${QXLSX_SOURCES}
        ${QXLSX_HEADERS}
    )
    add_translations(tst_smartschedule)
    target_include_directories(tst_smartschedule PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${QXLSX_DIR}/header)
    target_link_libraries(tst_smartschedule PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Sql Qt6::Svg Qt6::GuiPrivate Qt6::Test)
    target_compile_definitions(tst_smartschedule PRIVATE SCHEMA_SQL="${CMAKE_CURRENT_SOURCE_DIR}/db/schema.sql" SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" CMAKE_PROGRAM="${CMAKE_COMMAND}")
    set_target_properties(tst_smartschedule PROPERTIES FOLDER qtc_runnable)
    # У Windows вивід тестів до ctest не доходить, тому пишемо його й у файл.
    add_test(NAME tst_smartschedule COMMAND tst_smartschedule -o ${CMAKE_CURRENT_BINARY_DIR}/test-results.txt,txt -o -,txt)
    if(UNIX AND NOT APPLE)
        # Тести не відкривають вікон, тому працюють і на сервері без графічного середовища.
        set_tests_properties(tst_smartschedule PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
    endif()
endif()