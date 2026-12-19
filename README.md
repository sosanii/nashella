<!-- project-presentation -->
<p align="center">
  <img src="assets/nashella.png" alt="Nashella logo" width="120">
</p>

<h1 align="center">Nashella</h1>

<p align="center">
  Нативное приложение для настройки панели задач и виджетов рабочего стола Windows 11.
</p>

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%2011%20x64-0078D4?logo=windows11&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6.8%2B-41CD52?logo=qt&logoColor=white">
  <img alt="UI" src="https://img.shields.io/badge/UI-Qt%20Quick%20%2F%20QML-2ea44f">
  <img alt="License" src="https://img.shields.io/badge/license-All%20rights%20reserved-lightgrey">
</p>

<p align="center">
  <sub>Системный вид · Mica / Acrylic · Без телеметрии</sub>
</p>

---

## О проекте

**Nashella** — настольное приложение для Windows 11, которое дает аккуратный интерфейс для настройки панели задач и виджетов рабочего стола. Интерфейс следует системной теме Windows (светлая/тёмная, акцентный цвет, прозрачность/Mica) и применяет изменения плавно, без лишних действий.

> [!NOTE]
> Проект взаимодействует с внутренними/недокументированными компонентами панели задач Windows 11. Перед использованием проверяйте поведение на своей версии ОС.

## Возможности

| Область | Что умеет |
|---|---|
| **Панель задач** | Положение, стиль (системный / отдельная / острова), ширина, толщина, прозрачность, автоскрытие |
| **Компоненты панели** | Порядок и размещение системных элементов |
| **Виджеты** | Часы на рабочем столе для выбранных мониторов |
| **Внешний вид** | Автоматическое следование теме Windows 11 (dark/light, accent, blur/transparency) |
| **Безопасность** | Без телеметрии, без фоновой загрузки и установки обновлений |

## Системные требования

- **Windows 11 x64** (build 22000+)
- Для сборки из исходников: Visual Studio 2022 (MSVC), CMake 3.25+, Qt 6.8+ (`msvc2022_64`)

## Установка

1. Скачайте установщик `NashellaShell-<версия>-windows-x64-setup.exe` со страницы [Releases](../../releases).
2. Проверьте SHA-256 (`.sha256` рядом с установщиком).
3. Запустите установщик. Приложение устанавливается в `C:\Program Files\Nashella Shell`.
4. Откройте **Nashella** из меню «Пуск».

Для удаления используйте стандартное средство Windows: **Параметры → Приложения → Установленные приложения** (или «Установка и удаление программ»). Деинсталлятор восстанавливает внешний вид панели задач и удаляет данные приложения.

## Автозапуск и восстановление

- Nashella может восстанавливать применённые настройки панели задач после перезапуска Explorer.
- Автозапуск управляется стандартными средствами Windows: **Параметры → Приложения → Автозагрузка**.
- Ручное восстановление внешнего вида панели:

```powershell
NashellaShell.exe --restore-taskbar-style
```

## Обновления

Автоматическая загрузка и установка обновлений отключена.

В разделе **«О системе»** внутри приложения можно проверить наличие подготовленного пакета или открыть страницу релизов. Установка обновления выполняется вручную через проверенный установщик.

## Конфиденциальность

- Приложение не отправляет телеметрию.
- Приложение не скачивает и не устанавливает обновления автоматически.
- Настройки хранятся локально в профиле пользователя.

## Сборка из исходников

```powershell
cmake --preset windows-msvc
cmake --build --preset release
ctest --preset release
```

Сборка установочного пакета:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/Build-Package.ps1
```

Диагностика локального запуска:

```powershell
.\build\windows-msvc\NashellaShell.exe --diagnostics
```

## Структура проекта

```text
src/
  app/           # Точка входа, модели настроек/виджетов
  core/          # Логика без зависимости от Qt/Windows
  platform/      # Win32/DWM/Desktop/Taskbar интеграция
  presentation/  # QML-интерфейс
assets/          # Иконки и графика
docs/            # Архитектура и эксплуатационные заметки
scripts/         # Сборка и упаковка
tests/           # Тесты и фикстуры
```

## Документация

- [ARCHITECTURE.md](docs/ARCHITECTURE.md) — устройство проекта
- [STARTUP_RECOVERY.md](docs/STARTUP_RECOVERY.md) — автозапуск и восстановление
- [VERIFICATION.md](docs/VERIFICATION.md) — проверка и верификация
- [TASKBAR_CONFIGURATION.md](docs/TASKBAR_CONFIGURATION.md) — конфигурация панели задач
- [CHANGELOG.md](CHANGELOG.md) — история изменений

## Лицензия

Copyright (c) 2026 Nashella contributors. All rights reserved.

Распространение и использование исходного кода регулируются условиями, установленными правообладателем репозитория.
