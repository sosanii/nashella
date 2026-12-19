import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    property var updateSystem
    SettingsTheme { id: theme }
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: page.availableWidth
        spacing: 16

        Text { text: "О системе"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 30; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
        Text { Layout.fillWidth: true; text: "Nashella"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 16; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
        Text { Layout.fillWidth: true; text: "Настройка панели задач и виджетов Windows 11. Приложение работает автономно и не использует фоновые сетевые службы."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 13; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: infoCol.implicitHeight + 32
            radius: 8; color: theme.card; border.width: 1; border.color: theme.line
            ColumnLayout {
                id: infoCol
                anchors.fill: parent; anchors.margins: 16; spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "Версия"; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 13; Layout.fillWidth: true; renderType: Text.NativeRendering }
                    Text { text: updateSystem ? updateSystem.version : ""; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 13; renderType: Text.NativeRendering }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: theme.line }
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "Обновления"; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 13; Layout.fillWidth: true; renderType: Text.NativeRendering }
                    Text { text: updateSystem && updateSystem.available ? ("Доступна " + updateSystem.availableVersion) : "Проверка вручную"; color: updateSystem && updateSystem.available ? theme.accent : theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 13; renderType: Text.NativeRendering }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: updCol.implicitHeight + 32
            radius: 8; color: theme.card; border.width: 1; border.color: theme.line
            ColumnLayout {
                id: updCol
                anchors.fill: parent; anchors.margins: 16; spacing: 12
                Text { text: "Обновление"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 15; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
                Text { Layout.fillWidth: true; text: "Nashella не скачивает и не устанавливает обновления автоматически. Проверка ищет подготовленный локальный пакет и проверяет SHA-256 и подпись перед установкой."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
                Text { Layout.fillWidth: true; text: updateSystem ? updateSystem.status : ""; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 12; wrapMode: Text.WordWrap; visible: text.length > 0; renderType: Text.NativeRendering }
                RowLayout {
                    spacing: 8
                    FluentButton {
                        text: "Проверить"
                        onClicked: if (updateSystem) updateSystem.check()
                        Accessible.name: "Проверить обновления"
                    }
                    FluentButton {
                        text: "Открыть релизы"
                        onClicked: if (updateSystem) updateSystem.openReleases()
                        Accessible.name: "Открыть страницу релизов"
                    }
                    FluentButton {
                        text: "Папка обновления"
                        onClicked: if (updateSystem) updateSystem.openUpdateFolder()
                        Accessible.name: "Открыть папку обновления"
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: aboutCol.implicitHeight + 32
            radius: 8; color: theme.card; border.width: 1; border.color: theme.line
            ColumnLayout {
                id: aboutCol
                anchors.fill: parent; anchors.margins: 16; spacing: 10
                Text { text: "Безопасность и управление"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 15; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Text { text: "Запускать Nashella при входе в Windows"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 13; renderType: Text.NativeRendering }
                        Text { Layout.fillWidth: true; text: "Используется только для восстановления применённых настроек панели после входа в систему."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
                    }
                    Switch {
                        checked: taskbarSystem ? taskbarSystem.resumeAtLogin : false
                        enabled: taskbarSystem !== null
                        onToggled: if (taskbarSystem) taskbarSystem.resumeAtLogin = checked
                        Accessible.name: "Запускать Nashella при входе в Windows"
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: theme.line }
                Text { Layout.fillWidth: true; text: "• Установка выполняется стандартным установщиком Windows.\n• При удалении можно сохранить настройки пользователя (будет задан вопрос).\n• Перед установкой обновления проверяйте SHA-256 и подпись.\n• Приложение не отправляет телеметрию и не загружает обновления автоматически."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
            }
        }
    }
}
