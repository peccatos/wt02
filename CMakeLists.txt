cmake_minimum_required(VERSION 3.16)
project(SystemWidget LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Включаем автоматическую генерацию мета-объектов Qt (MOC)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Находим Qt6 (Core, Gui, Widgets, Svg)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg)

option(ENABLE_NVAPI "Enable NVIDIA NVAPI backend when SDK files are present" ON)

add_executable(SystemWidget
    main.cpp
    ResourceWidget.cpp
    ResourceWidget.h
    GpuMonitor.cpp
    GpuMonitor.h
)

target_link_libraries(SystemWidget PRIVATE 
    Qt6::Core 
    Qt6::Gui 
    Qt6::Widgets 
    Qt6::Svg
)

# Для получения системных данных на Windows
if(WIN32)
    add_definitions(-D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000000 -DNOMINMAX)
    target_link_libraries(SystemWidget PRIVATE user32 psapi iphlpapi pdh ws2_32)

    if(ENABLE_NVAPI)
        set(NVAPI_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/NVAPI")
        set(NVAPI_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/NVAPI/amd64/nvapi64.lib")
        if(EXISTS "${NVAPI_INCLUDE_DIR}/nvapi.h" AND EXISTS "${NVAPI_LIB_PATH}")
            target_include_directories(SystemWidget PRIVATE "${NVAPI_INCLUDE_DIR}")
            target_compile_definitions(SystemWidget PRIVATE ENABLE_NVAPI)
            target_link_libraries(SystemWidget PRIVATE "${NVAPI_LIB_PATH}")
            message(STATUS "NVAPI backend enabled")
        else()
            message(WARNING "NVAPI SDK files are missing. Building without NVAPI backend.")
        endif()
    endif()
endif()

# --- Настройка создания установщика (setup.exe) ---
install(TARGETS SystemWidget RUNTIME DESTINATION bin)

if(WIN32)
    # Ищем windeployqt для автоматического сбора DLL библиотек Qt
    get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
    
    if(WINDEPLOYQT_EXECUTABLE)
        # Запускаем windeployqt во время сборки пакета
        install(CODE "execute_process(COMMAND \"${WINDEPLOYQT_EXECUTABLE}\" --release --no-translations --compiler-runtime \"\${CMAKE_INSTALL_PREFIX}/bin/SystemWidget.exe\")")
    else()
        message(WARNING "windeployqt not found. Installer will not include Qt runtime automatically.")
    endif()

    # Настройки CPack для установщика и portable архива
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_PACKAGE_NAME "SystemWidget")
    set(CPACK_PACKAGE_VENDOR "MyCompany")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "System Resource Monitor Widget")
    set(CPACK_PACKAGE_VERSION "1.0.0")
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-win64")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "SystemWidget")
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    
    # Опционально: Иконка для установщика (раскомментируйте и добавьте icon.ico)
    # set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/icon.ico")
    # set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/icon.ico")
endif()

include(CPack)
