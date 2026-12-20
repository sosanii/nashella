import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    SettingsTheme { id: theme }
    objectName: "taskbarPage"
    property string edge: system ? system.edge : "bottom"
    property bool detached: system ? (system.detached || system.islands) : false
    property real transparency: system ? system.transparency : 35
    property int thickness: system ? system.thickness : 48
    property bool islands: system ? system.islands : false
    property real widthPercent: system ? system.widthPercent : 100
    readonly property string panelStyle: islands ? "islands" : detached ? "detached" : "attached"
    property int separateThickness: system && system.detached && !system.islands ? system.thickness : 48
    property int islandThickness: system && system.islands ? system.thickness : 48
    function selectStyle(style) {
        if (["attached","detached","islands"].indexOf(style) < 0) return
        if (style === "islands" && !islandsAvailable) return
        if (style === "detached" && !widthAvailable) return
        if (style === panelStyle || (style === "islands" && !islandsAvailable)) return
        if (applyQueued || applying || system.pending) return
        if (panelStyle === "detached") separateThickness = thickness
        if (panelStyle === "islands") islandThickness = thickness
        islands = style === "islands"
        detached = style !== "attached"
        thickness = islands ? Math.max(48, islandThickness) : detached ? separateThickness : 48
        scheduleApply()
    }
    readonly property bool vertical: edge === "left" || edge === "right"
    readonly property bool widthAvailable: system ? system.widthAvailable : false
    readonly property bool sidesAvailable: system ? system.sidesAvailable : false
    readonly property bool islandsAvailable: system ? system.islandsAvailable : false
    readonly property bool thicknessAvailable: system ? system.thicknessAvailable : false
    readonly property bool canApply: (!vertical || sidesAvailable) && (!detached || widthAvailable)
        && (!islands || islandsAvailable) && (!detached || thickness === 48 || thicknessAvailable)
    property var system
    property bool autoHide: system ? system.autoHide : false
    property bool readyToApply: false
    property bool applyQueued: false
    readonly property bool applying: system ? system.applying : false
    property string _autoRetrySignature: ""
    property var _applyTarget: null
    readonly property color accent: theme.accent

    Component.onCompleted: readyToApply = true
    function scheduleApply() {
        if (!readyToApply || !canApply || !system || !system.available) return
        applyQueued = true
        liveApply.restart()
    }
    // Slider drags only update the page properties (the preview follows); the
    // full apply transaction runs once on release, not per throttled move tick.
    function sliderReleased() {
        if (!readyToApply || !canApply || !system || !system.available) return
        applyQueued = true
        applyNow()
    }
    function applyNow() {
        if (!applyQueued || !canApply || !system || !system.available) return
        if (system.pending || system.applying) { liveApply.restart(); return }
        liveApply.stop()
        _applyTarget = {edge: page.edge, detached: page.detached, transparency: Math.round(page.transparency), autoHide: page.autoHide, widthPercent: Math.round(page.widthPercent), thickness: page.thickness, islands: page.islands}
        applyQueued = false
        system.apply(page.edge, page.detached, Math.round(page.transparency),
                     page.autoHide, Math.round(page.widthPercent), page.thickness, page.islands)
    }
    Timer {
        id: liveApply
        interval: 180
        repeat: false
        onTriggered: page.applyNow()
    }
    Connections {
        target: page.system
        function onChanged() {
            // Если во время применения пользователь менял настройки - применяем ещё раз.
            // Если целевое состояние уже совпало с подтверждённым, очищаем очередь.
            if (page.applyQueued && !page.system.pending && !page.system.applying) {
                const same = page.edge === page.system.edge
                    && page.detached === page.system.detached
                    && Math.round(page.transparency) === page.system.transparency
                    && page.autoHide === page.system.autoHide
                    && Math.round(page.widthPercent) === page.system.widthPercent
                    && page.thickness === page.system.thickness
                    && page.islands === page.system.islands
                if (same) {
                    page.applyQueued = false
                    page._autoRetrySignature = ""
                } else {
                    const sig = page.edge + "|" + page.detached + "|" + Math.round(page.transparency) + "|"
                        + page.autoHide + "|" + Math.round(page.widthPercent) + "|" + page.thickness + "|" + page.islands
                    if (sig === page._autoRetrySignature) {
                        // Уже пробовали применить это состояние после завершения транзакции; не зацикливаемся.
                        page.applyQueued = false
                        page._autoRetrySignature = ""
                    } else {
                        page._autoRetrySignature = sig
                        page.liveApply.restart()
                        return
                    }
                }
            }
            // Если только что завершённый apply не привёл систему к целевому
            // состоянию (fail/refuse/rollback), планируем один отложенный retry.
            if (_applyTarget && !page.system.pending && !page.system.applying) {
                const same = page.edge === _applyTarget.edge
                    && page.detached === _applyTarget.detached
                    && Math.round(page.transparency) === _applyTarget.transparency
                    && page.autoHide === _applyTarget.autoHide
                    && Math.round(page.widthPercent) === _applyTarget.widthPercent
                    && page.thickness === _applyTarget.thickness
                    && page.islands === _applyTarget.islands
                if (!same) {
                    const sig = _applyTarget.edge + "|" + _applyTarget.detached + "|" + _applyTarget.transparency + "|"
                        + _applyTarget.autoHide + "|" + _applyTarget.widthPercent + "|" + _applyTarget.thickness + "|" + _applyTarget.islands
                    if (sig === page._autoRetrySignature) {
                        _applyTarget = null
                        page._autoRetrySignature = ""
                    } else {
                        page._autoRetrySignature = sig
                        page.applyQueued = true
                        page.liveApply.restart()
                        return
                    }
                } else {
                    _applyTarget = null
                }
            }
            // Синхронизируем локальные свойства только когда нет queued, нет активного применения и нет ожидающего целевого состояния
            if (!_applyTarget && !page.applyQueued && !page.system.pending && !page.system.applying) {
                page._autoRetrySignature = ""
                page.edge = page.system.edge
                page.detached = page.system.detached
                page.transparency = page.system.transparency
                page.thickness = page.system.thickness
                page.islands = page.system.islands
                page.widthPercent = page.system.widthPercent
                page.autoHide = page.system.autoHide
            }
        }
    }

    component Caption: Text {
        color: theme.ink
        font.family: "Segoe UI Variable"
        font.pixelSize: 13
        renderType: Text.NativeRendering
    }
    component Choice: FluentButton {
        id: choice
        property bool selected: false
        hoverEnabled: true
        font.family: "Segoe UI Variable"
        font.pixelSize: 12
        implicitHeight: 34
        scale: pressed ? 0.97 : hovered ? 1 : 1
        Behavior on scale { NumberAnimation { duration: theme.animations ? 130 : 0; easing.type: Easing.OutCubic } }
        background: Rectangle {
            radius: 6
            color: choice.selected ? page.accent : choice.hovered ? theme.hover : theme.card
            border.width: choice.selected ? 0 : 1
            border.color: theme.line
            Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
        }
        contentItem: Text {
            text: choice.text; font: choice.font; color: choice.selected ? theme.onAccent : theme.ink
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            renderType: Text.NativeRendering
        }
    }
    component Toggle: Switch {
        id: toggle
        text: ""
        implicitWidth: 48; implicitHeight: 30
        padding: 0
        indicator: Rectangle {
            width: 48; height: 28; radius: 14
            anchors.centerIn: parent
            border.width: toggle.checked ? 0 : 1; border.color: theme.muted
            color: toggle.checked ? page.accent : theme.soft
            Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
            Rectangle {
                width: 20; height: 20; radius: 10; y: 4
                x: toggle.checked ? 24 : 4
                color: toggle.checked ? theme.onAccent : theme.ink
                Behavior on x { NumberAnimation { duration: theme.animations ? 150 : 0; easing.type: Easing.OutCubic } }
            }
        }
        contentItem: Item {}
    }

    ScrollView {
        id: pageScroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        ColumnLayout {
            width: parent.width
            spacing: 14
            Caption { text: "Панель задач"; font.pixelSize: 30; font.weight: Font.DemiBold }
            Caption {
                text: "Внешний вид и поведение панели задач Windows 11. Изменения применяются сразу и сохраняются автоматически."
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                color: theme.muted
            }            }

            Rectangle {
                id: desktop
                Layout.fillWidth: true
                implicitHeight: 132
                radius: 8; clip: true
                border.width: 1; border.color: theme.line
                gradient: Gradient {
                    GradientStop { position: 0; color: theme.dark ? "#2c3a52" : "#7ea6d8" }
                    GradientStop { position: 1; color: theme.dark ? "#1a2233" : "#5f7fb0" }
                }
                readonly property bool vertical: page.edge === "left" || page.edge === "right"
                readonly property real gap: page.detached ? 9 : 0
                readonly property real thickness: 22 * page.thickness / 48
                Rectangle {
                    x: desktop.width * 0.18; y: 24
                    width: desktop.width * 0.30; height: 50; radius: 6
                    color: Qt.rgba(1,1,1, theme.dark ? 0.08 : 0.35)
                    border.width: 1; border.color: Qt.rgba(1,1,1,0.12)
                }
                Rectangle {
                    x: desktop.width * 0.42; y: 40
                    width: desktop.width * 0.34; height: 54; radius: 6
                    color: Qt.rgba(1,1,1, theme.dark ? 0.10 : 0.45)
                    border.width: 1; border.color: Qt.rgba(1,1,1,0.14)
                }
                Rectangle {
                    id: previewBar
                    objectName: "taskbarPreview"
                    readonly property bool hidden: page.autoHide && !previewHover.hovered
                    x: desktop.vertical ? (page.edge === "right" ? desktop.width - width - desktop.gap : desktop.gap)
                       : (desktop.width - width) / 2
                    y: page.edge === "bottom" ? desktop.height - height - desktop.gap : desktop.gap
                    width: desktop.vertical ? desktop.thickness
                           : (desktop.width - 2 * desktop.gap) * (page.detached ? page.widthPercent / 100 : 1)
                    height: desktop.vertical ? desktop.height - 2 * desktop.gap : desktop.thickness
                    radius: page.detached ? 9 : 0
                    color: page.islands ? "transparent" : Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 1 - page.transparency / 130)
                    border.width: page.islands ? 0 : 1
                    border.color: Qt.rgba(1,1,1, theme.dark ? 0.10 : 0.35)
                    opacity: hidden ? 0.15 : 1
                    Behavior on x { NumberAnimation { duration: theme.animations ? 220 : 0; easing.type: Easing.OutCubic } }
                    Behavior on y { NumberAnimation { duration: theme.animations ? 220 : 0; easing.type: Easing.OutCubic } }
                    Behavior on width { NumberAnimation { duration: theme.animations ? 220 : 0; easing.type: Easing.OutCubic } }
                    Behavior on height { NumberAnimation { duration: theme.animations ? 220 : 0; easing.type: Easing.OutCubic } }
                    Behavior on radius { NumberAnimation { duration: theme.animations ? 160 : 0 } }
                    Behavior on color { ColorAnimation { duration: theme.animations ? 120 : 0 } }
                    Behavior on opacity { NumberAnimation { duration: theme.animations ? 180 : 0 } }
                    Repeater {
                        model: page.islands ? 3 : 5
                        Rectangle {
                            required property int index
                            width: page.islands ? (desktop.vertical ? 16 : index === 1 ? 78 : 28) : 9
                            height: page.islands ? (desktop.vertical ? index === 1 ? 42 : 18 : 20) : 9
                            radius: page.islands ? 7 : 3
                            x: desktop.vertical ? (previewBar.width - width) / 2
                               : page.islands ? (index === 0 ? 5 : index === 1 ? (previewBar.width - width) / 2 : previewBar.width - width - 5) : previewBar.width / 2 - 36 + index * 15
                            y: desktop.vertical ? (page.islands ? (index === 0 ? 3 : index === 1 ? (previewBar.height - height) / 2 : previewBar.height - height - 3) : previewBar.height / 2 - 36 + index * 15)
                               : (previewBar.height - height) / 2
                            color: page.islands ? Qt.rgba(theme.card.r, theme.card.g, theme.card.b, 0.72) : index === 0 ? page.accent : Qt.rgba(theme.ink.r, theme.ink.g, theme.ink.b, 0.35)
                            border.width: page.islands ? 1 : 0
                            border.color: theme.line
                        }
                    }
                }
                HoverHandler { id: previewHover }
                Caption {
                    anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 10
                    text: "Предпросмотр"
                    font.pixelSize: 11; color: Qt.rgba(1,1,1,0.75)
                }
            }

            Rectangle {
                Layout.fillWidth: true; implicitHeight: 86
                radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 8
                    Caption { text: "Расположение" }
                    RowLayout {
                        spacing: 6
                        Repeater {
                            model: [ {label: "Сверху", key: "top"}, {label: "Снизу", key: "bottom"},
                                     {label: "Слева", key: "left"}, {label: "Справа", key: "right"} ]
                            Choice {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.label
                                enabled: page.sidesAvailable || modelData.key === "top" || modelData.key === "bottom"
                                opacity: enabled ? 1 : 0.45
                                selected: page.edge === modelData.key
                                onClicked: {
                                    if (applyQueued || applying || system.pending) return
                                    page.edge = modelData.key
                                    if (page.edge !== "bottom") page.autoHide = false
                                    page.scheduleApply()
                                }
                                Accessible.name: "Расположение: " + text
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; implicitHeight: page.system && (!page.islandsAvailable || !page.thicknessAvailable) ? 116 : 86
                radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 8
                    Caption { text: "Стиль панели" }
                    RowLayout {
                        spacing: 6
                        Choice { Layout.fillWidth: true; text: "Системный"; objectName: "taskbarStyleAttached"; selected: page.panelStyle === "attached"; onClicked: page.selectStyle("attached") }
                        Choice {
                            Layout.fillWidth: true; text: "Отдельная"; objectName: "taskbarStyleDetached"
                            selected: page.panelStyle === "detached"; enabled: page.widthAvailable
                            opacity: enabled ? 1 : 0.45; onClicked: page.selectStyle("detached")
                            ToolTip.visible: hovered && !enabled
                            ToolTip.text: "Отдельная панель недоступна: рядом с приложением нет native-модуля панели."
                        }
                        Choice {
                            objectName: "taskbarStyleIslands"
                            Layout.fillWidth: true; text: "Острова"
                            selected: page.panelStyle === "islands"
                            enabled: page.islandsAvailable
                            opacity: enabled ? 1 : 0.45
                            onClicked: page.selectStyle("islands")
                            ToolTip.visible: hovered && !enabled
                            ToolTip.text: "«Острова» требуют native-модуль панели рядом с приложением."
                            Accessible.name: "Стиль панели: Острова"
                        }
                    }
                    Caption {
                        objectName: "taskbarStyleHint"
                        Layout.fillWidth: true
                        visible: !!page.system && (!page.islandsAvailable || !page.thicknessAvailable)
                        text: !page.islandsAvailable
                            ? "Стили «Острова»/«Отдельная», ширина и толщина недоступны: рядом с приложением нет native-модуля панели."
                            : "Изменение толщины недоступно на этой сборке Windows."
                        wrapMode: Text.WordWrap
                        font.pixelSize: 11
                        color: theme.muted
                    }
                }
            }

            Rectangle {
                objectName: "taskbarWidthSection"
                Layout.fillWidth: true
                implicitHeight: page.detached ? 86 : 0
                opacity: page.detached ? 1 : 0
                visible: implicitHeight > 0
                clip: true; radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                Behavior on implicitHeight { NumberAnimation { duration: theme.animations ? 180 : 0; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: theme.animations ? 140 : 0 } }
                ColumnLayout {
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.top: parent.top; anchors.margins: 12
                    height: 62; spacing: 4
                    RowLayout {
                        Caption { text: page.vertical ? "Высота панели" : "Ширина панели"; Layout.fillWidth: true }
                        Caption { text: Math.round(page.widthPercent) + "%"; opacity: 0.8 }
                    }
                    FluentSlider {
                        id: widthSlider
                        objectName: "taskbarWidth"
                        Layout.fillWidth: true; implicitHeight: 30
                        from: 40; to: 100; stepSize: 1; value: page.widthPercent
                        enabled: page.widthAvailable && !page.autoHide
                        opacity: enabled ? 1 : 0.45
                        onMoved: { page.widthPercent = value }
                        onPressedChanged: if (!pressed) page.sliderReleased()
                        Accessible.name: page.vertical ? "Высота панели" : "Ширина панели"
                    }
                }
            }

            Rectangle {
                objectName: "taskbarThicknessSection"
                Layout.fillWidth: true
                implicitHeight: page.detached ? 86 : 0
                opacity: page.detached ? 1 : 0
                visible: implicitHeight > 0
                clip: true; radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                Behavior on implicitHeight { NumberAnimation { duration: theme.animations ? 180 : 0; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: theme.animations ? 140 : 0 } }
                ColumnLayout {
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.top: parent.top; anchors.margins: 12; height: 62; spacing: 4
                    RowLayout {
                        Caption { text: "Толщина панели"; Layout.fillWidth: true }
                        Caption { text: page.thickness + " px"; opacity: 0.8 }
                    }
                    FluentSlider {
                        id: thicknessSlider
                        objectName: "taskbarThickness"
                        Layout.fillWidth: true; implicitHeight: 30
                        from: 48; to: 96; stepSize: 2; value: page.thickness
                        enabled: page.thicknessAvailable && !page.autoHide
                        opacity: enabled ? 1 : 0.45
                        onMoved: { page.thickness = Math.round(value) }
                        onPressedChanged: if (!pressed) page.sliderReleased()
                        Accessible.name: "Толщина панели"
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; implicitHeight: 86
                radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 4
                    RowLayout {
                        Caption { text: "Прозрачность"; Layout.fillWidth: true }
                        Caption { text: Math.round(page.transparency) + "%"; opacity: 0.8 }
                    }
                    FluentSlider {
                        id: transparencySlider
                        Layout.fillWidth: true
                        from: 0; to: 100; value: page.transparency; stepSize: 1
                        onMoved: { page.transparency = value }
                        onPressedChanged: if (!pressed) page.sliderReleased()
                        Accessible.name: "Прозрачность панели"
                        implicitHeight: 30
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; implicitHeight: 68
                radius: 8; color: theme.card; border.color: theme.line; border.width: 1
                RowLayout {
                    anchors.fill: parent; anchors.margins: 12
                    ColumnLayout {
                        spacing: 3; Layout.fillWidth: true
                        Caption { text: "Автоматически скрывать" }
                        Caption { text: page.edge === "bottom" ? "Показывать панель при наведении к краю экрана." : "Доступно для нижнего расположения панели."; opacity: 0.7; font.pixelSize: 11 }
                    }
                    Toggle {
                        objectName: "taskbarAutoHide"
                        checked: page.autoHide
                        enabled: page.edge === "bottom"
                        opacity: enabled ? 1 : 0.45
                        onToggled: {
                            if (applyQueued || applying || system.pending) return
                            page.autoHide = checked
                            page.scheduleApply()
                        }
                        Accessible.name: "Автоматически скрывать панель задач"
                    }
                }
            }

            Choice {
                text: "Сбросить настройки панели"
                Layout.fillWidth: true
                enabled: page.system && !page.system.pending && !page.applying
                onClicked: {
                    liveApply.stop()
                    page.applyQueued = false
                    page.system.resetAppearance()
                }
            }

            Caption {
                Layout.fillWidth: true
                text: page.system ? page.system.status : ""
                visible: text.length > 0
                wrapMode: Text.WordWrap; opacity: 0.85; font.pixelSize: 12; color: theme.muted
            }
            Item { implicitHeight: 8 }
        }
    }
