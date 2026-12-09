import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    objectName: "libraryView"

    signal openInDevelop(int index)
    signal importFolderRequested()
    signal importFilesRequested()
    signal batchExportRequested()

    property int focusedCatalogIndex: -1
    readonly property var labelColors: ["transparent", "#e05555", "#e5c045", "#5ab868", "#4c95e8", "#a36ce8", "#45bccc", "#9a9a95"]
    readonly property var labelNames: ["无", "红", "黄", "绿", "蓝", "紫", "青", "灰"]

    readonly property var inspectedItem: {
        var items = preview.libraryItems
        if (!items || items.length === 0) return null
        if (focusedCatalogIndex >= 0 && focusedCatalogIndex < items.length)
            return items[focusedCatalogIndex]
        var filtered = preview.filteredLibraryItems
        if (filtered) {
            for (var i = 0; i < filtered.length; ++i)
                if (filtered[i].selected) return filtered[i]
        }
        if (preview.activeIndex >= 0 && preview.activeIndex < items.length)
            return items[preview.activeIndex]
        return filtered && filtered.length > 0 ? filtered[0] : items[0]
    }

    function applyRating(rating) {
        if (preview.selectedCount > 1) preview.setSelectedRating(rating)
        else if (inspectedItem) preview.setPhotoRating(inspectedItem.index, rating)
    }
    function applyColorLabel(label) {
        if (preview.selectedCount > 1) preview.setSelectedColorLabel(label)
        else if (inspectedItem) preview.setPhotoColorLabel(inspectedItem.index, label)
    }

    component CollectionRow: Rectangle {
        id: crow
        property string label
        property string key
        property int count: 0
        readonly property bool isCurrent: preview.activeCollection === key
        Layout.fillWidth: true; implicitHeight: 28; radius: 4
        color: isCurrent ? Theme.selection : cmouse.containsMouse ? "#41413e" : "transparent"
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; spacing: 6
            Text { Layout.fillWidth: true; text: crow.label; color: crow.isCurrent ? Theme.selectionText : Theme.text; font.pixelSize: 11; elide: Text.ElideRight }
            Text { text: crow.count; color: crow.isCurrent ? Theme.selectionText : Theme.muted; font.pixelSize: 10 }
        }
        MouseArea { id: cmouse; anchors.fill: parent; hoverEnabled: true; onClicked: preview.activeCollection = crow.key }
    }

    component MetaRow: RowLayout {
        property string name
        property string value
        Layout.fillWidth: true; spacing: 6
        visible: value.length > 0
        Text { text: name; color: Theme.muted; font.pixelSize: 10; Layout.preferredWidth: 58 }
        Text { text: value; color: Theme.text; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    }

    RowLayout {
        anchors.fill: parent; spacing: 1

        // Left sidebar: Collections, Folders, Filters
        Rectangle {
            Layout.preferredWidth: Theme.leftWidth; Layout.fillHeight: true; color: Theme.card
            ColumnLayout {
                anchors.fill: parent; spacing: 0
                Text {
                    text: "图库与整理"
                    color: Theme.text; font.pixelSize: 14; font.bold: true
                    Layout.leftMargin: 14; Layout.preferredHeight: Theme.topHeight
                    verticalAlignment: Text.AlignVCenter
                }
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width; spacing: 0

                        Section {
                            title: "照片集"
                            CollectionRow { label: "全部照片"; key: "all"; count: Number(preview.libraryCounts.all || 0) }
                            CollectionRow { label: "最近导入"; key: "recent"; count: Number(preview.libraryCounts.recent || 0) }
                            CollectionRow { label: "已调整"; key: "edited"; count: Number(preview.libraryCounts.edited || 0) }
                        }

                        Section {
                            title: "文件夹"
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                ActionButton { Layout.fillWidth: true; text: "导入文件夹…"; accented: true; implicitHeight: 26; enabled: !preview.busy && !preview.batchExporting; onClicked: root.importFolderRequested() }
                                ActionButton { text: "单张…"; implicitHeight: 26; enabled: !preview.busy && !preview.batchExporting; onClicked: root.importFilesRequested() }
                            }
                            Text {
                                visible: preview.libraryFolders.length === 0
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: "导入的文件夹会保存在图库中，下次启动自动恢复。"
                                color: Theme.muted; font.pixelSize: 10; lineHeight: 1.35
                            }
                            Repeater {
                                model: preview.libraryFolders
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property string colKey: "folder:" + modelData.path
                                    readonly property bool isCurrent: preview.activeCollection === colKey
                                    Layout.fillWidth: true; implicitHeight: 28; radius: 4
                                    color: isCurrent ? Theme.selection : fmouse.containsMouse ? "#41413e" : "transparent"
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 4; spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            color: isCurrent ? Theme.selectionText : Theme.text
                                            font.pixelSize: 11; elide: Text.ElideMiddle
                                        }
                                        Text {
                                            text: modelData.count
                                            color: isCurrent ? Theme.selectionText : Theme.muted
                                            font.pixelSize: 10
                                        }
                                        Rectangle {
                                            width: 18; height: 18; radius: 3; color: rmouse.containsMouse ? "#60ffffff" : "transparent"
                                            Text { anchors.centerIn: parent; text: "↻"; color: isCurrent ? Theme.selectionText : Theme.muted; font.pixelSize: 11 }
                                            MouseArea {
                                                id: rmouse; anchors.fill: parent; hoverEnabled: true
                                                ToolTip.visible: containsMouse; ToolTip.text: "重新扫描文件夹"
                                                onClicked: function(m) { m.accepted = true; preview.rescanFolder(modelData.path) }
                                            }
                                        }
                                        Rectangle {
                                            width: 18; height: 18; radius: 3; color: xmouse.containsMouse ? "#60ff6060" : "transparent"
                                            Text { anchors.centerIn: parent; text: "×"; color: isCurrent ? Theme.selectionText : Theme.muted; font.pixelSize: 12 }
                                            MouseArea {
                                                id: xmouse; anchors.fill: parent; hoverEnabled: true
                                                ToolTip.visible: containsMouse; ToolTip.text: "从图库移除文件夹（不删原文件）"
                                                onClicked: function(m) { m.accepted = true; preview.removeFolderFromLibrary(modelData.path) }
                                            }
                                        }
                                    }
                                    MouseArea {
                                        id: fmouse; anchors.fill: parent; hoverEnabled: true; z: -1
                                        onClicked: preview.activeCollection = colKey
                                        ToolTip.visible: containsMouse; ToolTip.text: modelData.path
                                    }
                                }
                            }
                        }

                        Section {
                            title: "筛选"
                            TextField {
                                id: librarySearchField
                                objectName: "librarySearchField"
                                Layout.fillWidth: true; implicitHeight: 28
                                placeholderText: "按文件名或相机筛选…"
                                placeholderTextColor: Theme.muted
                                color: Theme.text; font.pixelSize: 11
                                text: preview.searchQuery
                                onTextEdited: preview.searchQuery = text
                                background: Rectangle { color: Theme.wellDark; radius: 4; border.color: librarySearchField.activeFocus ? Theme.accent : Theme.line; border.width: 1 }
                            }
                            Text { text: "最低星级"; color: Theme.muted; font.pixelSize: 10 }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 4
                                Repeater {
                                    model: [
                                        { label: "全部", value: -1 },
                                        { label: "1★", value: 1 },
                                        { label: "2★", value: 2 },
                                        { label: "3★", value: 3 },
                                        { label: "4★", value: 4 },
                                        { label: "5★", value: 5 }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool on: preview.ratingFilter === modelData.value
                                        Layout.fillWidth: true; implicitHeight: 24; radius: 3
                                        color: on ? "#645039" : Theme.well
                                        border.width: on ? 1 : 0; border.color: Theme.accent
                                        Text { anchors.centerIn: parent; text: modelData.label; color: on ? Theme.accent : Theme.text; font.pixelSize: 10 }
                                        MouseArea { anchors.fill: parent; onClicked: preview.ratingFilter = modelData.value }
                                    }
                                }
                            }
                            Text { text: "颜色标签"; color: Theme.muted; font.pixelSize: 10 }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 5
                                Rectangle {
                                    width: 24; height: 20; radius: 3
                                    color: preview.colorFilter === -1 ? "#645039" : Theme.well
                                    border.width: preview.colorFilter === -1 ? 1 : 0; border.color: Theme.accent
                                    Text { anchors.centerIn: parent; text: "全"; color: Theme.text; font.pixelSize: 10 }
                                    MouseArea { anchors.fill: parent; onClicked: preview.colorFilter = -1 }
                                }
                                Repeater {
                                    model: 8
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property bool on: preview.colorFilter === index
                                        width: 18; height: 18; radius: 9
                                        color: index === 0 ? Theme.wellDark : root.labelColors[index]
                                        border.width: on ? 2 : 1
                                        border.color: on ? Theme.accent : Theme.line
                                        Text { visible: index === 0; anchors.centerIn: parent; text: "0"; color: Theme.muted; font.pixelSize: 9 }
                                        MouseArea {
                                            anchors.fill: parent; hoverEnabled: true
                                            ToolTip.visible: containsMouse; ToolTip.text: root.labelNames[index]
                                            onClicked: preview.colorFilter = (preview.colorFilter === index ? -1 : index)
                                        }
                                    }
                                }
                            }
                            ActionButton {
                                Layout.fillWidth: true; implicitHeight: 24; text: "清除筛选"
                                visible: preview.searchQuery.length > 0 || preview.ratingFilter >= 0 || preview.colorFilter >= 0
                                onClicked: preview.clearLibraryFilters()
                            }
                        }
                    }
                }
            }
        }

        // Center grid + top sort bar + bottom batch action bar
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; color: Theme.ground
            ColumnLayout {
                anchors.fill: parent; spacing: 0

                Rectangle {
                    Layout.fillWidth: true; implicitHeight: Theme.topHeight; color: Theme.card
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 8
                        Text {
                            text: preview.filteredLibraryItems.length + " 张显示 · 共 " + preview.libraryItems.length + " 张"
                            color: Theme.text; font.pixelSize: 11; font.bold: true
                        }
                        RowLayout {
                            visible: preview.probing || preview.probeStatus.length > 0
                            spacing: 5
                            BusyIndicator { running: preview.probing; visible: preview.probing; implicitWidth: 16; implicitHeight: 16 }
                            Text { text: preview.probeStatus; color: Theme.accent; font.pixelSize: 10 }
                        }
                        Item { Layout.fillWidth: true }
                        Text { text: "排序"; color: Theme.muted; font.pixelSize: 11 }
                        ComboBox {
                            id: sortCombo; implicitWidth: 112; implicitHeight: 26
                            model: ["拍摄时间", "文件名", "星级", "导入顺序"]
                            readonly property var keys: ["date", "name", "rating", "imported"]
                            currentIndex: Math.max(0, keys.indexOf(preview.sortBy))
                            onActivated: preview.sortBy = keys[currentIndex]
                        }
                        ActionButton {
                            text: preview.sortAsc ? "升序 ↑" : "降序 ↓"
                            implicitHeight: 26; font.pixelSize: 10
                            onClicked: preview.sortAsc = !preview.sortAsc
                        }
                        Text { text: "缩略图"; color: Theme.muted; font.pixelSize: 10; Layout.leftMargin: 6 }
                        Slider {
                            id: thumbSizeSlider
                            implicitWidth: 96; implicitHeight: 24
                            from: 130; to: 260; stepSize: 6; value: 184
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true; Layout.fillHeight: true

                    Column {
                        anchors.centerIn: parent; spacing: 14
                        visible: preview.filteredLibraryItems.length === 0
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: "SpektraLab 图库"; color: "#e5e2dc"; font.pixelSize: 28; font.letterSpacing: 1 }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: preview.libraryItems.length === 0 ? "导入文件夹或拖入多张 RAW 照片，快速浏览 EXIF、评分与批量冲印" : "当前筛选条件下没有照片"
                            color: "#d0cdc6"; font.pixelSize: 12
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter; spacing: 10
                            ActionButton {
                                text: preview.libraryItems.length === 0 ? "导入文件夹…" : "清除筛选"
                                accented: true
                                onClicked: preview.libraryItems.length === 0 ? root.importFolderRequested() : preview.clearLibraryFilters()
                            }
                            ActionButton {
                                visible: preview.libraryItems.length === 0
                                text: "导入 RAW 文件…"
                                onClicked: root.importFilesRequested()
                            }
                        }
                    }

                    GridView {
                        id: grid
                        objectName: "libraryGrid"
                        anchors.fill: parent; anchors.margins: 10
                        clip: true
                        visible: preview.filteredLibraryItems.length > 0
                        property int lastClickedRow: -1
                        readonly property int cols: Math.max(1, Math.floor(width / (thumbSizeSlider.value + 10)))
                        cellWidth: Math.floor(width / cols)
                        cellHeight: Math.round(cellWidth * 0.78) + 46
                        model: preview.filteredLibraryItems
                        ScrollBar.vertical: ScrollBar {}

                        delegate: Item {
                            required property var modelData
                            required property int index
                            width: grid.cellWidth; height: grid.cellHeight

                            Rectangle {
                                anchors.fill: parent; anchors.margins: 5; radius: 5
                                color: Theme.card
                                border.width: modelData.active ? 2 : modelData.selected ? 1.5 : 1
                                border.color: modelData.active ? Theme.accent : modelData.selected ? Theme.selection : "#3c3c39"

                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 6; spacing: 5

                                    Rectangle {
                                        Layout.fillWidth: true; Layout.fillHeight: true
                                        color: Theme.wellDark; radius: 3; clip: true

                                        Text {
                                            anchors.centerIn: parent
                                            visible: thumbImg.status !== Image.Ready
                                            text: modelData.error ? "无法读取" : "读取缩略图中…"
                                            color: modelData.error ? "#ffb39f" : Theme.muted
                                            font.pixelSize: 10
                                        }

                                        Image {
                                            id: thumbImg
                                            anchors.fill: parent; anchors.margins: 3
                                            source: modelData.thumbKey ? ("image://thumb/" + modelData.thumbKey + "?rev=" + modelData.thumbRev) : ""
                                            fillMode: Image.PreserveAspectFit
                                            asynchronous: true
                                            cache: false
                                        }

                                        // Color label dot
                                        Rectangle {
                                            anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 6
                                            width: 10; height: 10; radius: 5
                                            visible: modelData.colorLabel > 0 && modelData.colorLabel < root.labelColors.length
                                            color: root.labelColors[modelData.colorLabel] || "transparent"
                                            border.width: 1; border.color: "#cc000000"
                                        }

                                        // Edited badge
                                        Rectangle {
                                            anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 6
                                            visible: modelData.edited
                                            width: 34; height: 16; radius: 3; color: "#cc645039"
                                            border.width: 1; border.color: Theme.accent
                                            Text { anchors.centerIn: parent; text: "已调"; color: Theme.text; font.pixelSize: 9 }
                                        }

                                        // Selection toggle box
                                        Rectangle {
                                            anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 5
                                            width: 18; height: 18; radius: 3
                                            color: modelData.selected ? Theme.accent : "#991e1e1c"
                                            border.width: 1; border.color: modelData.selected ? Theme.accent : Theme.line
                                            Text { anchors.centerIn: parent; visible: modelData.selected; text: "✓"; color: "#1e1e1c"; font.pixelSize: 11; font.bold: true }
                                            MouseArea {
                                                anchors.fill: parent
                                                onClicked: function(m) {
                                                    m.accepted = true
                                                    preview.setItemSelected(modelData.index, !modelData.selected)
                                                    root.focusedCatalogIndex = modelData.index
                                                    grid.lastClickedRow = index
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            color: Theme.text; font.pixelSize: 10; elide: Text.ElideMiddle
                                        }
                                        Text {
                                            visible: modelData.rating > 0
                                            text: "★".repeat(modelData.rating)
                                            color: Theme.accent; font.pixelSize: 9
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.captureDate || modelData.camera || ""
                                            color: Theme.muted; font.pixelSize: 9; elide: Text.ElideRight
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent; z: -1
                                    onClicked: function(mouse) {
                                        root.focusedCatalogIndex = modelData.index
                                        if ((mouse.modifiers & Qt.ShiftModifier) && grid.lastClickedRow >= 0) {
                                            preview.selectRange(grid.lastClickedRow, index)
                                        } else if (mouse.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) {
                                            preview.setItemSelected(modelData.index, !modelData.selected)
                                            grid.lastClickedRow = index
                                        } else {
                                            preview.selectOnly(modelData.index)
                                            grid.lastClickedRow = index
                                        }
                                    }
                                    onDoubleClicked: {
                                        root.focusedCatalogIndex = modelData.index
                                        root.openInDevelop(modelData.index)
                                    }
                                }
                            }
                        }
                    }

                    DropArea {
                        anchors.fill: parent
                        enabled: !preview.busy && !preview.batchExporting
                        onDropped: function(drop) { if (drop.hasUrls) preview.openFiles(drop.urls) }
                    }
                }

                // Bottom batch actions
                Rectangle {
                    Layout.fillWidth: true; implicitHeight: 44; color: Theme.card
                    Rectangle { width: parent.width; height: 1; color: Theme.line; opacity: 0.5 }
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 8
                        ActionButton { text: "全选"; implicitHeight: 26; font.pixelSize: 10; enabled: preview.libraryItems.length > 0 && !preview.batchExporting; onClicked: preview.selectAllPhotos(true) }
                        ActionButton { text: "取消选择"; implicitHeight: 26; font.pixelSize: 10; enabled: preview.selectedCount > 0 && !preview.batchExporting; onClicked: preview.selectAllPhotos(false) }
                        Text { text: "已选 " + preview.selectedCount + " 张"; color: Theme.muted; font.pixelSize: 11 }
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            text: "同步设置到所选"
                            implicitHeight: 26; font.pixelSize: 10
                            enabled: preview.hasFrame && preview.selectedCount > 0 && !preview.busy && !preview.batchExporting
                            onClicked: preview.syncSelectedSettings(false)
                            ToolTip.visible: hovered; ToolTip.text: "将当前冲印中的胶片、相纸、效果和日期后背同步到所选照片"
                        }
                        ActionButton {
                            text: "批量导出所选…"
                            accented: preview.selectedCount > 0
                            implicitHeight: 26; font.pixelSize: 10
                            enabled: preview.selectedCount > 0 && !preview.busy && !preview.batchExporting
                            onClicked: root.batchExportRequested()
                        }
                        ActionButton {
                            text: "从图库移除"
                            implicitHeight: 26; font.pixelSize: 10
                            enabled: preview.selectedCount > 0 && !preview.busy && !preview.batchExporting
                            onClicked: preview.removeSelectedFromLibrary()
                        }
                    }
                }
            }
        }

        // Right inspector
        Rectangle {
            Layout.preferredWidth: Theme.rightWidth; Layout.fillHeight: true; color: Theme.card
            ColumnLayout {
                anchors.fill: parent; spacing: 0
                Text {
                    text: "照片检查器"
                    color: Theme.text; font.pixelSize: 14; font.bold: true
                    Layout.leftMargin: 14; Layout.preferredHeight: Theme.topHeight
                    verticalAlignment: Text.AlignVCenter
                }
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width; spacing: 0

                        Section {
                            title: "预览"
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 164; color: Theme.wellDark; radius: 3; clip: true
                                Text {
                                    anchors.centerIn: parent
                                    visible: !root.inspectedItem || inspectImg.status !== Image.Ready
                                    text: root.inspectedItem ? "加载缩略图中…" : "未选择照片"
                                    color: Theme.muted; font.pixelSize: 11
                                }
                                Image {
                                    id: inspectImg
                                    anchors.fill: parent; anchors.margins: 4
                                    source: root.inspectedItem && root.inspectedItem.thumbKey ? ("image://thumb/" + root.inspectedItem.thumbKey + "?rev=" + root.inspectedItem.thumbRev) : ""
                                    fillMode: Image.PreserveAspectFit; asynchronous: true; cache: false
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: root.inspectedItem ? root.inspectedItem.name : "—"
                                color: Theme.text; font.pixelSize: 11; font.bold: true; elide: Text.ElideMiddle
                            }
                            ActionButton {
                                Layout.fillWidth: true; accented: true; text: "在冲印中打开"
                                enabled: root.inspectedItem !== null && !preview.busy && !preview.batchExporting
                                onClicked: root.openInDevelop(root.inspectedItem.index)
                            }
                        }

                        Section {
                            title: "星级与颜色标签"
                            RowLayout {
                                Layout.fillWidth: true; spacing: 4
                                Repeater {
                                    model: 5
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property int starValue: index + 1
                                        readonly property bool lit: root.inspectedItem && root.inspectedItem.rating >= starValue
                                        width: 26; height: 26; radius: 3; color: Theme.wellDark
                                        Text { anchors.centerIn: parent; text: lit ? "★" : "☆"; color: lit ? Theme.accent : Theme.muted; font.pixelSize: 15 }
                                        MouseArea {
                                            anchors.fill: parent
                                            enabled: root.inspectedItem !== null
                                            onClicked: root.applyRating(root.inspectedItem && root.inspectedItem.rating === starValue ? 0 : starValue)
                                        }
                                    }
                                }
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    text: "清零"; implicitHeight: 24; font.pixelSize: 10
                                    enabled: root.inspectedItem !== null
                                    onClicked: root.applyRating(0)
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                Repeater {
                                    model: 8
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property bool on: root.inspectedItem && root.inspectedItem.colorLabel === index
                                        width: 22; height: 22; radius: 11
                                        color: index === 0 ? Theme.wellDark : root.labelColors[index]
                                        border.width: on ? 2 : 1
                                        border.color: on ? Theme.accent : Theme.line
                                        Text { visible: index === 0; anchors.centerIn: parent; text: "0"; color: Theme.muted; font.pixelSize: 10 }
                                        MouseArea {
                                            anchors.fill: parent; hoverEnabled: true
                                            enabled: root.inspectedItem !== null
                                            ToolTip.visible: containsMouse; ToolTip.text: root.labelNames[index]
                                            onClicked: root.applyColorLabel(index)
                                        }
                                    }
                                }
                            }
                            Text {
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: preview.selectedCount > 1 ? ("当前将应用到全部已选 " + preview.selectedCount + " 张照片。快捷键 0–5 可快速评星。") : "快捷键 0–5 可快速设定星级。"
                                color: Theme.muted; font.pixelSize: 10; lineHeight: 1.35
                            }
                        }

                        Section {
                            title: "EXIF 与信息"
                            MetaRow { name: "相机"; value: root.inspectedItem ? (root.inspectedItem.camera || "未读取") : "" }
                            MetaRow { name: "拍摄时间"; value: root.inspectedItem ? (root.inspectedItem.captureDate || "未读取") : "" }
                            MetaRow { name: "曝光参数"; value: root.inspectedItem ? (root.inspectedItem.exposureSummary || "") : "" }
                            MetaRow { name: "分辨率"; value: root.inspectedItem && root.inspectedItem.width > 0 ? (root.inspectedItem.width + " × " + root.inspectedItem.height + " 像素") : "" }
                            MetaRow { name: "调整状态"; value: root.inspectedItem ? (root.inspectedItem.edited ? "已保存非破坏性调整" : "默认预设") : "" }
                            MetaRow { name: "文件路径"; value: root.inspectedItem ? root.inspectedItem.path : "" }
                        }
                    }
                }
            }
        }
    }
}
