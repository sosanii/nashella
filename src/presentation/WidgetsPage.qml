import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    SettingsTheme { id: theme }
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ColumnLayout {
        width: page.availableWidth
        spacing: 16
        Text { text: "Виджеты"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 30; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
        Text { Layout.fillWidth: true; text: "Виджеты рабочего стола"; wrapMode: Text.WordWrap; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 16; renderType: Text.NativeRendering }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: "Выберите монитор и разместите виджеты. Они отображаются на рабочем столе и не мешают окнам."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 13; renderType: Text.NativeRendering }
        Repeater {
            model: widgetSystem.monitors
            Rectangle {
                id: card
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 92
                radius: 8
                color: theme.card
                border.color: theme.line
                RowLayout {
                    anchors.fill: parent; anchors.margins: 18; spacing: 14
                    Rectangle {
                        Layout.preferredWidth: 42; Layout.preferredHeight: 42; radius: 8; color: theme.tint
                        Text { anchors.centerIn: parent; text: "\uE7F4"; font.family: "Segoe Fluent Icons"; font.pixelSize: 20; color: theme.accent }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Text { text: card.modelData.label + (card.modelData.primary ? " · основной" : ""); color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 15; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
                        Text {
                            readonly property int count: widgetSystem.instances.filter(item => item.screenId === card.modelData.id).length
                            text: card.modelData.width + " × " + card.modelData.height + " · " + (count === 0 ? "нет виджетов" : "виджетов: " + count)
                            color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; renderType: Text.NativeRendering
                        }
                    }
                    FluentButton {
                        id: configure
                        objectName: "openWidgetEditor_" + card.modelData.id
                        text: "Настроить"
                        Accessible.name: "Настроить виджеты: " + card.modelData.label
                        onClicked: widgetSystem.openEditor(card.modelData.id)
                    }
                }
            }
        }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: widgetSystem.status; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; visible: text.length > 0; renderType: Text.NativeRendering }
    }
}
