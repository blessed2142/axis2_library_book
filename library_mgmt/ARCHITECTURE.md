# Архитектура Axis2/C 2.0.0 на примере Library Management System

## Оглавление

1. [Axis2/C: общий обзор](#1-axis2c-общий-обзор)
2. [Иерархия дескрипторов (Description Hierarchy)](#2-иерархия-дескрипторов-description-hierarchy)
3. [Иерархия контекстов (Context Hierarchy)](#3-иерархия-контекстов-runtime-context-hierarchy)
4. [Движок (Engine) и потоки выполнения](#4-движок-engine-и-потоки-выполнения)
5. [Фазы и обработчики (Phases & Handlers)](#5-фазы-и-обработчики-phases--handlers)
6. [Модули (Modules)](#6-модули-modules)
7. [Транспорты (Transports)](#7-транспорты-transports)
8. [AXIOM: Axis Object Model](#8-axiom-axis-object-model)
9. [Скелетон сервиса (Service Skeleton)](#9-скелетон-сервиса-service-skeleton)
10. [Приёмник сообщений (Message Receiver)](#10-приёмник-сообщений-message-receiver)
11. [Message Exchange Patterns (MEP)](#11-message-exchange-patterns-mep)
12. [Конфигурация axis2.xml](#12-конфигурация-axis2xml)
13. [Путь сообщения: полный разбор](#13-путь-сообщения-полный-разбор)
14. [Структура проекта Library Management System](#14-структура-проекта)
15. [Отличия версий 1.6.0 и 2.0.0](#15-отличия-версий-160-и-200)

---

## 1. Axis2/C: общий обзор

**Axis2/C** — это SOAP-движок на языке C, реализующий архитектуру Apache Axis2. Он
предоставляет среду выполнения для веб-сервисов: принимает SOAP-запросы по HTTP,
диспетчеризует их к нужному сервису и операции, вызывает бизнес-логику и возвращает
SOAP-ответ.

### Ключевые компоненты

```
┌─────────────────────────────────────────────────────────────────────┐
│                        ПРИЛОЖЕНИЕ                                   │
│  ┌──────────────┐   ┌──────────────┐   ┌─────────────────────────┐ │
│  │ Скелетон     │   │ Модули       │   │ Клиент (svc_client)     │ │
│  │ сервиса      │   │ (расширения) │   │ строит SOAP-запросы     │ │
│  └──────┬───────┘   └──────┬───────┘   └───────────┬─────────────┘ │
├─────────┼──────────────────┼───────────────────────┼───────────────┤
│         │                  │                       │               │
│  ┌──────▼──────────────────▼───────────────────────▼─────────────┐ │
│  │                    Axis2 Engine (ДВИЖОК)                      │ │
│  │  • Принимает сообщения                                        │ │
│  │  • Запускает цепочки фаз (InFlow / OutFlow)                   │ │
│  │  • Диспетчеризует к сервису и операции                        │ │
│  │  • Вызывает скелетон сервиса                                  │ │
│  └──────┬────────────────────────────────────────────────────────┘ │
│         │                                                          │
│  ┌──────▼────────────────────────────────────────────────────────┐ │
│  │                    AXIOM (XML Object Model)                    │ │
│  │  • Строит и разбирает XML                                     │ │
│  │  • SOAP Envelope → SOAP Body → payload                        │ │
│  └──────┬────────────────────────────────────────────────────────┘ │
│         │                                                          │
│  ┌──────▼────────────────────────────────────────────────────────┐ │
│  │                    Transport (HTTP Server / Client)            │ │
│  │  • Принимает TCP-соединения                                   │ │
│  │  • Отправляет HTTP-запросы                                    │ │
│  └───────────────────────────────────────────────────────────────┘ │
└─────────────────────────────────────────────────────────────────────┘
```

### Библиотеки Axis2/C 2.0.0

| Библиотека           | Назначение                                                  |
|----------------------|-------------------------------------------------------------|
| `libaxutil.so`       | Утилиты: аллокатор памяти, хеш-таблицы, строки, логи, потоки |
| `libaxis2_parser.so` | Абстракция XML-парсера                                      |
| `libaxis2_axiom.so`  | AXIOM: SOAP-конверт, тело, заголовки, fault                |
| `libaxis2_engine.so` | Ядро: сервисы, операции, фазы, модули, диспетчеры           |
| `libaxis2_http_receiver.so` | HTTP-транспортный приёмник (сервер)                  |
| `libaxis2_http_sender.so`   | HTTP-транспортный отправитель (клиент)               |
| `libaxis2_http_common.so`   | Общие HTTP-утилиты                                    |

---

## 2. Иерархия дескрипторов (Description Hierarchy)

Дескрипторы — это **статические метаданные**, описывающие структуру развёрнутого
приложения. Они создаются при старте из `axis2.xml` / `services.xml` или программно.

```
axis2_conf_t                          ← глобальная конфигурация
├── Транспортные приёмники (transportReceiver: http)
├── Транспортные отправители (transportSender: http)
├── Порядок фаз (phaseOrder: InFlow, OutFlow, ...)
├── Приёмники сообщений по умолчанию (messageReceivers)
│
├── axis2_svc_grp_t                   ← группа сервисов (контейнер)
│   └── axis2_svc_t                   ← СЕРВИС (LibraryService)
│       ├── QName: {http://library.example.org}LibraryService
│       ├── Параметры (ServiceClass, scope, ...)
│       ├── Указатель на скелетон (impl_class)
│       ├── Стиль: AXIS2_STYLE_DOC или AXIS2_STYLE_RPC
│       │
│       └── axis2_op_t                ← ОПЕРАЦИЯ
│           ├── QName: {ns}addBook
│           ├── MEP: in-out / in-only / robust-in-only
│           ├── Приёмник сообщений (axis2_msg_recv_t)
│           ├── InFlow / OutFlow (специфичные для операции фазы)
│           └── Обработчики модулей, вовлечённые в операцию
│
└── axis2_module_desc_t               ← дескриптор модуля
    ├── QName модуля
    ├── Указатель на axis2_module_t
    ├── InFlow / OutFlow (специфичные для модуля фазы)
    └── Обработчики модуля (handler_desc)
```

### Ключевые структуры и функции

- **`axis2_conf_t`** — корневая конфигурация. Создаётся:
  - `axis2_conf_create(env)` — пустая конфигурация
  - `axis2_build_conf_ctx_with_file(env, path)` — из axis2.xml

- **`axis2_svc_t`** — сервис. Создаётся:
  - `axis2_svc_create_with_qname(env, qname)`
  - Операции добавляются через `axis2_svc_add_op(svc, env, op)`
  - Скелетон привязывается через `axis2_svc_set_impl_class(svc, env, skeleton)`

- **`axis2_op_t`** — операция. Создаётся:
  - `axis2_op_create_with_qname(env, qname)`
  - Приёмник сообщений: `axis2_op_set_msg_recv(op, env, msg_recv)`
  - MEP: `axis2_op_set_msg_exchange_pattern(op, env, AXIS2_MEP_URI_IN_OUT)`

---

## 3. Иерархия контекстов (Runtime Context Hierarchy)

Контексты — это **динамические структуры времени выполнения**. Они создаются для
каждого экземпляра приложения, сессии или запроса в зависимости от области видимости
(scope).

```
axis2_conf_ctx_t                     ← контекст конфигурации (один на движок)
├── Карта контекстов групп сервисов (svc_grp_ctx_map)
│   └── axis2_svc_grp_ctx_t         ← контекст группы сервисов
│       └── Карта контекстов сервисов (svc_ctx_map)
│           └── axis2_svc_ctx_t     ← КОНТЕКСТ СЕРВИСА
│               ├── Указатель на axis2_svc_t (дескриптор)
│               ├── Указатель на axis2_conf_ctx_t (родитель)
│               └── Карта контекстов операций (op_ctx_map)
│                   └── axis2_op_ctx_t ← КОНТЕКСТ ОПЕРАЦИИ
│                       ├── Указатель на axis2_op_t (дескриптор)
│                       └── Родитель: axis2_msg_ctx_t
│
axis2_msg_ctx_t                     ← КОНТЕКСТ СООБЩЕНИЯ
├── SOAP Envelope (входящий или ответный)
├── Указатель на сервис и операцию
├── Направление потока (InFlow / OutFlow / Fault)
├── Транспортные заголовки (HTTP headers)
├── Приостановленная фаза (paused phase index)
├── Статус ответа (HTTP status code)
└── Пользовательские свойства (properties)
```

### Области видимости (Scope)

| Scope       | Когда создаётся контекст сервиса           |
|-------------|--------------------------------------------|
| `application` | Один раз при старте (общий для всех запросов) |
| `session`     | Один раз на сессию пользователя             |
| `message`     | Новый экземпляр на КАЖДЫЙ запрос            |

В нашем проекте используется `AXIS2_APPLICATION_SCOPE` — состояние библиотеки
(`library_state_t`) создаётся один раз и разделяется всеми запросами.

---

## 4. Движок (Engine) и потоки выполнения

**`axis2_engine_t`** — сердце Axis2/C. Единый движок обрабатывает и серверную,
и клиентскую сторону.

### Четыре потока выполнения (Flows)

```
                   ┌─────────────┐
                   │ HTTP Request │
                   └──────┬──────┘
                          │
          ┌───────────────▼───────────────┐
          │        IN FLOW                │
          │  (обработка входящего запроса) │
          │                               │
          │  Transport → Addressing →     │
          │  PreDispatch → Dispatch →     │
          │  PostDispatch → MessageOut    │
          └───────────────┬───────────────┘
                          │
          ┌───────────────▼───────────────┐
          │     БИЗНЕС-ЛОГИКА            │
          │  (скелетон сервиса)           │
          └───────────────┬───────────────┘
                          │
          ┌───────────────▼───────────────┐
          │        OUT FLOW               │
          │  (обработка исходящего ответа) │
          │                               │
          │  MessageOut → Security        │
          └───────────────┬───────────────┘
                          │
                   ┌──────▼──────┐
                   │ HTTP Response│
                   └─────────────┘
```

#### InFlow (входящий поток) — обработка запроса

1. **Transport** — чтение HTTP-заголовков, создание `msg_ctx`
2. **Addressing** — обработка WS-Addressing заголовков (если включено)
3. **PreDispatch** — предварительная обработка (например, проверка прав)
4. **Dispatch** — **диспетчеризация**: определение сервиса и операции
   - По URL: `/axis2/services/LibraryService`
   - По SOAP Action: `urn:addBook`
   - По содержимому тела SOAP
5. **PostDispatch** — пост-диспетчеризация (например, проверка сессии)
6. **MessageOut** — финальная подготовка перед передачей бизнес-логике

#### OutFlow (исходящий поток) — формирование ответа

1. **MessageOut** — сериализация ответа в XML, установка HTTP-заголовков
2. **Security** — применение безопасности (подпись, шифрование)

#### FaultFlows — обработка ошибок

- **InFaultFlow** — если ошибка произошла на InFlow
- **OutFaultFlow** — если ошибка произошла на OutFlow

### Ключевые функции движка

```c
// Отправка сообщения (клиентская сторона, OutFlow)
axis2_engine_send(engine, env, msg_ctx);

// Приём сообщения (серверная сторона, InFlow)
axis2_engine_receive(engine, env, msg_ctx);

// Создание контекста сообщения с SOAP Fault
axis2_engine_create_fault_msg_ctx(engine, env, ...);

// Вызов цепочки фаз
axis2_engine_invoke_phases(engine, env, phases, msg_ctx);
```

---

## 5. Фазы и обработчики (Phases & Handlers)

### Фаза (phase)

**Фаза** — это логическая единица выполнения в потоке. Фаза содержит упорядоченный
список обработчиков и вызывает их последовательно при активации.

```c
// Структура axis2_phase_t (ключевые функции)
axis2_phase_t *axis2_phase_create(env, "Transport");
axis2_phase_add_handler(phase, env, handler);          // добавить в конец
axis2_phase_add_handler_at(phase, env, index, handler);// добавить в позицию
axis2_phase_invoke(phase, env, msg_ctx);               // выполнить все обработчики
```

### Обработчик (handler)

**Обработчик** — минимальная единица выполнения. Каждый обработчик реализует функцию
`invoke()`, которая вызывается при активации фазы.

```c
// Сигнатура функции обработчика
axis2_status_t my_handler_invoke(
    axis2_handler_t   *handler,
    const axutil_env_t *env,
    axis2_msg_ctx_t   *msg_ctx);
```

Обработчик может:
- **Прочитать** данные из `msg_ctx` (SOAP envelope, HTTP-заголовки, свойства)
- **Модифицировать** сообщение
- **Прервать** цепочку, вернув `AXIS2_FAILURE`
- **Продолжить** цепочку, вернув `AXIS2_SUCCESS`

### Правила вставки обработчиков в фазы (Phase Rules)

Каждый обработчик имеет **`handler_desc`** с правилами размещения:

| Правило      | Описание                                          |
|--------------|--------------------------------------------------|
| `phaseFirst` | Вставить ПЕРВЫМ в указанную фазу                   |
| `phaseLast`  | Вставить ПОСЛЕДНИМ в указанную фазу                 |
| `before`     | Вставить ПЕРЕД указанным обработчиком               |
| `after`      | Вставить ПОСЛЕ указанного обработчика               |
| `anywhere`   | Вставить в любое место фазы                        |

В нашем проекте модуль `LoggingModule` с обработчиком `LogHandler` демонстрирует
создание пользовательского обработчика и его регистрацию через `phase_resolver`.

---

## 6. Модули (Modules)

**Модуль** — это расширение Axis2/C, реализованное как разделяемая библиотека (`.so`).
Модуль предоставляет один или несколько обработчиков, которые вставляются в фазы
потоков выполнения.

### Структура модуля

```c
typedef struct axis2_module {
    axis2_module_ops_t *ops;                   // таблица операций модуля
    axutil_hash_t *handler_create_func_map;    // карта: имя → фабрика обработчика
} axis2_module_t;

typedef struct axis2_module_ops {
    axis2_status_t (*init)(module, env, conf_ctx, module_desc);   // инициализация
    axis2_status_t (*shutdown)(module, env);                       // завершение
    axis2_status_t (*fill_handler_create_func_map)(module, env);   // заполнение карты
} axis2_module_ops_t;
```

### Жизненный цикл модуля

```
1. axis2_mod_xxx_create(env)           ← фабрика модуля (экспортируемая функция)
       │
2. init(module, env, conf_ctx, desc)    ← инициализация (при загрузке в axis2.xml)
       │
3. fill_handler_create_func_map()       ← заполнение карты фабрик обработчиков
       │
4. [Ядро вызывает фабрики для создания обработчиков]
       │
5. [Обработчики вставляются в фазы согласно phase rules]
       │
6. shutdown(module, env)                ← завершение (при остановке сервера)
```

### Вовлечение модуля

Модуль можно вовлечь на трёх уровнях:

1. **Глобально** — обработчики вставляются во ВСЕ операции ВСЕХ сервисов
2. **В сервис** — обработчики вставляются во все операции конкретного сервиса
3. **В операцию** — обработчики вставляются только в одну операцию

```c
axis2_phase_resolver_t *resolver =
    axis2_phase_resolver_create_with_config_and_svc(env, conf, svc);

// Глобальное вовлечение
axis2_phase_resolver_engage_module_globally(resolver, env, module_desc);

// Вовлечение в конкретный сервис
axis2_phase_resolver_engage_module_to_svc(resolver, env, svc, module_desc);

// Построение цепочек выполнения
axis2_phase_resolver_build_execution_chains_for_svc(resolver, env);
```

В нашем проекте модуль `logging_module.c` регистрирует обработчик `LogHandler`,
который выводит в консоль информацию о каждом проходящем сообщении —
направление потока, имя сервиса, имя операции.

---

## 7. Транспорты (Transports)

### Transport Receiver (серверная сторона)

**`axis2_transport_receiver_t`** — интерфейс транспортного приёмника. Отвечает за
приём входящих сообщений из сети.

```c
typedef struct axis2_transport_receiver_ops {
    axis2_status_t (*init)(receiver, env, conf_ctx, transport_in);  // инициализация
    axis2_status_t (*start)(receiver, env);                          // запуск прослушивания
    axis2_status_t (*stop)(receiver, env);                           // остановка
    void           (*free)(receiver, env);                           // освобождение
    axis2_endpoint_ref_t *(*get_reply_to_epr)(receiver, env, name); // получение EPR
    // ...
} axis2_transport_receiver_ops_t;
```

В нашем проекте используется HTTP-транспорт:
```c
axis2_transport_receiver_t *server = axis2_http_server_create_with_file(env, "axis2.xml", 9090);
axis2_transport_receiver_start(server, env);   // БЛОКИРУЮЩИЙ вызов
```

### Transport Sender (клиентская сторона)

**`axis2_transport_sender_t`** — интерфейс транспортного отправителя. Отвечает за
отправку исходящих сообщений.

```c
typedef struct axis2_transport_sender_ops {
    axis2_status_t (*init)(sender, env, conf_ctx, transport_out);  // инициализация
    axis2_status_t (*invoke)(sender, env, msg_ctx);                 // отправка сообщения
    axis2_status_t (*cleanup)(sender, env, msg_ctx);               // очистка после отправки
    void           (*free)(sender, env);                            // освобождение
} axis2_transport_sender_ops_t;
```

На клиенте `axis2_svc_client_send_receive()` автоматически использует
`axis2_http_sender` для отправки HTTP POST и получения ответа.

---

## 8. AXIOM: Axis Object Model

**AXIOM** — объектная модель XML, используемая Axis2/C. Представляет SOAP-сообщение
в виде дерева объектов в памяти. Основана на модели **pull-parsing** (StAX).

### Иерархия SOAP-сообщения

```
axiom_soap_envelope_t                 ← <soapenv:Envelope>
├── axiom_soap_header_t (опционально) ← <soapenv:Header>
│   └── axiom_soap_header_block_t     ← WS-Addressing, Security и т.д.
│
└── axiom_soap_body_t                 ← <soapenv:Body>
    └── axiom_node_t                  ← полезная нагрузка (например, <addBook>)
        ├── axiom_element_t           ← <isbn>978-5-8459-2079-9</isbn>
        ├── axiom_element_t           ← <title>Язык C</title>
        └── axiom_element_t           ← ...
```

### Ключевые типы AXIOM

| Тип                     | Назначение                               |
|-------------------------|------------------------------------------|
| `axiom_node_t`          | Узел дерева (обёртка)                    |
| `axiom_element_t`       | XML-элемент                              |
| `axiom_namespace_t`     | Пространство имён XML                    |
| `axiom_soap_envelope_t` | SOAP-конверт (корень SOAP-сообщения)     |
| `axiom_soap_body_t`     | Тело SOAP-сообщения                      |
| `axiom_soap_header_t`   | Заголовок SOAP-сообщения                 |
| `axiom_soap_fault_t`    | SOAP Fault (ошибка)                      |
| `axiom_stax_builder_t`  | Построитель AXIOM-дерева из XML-потока  |

### Создание XML (сервер и клиент)

```c
// Создание пространства имён
axiom_namespace_t *ns = axiom_namespace_create(env, "http://library.example.org", "lib");

// Создание корневого элемента (например, <addBook>)
axiom_node_t *root = NULL;
axiom_element_t *el = axiom_element_create(env, NULL, "addBook", ns, &root);

// Создание дочернего элемента с текстом
axiom_node_t *child = NULL;
axiom_element_create(env, root, "isbn", ns, &child);
axiom_element_set_text(el, env, "978-5-8459-2079-9", child);

// Добавление к родителю
axiom_node_add_child(root, env, child);
```

### Разбор XML (сервер)

```c
// Получение первого дочернего элемента
axiom_node_t *first_child = axiom_node_get_first_child(body_node, env);

// Получение типа узла
int type = axiom_node_get_node_type(node, env);
// AXIOM_ELEMENT, AXIOM_TEXT, AXIOM_COMMENT, ...

// Получение данных элемента
axiom_element_t *element = (axiom_element_t*)axiom_node_get_data_element(node, env);

// Получение локального имени элемента
const axis2_char_t *name = axiom_element_get_localname(element, env);

// Получение текста элемента
const axis2_char_t *text = axiom_element_get_text(element, env, node);
```

---

## 9. Скелетон сервиса (Service Skeleton)

**Скелетон** (`axis2_svc_skeleton_t`) — это реализация бизнес-логики сервиса.
Скелетон реализует интерфейс из четырёх методов:

```c
struct axis2_svc_skeleton_ops {
    axiom_node_t* (*invoke)  (svc_skeleton, env, body_payload, msg_ctx);
    axiom_node_t* (*on_fault)(svc_skeleton, env, node);
    int           (*free)    (svc_skeleton, env);
    int           (*init)    (svc_skeleton, env);
};
```

### Метод `invoke()`

**Главный метод.** Вызывается при каждом запросе.

- **Вход**: `axiom_node_t*` — первый дочерний элемент SOAP Body (полезная нагрузка).
  Например, для вызова `addBook`: `<addBook xmlns="..."><isbn>...</isbn></addBook>`
- **Выход**: `axiom_node_t*` — корневой элемент ответа, который будет помещён в тело
  ответного SOAP-сообщения. Или узел SOAP Fault для ошибки.

```c
static axiom_node_t *AXIS2_CALL
my_invoke(axis2_svc_skeleton_t *skel, const axutil_env_t *env,
          axiom_node_t *payload, axis2_msg_ctx_t *msg_ctx)
{
    // 1. Определяем операцию по имени корневого элемента
    axiom_element_t *el = (axiom_element_t*)axiom_node_get_data_element(payload, env);
    const char *op_name = axiom_element_get_localname(el, env);

    // 2. Извлекаем параметры из дочерних элементов
    const char *isbn = get_child_text(payload, "isbn");

    // 3. Выполняем бизнес-логику

    // 4. Формируем ответ
    axiom_node_t *resp = /* ... создаём <addBookResponse> ... */;
    return resp;
}
```

### Хранение состояния

В стандартной структуре `axis2_svc_skeleton_t` нет поля `user_data`. Мы используем
`func_array[0]` для хранения указателя на `library_state_t`. Это демонстрационный
подход; в production можно расширить структуру:

```c
typedef struct {
    axis2_svc_skeleton_t base;    // наследование структуры
    library_state_t *state;       // пользовательские данные
} my_skeleton_t;
```

### Экспортируемая точка входа

```c
AXIS2_EXPORT axis2_svc_skeleton_t *AXIS2_CALL
axis2_get_instance(const axutil_env_t *env)
{
    // Создаёт и возвращает скелетон
}
```

---

## 10. Приёмник сообщений (Message Receiver)

**Приёмник сообщений** (`axis2_msg_recv_t`) — это мост между движком и скелетоном.
Он отвечает за:

1. Извлечение полезной нагрузки из SOAP Body
2. Вызов скелетона сервиса
3. Формирование ответного SOAP-сообщения

### Стандартные приёмники

| Приёмник                             | MEP              | Описание                        |
|--------------------------------------|------------------|---------------------------------|
| `axis2_raw_xml_in_out_msg_recv`      | in-out           | Синхронный запрос-ответ        |
| `axis2_raw_xml_in_only_msg_recv`     | in-only          | Только входящий (без ответа)    |
| `axis2_raw_xml_robust_in_only_msg_recv` | robust-in-only | Входящий + подтверждение       |

Стандартный приёмник для in-out выполняет:
```c
1. soap_env = axis2_msg_ctx_get_soap_envelope(msg_ctx, env);
2. body = axiom_soap_envelope_get_body(soap_env, env);
3. body_node = axiom_soap_body_get_base_node(body, env);
4. payload = axiom_node_get_first_child(body_node, env);
5. skeleton = axis2_svc_get_impl_class(svc, env);
6. response = AXIS2_SVC_SKELETON_INVOKE(skeleton, env, payload, msg_ctx);
7. resp_env = /* создать ответный SOAP Envelope */;
8. resp_body = axiom_soap_body_create_with_parent(env, resp_env);
9. axiom_node_add_child(resp_body_node, env, response);
10. axis2_msg_ctx_set_response_soap_envelope(msg_ctx, env, resp_env);
```

---

## 11. Message Exchange Patterns (MEP)

**MEP** определяет шаблон обмена сообщениями между клиентом и сервером.

| MEP URI                                  | Константа                         | Описание                          |
|------------------------------------------|-----------------------------------|-----------------------------------|
| `http://www.w3.org/2004/08/wsdl/in-out`  | `AXIS2_MEP_URI_IN_OUT`            | Запрос → Ответ (синхронный)      |
| `http://www.w3.org/2004/08/wsdl/in-only` | `AXIS2_MEP_URI_IN_ONLY`           | Только запрос (без ответа)       |
| `http://www.w3.org/2004/08/wsdl/robust-in-only` | `AXIS2_MEP_URI_ROBUST_IN_ONLY` | Запрос → Подтверждение           |
| `http://www.w3.org/2004/08/wsdl/out-only` | `AXIS2_MEP_URI_OUT_ONLY`          | Только ответ                     |

В нашем проекте все операции используют **in-out** — синхронный запрос-ответ.

### Клиентские методы для разных MEP

```c
// In-Out (синхронный) — наш проект использует этот
axiom_node_t *resp = axis2_svc_client_send_receive(client, env, payload);

// In-Only (без ответа)
axis2_svc_client_fire_and_forget(client, env, payload);

// Robust In-Only (с подтверждением)
axis2_svc_client_send_robust(client, env, payload);

// In-Out (асинхронный с callback)
axis2_svc_client_send_receive_non_blocking(client, env, payload, callback, data);
```

---

## 12. Конфигурация axis2.xml

Файл `axis2.xml` определяет глобальные настройки Axis2/C. В нашем проекте он
находится в `config/axis2.xml`.

### Секции axis2.xml

```xml
<axisconfig name="...">

    <!-- 1. Глобальные параметры -->
    <parameter name="hotdeployment">false</parameter>

    <!-- 2. Транспортный приёмник (сервер) -->
    <transportReceiver name="http" class="axis2_http_receiver">
        <parameter name="port">9090</parameter>
    </transportReceiver>

    <!-- 3. Транспортный отправитель (клиент) -->
    <transportSender name="http" class="axis2_http_sender"/>

    <!-- 4. Порядок фаз -->
    <phaseOrder type="InFlow">
        <phase name="Transport"/>
        <phase name="Dispatch"/>
        ...
    </phaseOrder>

    <!-- 5. Приёмники сообщений по умолчанию -->
    <messageReceivers>
        <messageReceiver mep="http://www.w3.org/2004/08/wsdl/in-out"
                         class="axis2_raw_xml_in_out_msg_recv"/>
    </messageReceivers>

</axisconfig>
```

---

## 13. Путь сообщения: полный разбор

Рассмотрим полный путь SOAP-сообщения от клиента до сервера и обратно на примере
операции `addBook`.

### А. Клиентская сторона (отправка запроса)

```
1. Пользовательский код создаёт AXIOM XML:
   <addBook xmlns="http://library.example.org">
     <isbn>978-5-8459-2079-9</isbn>
     <title>Язык C</title>
     ...
   </addBook>

2. axis2_svc_client_send_receive(client, env, payload)

3. axis2_svc_client:
   a) Создаёт SOAP Envelope (SOAP 1.1):
      <soapenv:Envelope xmlns:soapenv="http://schemas.xmlsoap.org/soap/envelope/">
        <soapenv:Body>
          <addBook xmlns="http://library.example.org">...</addBook>
        </soapenv:Body>
      </soapenv:Envelope>

   b) Создаёт msg_ctx (контекст сообщения)
   c) Сериализует SOAP Envelope в XML-строку
   d) Запускает OutFlow (фазы исходящего потока)
   e) Вызывает axis2_transport_sender_invoke():
      - Устанавливает HTTP-заголовки: Content-Type: text/xml, SOAPAction: "urn:addBook"
      - Отправляет HTTP POST на http://localhost:9090/axis2/services/LibraryService
```

### Б. Серверная сторона (приём и обработка)

```
4. axis2_http_receiver принимает TCP-соединение

5. Читает HTTP-заголовки, создаёт msg_ctx

6. Читает тело HTTP-запроса → XML-строка

7. StAX pull-parser разбирает XML → axiom_soap_envelope_t

8. Запускается InFlow (цепочка фаз):

   Фаза "Transport":
     - Установка транспортных свойств в msg_ctx

   Фаза "Addressing":
     - Обработка WS-Addressing (если настроено)

   Фаза "Dispatch":
     - Диспетчер URL: /axis2/services/LibraryService → сервис "LibraryService"
     - Диспетчер SOAP Action: "urn:addBook" → операция "addBook"
     - Диспетчер тела SOAP: <addBook> → операция "addBook"

   Фаза "PostDispatch":
     - Создание контекстов сервиса и операции
     - Вовлечение модулей (если есть)

9. Внутри фазы Dispatch/postDispatch вызывается ПРИЁМНИК СООБЩЕНИЙ:

   axis2_msg_recv_receive(msg_recv, env, msg_ctx, <addBook>):
     a) Извлекает SOAP Body из конверта
     b) Берёт первый дочерний элемент тела: <addBook>
     c) Получает скелетон через axis2_svc_get_impl_class(svc, env)
     d) Вызывает AXIS2_SVC_SKELETON_INVOKE(skeleton, env, <addBook>, msg_ctx)

10. СКЕЛЕТОН СЕРВИСА (наша реализация):
    lib_mgmt_invoke_business_logic(env, <addBook>, state):
      a) axiom_element_get_localname() → "addBook"
      b) strcmp → handle_add_book()
      c) Извлекает параметры: get_child_text(payload, "isbn") → "978-5-8459-2079-9"
      d) Создаёт book_t, добавляет в хеш-таблицу state->books
      e) Формирует ответ:
         <addBookResponse xmlns="http://library.example.org">
           <result>success</result>
           <isbn>978-5-8459-2079-9</isbn>
         </addBookResponse>
      f) Возвращает axiom_node_t*
```

### В. Серверная сторона (отправка ответа)

```
11. Приёмник сообщений:
    a) Создаёт ответный SOAP Envelope
    b) Добавляет <addBookResponse> в тело ответа
    c) Устанавливает через axis2_msg_ctx_set_response_soap_envelope()

12. Движок запускает OutFlow:

    Фаза "MessageOut":
      - Сериализация SOAP Envelope в XML
      - Установка HTTP-заголовков ответа

    Фаза "Security":
      - Применение безопасности (если настроено)

13. axis2_http_receiver отправляет HTTP Response клиенту:
    HTTP/1.1 200 OK
    Content-Type: text/xml
    ...
    <soapenv:Envelope>...</soapenv:Envelope>
```

### Г. Клиентская сторона (получение ответа)

```
14. axis2_http_sender получает HTTP Response

15. StAX pull-parser разбирает XML → axiom_soap_envelope_t

16. Запускается InFlow клиента

17. axis2_svc_client_send_receive() возвращает первый дочерний элемент
    SOAP Body: узел <addBookResponse>

18. Пользовательский код разбирает ответ:
    get_child_text(response, "result") → "success"
```

---

## 14. Структура проекта

```
library_mgmt/
├── CMakeLists.txt                         # Система сборки CMake
├── ARCHITECTURE.md                        # Этот файл
├── config/
│   └── axis2.xml                          # Глобальная конфигурация Axis2/C
├── include/
│   └── lib_mgmt.h                         # Общий заголовочный файл
├── src/
│   ├── lib_mgmt_svc_skeleton.c            # Скелетон сервиса (бизнес-логика)
│   ├── lib_mgmt_server.c                  # Главный модуль сервера
│   └── logging_module.c                   # Пользовательский модуль логирования
└── client/
    └── lib_mgmt_client.c                  # SOAP-клиент
```

### Описание каждого файла

| Файл                           | Роль                                                                 |
|--------------------------------|----------------------------------------------------------------------|
| `CMakeLists.txt`               | Сборка проекта: сервер (`libmgmt_server`) и клиент (`libmgmt_client`) |
| `ARCHITECTURE.md`              | Документация по архитектуре Axis2/C и проекта                        |
| `config/axis2.xml`             | Конфигурация транспортов (HTTP:9090), порядка фаз, приёмников сообщений |
| `include/lib_mgmt.h`           | Структуры данных (`book_t`, `borrow_record_t`, `library_state_t`), объявления функций |
| `src/lib_mgmt_svc_skeleton.c`  | **Ядро бизнес-логики**: 6 операций сервиса, создание скелетона, AXIOM-хелперы |
| `src/lib_mgmt_server.c`        | **Развёртывание сервера**: создание env, conf, сервиса, операций, модуля, запуск HTTP |
| `src/logging_module.c`         | **Модуль логирования**: перехватывает сообщения на InFlow/OutFlow, выводит в консоль |
| `client/lib_mgmt_client.c`     | **Клиент**: формирует SOAP-запросы, вызывает 6 операций, разбирает ответы |

### Сборка и запуск

```bash
# Сборка
cd library_mgmt
mkdir -p build && cd build
cmake .. -DAXIS2C_HOME=/home/user/acis2/home
make

# Запуск сервера (блокирует терминал, ждёт Ctrl+C)
./libmgmt_server

# Запуск клиента (в другом терминале)
./libmgmt_client
```

---

## 15. Отличия версий 1.6.0 и 2.0.0

Версия 2.0.0 (2023+) накопила 17 лет исправлений и улучшений по сравнению с 1.6.0 (2009).

### Критические для разработчика изменения

| Аспект                  | 1.6.0                         | 2.0.0                                  |
|-------------------------|-------------------------------|----------------------------------------|
| Путь include            | `include/`                    | `include/axis2-2.0.0/`                 |
| Структура handler       | `handler->ops->invoke`        | `axis2_handler_set_invoke()`           |
| `make_new_svc_obj`      | `axis2_msg_recv_get_impl_obj` | `axis2_msg_recv_make_new_svc_obj` (void*) |
| HTTP-транспорт          | libcurl                       | Нативный HTTP-клиент                    |
| TCP-транспорт           | Поддерживался                 | Удалён (используйте HTTP/2)            |
| JSON-поддержка          | Отсутствовала                 | JSON-RPC, JSON message receiver         |
| WSDL2C-генератор        | Java-based                    | Нативный C (wsdl2c-native)             |
| Многопоточность клиента | Базовая                       | Оптимизированная                       |

### Что НЕ изменилось

- AXIOM API: `axiom_element_create`, `axiom_node_t`, `axiom_soap_envelope_t`
- Структура `axis2_svc_skeleton_t` и `axis2_svc_skeleton_ops_t`
- Фазы, модули, `axis2_phase_t`, `axis2_module_t`
- MEP-ы и константы пространств имён
- `axutil_env_t`, `axutil_allocator_t`, `axutil_hash_t`

---

## Заключение

Проект Library Management System демонстрирует все ключевые концепции Axis2/C 2.0.0:

1. **Сервисы и операции** — `axis2_svc_t`, `axis2_op_t`, QName, MEP
2. **Скелетон сервиса** — реализация бизнес-логики через `axis2_svc_skeleton_t`
3. **Приёмники сообщений** — мост между движком и скелетоном
4. **Модули и обработчики** — расширение ядра через `axis2_module_t` + фазы
5. **Транспорты** — HTTP-сервер и HTTP-клиент
6. **AXIOM** — построение и разбор SOAP/XML
7. **Конфигурация** — `axis2.xml`, программное развёртывание
8. **Клиентский API** — `axis2_svc_client_t` для синхронных SOAP-вызовов

Каждый файл проекта содержит подробные комментарии на русском языке, объясняющие
**для чего** вызывается каждая функция и **какую роль** играет каждая структура.
