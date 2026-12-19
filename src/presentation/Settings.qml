import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    SettingsTheme { id: theme }
    property bool backdropAvailable: false
    property bool firstFrameReady: false
    property int phase: 0 // 0 loading, 1 ready
    property bool homeOpen: true
    property bool taskbarExpanded: true
    property string taskbarSection: "settings"
    readonly property real sidebarWidth: Math.min(248, Math.max(220, root.width * 0.27))
    readonly property real contentLeft: 20 + sidebarWidth
    readonly property bool interfaceReady: firstFrameReady
        && settingsLoader.status === Loader.Ready && (logo.status === Image.Ready || logo.status === Image.Error)

    width: 1040
    height: 720
    color: root.backdropAvailable && theme.transparency
        ? Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.72)
        : theme.background
    radius: 10
    border.width: 1
    border.color: theme.line
    focus: true
    Keys.onEscapePressed: root.Window.window.close()

    function finishLoading() {
        if (!interfaceReady || phase !== 0) return
        phase = 1
    }
    onInterfaceReadyChanged: if (interfaceReady) finishLoading()
    Component.onCompleted: if (interfaceReady) finishLoading()

    DragHandler {
        target: null
        onActiveChanged: if (active) root.Window.window.startSystemMove()
    }

    Loader {
        id: settingsLoader
        anchors.fill: parent
        asynchronous: true
        opacity: root.phase === 1 ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: theme.animations ? 180 : 0; easing.type: Easing.OutCubic } }
        sourceComponent: Item {
            Rectangle {
                x: 12; y: 12
                width: root.sidebarWidth
                height: parent.height - 24
                radius: 8
                color: root.backdropAvailable && theme.transparency
                    ? Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 0.35)
                    : Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 0.72)
                border.width: 1
                border.color: theme.line
            }
        }
    }

    // Sidebar brand
    Item {
        id: brand
        objectName: "homeBrand"
        x: 24; y: 28
        width: root.sidebarWidth - 24
        height: 44
        visible: root.phase === 1
        scale: brandMouse.containsMouse ? 1.01 : 1
        Behavior on scale { NumberAnimation { duration: theme.animations ? 120 : 0; easing.type: Easing.OutCubic } }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 8
            spacing: 10
            Image {
                id: logo
                objectName: "homeLogo"
                width: 28; height: 28
                source: "qrc:/assets/Nashella.png"
                sourceSize: Qt.size(56, 56)
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Nashella"
                color: theme.ink
                font.family: "Segoe UI Variable"
                font.pixelSize: 20
                font.weight: Font.DemiBold
                renderType: Text.NativeRendering
            }
        }
        MouseArea {
            id: brandMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { root.homeOpen = true }
            Accessible.role: Accessible.Button
            Accessible.name: "Nashella"
            Accessible.onPressAction: root.homeOpen = true
        }
    }

    // Nav: Taskbar
    Rectangle {
        id: taskbarNav
        objectName: "taskbarNavigation"
        activeFocusOnTab: true
        Keys.onSpacePressed: navMouse.clicked(null)
        Keys.onReturnPressed: navMouse.clicked(null)
        border.width: activeFocus ? 2 : 0; border.color: theme.accent
        x: 24; y: 96
        width: root.sidebarWidth - 24; height: 40; radius: 6
        visible: root.phase === 1
        color: !root.homeOpen && root.taskbarSection !== "widgets" ? theme.tint : navMouse.containsMouse ? theme.hover : "transparent"
        Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
        Rectangle { x: 4; anchors.verticalCenter: parent.verticalCenter; width: 3; height: 16; radius: 2; color: theme.accent; visible: !root.homeOpen && root.taskbarSection !== "widgets" }
        Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: "\uE90E"; font.family: "Segoe Fluent Icons"; font.pixelSize: 15; color: theme.ink }
        Text {
            x: 42; anchors.verticalCenter: parent.verticalCenter
            text: "Панель задач"
            color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 14
            renderType: Text.NativeRendering
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            text: "\uE70D"; color: theme.muted; font.family: "Segoe Fluent Icons"; font.pixelSize: 10
            rotation: root.taskbarExpanded ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: theme.animations ? 140 : 0; easing.type: Easing.OutCubic } }
        }
        MouseArea {
            id: navMouse
            anchors.fill: parent; hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { root.taskbarExpanded = !root.taskbarExpanded; if (root.taskbarSection === "widgets") root.taskbarSection = "settings"; root.homeOpen = false }
            Accessible.role: Accessible.Button
            Accessible.name: "Панель задач"
            Accessible.onPressAction: { root.taskbarExpanded = !root.taskbarExpanded; if (root.taskbarSection === "widgets") root.taskbarSection = "settings"; root.homeOpen = false }
        }
    }

    Column {
        x: 36; y: 142; width: root.sidebarWidth - 48; spacing: 4
        height: root.taskbarExpanded ? 84 : 0
        opacity: root.taskbarExpanded ? 1 : 0
        visible: root.phase === 1 && height > 0; clip: true
        Behavior on height { NumberAnimation { duration: theme.animations ? 150 : 0; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: theme.animations ? 120 : 0 } }
        Repeater {
            model: [
                { key: "settings", label: "Параметры" },
                { key: "configuration", label: "Компоненты" }
            ]
            Rectangle {
                required property var modelData
                objectName: "taskbarNavigation_" + modelData.key
                activeFocusOnTab: true
                Keys.onSpacePressed: subMouse.clicked(null)
                Keys.onReturnPressed: subMouse.clicked(null)
                border.width: activeFocus ? 2 : 0; border.color: theme.accent
                width: parent.width; height: 38; radius: 6
                color: !root.homeOpen && root.taskbarSection === modelData.key ? theme.tint : subMouse.containsMouse ? theme.hover : "transparent"
                Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
                Text { anchors.fill: parent; anchors.leftMargin: 14; verticalAlignment: Text.AlignVCenter; text: modelData.label; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 13; renderType: Text.NativeRendering }
                MouseArea {
                    id: subMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { root.homeOpen = false; root.taskbarSection = modelData.key }
                    Accessible.role: Accessible.Button; Accessible.name: modelData.label
                    Accessible.onPressAction: { root.homeOpen = false; root.taskbarSection = modelData.key }
                }
            }
        }
    }

    FluentButton {
        objectName: "widgetsNavigation"
        x: 24; y: root.taskbarExpanded ? 236 : 144
        width: root.sidebarWidth - 24; height: 40
        visible: root.phase === 1
        text: "Виджеты"
        onClicked: { root.homeOpen = false; root.taskbarSection = "widgets"; root.taskbarExpanded = false }
        Accessible.name: "Виджеты"
    }

    Rectangle {
        id: aboutNav
        objectName: "aboutNavigation"
        activeFocusOnTab: true
        Keys.onSpacePressed: aboutMouse.clicked(null)
        Keys.onReturnPressed: aboutMouse.clicked(null)
        border.width: activeFocus ? 2 : 0; border.color: theme.accent
        x: 24; y: root.taskbarExpanded ? 284 : 192
        width: root.sidebarWidth - 24; height: 40; radius: 6
        visible: root.phase === 1
        color: !root.homeOpen && root.taskbarSection === "about" ? theme.tint : aboutMouse.containsMouse ? theme.hover : "transparent"
        Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
        Rectangle { x: 4; anchors.verticalCenter: parent.verticalCenter; width: 3; height: 16; radius: 2; color: theme.accent; visible: !root.homeOpen && root.taskbarSection === "about" }
        Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: "\uE946"; font.family: "Segoe Fluent Icons"; font.pixelSize: 15; color: theme.ink }
        Text { x: 42; anchors.verticalCenter: parent.verticalCenter; text: "О системе"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 14; renderType: Text.NativeRendering }
        MouseArea {
            id: aboutMouse
            anchors.fill: parent; hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { root.homeOpen = false; root.taskbarSection = "about"; root.taskbarExpanded = false }
            Accessible.role: Accessible.Button
            Accessible.name: "О системе"
            Accessible.onPressAction: { root.homeOpen = false; root.taskbarSection = "about"; root.taskbarExpanded = false }
        }
    }

    // Home page
    ScrollView {
        id: homePage
        x: root.contentLeft + 20; y: 36
        width: root.width - x - 36; height: root.height - y - 24
        clip: true; contentWidth: availableWidth
        opacity: root.phase === 1 && root.homeOpen ? 1 : 0
        visible: opacity > 0
        enabled: root.phase === 1 && root.homeOpen
        Behavior on opacity { NumberAnimation { duration: theme.animations ? 160 : 0; easing.type: Easing.OutCubic } }
        Column {
            width: parent.width; spacing: 18
            Text { text: "Главная"; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; renderType: Text.NativeRendering }
            Text { text: "Nashella"; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 34; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
            Text { text: "Настройка панели задач и виджетов рабочего стола в стиле Windows 11."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 14; width: Math.min(parent.width, 620); wrapMode: Text.WordWrap; renderType: Text.NativeRendering }

            Repeater {
                model: [
                    { title: "Панель задач", detail: "Положение, вид, прозрачность и поведение панели.", key: "settings", glyph: "\uE90E", nav: "taskbar" },
                    { title: "Компоненты", detail: "Порядок и размещение системных элементов панели.", key: "configuration", glyph: "\uE8A9", nav: "taskbar" },
                    { title: "Виджеты", detail: "Виджеты рабочего стола для выбранных мониторов.", key: "widgets", glyph: "\uF246", nav: "widgets" }
                ]
                FluentButton {
                    id: homeCard
                    required property var modelData
                    width: Math.min(parent.width, 720); height: 88; hoverEnabled: true
                    onClicked: {
                        root.homeOpen = false
                        root.taskbarSection = modelData.key
                        root.taskbarExpanded = modelData.nav !== "widgets"
                    }
                    background: Rectangle {
                        radius: 8
                        color: homeCard.hovered ? theme.hover : (root.backdropAvailable && theme.transparency ? Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 0.55) : theme.card)
                        border.width: homeCard.visualFocus ? 2 : 1
                        border.color: homeCard.visualFocus ? theme.accent : theme.line
                        Behavior on color { ColorAnimation { duration: theme.fast } }
                    }
                    contentItem: Item {
                        Rectangle { x: 16; y: 16; width: 44; height: 44; radius: 8; color: theme.tint
                            Text { anchors.centerIn: parent; text: homeCard.modelData.glyph; font.family: "Segoe Fluent Icons"; font.pixelSize: 19; color: theme.accent }
                        }
                        Column { x: 74; y: 16; width: parent.width - 100; spacing: 6
                            Text { text: homeCard.modelData.title; color: theme.ink; font.family: "Segoe UI Variable"; font.pixelSize: 16; font.weight: Font.DemiBold; renderType: Text.NativeRendering }
                            Text { text: homeCard.modelData.detail; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; width: parent.width; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
                        }
                        Text { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; text: "\uE76C"; font.family: "Segoe Fluent Icons"; font.pixelSize: 12; color: theme.muted }
                    }
                    Accessible.name: modelData.title
                }
            }

            Rectangle {
                width: Math.min(parent.width, 720); height: 72; radius: 8
                color: root.backdropAvailable && theme.transparency ? Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 0.45) : theme.card
                border.width: 1; border.color: theme.line
                Row {
                    anchors.fill: parent; anchors.margins: 16; spacing: 12
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "\uE946"; font.family: "Segoe Fluent Icons"; font.pixelSize: 16; color: theme.accent }
                Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 44; text: "Тема, акцент и прозрачность следуют настройкам Windows. Изменения применяются сразу."; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 12; wrapMode: Text.WordWrap; renderType: Text.NativeRendering }
                }
            }
        }
    }

    // Content pages
    Loader {
        x: root.contentLeft + 14; y: 28; width: root.width - x - 26; height: root.height - 54
        active: root.phase === 1 && !root.homeOpen && root.taskbarSection === "widgets"
        sourceComponent: WidgetsPage {}
    }
    WidgetHost {}

    ScrollView {
        id: configurationScroll
        objectName: "configurationPageScroll"
        x: root.contentLeft + 14; y: 28; width: root.width - x - 26; height: root.height - 54
        opacity: root.phase === 1 && !root.homeOpen && root.taskbarSection === "configuration" ? 1 : 0
        visible: opacity > 0; enabled: !root.homeOpen && root.taskbarSection === "configuration"
        clip: true; contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Behavior on opacity { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
        TaskbarConfiguration { width: parent.width; system: taskbarSystem; scrollTarget: configurationScroll.contentItem }
    }
    TaskbarPage {
        id: taskbarPage
        system: taskbarSystem
        x: root.contentLeft + 14; y: 28
        width: root.width - x - 26; height: root.height - 54
        opacity: root.phase === 1 && !root.homeOpen && root.taskbarSection === "settings" ? 1 : 0
        visible: opacity > 0
        enabled: !root.homeOpen && root.phase === 1 && root.taskbarSection === "settings"
        Behavior on opacity { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
    }

    Loader {
        x: root.contentLeft + 14; y: 28; width: root.width - x - 26; height: root.height - 54
        active: root.phase === 1 && !root.homeOpen && root.taskbarSection === "about"
        sourceComponent: Component { AboutPage { updateSystem: updateSystem } }
    }

    // Close button
    FluentButton {
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12
        width: 40; height: 32; text: "\uE8BB"
        font.family: "Segoe Fluent Icons"; font.pixelSize: 10
        onClicked: root.Window.window.close()
        Accessible.name: "Закрыть"
        contentItem: Text { text: parent.text; font: parent.font; color: parent.hovered ? "#ffffff" : theme.ink; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
    }

    // Initial loading state
    Item {
        anchors.centerIn: parent
        visible: root.phase === 0
        opacity: visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 120 } }
        Column {
            anchors.centerIn: parent; spacing: 16
            Image {
                width: 72; height: 72
                source: "qrc:/assets/Nashella.png"
                sourceSize: Qt.size(144, 144)
                fillMode: Image.PreserveAspectFit
                smooth: true; mipmap: true
                anchors.horizontalCenter: parent.horizontalCenter
                RotationAnimation on rotation { from: 0; to: 360; duration: 1800; loops: Animation.Infinite; running: root.phase === 0 && theme.animations }
            }
            Text { text: "Nashella"; color: theme.muted; font.family: "Segoe UI Variable"; font.pixelSize: 14; anchors.horizontalCenter: parent.horizontalCenter; renderType: Text.NativeRendering }
        }
    }
}


