cmake_minimum_required(VERSION 3.10)
project(library_mgmt C)

# ===========================================================================
# CMakeLists.txt — Система сборки проекта Library Management System
#
# Проект собирает:
#   1. libmgmt_server   — исполняемый файл SOAP-сервера
#   2. libmgmt_client   — исполняемый файл SOAP-клиента
#   3. logging_module   — разделяемую библиотеку (.so) модуля логирования
#
# Сборка использует Axis2/C 2.0.0, установленный в /home/user/acis2/home
# ===========================================================================

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------------------------------------------------------------------------
# Параметры Axis2/C
# ---------------------------------------------------------------------------

# Корень установки Axis2/C 2.0.0
set(AXIS2C_HOME "/home/user/acis2/home" CACHE PATH "Axis2/C 2.0.0 installation prefix")

# Заголовочные файлы Axis2/C 2.0.0
# ВНИМАНИЕ: версия 2.0.0 использует путь include/axis2-2.0.0/
set(AXIS2C_INCLUDE_DIR "${AXIS2C_HOME}/include/axis2-2.0.0")

# Библиотеки Axis2/C
set(AXIS2C_LIB_DIR "${AXIS2C_HOME}/lib")

# Проверка существования путей
if(NOT EXISTS "${AXIS2C_INCLUDE_DIR}/axis2_svc.h")
    message(FATAL_ERROR "Axis2/C headers not found at ${AXIS2C_INCLUDE_DIR}")
endif()

if(NOT EXISTS "${AXIS2C_LIB_DIR}/libaxis2_engine.so")
    message(FATAL_ERROR "Axis2/C libraries not found at ${AXIS2C_LIB_DIR}")
endif()

# ---------------------------------------------------------------------------
# Компилятор и флаги
# ---------------------------------------------------------------------------

# Включаем подробные предупреждения для отлова потенциальных ошибок
add_compile_options(-Wall -Wextra)

# Отключаем предупреждения от заголовков Axis2/C (они находятся в include/)
# Используем -isystem вместо -I для подавления предупреждений
include_directories(SYSTEM "${AXIS2C_INCLUDE_DIR}")

# Добавляем директорию с нашим заголовочным файлом
include_directories("${CMAKE_SOURCE_DIR}/include")

# Путь к разделяемым библиотекам для линковщика
link_directories("${AXIS2C_LIB_DIR}")

# ---------------------------------------------------------------------------
# Библиотеки Axis2/C для линковки
# ---------------------------------------------------------------------------
# Ядро Axis2/C:
#   libaxis2_engine  — движок (сервисы, операции, фазы, модули, диспетчеры)
#   libaxis2_axiom   — AXIOM: Axis Object Model (SOAP envelope/body/header/fault)
#   libaxis2_parser  — абстракция XML-парсера
#   libaxutil        — утилиты (аллокатор, строки, хеши, логирование)
#
# Транспорты:
#   libaxis2_http_receiver — HTTP-сервер (приём входящих запросов)
#   libaxis2_http_sender   — HTTP-клиент (отправка исходящих запросов)
#   libaxis2_http_common   — общие HTTP-утилиты
#
# Системные зависимости:
#   libxml2    — XML-парсер (если Axis2/C собран с --with-libxml2)
#   libz       — сжатие (zlib)
#   libdl      — динамическая загрузка (dlopen/dlsym)
#   libpthread — потоки POSIX

set(AXIS2C_CORE_LIBS
    axis2_engine
    axis2_axiom
    axis2_parser
    axutil
)

set(AXIS2C_TRANSPORT_LIBS
    axis2_http_receiver
    axis2_http_sender
    axis2_http_common
)

set(SYSTEM_LIBS
    xml2
    z
    dl
    pthread
)

set(ALL_AXIS2_LIBS
    ${AXIS2C_CORE_LIBS}
    ${AXIS2C_TRANSPORT_LIBS}
    ${SYSTEM_LIBS}
)

# ---------------------------------------------------------------------------
# ЦЕЛЬ 1: Сервер (исполняемый файл)
# ---------------------------------------------------------------------------
# Компилируется из:
#   src/lib_mgmt_svc_skeleton.c   — бизнес-логика сервиса + скелетон
#   src/lib_mgmt_server.c          — главный модуль сервера (развёртывание)
#   src/logging_module.c           — модуль логирования
#
# После сборки исполняемый файл находится в build/libmgmt_server
# Для запуска:
#   cd build && ./libmgmt_server
#
# При запуске сервер ищет config/axis2.xml относительно рабочей директории.

add_executable(libmgmt_server
    src/lib_mgmt_svc_skeleton.c
    src/lib_mgmt_server.c
    src/logging_module.c
)

target_link_libraries(libmgmt_server
    ${ALL_AXIS2_LIBS}
)

# Говорим линковщику искать разделяемые библиотеки Axis2/C в AXIS2C_LIB_DIR
# Это позволяет запускать исполняемый файл без LD_LIBRARY_PATH
target_link_options(libmgmt_server PRIVATE
    "-Wl,-rpath,${AXIS2C_LIB_DIR}"
)

# ---------------------------------------------------------------------------
# ЦЕЛЬ 2: Клиент (исполняемый файл)
# ---------------------------------------------------------------------------
# Компилируется из:
#   client/lib_mgmt_client.c — SOAP-клиент
#   src/lib_mgmt_svc_skeleton.c — общие функции (create_fault_node и т.д.)
#
# После сборки:
#   cd build && ./libmgmt_client
#
# При запуске клиент ищет config/axis2.xml относительно рабочей директории
# (нужен transportSender для HTTP-отправки).
#
# Аргументы командной строки:
#   ./libmgmt_client [axis2_repo_path]
#     axis2_repo_path — путь к директории с axis2.xml (по умолчанию ../config)

add_executable(libmgmt_client
    client/lib_mgmt_client.c
    src/lib_mgmt_svc_skeleton.c
)

target_link_libraries(libmgmt_client
    ${ALL_AXIS2_LIBS}
)

target_link_options(libmgmt_client PRIVATE
    "-Wl,-rpath,${AXIS2C_LIB_DIR}"
)

# ---------------------------------------------------------------------------
# Информация о сборке
# ---------------------------------------------------------------------------
message(STATUS "Axis2/C home:    ${AXIS2C_HOME}")
message(STATUS "Axis2/C include: ${AXIS2C_INCLUDE_DIR}")
message(STATUS "Axis2/C lib:     ${AXIS2C_LIB_DIR}")
message(STATUS "Server target:   libmgmt_server")
message(STATUS "Client target:   libmgmt_client")
